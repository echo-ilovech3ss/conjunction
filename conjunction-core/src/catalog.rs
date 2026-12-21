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
    };

    CatalogGeneration {
        generation: 1,
        updated_at_epoch_s: now_epoch_s,
        expires_at_epoch_s: now_epoch_s + 7 * 86_400,
        source_sha256: String::new(),
        disabled_sources: BTreeSet::new(),
        items: vec![
            mk("org.mozilla.firefox", "Firefox", "mozilla", CatalogProvider::Flatpak, "org.mozilla.firefox", ExecutionRoute::NativeLinux, CatalogCategory::Apps, "Fast private web browser", "MPL-2.0", "firefox,org.mozilla.firefox", 92_000_000, 260_000_000),
            mk("org.videolan.VLC", "VLC Media Player", "videolan", CatalogProvider::Flatpak, "org.videolan.VLC", ExecutionRoute::NativeLinux, CatalogCategory::Apps, "Play any video or audio format", "GPL-2.0", "vlc,org.videolan.VLC", 54_000_000, 145_000_000),
            mk("org.gimp.GIMP", "GIMP", "gimp", CatalogProvider::Flatpak, "org.gimp.GIMP", ExecutionRoute::NativeLinux, CatalogCategory::Apps, "Image editing and retouching", "GPL-3.0", "gimp,org.gimp.GIMP", 115_000_000, 340_000_000),
            mk("com.valvesoftware.Steam", "Steam", "valve", CatalogProvider::SteamProton, "com.valvesoftware.Steam", ExecutionRoute::NativeLinux, CatalogCategory::Games, "PC gaming and Proton compatibility", "Proprietary", "steam,com.valvesoftware.Steam", 180_000_000, 520_000_000),
            mk("net.lutris.Lutris", "Lutris", "lutris", CatalogProvider::Flatpak, "net.lutris.Lutris", ExecutionRoute::WindowsWine, CatalogCategory::Games, "Open gaming platform for Wine and emulators", "GPL-3.0", "lutris,net.lutris.Lutris", 48_000_000, 140_000_000),
            mk("org.brew.ripgrep", "ripgrep", "homebrew", CatalogProvider::Homebrew, "ripgrep", ExecutionRoute::NativeLinux, CatalogCategory::Cli, "Recursively search directories for regex", "MIT", "utilities-terminal", 3_200_000, 9_500_000),
            mk("org.brew.jq", "jq", "homebrew", CatalogProvider::Homebrew, "jq", ExecutionRoute::NativeLinux, CatalogCategory::Cli, "Lightweight command-line JSON processor", "MIT", "utilities-terminal", 1_400_000, 4_000_000),
            mk("org.fdroid.NewPipe", "NewPipe", "fdroid", CatalogProvider::AndroidFDroid, "org.schabi.newpipe", ExecutionRoute::AndroidContainer, CatalogCategory::Apps, "Lightweight Android video client via Waydroid", "GPL-3.0", "org.schabi.newpipe,multimedia-video-player", 14_000_000, 42_000_000),
            mk("org.win.notepadpp", "Notepad++", "notepad-plus-plus", CatalogProvider::WindowsReviewed, "notepad-plus-plus", ExecutionRoute::WindowsWine, CatalogCategory::Apps, "Win32 source code editor via Wine", "GPL-3.0", "notepad-plus-plus,accessories-text-editor", 4_800_000, 16_000_000),
            mk("com.apple.xcode", "Xcode", "apple", CatalogProvider::MacPaired, "com.apple.dt.Xcode", ExecutionRoute::PairedMac, CatalogCategory::Apps, "Runs on your paired Mac or Mac VM", "Apple-SLA", "xcode,applications-development", 0, 0),
        ],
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

/// Refreshes the local catalog from live installed/configured sources (`flatpak remote-ls`,
/// `rpm -qa`, and cached F-Droid JSON if present) without blocking search queries.
pub fn refresh_local_catalog(prev_gen: u64, now_epoch_s: u64) -> CatalogGeneration {
    let mut gen = built_in_seed_catalog(now_epoch_s);
    gen.generation = prev_gen.saturating_add(1);

    if crate::desktop_entry::is_executable_available("flatpak") {
        if let Ok(out) = std::process::Command::new("flatpak")
            .args([
                "remote-ls",
                "--app",
                "--cached",
                "--columns=application,name,description,version,branch,arch",
            ])
            .output()
        {
            if out.status.success() {
                let text = String::from_utf8_lossy(&out.stdout);
                gen.items.extend(parse_flatpak_remote_ls(&text, "flathub", "user"));
            }
        }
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
}
