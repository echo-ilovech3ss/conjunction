use crate::identity::{ExecutionRoute, OfferKey, OfferRecord, SupportStatus};
use crate::security::sha256_bytes;
use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::fs;
use std::path::Path;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum CatalogCategory {
    Apps,
    Games,
    Cli,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum CatalogProvider {
    ConjunctionBundle,
    AppImage,
    Flatpak,
    FedoraBase,
    Homebrew,
    AndroidFDroid,
    WindowsReviewed,
    SteamProton,
    MacPaired,
}

impl CatalogProvider {
    pub fn as_str(self) -> &'static str {
        match self {
            CatalogProvider::ConjunctionBundle => "bundle",
            CatalogProvider::AppImage => "appimage",
            CatalogProvider::Flatpak => "flatpak",
            CatalogProvider::FedoraBase => "fedora_base",
            CatalogProvider::Homebrew => "homebrew",
            CatalogProvider::AndroidFDroid => "fdroid",
            CatalogProvider::WindowsReviewed => "windows",
            CatalogProvider::SteamProton => "steam",
            CatalogProvider::MacPaired => "mac_paired",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct CatalogItem {
    pub offer: OfferRecord,
    pub category: CatalogCategory,
    pub summary: String,
    #[serde(default)]
    pub installed: bool,
    #[serde(default)]
    pub user_preferred: bool,
    #[serde(default)]
    pub mac_only_cask: bool,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct VerifiedProductGroup {
    pub product_id: String,
    pub display_name: String,
    pub publisher_id: String,
    pub category: CatalogCategory,
    pub primary_offer: OfferRecord,
    pub all_offers: Vec<CatalogItem>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct CatalogGeneration {
    pub generation: u64,
    pub updated_at_epoch_s: u64,
    pub expires_at_epoch_s: u64,
    pub source_sha256: String,
    #[serde(default)]
    pub disabled_sources: BTreeSet<String>,
    pub items: Vec<CatalogItem>,
}

/// Zero-dependency local inverted token catalog index (S5 / C01 / E1).
/// Never runs package managers or hits the network during search.
#[derive(Debug, Clone, Default)]
pub struct CatalogIndex {
    pub generation: u64,
    pub expires_at_epoch_s: u64,
    pub disabled_sources: BTreeSet<String>,
    items: Vec<CatalogItem>,
    inverted: HashMap<String, Vec<usize>>,
}

impl CatalogIndex {
    pub fn build(gen: CatalogGeneration) -> Self {
        let mut inverted: HashMap<String, Vec<usize>> = HashMap::new();
        for (idx, item) in gen.items.iter().enumerate() {
            let mut seen = BTreeSet::new();
            for tok in tokenize(&item.offer.display_name)
                .into_iter()
                .chain(tokenize(&item.offer.key.upstream_id))
                .chain(tokenize(&item.summary))
            {
                if seen.insert(tok.clone()) {
                    inverted.entry(tok).or_default().push(idx);
                }
            }
        }
        Self {
            generation: gen.generation,
            expires_at_epoch_s: gen.expires_at_epoch_s,
            disabled_sources: gen.disabled_sources,
            items: gen.items,
            inverted,
        }
    }

    pub fn is_expired(&self, now_epoch_s: u64) -> bool {
        self.expires_at_epoch_s > 0 && now_epoch_s > self.expires_at_epoch_s
    }

    pub fn len(&self) -> usize {
        self.items.len()
    }

    pub fn is_empty(&self) -> bool {
        self.items.is_empty()
    }

    /// Saves a new generation atomically with SHA-256 verification.
    pub fn save_generation_atomic(path: &Path, mut gen: CatalogGeneration) -> std::io::Result<()> {
        let items_json = serde_json::to_vec(&gen.items)
            .map_err(|e| std::io::Error::new(std::io::ErrorKind::InvalidData, e))?;
        gen.source_sha256 = sha256_bytes(&items_json);
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)?;
        }
        let tmp = path.with_extension("catalog.tmp");
        let payload = serde_json::to_vec(&gen)
            .map_err(|e| std::io::Error::new(std::io::ErrorKind::InvalidData, e))?;
        let mut f = fs::File::create(&tmp)?;
        use std::io::Write;
        f.write_all(&payload)?;
        f.sync_all()?;
        drop(f);
        fs::rename(&tmp, path)?;
        Ok(())
    }

    /// Loads generation while rejecting tampered/corrupt payloads (rollback to last-good stays safe).
    pub fn load_verified(path: &Path) -> Result<Self, String> {
        let raw = fs::read_to_string(path).map_err(|e| format!("catalog read failed: {}", e))?;
        let gen: CatalogGeneration =
            serde_json::from_str(&raw).map_err(|e| format!("corrupt catalog JSON: {}", e))?;
        let items_json =
            serde_json::to_vec(&gen.items).map_err(|e| format!("re-serialize failed: {}", e))?;
        let actual = sha256_bytes(&items_json);
        if !gen.source_sha256.is_empty() && actual != gen.source_sha256 {
            return Err("catalog SHA-256 mismatch; refusing corrupted generation".to_string());
        }
        Ok(Self::build(gen))
    }

    /// Groups verified offers by `(product_id, publisher_id)` — NEVER by bare display name —
    /// so unrelated publishers sharing a name stay separate rows.
    pub fn search(
        &self,
        query: &str,
        category: Option<CatalogCategory>,
        offset: usize,
        limit: usize,
    ) -> (usize, Vec<VerifiedProductGroup>) {
        let tokens = tokenize(query);
        let candidates: Vec<usize> = if tokens.is_empty() {
            (0..self.items.len()).collect()
        } else {
            let mut counts: HashMap<usize, usize> = HashMap::new();
            for tok in &tokens {
                if let Some(list) = self.inverted.get(tok) {
                    for &i in list {
                        *counts.entry(i).or_default() += 1;
                    }
                } else {
                    // Prefix match only on token map when exact miss occurs
                    for (k, list) in &self.inverted {
                        if k.starts_with(tok) {
                            for &i in list {
                                *counts.entry(i).or_default() += 1;
                            }
                        }
                    }
                }
            }
            counts
                .into_iter()
                .filter(|(_, c)| *c >= tokens.len())
                .map(|(i, _)| i)
                .collect()
        };

        let mut groups: BTreeMap<(String, String), Vec<CatalogItem>> = BTreeMap::new();
        for idx in candidates {
            let item = &self.items[idx];
            if self.disabled_sources.contains(&item.offer.key.provider) {
                continue;
            }
            if let Some(cat) = category {
                if item.category != cat {
                    continue;
                }
            }
            // Key strictly by product_id + publisher_id (never display name!)
            let gkey = (
                item.offer.product_id.clone(),
                item.offer.publisher_id.clone(),
            );
            groups.entry(gkey).or_default().push(item.clone());
        }

        let mut ranked: Vec<(i32, VerifiedProductGroup)> = groups
            .into_iter()
            .filter_map(|((product_id, publisher_id), mut offers)| {
                offers.sort_by_key(|it| std::cmp::Reverse(offer_rank_score(it)));
                let primary = offers.iter().find(|it| !is_unavailable(it))?.clone();
                let score = offer_rank_score(&primary);
                Some((
                    score,
                    VerifiedProductGroup {
                        product_id,
                        display_name: primary.offer.display_name.clone(),
                        publisher_id,
                        category: primary.category,
                        primary_offer: primary.offer,
                        all_offers: offers,
                    },
                ))
            })
            .collect();

        ranked.sort_by(|a, b| {
            b.0.cmp(&a.0)
                .then_with(|| a.1.display_name.cmp(&b.1.display_name))
        });

        let total = ranked.len();
        let page = ranked
            .into_iter()
            .skip(offset)
            .take(limit.max(1).min(200))
            .map(|(_, g)| g)
            .collect();
        (total, page)
    }

    pub fn count_by_provider(&self) -> BTreeMap<String, usize> {
        let mut counts = BTreeMap::new();
        for item in &self.items {
            if !self.disabled_sources.contains(&item.offer.key.provider) && !is_unavailable(item) {
                *counts.entry(item.offer.key.provider.clone()).or_default() += 1;
            }
        }
        counts
    }
}

fn is_unavailable(item: &CatalogItem) -> bool {
    if item.mac_only_cask || item.offer.route == ExecutionRoute::ResearchUnavailable {
        return true;
    }
    item.offer
        .evidence
        .as_ref()
        .is_some_and(|e| e.status == SupportStatus::Unavailable || e.kernel_level_blocker)
}

/// Ranking per S5: installed > user preferred > native trusted > tested compat > unknown.
fn offer_rank_score(item: &CatalogItem) -> i32 {
    let mut score = 0;
    if item.installed {
        score += 10_000;
    }
    if item.user_preferred {
        score += 5_000;
    }
    if item.offer.publisher_verified {
        score += 500;
    }
    score += match item.offer.route {
        ExecutionRoute::NativeLinux => 400,
        ExecutionRoute::WindowsWine => 250,
        ExecutionRoute::WindowsTranslated => 200,
        ExecutionRoute::AndroidContainer => 180,
        ExecutionRoute::PairedMac | ExecutionRoute::PairedMacVm => 120,
        ExecutionRoute::ResearchUnavailable => -10_000,
    };
    if let Some(ref ev) = item.offer.evidence {
        score += match ev.status {
            SupportStatus::Tested => 100,
            SupportStatus::Limited => 50,
            SupportStatus::Unknown => 0,
            SupportStatus::Unavailable => -10_000,
        };
    }
    score
}

fn tokenize(raw: &str) -> Vec<String> {
    raw.to_lowercase()
        .split(|c: char| !c.is_alphanumeric())
        .filter(|s| s.len() >= 2)
        .map(|s| s.to_string())
        .collect()
}

pub fn built_in_seed_catalog(now_epoch_s: u64) -> CatalogGeneration {
    let mk = |pid: &str,
              name: &str,
              pub_id: &str,
              prov: CatalogProvider,
              upstream: &str,
              route: ExecutionRoute,
              cat: CatalogCategory,
              summary: &str,
              license: &str,
              dl: u64,
              disk: u64| CatalogItem {
        offer: OfferRecord {
            key: OfferKey {
                provider: prov.as_str().to_string(),
                origin: "curated".to_string(),
                upstream_id: upstream.to_string(),
                channel: "stable".to_string(),
                arch: crate::bundle::host_arch().to_string(),
                scope: "user".to_string(),
            },
            product_id: pid.to_string(),
            display_name: name.to_string(),
            version: "latest".to_string(),
            route,
            publisher_id: pub_id.to_string(),
            publisher_verified: true,
            license: license.to_string(),
            permissions: vec![],
            download_bytes: dl,
            disk_bytes: disk,
            evidence: None,
        },
        category: cat,
        summary: summary.to_string(),
        installed: false,
        user_preferred: false,
        mac_only_cask: false,
    };

    CatalogGeneration {
        generation: 1,
        updated_at_epoch_s: now_epoch_s,
        expires_at_epoch_s: now_epoch_s + 7 * 86_400,
        source_sha256: String::new(),
        disabled_sources: BTreeSet::new(),
        items: vec![
            mk("org.mozilla.firefox", "Firefox", "mozilla", CatalogProvider::Flatpak, "org.mozilla.firefox", ExecutionRoute::NativeLinux, CatalogCategory::Apps, "Fast private web browser", "MPL-2.0", 92_000_000, 260_000_000),
            mk("org.videolan.VLC", "VLC Media Player", "videolan", CatalogProvider::Flatpak, "org.videolan.VLC", ExecutionRoute::NativeLinux, CatalogCategory::Apps, "Play any video or audio format", "GPL-2.0", 54_000_000, 145_000_000),
            mk("org.gimp.GIMP", "GIMP", "gimp", CatalogProvider::Flatpak, "org.gimp.GIMP", ExecutionRoute::NativeLinux, CatalogCategory::Apps, "Image editing and retouching", "GPL-3.0", 115_000_000, 340_000_000),
            mk("com.valvesoftware.Steam", "Steam", "valve", CatalogProvider::SteamProton, "com.valvesoftware.Steam", ExecutionRoute::NativeLinux, CatalogCategory::Games, "PC gaming and Proton compatibility", "Proprietary", 180_000_000, 520_000_000),
            mk("net.lutris.Lutris", "Lutris", "lutris", CatalogProvider::Flatpak, "net.lutris.Lutris", ExecutionRoute::WindowsWine, CatalogCategory::Games, "Open gaming platform for Wine and emulators", "GPL-3.0", 48_000_000, 140_000_000),
            mk("org.brew.ripgrep", "ripgrep", "homebrew", CatalogProvider::Homebrew, "ripgrep", ExecutionRoute::NativeLinux, CatalogCategory::Cli, "Recursively search directories for regex", "MIT", 3_200_000, 9_500_000),
            mk("org.brew.jq", "jq", "homebrew", CatalogProvider::Homebrew, "jq", ExecutionRoute::NativeLinux, CatalogCategory::Cli, "Lightweight command-line JSON processor", "MIT", 1_400_000, 4_000_000),
            mk("org.fdroid.NewPipe", "NewPipe", "fdroid", CatalogProvider::AndroidFDroid, "org.schabi.newpipe", ExecutionRoute::AndroidContainer, CatalogCategory::Apps, "Lightweight Android video client via Waydroid", "GPL-3.0", 14_000_000, 42_000_000),
            mk("org.win.notepadpp", "Notepad++", "notepad-plus-plus", CatalogProvider::WindowsReviewed, "notepad-plus-plus", ExecutionRoute::WindowsWine, CatalogCategory::Apps, "Win32 source code editor via Wine", "GPL-3.0", 4_800_000, 16_000_000),
            mk("com.apple.xcode", "Xcode", "apple", CatalogProvider::MacPaired, "com.apple.dt.Xcode", ExecutionRoute::PairedMac, CatalogCategory::Apps, "Runs on your paired Mac or Mac VM", "Apple-SLA", 0, 0),
        ],
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_never_merges_unrelated_publishers_sharing_display_name() {
        let mk = |pub_id: &str, pid: &str, prov: &str, route: ExecutionRoute| CatalogItem {
            offer: OfferRecord {
                key: OfferKey {
                    provider: prov.into(),
                    origin: "test".into(),
                    upstream_id: pid.into(),
                    channel: "stable".into(),
                    arch: "x86_64".into(),
                    scope: "user".into(),
                },
                product_id: pid.into(),
                display_name: "Sketchpad".into(),
                version: "1.0".into(),
                route,
                publisher_id: pub_id.into(),
                publisher_verified: true,
                license: "MIT".into(),
                permissions: vec![],
                download_bytes: 100,
                disk_bytes: 200,
                evidence: None,
            },
            category: CatalogCategory::Apps,
            summary: "drawing app".into(),
            installed: false,
            user_preferred: false,
            mac_only_cask: false,
        };
        let gen = CatalogGeneration {
            generation: 1,
            updated_at_epoch_s: 10,
            expires_at_epoch_s: 1000,
            source_sha256: String::new(),
            disabled_sources: BTreeSet::new(),
            items: vec![
                mk("acme", "org.acme.sketchpad", "flatpak", ExecutionRoute::NativeLinux),
                mk("acme", "org.acme.sketchpad", "windows", ExecutionRoute::WindowsWine),
                mk("evilcorp", "com.evil.sketchpad", "appimage", ExecutionRoute::NativeLinux),
            ],
        };
        let idx = CatalogIndex::build(gen);
        let (total, results) = idx.search("sketchpad", Some(CatalogCategory::Apps), 0, 40);
        assert_eq!(total, 2, "must group acme offers together and keep evilcorp separate");
        let acme = results.iter().find(|g| g.publisher_id == "acme").unwrap();
        assert_eq!(acme.all_offers.len(), 2);
        assert_eq!(acme.primary_offer.route, ExecutionRoute::NativeLinux);
    }

    #[test]
    fn test_corrupt_generation_rejected_and_mac_only_cask_excluded() {
        let dir = std::env::temp_dir().join(format!(
            "conj_catalog_test_{}",
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        let path = dir.join("catalog.json");
        let mut gen = built_in_seed_catalog(100);
        gen.items.push(CatalogItem {
            mac_only_cask: true,
            ..gen.items[0].clone()
        });
        CatalogIndex::save_generation_atomic(&path, gen).unwrap();
        let idx = CatalogIndex::load_verified(&path).unwrap();
        let (_, res) = idx.search("firefox", None, 0, 40);
        assert_eq!(res.len(), 1);
        assert_eq!(res[0].all_offers.len(), 2);
        assert!(!res[0].primary_offer.display_name.is_empty());

        // Tamper payload -> must reject
        let tampered = fs::read_to_string(&path).unwrap().replace("Firefox", "Pwnfox");
        fs::write(&path, tampered).unwrap();
        assert!(CatalogIndex::load_verified(&path).is_err());
        let _ = fs::remove_dir_all(&dir);
    }
}
