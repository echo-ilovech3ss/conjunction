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
    pub icon_ref: Option<String>,
    #[serde(default)]
    pub installed: bool,
    #[serde(default)]
    pub user_preferred: bool,
    #[serde(default)]
    pub mac_only_cask: bool,
    #[serde(default)]
    pub store: StoreInfo,
}

/// App-store presentation metadata (human text, never used for install decisions).
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct StoreInfo {
    #[serde(default)]
    pub developer: String,
    #[serde(default)]
    pub description: String,
    #[serde(default)]
    pub screenshots: Vec<String>,
    /// Everyday groups: `web`, `chat`, `media`, `work`, `games`, `creative`, `tools`.
    #[serde(default)]
    pub groups: Vec<String>,
    /// Extra words people type ("word", "photoshop", "whatsapp").
    #[serde(default)]
    pub keywords: String,
    /// 1-based position in the hand-picked list; 0 = not hand-picked.
    #[serde(default)]
    pub featured: u32,
    /// True once this entry came from the live Flathub list rather than the built-in one.
    #[serde(default)]
    pub live: bool,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct VerifiedProductGroup {
    pub product_id: String,
    pub display_name: String,
    pub publisher_id: String,
    pub category: CatalogCategory,
    #[serde(default)]
    pub icon_ref: Option<String>,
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
                let icon_ref = offers
                    .iter()
                    .find_map(|it| it.icon_ref.clone())
                    .or_else(|| primary.icon_ref.clone());
                let score = offer_rank_score(&primary);
                Some((
                    score,
                    VerifiedProductGroup {
                        product_id,
                        display_name: primary.offer.display_name.clone(),
                        publisher_id,
                        category: primary.category,
                        icon_ref,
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

/// Ranking per S5: user-installed > user preferred > native trusted > tested compat > unknown.
/// OS-managed base RPMs (`fedora_base`) remain searchable but rank behind installable apps on Explore.
fn offer_rank_score(item: &CatalogItem) -> i32 {
    let mut score = 0;
    let is_base_rpm = item.offer.key.provider == CatalogProvider::FedoraBase.as_str();
    if item.installed && !is_base_rpm {
        score += 10_000;
    }
    if item.user_preferred {
        score += 5_000;
    }
    if is_base_rpm {
        score -= 2_000;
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
              icon: &str,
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
        icon_ref: Some(icon.to_string()),
        installed: false,
        user_preferred: false,
        mac_only_cask: false,
        store: StoreInfo::default(),
    };

    let mut items = curated_store_items(crate::bundle::host_arch());
    items.extend([
        mk("org.brew.ripgrep", "ripgrep", "homebrew", CatalogProvider::Homebrew, "ripgrep", ExecutionRoute::NativeLinux, CatalogCategory::Cli, "Recursively search directories for regex", "MIT", "utilities-terminal", 3_200_000, 9_500_000),
        mk("org.brew.jq", "jq", "homebrew", CatalogProvider::Homebrew, "jq", ExecutionRoute::NativeLinux, CatalogCategory::Cli, "Lightweight command-line JSON processor", "MIT", "utilities-terminal", 1_400_000, 4_000_000),
    ]);
    CatalogGeneration {
        generation: 1,
        updated_at_epoch_s: now_epoch_s,
        expires_at_epoch_s: now_epoch_s + 7 * 86_400,
        source_sha256: String::new(),
        disabled_sources: BTreeSet::new(),
        items,
    }
}

/// Parses tab-separated output of `flatpak remote-ls --app --columns=application,name,description,version,branch,arch`.
pub fn parse_flatpak_remote_ls(output: &str, origin: &str, scope: &str) -> Vec<CatalogItem> {
    let mut items = Vec::new();
    for line in output.lines() {
        let cols: Vec<&str> = line.split('\t').collect();
        if cols.len() < 2 {
            continue;
        }
        let app_id = cols[0].trim();
        let name = cols[1].trim();
        if app_id.is_empty() || name.is_empty() || !OfferKey::is_safe_id(app_id) {
            continue;
        }
        let summary = cols.get(2).copied().unwrap_or("").trim();
        let version = cols.get(3).copied().unwrap_or("stable").trim();
        let branch = cols.get(4).copied().unwrap_or("stable").trim();
        let arch = cols
            .get(5)
            .copied()
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| crate::bundle::host_arch());
        let publisher_id = app_id.split('.').take(2).collect::<Vec<_>>().join(".");
        let category = if summary.to_ascii_lowercase().contains("game")
            || app_id.to_ascii_lowercase().contains("game")
        {
            CatalogCategory::Games
        } else {
            CatalogCategory::Apps
        };
        items.push(CatalogItem {
            offer: OfferRecord {
                key: OfferKey {
                    provider: CatalogProvider::Flatpak.as_str().to_string(),
                    origin: origin.to_string(),
                    upstream_id: app_id.to_string(),
                    channel: if branch.is_empty() { "stable" } else { branch }.to_string(),
                    arch: arch.to_string(),
                    scope: scope.to_string(),
                },
                product_id: app_id.to_string(),
                display_name: name.to_string(),
                version: if version.is_empty() { "stable" } else { version }.to_string(),
                route: ExecutionRoute::NativeLinux,
                publisher_id,
                publisher_verified: origin == "flathub",
                license: "See Flatpak metadata".to_string(),
                permissions: vec![],
                download_bytes: 0,
                disk_bytes: 0,
                evidence: None,
            },
            category,
            summary: summary.to_string(),
            icon_ref: Some(app_id.to_string()),
            installed: false,
            user_preferred: false,
            mac_only_cask: false,
            store: StoreInfo::default(),
        });
    }
    items
}

/// Parses tab-separated output of `rpm -qa --qf '%{NAME}\t%{VERSION}-%{RELEASE}\t%{SUMMARY}\t%{LICENSE}\n'`
/// as read-only OS-managed Fedora entries (never silently auto-layered or removed).
pub fn parse_rpm_qa(output: &str) -> Vec<CatalogItem> {
    let arch = crate::bundle::host_arch().to_string();
    let mut items = Vec::new();
    for line in output.lines() {
        let cols: Vec<&str> = line.split('\t').collect();
        if cols.len() < 2 {
            continue;
        }
        let name = cols[0].trim();
        let ver = cols[1].trim();
        if name.is_empty() || !OfferKey::is_safe_id(name) {
            continue;
        }
        let summary = cols.get(2).copied().unwrap_or("").trim();
        let license = cols.get(3).copied().unwrap_or("unknown").trim();
        items.push(CatalogItem {
            offer: OfferRecord {
                key: OfferKey {
                    provider: CatalogProvider::FedoraBase.as_str().to_string(),
                    origin: "os-image".to_string(),
                    upstream_id: name.to_string(),
                    channel: "bootc".to_string(),
                    arch: arch.clone(),
                    scope: "system".to_string(),
                },
                product_id: format!("rpm:{}", name),
                display_name: name.to_string(),
                version: ver.to_string(),
                route: ExecutionRoute::NativeLinux,
                publisher_id: "fedora".to_string(),
                publisher_verified: true,
                license: license.to_string(),
                permissions: vec!["os-managed".to_string()],
                download_bytes: 0,
                disk_bytes: 0,
                evidence: None,
            },
            category: CatalogCategory::Cli,
            summary: summary.to_string(),
            icon_ref: Some(name.to_ascii_lowercase()),
            installed: true,
            user_preferred: false,
            mac_only_cask: false,
            store: StoreInfo::default(),
        });
    }
    items
}

/// Parses F-Droid `index-v1.json` metadata safely (metadata only, preserves license/signer/ABI).
pub fn parse_fdroid_index_v1(raw_json: &str) -> Result<Vec<CatalogItem>, String> {
    let v: serde_json::Value =
        serde_json::from_str(raw_json).map_err(|e| format!("invalid F-Droid JSON: {}", e))?;
    let apps = v
        .get("apps")
        .and_then(|x| x.as_array())
        .ok_or_else(|| "missing 'apps' array in F-Droid index".to_string())?;
    let packages = v.get("packages").and_then(|x| x.as_object());
    let mut out = Vec::new();
    for app in apps {
        let Some(pkg) = app.get("packageName").and_then(|x| x.as_str()) else {
            continue;
        };
        if !OfferKey::is_safe_id(pkg) {
            continue;
        }
        let name = app
            .get("name")
            .and_then(|x| x.as_str())
            .or_else(|| {
                app.pointer("/localized/en-US/name").and_then(|x| x.as_str())
            })
            .unwrap_or(pkg);
        let summary = app
            .get("summary")
            .and_then(|x| x.as_str())
            .or_else(|| {
                app.pointer("/localized/en-US/summary").and_then(|x| x.as_str())
            })
            .unwrap_or("");
        let license = app.get("license").and_then(|x| x.as_str()).unwrap_or("unknown");
        let latest_pkg = packages
            .and_then(|m| m.get(pkg))
            .and_then(|a| a.as_array())
            .and_then(|arr| arr.first());
        let version = latest_pkg
            .and_then(|p| p.get("versionName"))
            .and_then(|x| x.as_str())
            .unwrap_or("unknown");
        let size = latest_pkg
            .and_then(|p| p.get("size"))
            .and_then(|x| x.as_u64())
            .unwrap_or(0);
        let signer = latest_pkg
            .and_then(|p| p.get("signer"))
            .and_then(|x| x.as_str())
            .unwrap_or("");
        out.push(CatalogItem {
            offer: OfferRecord {
                key: OfferKey {
                    provider: CatalogProvider::AndroidFDroid.as_str().to_string(),
                    origin: "fdroid".to_string(),
                    upstream_id: pkg.to_string(),
                    channel: "stable".to_string(),
                    arch: crate::bundle::host_arch().to_string(),
                    scope: "user".to_string(),
                },
                product_id: pkg.to_string(),
                display_name: name.to_string(),
                version: version.to_string(),
                route: ExecutionRoute::AndroidContainer,
                publisher_id: if signer.is_empty() {
                    "fdroid".to_string()
                } else {
                    format!("fdroid:{}", &signer[..signer.len().min(12)])
                },
                publisher_verified: !signer.is_empty(),
                license: license.to_string(),
                permissions: vec![],
                download_bytes: size,
                disk_bytes: size.saturating_mul(2),
                evidence: None,
            },
            category: CatalogCategory::Apps,
            summary: summary.to_string(),
            icon_ref: Some(pkg.to_string()),
            installed: false,
            user_preferred: false,
            mac_only_cask: false,
            store: StoreInfo::default(),
        });
    }
    Ok(out)
}

/// Parses `brew info --json=v2` formula/cask JSON, marking macOS casks non-installable on Linux.
pub fn parse_homebrew_info_json(raw_json: &str) -> Result<Vec<CatalogItem>, String> {
    let v: serde_json::Value =
        serde_json::from_str(raw_json).map_err(|e| format!("invalid brew JSON: {}", e))?;
    let mut out = Vec::new();
    if let Some(formulae) = v.get("formulae").and_then(|x| x.as_array()) {
        for f in formulae {
            let Some(name) = f.get("name").and_then(|x| x.as_str()) else {
                continue;
            };
            if !OfferKey::is_safe_id(name) {
                continue;
            }
            let desc = f.get("desc").and_then(|x| x.as_str()).unwrap_or("");
            let license = f.get("license").and_then(|x| x.as_str()).unwrap_or("unknown");
            let ver = f
                .pointer("/versions/stable")
                .and_then(|x| x.as_str())
                .unwrap_or("stable");
            out.push(CatalogItem {
                offer: OfferRecord {
                    key: OfferKey {
                        provider: CatalogProvider::Homebrew.as_str().to_string(),
                        origin: "homebrew-core".to_string(),
                        upstream_id: name.to_string(),
                        channel: "stable".to_string(),
                        arch: crate::bundle::host_arch().to_string(),
                        scope: "user".to_string(),
                    },
                    product_id: format!("brew:{}", name),
                    display_name: name.to_string(),
                    version: ver.to_string(),
                    route: ExecutionRoute::NativeLinux,
                    publisher_id: "homebrew".to_string(),
                    publisher_verified: true,
                    license: license.to_string(),
                    permissions: vec![],
                    download_bytes: 0,
                    disk_bytes: 0,
                    evidence: None,
                },
                category: CatalogCategory::Cli,
                summary: desc.to_string(),
                icon_ref: Some(format!("{},utilities-terminal", name)),
                installed: false,
                user_preferred: false,
                mac_only_cask: false,
                store: StoreInfo::default(),
            });
        }
    }
    if let Some(casks) = v.get("casks").and_then(|x| x.as_array()) {
        for c in casks {
            let Some(token) = c.get("token").and_then(|x| x.as_str()) else {
                continue;
            };
            if !OfferKey::is_safe_id(token) {
                continue;
            }
            let desc = c.get("desc").and_then(|x| x.as_str()).unwrap_or("");
            out.push(CatalogItem {
                offer: OfferRecord {
                    key: OfferKey {
                        provider: CatalogProvider::Homebrew.as_str().to_string(),
                        origin: "homebrew-cask".to_string(),
                        upstream_id: token.to_string(),
                        channel: "cask".to_string(),
                        arch: "macos".to_string(),
                        scope: "user".to_string(),
                    },
                    product_id: format!("cask:{}", token),
                    display_name: token.to_string(),
                    version: c
                        .get("version")
                        .and_then(|x| x.as_str())
                        .unwrap_or("unknown")
                        .to_string(),
                    route: ExecutionRoute::PairedMac,
                    publisher_id: "homebrew-cask".to_string(),
                    publisher_verified: false,
                    license: "See cask".to_string(),
                    permissions: vec![],
                    download_bytes: 0,
                    disk_bytes: 0,
                    evidence: None,
                },
                category: CatalogCategory::Apps,
                summary: desc.to_string(),
                icon_ref: Some(token.to_string()),
                installed: false,
                user_preferred: false,
                mac_only_cask: true,
                store: StoreInfo::default(),
            });
        }
    }
    Ok(out)
}

/// Scans `.desktop` directories, Flatpak AppStream icon caches, and `.app` bundles to build
/// a fast lowercase lookup map from app/desktop/package ID -> real icon name or file path.
pub fn collect_local_icon_index(desktop_dirs: &[&Path], appstream_dirs: &[&Path], bundle_dirs: &[&Path]) -> HashMap<String, String> {
    let mut map: HashMap<String, String> = HashMap::new();

    for dir in desktop_dirs {
        let Ok(rd) = fs::read_dir(dir) else { continue };
        for entry in rd.flatten() {
            let p = entry.path();
            if p.extension().and_then(|e| e.to_str()) != Some("desktop") {
                continue;
            }
            let Ok(text) = fs::read_to_string(&p) else { continue };
            let mut in_entry = false;
            let mut icon = None;
            let mut name = None;
            for line in text.lines() {
                let t = line.trim();
                if t.starts_with('[') {
                    in_entry = t == "[Desktop Entry]";
                    continue;
                }
                if !in_entry {
                    continue;
                }
                if let Some(v) = t.strip_prefix("Icon=") {
                    if !v.trim().is_empty() {
                        icon = Some(v.trim().to_string());
                    }
                } else if let Some(v) = t.strip_prefix("Name=") {
                    if !v.trim().is_empty() {
                        name = Some(v.trim().to_string());
                    }
                }
            }
            if let Some(ic) = icon {
                if let Some(stem) = p.file_stem().and_then(|s| s.to_str()) {
                    map.entry(stem.to_ascii_lowercase()).or_insert_with(|| ic.clone());
                }
                if let Some(n) = name {
                    map.entry(n.to_ascii_lowercase()).or_insert_with(|| ic.clone());
                }
            }
        }
    }

    for dir in appstream_dirs {
        for size in ["128x128", "64x64"] {
            let sized = dir.join(size);
            let Ok(rd) = fs::read_dir(&sized) else { continue };
            for entry in rd.flatten() {
                let p = entry.path();
                if matches!(p.extension().and_then(|e| e.to_str()), Some("png") | Some("svg")) {
                    if let Some(stem) = p.file_stem().and_then(|s| s.to_str()) {
                        map.entry(stem.to_ascii_lowercase())
                            .or_insert_with(|| p.to_string_lossy().into_owned());
                    }
                }
            }
        }
    }

    for dir in bundle_dirs {
        let Ok(rd) = fs::read_dir(dir) else { continue };
        for entry in rd.flatten() {
            let app = entry.path();
            if app.extension().and_then(|e| e.to_str()) != Some("app") || !app.is_dir() {
                continue;
            }
            let res = app.join("Contents/Resources");
            if let Ok(r_rd) = fs::read_dir(&res) {
                if let Some(ic) = r_rd
                    .flatten()
                    .map(|e| e.path())
                    .find(|p| matches!(p.extension().and_then(|e| e.to_str()), Some("png") | Some("svg")))
                {
                    if let Some(stem) = app.file_stem().and_then(|s| s.to_str()) {
                        map.entry(stem.to_ascii_lowercase())
                            .or_insert_with(|| ic.to_string_lossy().into_owned());
                    }
                }
            }
        }
    }

    map
}

fn enrich_icons_from_local_index(items: &mut [CatalogItem], icon_index: &HashMap<String, String>) {
    for item in items {
        let candidates = [
            item.offer.key.upstream_id.to_ascii_lowercase(),
            item.offer.product_id.to_ascii_lowercase(),
            item.offer.display_name.to_ascii_lowercase(),
        ];
        if let Some(resolved) = candidates.iter().find_map(|k| icon_index.get(k)) {
            item.icon_ref = Some(match &item.icon_ref {
                Some(prev) if !prev.is_empty() && prev != resolved => format!("{},{}", resolved, prev),
                _ => resolved.clone(),
            });
        }
    }
}

/// Refreshes the local catalog from live installed/configured sources (the cached Flathub list,
/// `rpm -qa`, and cached F-Droid JSON if present) without blocking search queries.
pub fn refresh_local_catalog(prev_gen: u64, now_epoch_s: u64) -> CatalogGeneration {
    let mut gen = built_in_seed_catalog(now_epoch_s);
    gen.generation = prev_gen.saturating_add(1);

    if let Some(live) = load_flathub_appstream(crate::bundle::host_arch()) {
        merge_live_store_items(&mut gen.items, live);
    }

    if crate::desktop_entry::is_executable_available("rpm") {
        if let Ok(out) = std::process::Command::new("rpm")
            .args(["-qa", "--qf", "%{NAME}\t%{VERSION}-%{RELEASE}\t%{SUMMARY}\t%{LICENSE}\n"])
            .output()
        {
            if out.status.success() {
                let text = String::from_utf8_lossy(&out.stdout);
                gen.items.extend(parse_rpm_qa(&text));
            }
        }
    }

    let fdroid_cache = crate::registry::user_state_dir().join("fdroid-index-v1.json");
    if let Ok(raw) = fs::read_to_string(&fdroid_cache) {
        if let Ok(fd_items) = parse_fdroid_index_v1(&raw) {
            gen.items.extend(fd_items);
        }
    }

    // Resolve real installed/cached icons from .desktop entries, Flatpak AppStream, and .app bundles
    let home = crate::get_user_home();
    let user_apps = home.join(".local/share/applications");
    let user_fp_apps = home.join(".local/share/flatpak/exports/share/applications");
    let user_bundles = crate::registry::user_applications_dir();
    let sys_bundles = crate::registry::system_applications_dir();
    let sys_apps = Path::new("/usr/share/applications");
    let sys_fp_apps = Path::new("/var/lib/flatpak/exports/share/applications");
    let user_fp_appstream_root = home.join(".local/share/flatpak/appstream");
    let mut appstream_dirs: Vec<std::path::PathBuf> = Vec::new();
    for root in [
        Path::new("/var/lib/flatpak/appstream"),
        user_fp_appstream_root.as_path(),
    ] {
        if let Ok(remotes) = fs::read_dir(root) {
            for r in remotes.flatten() {
                let icons = r.path().join(crate::bundle::host_arch()).join("active/icons");
                if icons.is_dir() {
                    appstream_dirs.push(icons);
                }
            }
        }
    }
    let appstream_refs: Vec<&Path> = appstream_dirs.iter().map(|p| p.as_path()).collect();
    let icon_index = collect_local_icon_index(
        &[user_apps.as_path(), user_fp_apps.as_path(), sys_apps, sys_fp_apps],
        &appstream_refs,
        &[user_bundles.as_path(), sys_bundles.as_path()],
    );
    enrich_icons_from_local_index(&mut gen.items, &icon_index);

    gen
}

// ---------------------------------------------------------------------------
// App store: hand-picked apps, Flathub AppStream import, and store queries
// ---------------------------------------------------------------------------

/// Home page groups, in display order.
pub const STORE_GROUPS: &[(&str, &str)] = &[
    ("web", "Browse the web"),
    ("chat", "Chat & calls"),
    ("media", "Music & video"),
    ("work", "Work & school"),
    ("games", "Games"),
    ("creative", "Photos & creativity"),
    ("tools", "Everyday tools"),
];

struct Curated {
    id: &'static str,
    name: &'static str,
    summary: &'static str,
    developer: &'static str,
    group: &'static str,
    keywords: &'static str,
    download_bytes: u64,
    x86_only: bool,
}

#[allow(clippy::too_many_arguments)]
const fn cur(
    group: &'static str,
    id: &'static str,
    name: &'static str,
    developer: &'static str,
    summary: &'static str,
    keywords: &'static str,
    download_bytes: u64,
    x86_only: bool,
) -> Curated {
    Curated { id, name, summary, developer, group, keywords, download_bytes, x86_only }
}

/// Shown before the full Flathub list has been downloaded (first launch, offline) and used as
/// the "featured" order afterwards. Every ID was checked against
/// `https://flathub.org/api/v2/appstream/<id>` on 2026-12-22.
#[rustfmt::skip]
const CURATED: &[Curated] = &[
    cur("web", "org.mozilla.firefox", "Firefox", "Mozilla", "Fast, private web browser", "internet browser web", 132_554_538, false),
    cur("web", "com.google.Chrome", "Google Chrome", "Google", "Google's web browser", "internet browser web", 161_658_835, false),
    cur("web", "com.brave.Browser", "Brave", "Brave Software", "Web browser that blocks ads", "internet browser adblock web", 236_722_148, false),
    cur("web", "com.microsoft.Edge", "Microsoft Edge", "Microsoft", "Microsoft's web browser", "internet browser explorer web", 216_579_836, true),
    cur("web", "com.opera.Opera", "Opera", "Opera", "Web browser with a built-in sidebar", "internet browser web", 203_785_892, true),
    cur("web", "org.chromium.Chromium", "Chromium", "The Chromium Authors", "Open-source web browser", "internet browser web", 186_622_399, false),
    cur("chat", "com.discordapp.Discord", "Discord", "Discord Inc.", "Voice, video and text chat with friends", "chat call gaming", 253_066_625, true),
    cur("chat", "us.zoom.Zoom", "Zoom", "Zoom", "Video calls and online meetings", "video call meeting conference", 311_343_634, true),
    cur("chat", "com.rtosta.zapzap", "ZapZap", "Rafael Tosta", "Use WhatsApp on your computer", "whatsapp whats app chat", 146_209_551, false),
    cur("chat", "org.telegram.desktop", "Telegram", "Telegram", "Fast and secure messaging", "chat messenger", 126_983_325, false),
    cur("chat", "org.signal.Signal", "Signal", "Signal Foundation", "Private messages and calls", "chat messenger private", 157_946_260, false),
    cur("chat", "org.mozilla.Thunderbird", "Thunderbird", "Mozilla", "Email and calendar in one place", "email mail outlook gmail calendar", 108_334_149, true),
    cur("chat", "com.slack.Slack", "Slack", "Slack Technologies", "Team chat for work", "work chat team", 239_145_701, true),
    cur("chat", "com.github.IsmaelMartinez.teams_for_linux", "Portal for Teams", "Ismael Martinez", "Join Microsoft Teams chats and meetings", "microsoft teams meeting video call", 147_270_733, false),
    cur("media", "com.spotify.Client", "Spotify", "Spotify", "Listen to music and podcasts", "music podcast songs", 160_581_520, true),
    cur("media", "org.videolan.VLC", "VLC", "VideoLAN", "Plays almost any video or music file", "video player movie dvd media", 58_064_423, false),
    cur("media", "com.obsproject.Studio", "OBS Studio", "OBS Project", "Record your screen or stream live", "screen recorder streaming twitch", 224_814_184, true),
    cur("media", "org.audacityteam.Audacity", "Audacity", "Muse Group", "Record and edit sound", "audio recorder editor podcast", 47_868_962, false),
    cur("media", "org.kde.elisa", "Elisa", "KDE", "A simple music player", "music player songs mp3", 5_981_521, false),
    cur("media", "io.github.celluloid_player.Celluloid", "Celluloid", "The Celluloid Developers", "A simple video player", "video player movie", 71_137_200, false),
    cur("work", "org.libreoffice.LibreOffice", "LibreOffice", "The Document Foundation", "Documents, spreadsheets and presentations", "word excel powerpoint office microsoft docx xlsx", 334_814_646, false),
    cur("work", "org.onlyoffice.desktopeditors", "ONLYOFFICE", "ONLYOFFICE", "Edit Word, Excel and PowerPoint files", "word excel powerpoint office microsoft docx xlsx", 415_982_957, false),
    cur("work", "md.obsidian.Obsidian", "Obsidian", "Obsidian", "Take notes and link your ideas", "notes notebook onenote", 238_210_707, false),
    cur("work", "org.kde.okular", "Okular", "KDE", "Read and mark up PDFs and books", "pdf reader acrobat ebook", 41_096_306, false),
    cur("work", "com.todoist.Todoist", "Todoist", "Doist", "To-do lists and planning", "todo tasks reminders planner", 123_026_374, true),
    cur("work", "net.ankiweb.Anki", "Anki", "Damien Elmes", "Learn anything with flash cards", "study flashcards language school", 162_275_587, false),
    cur("work", "org.geogebra.GeoGebra", "GeoGebra", "GeoGebra", "Maths and geometry for school", "math maths school graph calculator", 114_181_565, true),
    cur("games", "com.valvesoftware.Steam", "Steam", "Valve", "Buy and play thousands of games", "games gaming valve", 36_037_296, true),
    cur("games", "com.heroicgameslauncher.hgl", "Heroic", "Heroic Games Launcher", "Play your Epic, GOG and Amazon games", "epic games fortnite gog amazon launcher", 323_751_275, false),
    cur("games", "com.mojang.Minecraft", "Minecraft", "Mojang", "Build and explore your own worlds", "minecraft java mojang", 35_796_714, true),
    cur("games", "org.vinegarhq.Sober", "Sober", "VinegarHQ", "Play Roblox on your computer", "roblox", 15_071_725, true),
    cur("games", "net.supertuxkart.SuperTuxKart", "SuperTuxKart", "SuperTuxKart Team", "Fun kart racing for all ages", "racing kart mario kids", 741_255_188, false),
    cur("games", "org.kde.kpat", "KPatience", "KDE", "Solitaire card games", "solitaire cards klondike spider freecell", 15_513_486, false),
    cur("games", "org.gnome.Mines", "Mines", "The GNOME Project", "Find the hidden mines", "minesweeper puzzle", 714_031, false),
    cur("creative", "org.gimp.GIMP", "GIMP", "The GIMP Team", "Edit and retouch photos", "photoshop photo editor image picture", 102_633_547, false),
    cur("creative", "org.kde.krita", "Krita", "Krita Foundation", "Draw and paint", "drawing painting art procreate", 269_089_897, false),
    cur("creative", "org.kde.kdenlive", "Kdenlive", "KDE", "Edit your videos", "video editor premiere imovie", 109_656_767, false),
    cur("creative", "org.shotcut.Shotcut", "Shotcut", "Meltytech", "Easy video editing", "video editor imovie", 109_196_552, false),
    cur("creative", "org.inkscape.Inkscape", "Inkscape", "Inkscape", "Design logos and illustrations", "illustrator vector logo drawing svg", 98_852_638, false),
    cur("creative", "org.blender.Blender", "Blender", "Blender Foundation", "Create 3D models and animation", "3d animation modelling", 508_837_254, true),
    cur("creative", "org.kde.digikam", "digiKam", "digiKam Team", "Organise your photo collection", "photos album library lightroom", 370_410_532, false),
    cur("creative", "com.github.PintaProject.Pinta", "Pinta", "Pinta", "Simple drawing and picture editing", "paint ms paint drawing", 56_671_351, false),
    cur("tools", "com.bitwarden.desktop", "Bitwarden", "Bitwarden Inc.", "Keep all your passwords safe", "password manager lastpass 1password", 214_512_708, false),
    cur("tools", "com.dropbox.Client", "Dropbox", "Dropbox", "Your files on every device", "cloud storage backup files", 89_508_950, true),
    cur("tools", "org.localsend.localsend_app", "LocalSend", "LocalSend", "Send files to nearby phones and computers", "airdrop share transfer phone", 23_436_546, false),
    cur("tools", "org.kde.kcalc", "KCalc", "KDE", "Calculator", "calculator math maths", 835_800, false),
];

fn store_item(id: &str, name: &str, summary: &str, arch: &str, store: StoreInfo) -> CatalogItem {
    let category = if store.groups.iter().any(|g| g == "games") {
        CatalogCategory::Games
    } else {
        CatalogCategory::Apps
    };
    CatalogItem {
        offer: OfferRecord {
            key: OfferKey {
                provider: CatalogProvider::Flatpak.as_str().to_string(),
                origin: "flathub".to_string(),
                upstream_id: id.to_string(),
                channel: "stable".to_string(),
                arch: arch.to_string(),
                scope: "user".to_string(),
            },
            product_id: id.to_string(),
            display_name: name.to_string(),
            version: "latest".to_string(),
            route: ExecutionRoute::NativeLinux,
            publisher_id: id.split('.').take(2).collect::<Vec<_>>().join("."),
            publisher_verified: false,
            license: String::new(),
            permissions: vec![],
            download_bytes: 0,
            disk_bytes: 0,
            evidence: None,
        },
        category,
        summary: summary.to_string(),
        icon_ref: Some(id.to_string()),
        installed: false,
        user_preferred: false,
        mac_only_cask: false,
        store,
    }
}

fn curated_store_items(arch: &str) -> Vec<CatalogItem> {
    CURATED
        .iter()
        .enumerate()
        .filter(|(_, c)| !c.x86_only || arch == "x86_64")
        .map(|(i, c)| {
            let mut item = store_item(
                c.id,
                c.name,
                c.summary,
                arch,
                StoreInfo {
                    developer: c.developer.to_string(),
                    groups: vec![c.group.to_string()],
                    keywords: c.keywords.to_string(),
                    featured: i as u32 + 1,
                    ..StoreInfo::default()
                },
            );
            item.offer.publisher_verified = true;
            item.offer.download_bytes = c.download_bytes;
            item
        })
        .collect()
}

/// Maps freedesktop menu categories to the everyday groups shown in the store.
fn store_groups_for(categories: &[String]) -> Vec<String> {
    let has = |names: &[&str]| categories.iter().any(|c| names.contains(&c.as_str()));
    if has(&["Game"]) {
        return vec!["games".to_string()];
    }
    let mut out: Vec<&str> = Vec::new();
    if has(&["WebBrowser"]) {
        out.push("web");
    }
    if !has(&["WebBrowser"])
        && has(&["Chat", "InstantMessaging", "VideoConference", "Telephony", "Email", "IRCClient"])
    {
        out.push("chat");
    }
    if has(&["Graphics", "Photography", "AudioVideoEditing"])
        && !(has(&["Office"]) && has(&["Viewer"]))
    {
        out.push("creative");
    }
    if has(&["AudioVideo", "Audio", "Video", "Music", "Player"]) && !has(&["AudioVideoEditing"]) {
        out.push("media");
    }
    if has(&["Office", "Education"]) {
        out.push("work");
    }
    if out.is_empty() {
        out.push("tools");
    }
    out.into_iter().map(str::to_string).collect()
}

fn decode_xml_text(raw: &str) -> String {
    let mut out = String::with_capacity(raw.len());
    let mut rest = raw;
    while let Some(i) = rest.find('&') {
        out.push_str(&rest[..i]);
        rest = &rest[i..];
        let Some(end) = rest.find(';').filter(|e| *e <= 10) else {
            out.push('&');
            rest = &rest[1..];
            continue;
        };
        let ent = &rest[1..end];
        let decoded = match ent {
            "amp" => Some('&'),
            "lt" => Some('<'),
            "gt" => Some('>'),
            "quot" => Some('"'),
            "apos" => Some('\''),
            _ => ent
                .strip_prefix("#x")
                .and_then(|h| u32::from_str_radix(h, 16).ok())
                .or_else(|| ent.strip_prefix('#').and_then(|d| d.parse().ok()))
                .and_then(char::from_u32),
        };
        match decoded {
            Some(c) => out.push(c),
            None => out.push_str(&rest[..=end]),
        }
        rest = &rest[end + 1..];
    }
    out.push_str(rest);
    out
}

fn squash_ws(s: &str) -> String {
    s.split_whitespace().collect::<Vec<_>>().join(" ")
}

fn xml_attr<'a>(tag: &'a str, name: &str) -> Option<&'a str> {
    let mut rest = tag;
    while let Some(i) = rest.find(name) {
        let boundary = i > 0 && rest.as_bytes()[i - 1].is_ascii_whitespace();
        let after = &rest[i + name.len()..];
        if boundary {
            if let Some(v) = after.strip_prefix("=\"").or_else(|| after.strip_prefix("='")) {
                let quote = after.as_bytes()[1] as char;
                return v.find(quote).map(|e| &v[..e]);
            }
        }
        rest = after;
    }
    None
}

/// Extracts one desktop app from a single `<component>` element's inner XML.
fn parse_component(body: &str, arch: &str, icon_dirs: &[std::path::PathBuf]) -> Option<CatalogItem> {
    let (mut app_id, mut name, mut summary) = (String::new(), String::new(), String::new());
    let (mut license, mut version, mut verified) = (String::new(), String::new(), false);
    let mut icons: Vec<String> = Vec::new();
    let mut categories: Vec<String> = Vec::new();
    let mut store = StoreInfo { live: true, ..StoreInfo::default() };
    let mut shot_done = false;
    // Path of open element names; localized (xml:lang) subtrees are skipped as a whole.
    let mut stack: Vec<&str> = Vec::new();
    let mut skip_depth: Option<usize> = None;
    let mut text = String::new();
    let mut attrs = "";
    let mut pos = 0usize;
    while let Some(lt) = body[pos..].find('<') {
        let start = pos + lt;
        if skip_depth.is_none() {
            text.push_str(&body[pos..start]);
        }
        if let Some(cd) = body[start..].strip_prefix("<![CDATA[") {
            let end = cd.find("]]>")?;
            if skip_depth.is_none() {
                text.push_str(&cd[..end].replace('&', "&amp;"));
            }
            pos = start + 9 + end + 3;
            continue;
        }
        if body[start..].starts_with("<!--") {
            pos = start + body[start..].find("-->")? + 3;
            continue;
        }
        let gt = start + body[start..].find('>')?;
        let tag = &body[start + 1..gt];
        pos = gt + 1;
        if let Some(closing) = tag.strip_prefix('/') {
            let closing = closing.trim();
            if let Some(d) = skip_depth {
                if stack.len() == d {
                    skip_depth = None;
                }
                stack.pop();
                text.clear();
                continue;
            }
            let value = squash_ws(&decode_xml_text(&text));
            let parent = if stack.len() >= 2 { stack[stack.len() - 2] } else { "" };
            match (parent, closing) {
                ("", "name") => name = value,
                ("", "summary") => summary = value,
                ("", "project_license") => license = value,
                ("", "developer_name") | ("developer", "name") => store.developer = value,
                ("", "bundle") => {
                    // app/<id>/<arch>/<branch>
                    let mut parts = value.split('/');
                    if parts.next() == Some("app") {
                        app_id = parts.next().unwrap_or("").to_string();
                    }
                }
                ("", "icon") => {
                    if xml_attr(attrs, "type") == Some("cached") {
                        icons.push(value);
                    }
                }
                ("categories", "category") => categories.push(value),
                ("description", "p") if !value.is_empty() => {
                    if !store.description.is_empty() {
                        store.description.push_str("\n\n");
                    }
                    store.description.push_str(&value);
                }
                (_, "li") if stack.first() == Some(&"description") && !value.is_empty() => {
                    store.description.push_str("\n• ");
                    store.description.push_str(&value);
                }
                ("screenshot", "image")
                    if !shot_done && store.screenshots.len() < 5 && value.starts_with("https://") =>
                {
                    // One mid-sized picture per screenshot is enough for the details page.
                    let width: u32 =
                        xml_attr(attrs, "width").and_then(|w| w.parse().ok()).unwrap_or(0);
                    if xml_attr(attrs, "type") == Some("thumbnail") && (600..=1300).contains(&width) {
                        store.screenshots.push(value);
                        shot_done = true;
                    }
                }
                ("screenshots", "screenshot") => shot_done = false,
                (_, "value") => {
                    if xml_attr(attrs, "key") == Some("flathub::verification::verified") {
                        verified = value == "true";
                    }
                }
                _ => {}
            }
            stack.pop();
            text.clear();
        } else {
            let self_closing = tag.ends_with('/');
            let el = tag
                .split(|c: char| c.is_whitespace() || c == '/')
                .next()
                .unwrap_or("");
            if skip_depth.is_none() {
                text.clear();
                attrs = tag;
                if el == "release" && version.is_empty() {
                    version = xml_attr(tag, "version").unwrap_or("").to_string();
                }
            }
            if !self_closing {
                stack.push(el);
                let localized = xml_attr(tag, "xml:lang").is_some_and(|l| l != "en" && l != "C");
                if skip_depth.is_none() && localized {
                    skip_depth = Some(stack.len());
                }
            }
        }
    }
    if name.is_empty() || !crate::package::is_valid_flatpak_id(&app_id) {
        return None;
    }
    store.groups = store_groups_for(&categories);
    let mut item = store_item(&app_id, &name, &summary, arch, store);
    item.offer.publisher_verified = verified;
    item.offer.license = license;
    if !version.is_empty() {
        item.offer.version = version;
    }
    let icon_file = icon_dirs.iter().find_map(|d| {
        icons
            .iter()
            .map(|i| d.join(i))
            .chain([d.join(format!("{}.png", app_id))])
            .find(|p| p.is_file())
    });
    if let Some(p) = icon_file {
        item.icon_ref = Some(format!("{},{}", p.to_string_lossy(), app_id));
    }
    Some(item)
}

/// Parses a Flathub AppStream collection, keeping only real desktop apps
/// (no runtimes, add-ons, codecs, drivers or command-line programs).
pub fn parse_appstream(xml: &str, arch: &str, icon_dirs: &[std::path::PathBuf]) -> Vec<CatalogItem> {
    let mut out = Vec::new();
    let mut seen = BTreeSet::new();
    let mut rest = xml;
    while let Some(i) = rest.find("<component ") {
        rest = &rest[i..];
        let Some(head_end) = rest.find('>') else { break };
        let Some(end) = rest.find("</component>") else { break };
        let kind = xml_attr(&rest[1..head_end], "type").unwrap_or("");
        if matches!(kind, "desktop-application" | "desktop") && head_end < end {
            if let Some(item) = parse_component(&rest[head_end + 1..end], arch, icon_dirs) {
                if seen.insert(item.offer.product_id.clone()) {
                    out.push(item);
                }
            }
        }
        rest = &rest[end + "</component>".len()..];
    }
    out
}

/// Locates and parses the newest downloaded Flathub list (per-user or system-wide).
fn load_flathub_appstream(arch: &str) -> Option<Vec<CatalogItem>> {
    let user = crate::get_user_home().join(".local/share/flatpak/appstream/flathub");
    let system = Path::new("/var/lib/flatpak/appstream/flathub").to_path_buf();
    let mut dirs: Vec<(std::time::SystemTime, std::path::PathBuf)> = [user, system]
        .into_iter()
        .filter_map(|r| {
            // `.timestamp` is rewritten on every successful check; the XML itself has mtime 1970.
            let base = r.join(arch);
            let active = base.join("active");
            let when = fs::metadata(base.join(".timestamp"))
                .and_then(|m| m.modified())
                .unwrap_or(std::time::UNIX_EPOCH);
            active.is_dir().then_some((when, active))
        })
        .collect();
    dirs.sort_by(|a, b| b.0.cmp(&a.0));
    for (_, dir) in dirs {
        let xml = fs::read_to_string(dir.join("appstream.xml")).ok().or_else(|| {
            let out = std::process::Command::new("gzip")
                .arg("-dc")
                .arg(dir.join("appstream.xml.gz"))
                .output()
                .ok()
                .filter(|o| o.status.success())?;
            String::from_utf8(out.stdout).ok()
        });
        let Some(xml) = xml else { continue };
        let icons = [dir.join("icons/128x128"), dir.join("icons/64x64")];
        let items = parse_appstream(&xml, arch, &icons);
        if !items.is_empty() {
            return Some(items);
        }
    }
    None
}

/// Replaces the built-in flatpak entries with the live list, keeping the hand-picked names,
/// one-line descriptions, groups and order. Hand-picked apps no longer on Flathub drop out.
fn merge_live_store_items(items: &mut Vec<CatalogItem>, mut live: Vec<CatalogItem>) {
    let flatpak = CatalogProvider::Flatpak.as_str();
    let curated: HashMap<String, CatalogItem> = items
        .iter()
        .filter(|i| i.offer.key.provider == flatpak)
        .map(|i| (i.offer.product_id.clone(), i.clone()))
        .collect();
    for it in &mut live {
        if let Some(c) = curated.get(&it.offer.product_id) {
            it.offer.display_name = c.offer.display_name.clone();
            it.summary = c.summary.clone();
            it.offer.download_bytes = c.offer.download_bytes;
            it.category = c.category;
            it.store.groups = c.store.groups.clone();
            it.store.keywords = c.store.keywords.clone();
            it.store.featured = c.store.featured;
            if it.store.developer.is_empty() {
                it.store.developer = c.store.developer.clone();
            }
        }
    }
    items.retain(|i| i.offer.key.provider != flatpak);
    live.append(items);
    *items = live;
}

/// One app as the store shows it.
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize)]
pub struct StoreEntry {
    pub id: String,
    pub name: String,
    pub summary: String,
    pub developer: String,
    pub description: String,
    pub screenshots: Vec<String>,
    pub icon: String,
    pub groups: Vec<String>,
    pub version: String,
    pub license: String,
    pub verified: bool,
    pub download_bytes: u64,
    /// `flatpak`, or a system source that is only listed with the Advanced switch on.
    pub provider: String,
}

fn to_store_entry(it: &CatalogItem) -> StoreEntry {
    StoreEntry {
        id: it.offer.key.upstream_id.clone(),
        name: it.offer.display_name.clone(),
        summary: it.summary.clone(),
        developer: it.store.developer.clone(),
        description: it.store.description.clone(),
        screenshots: it.store.screenshots.clone(),
        icon: it.icon_ref.clone().unwrap_or_default(),
        groups: it.store.groups.clone(),
        version: if it.offer.version == "latest" { String::new() } else { it.offer.version.clone() },
        license: it.offer.license.clone(),
        verified: it.offer.publisher_verified,
        download_bytes: it.offer.download_bytes,
        provider: it.offer.key.provider.clone(),
    }
}

impl CatalogIndex {
    /// True once the full Flathub list has been imported (not just the built-in picks).
    pub fn store_is_live(&self) -> bool {
        self.items.iter().any(|i| i.store.live)
    }

    pub fn store_find(&self, id: &str) -> Option<StoreEntry> {
        self.items
            .iter()
            .find(|i| i.offer.key.provider == "flatpak" && i.offer.key.upstream_id == id)
            .map(to_store_entry)
    }

    /// Home page: every group with its hand-picked apps.
    pub fn store_home(&self) -> Vec<(&'static str, &'static str, Vec<StoreEntry>)> {
        STORE_GROUPS
            .iter()
            .map(|(id, title)| (*id, *title, self.store_search("", Some(id), false, 0, 8, true).1))
            .filter(|(_, _, apps)| !apps.is_empty())
            .collect()
    }

    /// Searches apps by the words people type. System packages and command-line programs are
    /// only included when `advanced` is set.
    pub fn store_search(
        &self,
        query: &str,
        group: Option<&str>,
        advanced: bool,
        offset: usize,
        limit: usize,
        featured_only: bool,
    ) -> (usize, Vec<StoreEntry>) {
        let q = squash_ws(&query.to_lowercase());
        let words: Vec<&str> = q.split(' ').filter(|w| !w.is_empty()).collect();
        let mut hits: Vec<(i32, u32, String, &CatalogItem)> = Vec::new();
        for it in &self.items {
            let is_app = it.offer.key.provider == "flatpak";
            if (!is_app && !advanced) || (featured_only && it.store.featured == 0) {
                continue;
            }
            if let Some(g) = group {
                if !it.store.groups.iter().any(|x| x == g) {
                    continue;
                }
            }
            let name = it.offer.display_name.to_lowercase();
            let mut score = 0;
            if !words.is_empty() {
                let summary = it.summary.to_lowercase();
                let id = it.offer.key.upstream_id.to_lowercase();
                let dev = it.store.developer.to_lowercase();
                let starts_word = |hay: &str, w: &str| {
                    hay.split(|c: char| !c.is_alphanumeric()).any(|t| t.starts_with(w))
                };
                let mut all = true;
                for w in &words {
                    score += if starts_word(&name, w) {
                        60
                    } else if starts_word(&it.store.keywords, w) {
                        50
                    } else if name.contains(w) {
                        30
                    } else if starts_word(&summary, w) {
                        15
                    } else if starts_word(&dev, w) || id.contains(w) {
                        8
                    } else {
                        all = false;
                        0
                    };
                }
                if !all {
                    continue;
                }
                if name == q {
                    score += 400;
                } else if name.starts_with(&q) {
                    score += 100;
                }
            }
            if it.store.featured > 0 {
                score += 40;
            }
            if it.offer.publisher_verified && is_app {
                score += 5;
            }
            if !is_app {
                score -= 1000;
            }
            let order = if it.store.featured == 0 { u32::MAX } else { it.store.featured };
            hits.push((score, order, name, it));
        }
        hits.sort_by(|a, b| {
            b.0.cmp(&a.0).then_with(|| a.1.cmp(&b.1)).then_with(|| a.2.cmp(&b.2))
        });
        let total = hits.len();
        let page = hits
            .into_iter()
            .skip(offset)
            .take(limit.clamp(1, 200))
            .map(|(_, _, _, it)| to_store_entry(it))
            .collect();
        (total, page)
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
            icon_ref: None,
            installed: false,
            user_preferred: false,
            mac_only_cask: false,
            store: StoreInfo::default(),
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

    #[test]
    fn test_importers_and_100k_search_under_100ms() {
        let fp = parse_flatpak_remote_ls(
            "org.blender.Blender\tBlender\t3D creation suite\t4.3\tstable\tx86_64\n",
            "flathub",
            "user",
        );
        assert_eq!(fp.len(), 1);
        assert_eq!(fp[0].offer.display_name, "Blender");

        let rpms = parse_rpm_qa("kernel\t6.14.1-1\tLinux kernel\tGPLv2\n");
        assert_eq!(rpms.len(), 1);
        assert!(rpms[0].installed);

        let fd = parse_fdroid_index_v1(
            r#"{"apps":[{"packageName":"org.example.notes","name":"Notes","summary":"Offline notes","license":"MIT"}],"packages":{"org.example.notes":[{"versionName":"2.1","size":4096,"signer":"abcdef1234567890"}]}}"#,
        )
        .unwrap();
        assert_eq!(fd.len(), 1);
        assert_eq!(fd[0].offer.route, ExecutionRoute::AndroidContainer);

        let brew = parse_homebrew_info_json(
            r#"{"formulae":[{"name":"fd","desc":"Simple fast find","license":"MIT","versions":{"stable":"10.2.0"}}],"casks":[{"token":"sketch","desc":"Design tool","version":"100"}]}"#,
        )
        .unwrap();
        assert_eq!(brew.len(), 2);
        assert!(!brew[0].mac_only_cask);
        assert!(brew[1].mac_only_cask);

        // E1 budget check: search across 100,000 offers must complete well under 100ms
        let mut items = Vec::with_capacity(100_000);
        let template = built_in_seed_catalog(100).items[0].clone();
        for i in 0..100_000usize {
            let mut it = template.clone();
            it.offer.product_id = format!("org.bench.app{}", i);
            it.offer.key.upstream_id = format!("org.bench.app{}", i);
            it.offer.display_name = if i == 99_999 {
                "HyperNeedle Editor".to_string()
            } else {
                format!("Utility App {}", i)
            };
            items.push(it);
        }
        let idx = CatalogIndex::build(CatalogGeneration {
            generation: 2,
            updated_at_epoch_s: 100,
            expires_at_epoch_s: 100_000,
            source_sha256: String::new(),
            disabled_sources: BTreeSet::new(),
            items,
        });
        let start = std::time::Instant::now();
        let (total, hits) = idx.search("hyperneedle", None, 0, 40);
        let elapsed_ms = start.elapsed().as_millis();
        assert_eq!(total, 1);
        assert_eq!(hits[0].display_name, "HyperNeedle Editor");
        assert!(
            elapsed_ms < 100,
            "100k catalog search took {} ms (budget <100 ms)",
            elapsed_ms
        );
    }

    #[test]
    fn test_curated_apps_outrank_fedora_base_rpms_and_resolve_real_icons() {
        let mut gen = built_in_seed_catalog(100);
        gen.items.extend(parse_rpm_qa(
            "7zip\t24.09-1\tArchive tool\tLGPL-2.1\nImageMagick-libs\t7.1-1\tImage library\tImageMagick\n",
        ));
        let idx = CatalogIndex::build(gen);
        let (_, hits) = idx.search("", None, 0, 12);
        assert_ne!(
            hits[0].primary_offer.key.provider, "fedora_base",
            "OS-managed RPMs must not bury installable GUI apps on Explore"
        );
        assert!(hits[0].icon_ref.is_some(), "featured apps must carry icon_ref");

        // Verify local icon index resolves .desktop, AppStream, and .app bundle icons
        let dir = std::env::temp_dir().join(format!(
            "conj_icon_idx_{}",
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        let desktop_dir = dir.join("applications");
        let appstream_dir = dir.join("appstream");
        let bundle_dir = dir.join("Bundles");
        fs::create_dir_all(&desktop_dir).unwrap();
        fs::create_dir_all(appstream_dir.join("128x128")).unwrap();
        fs::create_dir_all(bundle_dir.join("Sketch.app/Contents/Resources")).unwrap();
        fs::write(
            desktop_dir.join("org.example.Wave.desktop"),
            "[Desktop Entry]\nName=Wave\nIcon=wave-app\n",
        )
        .unwrap();
        fs::write(appstream_dir.join("128x128/org.blender.Blender.png"), b"png").unwrap();
        fs::write(bundle_dir.join("Sketch.app/Contents/Resources/icon.png"), b"png").unwrap();

        let map = collect_local_icon_index(&[&desktop_dir], &[&appstream_dir], &[&bundle_dir]);
        assert_eq!(map.get("org.example.wave").map(String::as_str), Some("wave-app"));
        assert_eq!(map.get("wave").map(String::as_str), Some("wave-app"));
        assert!(map
            .get("org.blender.blender")
            .is_some_and(|p| p.ends_with("org.blender.Blender.png")));
        assert!(map.get("sketch").is_some_and(|p| p.ends_with("icon.png")));
        let _ = fs::remove_dir_all(&dir);
    }

    const SAMPLE: &str = r#"<?xml version="1.0"?><components version="0.8">
<component type="runtime"><id>org.kde.Platform</id><name>KDE Platform</name><bundle type="flatpak">runtime/org.kde.Platform/x86_64/6.11</bundle></component>
<component type="desktop-application">
  <id>org.kde.kcalc.desktop</id>
  <name xml:lang="de">Rechner</name>
  <name>KCalc &amp; Co</name>
  <summary>Scientific calculator</summary>
  <summary xml:lang="de">Taschenrechner</summary>
  <developer id="org.kde"><name>KDE</name><name xml:lang="ca">El KDE</name></developer>
  <description xml:lang="de"><p>Deutsch</p></description>
  <description><p>Adds   numbers.</p><ul><li>Fast</li><li xml:lang="de">Schnell</li></ul></description>
  <icon type="cached" width="128" height="128">org.kde.kcalc.desktop.png</icon>
  <categories><category>Utility</category></categories>
  <screenshots><screenshot type="default"><image type="source">https://x/a.png</image><image type="thumbnail" width="752" height="423">https://x/b.png</image><image type="thumbnail" width="1248" height="702">https://x/c.png</image></screenshot></screenshots>
  <releases><release version="26.1"/><release version="25.0"/></releases>
  <custom><value key="flathub::verification::verified">true</value></custom>
  <bundle type="flatpak" runtime="org.kde.Platform/x86_64/6.11">app/org.kde.kcalc/x86_64/stable</bundle>
</component>
<component type="desktop-application"><id>org.example.Editor</id><name>Example Word Tool</name><summary>Edit</summary>
  <categories><category>Office</category></categories><bundle type="flatpak">app/org.example.Editor/x86_64/stable</bundle></component>
</components>"#;

    #[test]
    fn test_parse_appstream_keeps_only_apps_in_plain_language() {
        let items = parse_appstream(SAMPLE, "x86_64", &[]);
        assert_eq!(items.len(), 2, "runtimes must not appear in the store");
        let k = &items[0];
        assert_eq!(k.offer.key.upstream_id, "org.kde.kcalc");
        assert_eq!(k.offer.display_name, "KCalc & Co");
        assert_eq!(k.summary, "Scientific calculator");
        assert_eq!(k.store.developer, "KDE");
        assert_eq!(k.store.description, "Adds numbers.\n• Fast");
        assert_eq!(k.store.screenshots, vec!["https://x/b.png"]);
        assert_eq!(k.offer.version, "26.1");
        assert!(k.offer.publisher_verified);
        assert_eq!(k.store.groups, vec!["tools"]);
        assert_eq!(items[1].store.groups, vec!["work"]);
    }

    #[test]
    fn test_store_hides_system_packages_and_understands_everyday_words() {
        let mut gen = built_in_seed_catalog(100);
        gen.items.extend(parse_rpm_qa("glibc\t2.42\tThe GNU libc libraries\tLGPL\n"));
        let idx = CatalogIndex::build(gen.clone());
        assert!(!idx.store_is_live());
        assert!(idx.store_home().len() >= 6);
        assert_eq!(idx.store_search("glibc", None, false, 0, 40, false).0, 0);
        assert_eq!(idx.store_search("glibc", None, true, 0, 40, false).0, 1);
        assert_eq!(idx.store_search("jq", None, false, 0, 40, false).0, 0);
        let first = |q: &str| idx.store_search(q, None, false, 0, 5, false).1[0].name.clone();
        assert_eq!(first("photoshop"), "GIMP");
        assert_eq!(first("word"), "LibreOffice");
        assert_eq!(first("whatsapp"), "ZapZap");

        // Live data keeps the friendly names, and vanished picks drop out.
        merge_live_store_items(&mut gen.items, parse_appstream(SAMPLE, "x86_64", &[]));
        let idx = CatalogIndex::build(gen);
        assert!(idx.store_is_live());
        assert_eq!(idx.store_find("org.kde.kcalc").unwrap().name, "KCalc");
        assert!(idx.store_find("org.gimp.GIMP").is_none());
    }

    #[test]
    fn test_curated_ids_are_valid_and_unique() {
        let mut seen = BTreeSet::new();
        for c in CURATED {
            assert!(crate::package::is_valid_flatpak_id(c.id), "{}", c.id);
            assert!(seen.insert(c.id), "duplicate {}", c.id);
            assert!(STORE_GROUPS.iter().any(|(g, _)| *g == c.group), "{}", c.group);
        }
    }

}
