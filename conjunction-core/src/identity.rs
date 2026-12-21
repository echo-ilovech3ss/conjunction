use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::{Component, Path, PathBuf};

/// Where an application runs (independent of SupportStatus, per S2).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum ExecutionRoute {
    NativeLinux,
    WindowsWine,
    WindowsTranslated,
    AndroidContainer,
    PairedMac,
    PairedMacVm,
    ResearchUnavailable,
}

impl ExecutionRoute {
    pub fn label(self) -> &'static str {
        match self {
            ExecutionRoute::NativeLinux => "Native Linux",
            ExecutionRoute::WindowsWine => "Windows via Wine",
            ExecutionRoute::WindowsTranslated => "Translated (FEX + Wine)",
            ExecutionRoute::AndroidContainer => "Android container (Waydroid)",
            ExecutionRoute::PairedMac => "On your Mac",
            ExecutionRoute::PairedMacVm => "Mac VM on paired Mac",
            ExecutionRoute::ResearchUnavailable => "Unavailable in stock (research only)",
        }
    }
}

/// Qualification state for a specific RuntimeTuple (per S2).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum SupportStatus {
    Tested,
    Limited,
    Unknown,
    Unavailable,
}

/// Tuple that pins compatibility evidence. Any field change invalidates Tested -> Unknown.
#[derive(Debug, Clone, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub struct RuntimeTuple {
    pub app_version: String,
    pub image_digest: String,
    pub cpu_arch: String,
    pub gpu_driver: String,
    pub runtime_version: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SupportEvidence {
    pub route: ExecutionRoute,
    pub status: SupportStatus,
    pub reason: String,
    pub evidence_date: String,
    pub tuple: RuntimeTuple,
    pub tested_workflow: String,
    #[serde(default)]
    pub missing_prerequisites: Vec<String>,
    #[serde(default)]
    pub kernel_level_blocker: bool,
}

impl SupportEvidence {
    /// Evaluates the effective support status for the caller's live tuple and prerequisites.
    /// Per S2: missing prerequisites always override positive evidence, and a changed tuple
    /// drops to Unknown until retested.
    pub fn effective_status(&self, live: &RuntimeTuple, live_missing_prereqs: &[String]) -> SupportStatus {
        if self.kernel_level_blocker || self.route == ExecutionRoute::ResearchUnavailable {
            return SupportStatus::Unavailable;
        }
        if !self.missing_prerequisites.is_empty() || !live_missing_prereqs.is_empty() {
            return SupportStatus::Unavailable;
        }
        if &self.tuple != live {
            return if self.status == SupportStatus::Unavailable {
                SupportStatus::Unavailable
            } else {
                SupportStatus::Unknown
            };
        }
        self.status
    }
}

/// Stable offer key: provider + origin + upstream_id + channel + arch + scope (version separate).
#[derive(Debug, Clone, PartialEq, Eq, Hash, PartialOrd, Ord, Serialize, Deserialize)]
pub struct OfferKey {
    pub provider: String,
    pub origin: String,
    pub upstream_id: String,
    pub channel: String,
    pub arch: String,
    pub scope: String,
}

impl OfferKey {
    pub fn canonical(&self) -> String {
        format!(
            "{}:{}:{}:{}:{}:{}",
            self.provider, self.origin, self.upstream_id, self.channel, self.arch, self.scope
        )
    }

    /// Rejects shell/path/control characters inside remote IDs (treat IDs as data, never paths).
    pub fn is_safe_id(raw: &str) -> bool {
        !raw.is_empty()
            && raw.len() <= 200
            && !raw.starts_with('-')
            && !raw.contains("..")
            && !raw.contains('/')
            && !raw.contains('\\')
            && !raw.contains('\0')
            && raw.chars().all(|c| !c.is_control())
    }

    pub fn validate(&self) -> Result<(), String> {
        for (name, val) in [
            ("provider", &self.provider),
            ("origin", &self.origin),
            ("upstream_id", &self.upstream_id),
            ("channel", &self.channel),
            ("arch", &self.arch),
            ("scope", &self.scope),
        ] {
            if !Self::is_safe_id(val) {
                return Err(format!("unsafe {} identifier: {:?}", name, val));
            }
        }
        Ok(())
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ProductRecord {
    pub product_id: String,
    pub name: String,
    #[serde(default)]
    pub icon_ref: Option<String>,
    #[serde(default)]
    pub verified_aliases: Vec<String>,
    pub publisher_id: String,
    pub publisher_verified: bool,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct OfferRecord {
    pub key: OfferKey,
    pub product_id: String,
    pub display_name: String,
    pub version: String,
    pub route: ExecutionRoute,
    pub publisher_id: String,
    pub publisher_verified: bool,
    pub license: String,
    #[serde(default)]
    pub permissions: Vec<String>,
    pub download_bytes: u64,
    pub disk_bytes: u64,
    #[serde(default)]
    pub evidence: Option<SupportEvidence>,
}

/// Persisted v2 installation record (preserves opaque install_id across upgrades).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct InstallationRecord {
    pub schema_version: u32,
    pub install_id: String,
    pub offer_key: OfferKey,
    pub version: String,
    pub scope: String,
    pub generation: u64,
    #[serde(default)]
    pub runtime_ref: Option<String>,
    #[serde(default)]
    pub state_roots: Vec<PathBuf>,
    #[serde(default)]
    pub exported_desktop_id: Option<String>,
    /// True only when Conjunction owns the installation directly; migrated shortcuts start false.
    pub owned: bool,
    #[serde(default)]
    pub receipt_sha256: Option<String>,
}

/// Legacy v1 entry converted losslessly to v2 (`owned = false` until explicitly adopted).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LegacyAppEntryV1 {
    pub id: String,
    pub name: String,
    #[serde(default)]
    pub version: Option<String>,
    pub backend: String,
    pub scope: String,
    #[serde(default)]
    pub flatpak_id: Option<String>,
    #[serde(default)]
    pub desktop_id: Option<String>,
    #[serde(default)]
    pub pinned: bool,
}

/// Migrates a v1 entry to v2 without deleting pins or claiming ownership over pre-existing externals.
pub fn migrate_v1_to_v2(old: &LegacyAppEntryV1, arch: &str) -> Result<InstallationRecord, String> {
    if old.id.trim().is_empty() || old.id.contains('\0') {
        return Err("malformed legacy app id".to_string());
    }
    let upstream = old.flatpak_id.clone().unwrap_or_else(|| old.id.clone());
    let key = OfferKey {
        provider: sanitize_id_component(&old.backend),
        origin: "legacy".to_string(),
        upstream_id: sanitize_id_component(&upstream),
        channel: "stable".to_string(),
        arch: sanitize_id_component(arch),
        scope: sanitize_id_component(&old.scope),
    };
    key.validate()?;
    let install_id = stable_install_id(&old.id, &key);
    Ok(InstallationRecord {
        schema_version: 2,
        install_id,
        offer_key: key,
        version: old.version.clone().unwrap_or_else(|| "unknown".to_string()),
        scope: old.scope.clone(),
        generation: 1,
        runtime_ref: None,
        state_roots: Vec::new(),
        exported_desktop_id: old.desktop_id.clone(),
        owned: old.backend == "bundle",
        receipt_sha256: None,
    })
}

fn sanitize_id_component(raw: &str) -> String {
    let cleaned: String = raw
        .trim()
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '.' || c == '_' || c == '-' {
                c
            } else {
                '_'
            }
        })
        .collect();
    let trimmed = cleaned.trim_start_matches('-');
    if trimmed.is_empty() {
        "unknown".to_string()
    } else {
        trimmed.chars().take(120).collect()
    }
}

pub fn stable_install_id(legacy_id: &str, key: &OfferKey) -> String {
    let seed = format!("v2|{}|{}", legacy_id, key.canonical());
    let digest = crate::security::sha256_bytes(seed.as_bytes());
    format!("inst_{}", &digest[..16])
}

/// Validates that a relative archive/bundle entry path cannot escape its root directory.
pub fn is_safe_relative_path(rel: &Path) -> bool {
    if rel.is_absolute() {
        return false;
    }
    let mut saw_normal = false;
    for comp in rel.components() {
        match comp {
            Component::Normal(_) => saw_normal = true,
            Component::CurDir => {}
            Component::ParentDir | Component::RootDir | Component::Prefix(_) => return false,
        }
    }
    saw_normal
}

/// Ensures a staging path is NOT located inside any watched Applications directory (per S4).
pub fn is_staging_outside_watched_roots(staging: &Path, watched_roots: &[PathBuf]) -> bool {
    let staging_norm = staging.canonicalize().unwrap_or_else(|_| staging.to_path_buf());
    for root in watched_roots {
        let root_norm = root.canonicalize().unwrap_or_else(|_| root.to_path_buf());
        if staging_norm.starts_with(&root_norm) {
            return false;
        }
    }
    true
}

/// Output of IPC `Resolve` — time-limited, bound to caller UID, hashes, and space checks.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct InstallPlan {
    pub plan_id: String,
    pub caller_uid: u32,
    pub offer_key: OfferKey,
    pub target_version: String,
    pub expected_sha256: Option<String>,
    pub required_bytes: u64,
    pub rollback_supported: bool,
    pub permission_diff: Vec<String>,
    pub touched_apps: Vec<String>,
    pub created_at_ms: u64,
    pub expires_at_ms: u64,
}

impl InstallPlan {
    pub fn is_valid_for(&self, caller_uid: u32, now_ms: u64) -> Result<(), &'static str> {
        if self.caller_uid != caller_uid {
            return Err("plan belongs to a different user");
        }
        if now_ms > self.expires_at_ms {
            return Err("plan expired; run Resolve again");
        }
        Ok(())
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum JobPhase {
    Pending,
    Staging,
    Verifying,
    Committing,
    Committed,
    Failed,
    Cancelled,
    RolledBack,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct JobEvent {
    pub sequence: u64,
    pub phase: JobPhase,
    pub bytes_done: u64,
    pub bytes_total: Option<u64>,
    pub cancelable: bool,
    pub message: String,
    #[serde(default)]
    pub error: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct JournalEntry {
    pub job_id: String,
    pub idempotency_token: String,
    pub plan_id: String,
    pub offer_key: OfferKey,
    pub staging_dir: Option<PathBuf>,
    pub target_dir: Option<PathBuf>,
    pub backup_dir: Option<PathBuf>,
    pub phase: JobPhase,
    pub events: Vec<JobEvent>,
}

/// Durable, atomic installation journal with idempotency, Watch replay, and crash recovery.
#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub struct InstallJournal {
    pub jobs: BTreeMap<String, JournalEntry>,
    pub idempotency_index: BTreeMap<String, String>,
    pub next_job_num: u64,
}

impl InstallJournal {
    pub fn load(path: &Path) -> Self {
        if let Ok(raw) = fs::read_to_string(path) {
            if let Ok(j) = serde_json::from_str::<InstallJournal>(&raw) {
                return j;
            }
        }
        Self::default()
    }

    pub fn save_atomic(&self, path: &Path) -> std::io::Result<()> {
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)?;
        }
        let tmp = path.with_extension("json.tmp");
        let payload = serde_json::to_vec_pretty(self)
            .map_err(|e| std::io::Error::new(std::io::ErrorKind::InvalidData, e))?;
        let mut f = fs::File::create(&tmp)?;
        use std::io::Write;
        f.write_all(&payload)?;
        f.sync_all()?;
        drop(f);
        fs::rename(&tmp, path)?;
        Ok(())
    }

    /// Starts or returns the existing job for an idempotency token (repeated requests = 1 install).
    pub fn begin_idempotent(
        &mut self,
        idempotency_token: &str,
        plan: &InstallPlan,
        staging_dir: Option<PathBuf>,
        watched_roots: &[PathBuf],
    ) -> Result<(String, bool), String> {
        if let Some(existing) = self.idempotency_index.get(idempotency_token) {
            return Ok((existing.clone(), false));
        }
        plan.offer_key.validate()?;
        if let Some(ref sdir) = staging_dir {
            if !is_staging_outside_watched_roots(sdir, watched_roots) {
                return Err("staging directory must reside outside watched application roots".to_string());
            }
        }
        self.next_job_num += 1;
        let job_id = format!("job_{:06}", self.next_job_num);
        let entry = JournalEntry {
            job_id: job_id.clone(),
            idempotency_token: idempotency_token.to_string(),
            plan_id: plan.plan_id.clone(),
            offer_key: plan.offer_key.clone(),
            staging_dir,
            target_dir: None,
            backup_dir: None,
            phase: JobPhase::Pending,
            events: vec![JobEvent {
                sequence: 1,
                phase: JobPhase::Pending,
                bytes_done: 0,
                bytes_total: Some(plan.required_bytes),
                cancelable: true,
                message: "Queued installation".to_string(),
                error: None,
            }],
        };
        self.idempotency_index
            .insert(idempotency_token.to_string(), job_id.clone());
        self.jobs.insert(job_id.clone(), entry);
        Ok((job_id, true))
    }

    pub fn record_event(
        &mut self,
        job_id: &str,
        phase: JobPhase,
        bytes_done: u64,
        bytes_total: Option<u64>,
        message: impl Into<String>,
        error: Option<String>,
    ) -> Result<u64, String> {
        let entry = self
            .jobs
            .get_mut(job_id)
            .ok_or_else(|| format!("unknown job {}", job_id))?;
        let seq = entry.events.last().map_or(1, |e| e.sequence + 1);
        let cancelable = matches!(phase, JobPhase::Pending | JobPhase::Staging | JobPhase::Verifying);
        entry.phase = phase;
        entry.events.push(JobEvent {
            sequence: seq,
            phase,
            bytes_done,
            bytes_total,
            cancelable,
            message: message.into(),
            error,
        });
        Ok(seq)
    }

    /// Replays ordered events strictly after `after_sequence` (`Watch` IPC contract).
    pub fn watch(&self, job_id: &str, after_sequence: u64) -> Result<Vec<JobEvent>, String> {
        let entry = self
            .jobs
            .get(job_id)
            .ok_or_else(|| format!("unknown job {}", job_id))?;
        Ok(entry
            .events
            .iter()
            .filter(|e| e.sequence > after_sequence)
            .cloned()
            .collect())
    }

    /// Cancels a job if still before commit; refuses silent cancellation mid-commit.
    pub fn cancel(&mut self, job_id: &str) -> Result<Option<PathBuf>, String> {
        let entry = self
            .jobs
            .get_mut(job_id)
            .ok_or_else(|| format!("unknown job {}", job_id))?;
        match entry.phase {
            JobPhase::Pending | JobPhase::Staging | JobPhase::Verifying => {
                let staging = entry.staging_dir.take();
                let seq = entry.events.last().map_or(1, |e| e.sequence + 1);
                entry.phase = JobPhase::Cancelled;
                entry.events.push(JobEvent {
                    sequence: seq,
                    phase: JobPhase::Cancelled,
                    bytes_done: 0,
                    bytes_total: None,
                    cancelable: false,
                    message: "Cancelled before commit; staging scheduled for cleanup".to_string(),
                    error: None,
                });
                Ok(staging)
            }
            JobPhase::Committing => Err(
                "job is already committing; waiting for atomic rename to complete so state remains consistent"
                    .to_string(),
            ),
            JobPhase::Committed | JobPhase::Failed | JobPhase::Cancelled | JobPhase::RolledBack => {
                Ok(None)
            }
        }
    }

    /// Recovers incomplete jobs after daemon crash: rolls back interrupted Staging/Verifying
    /// jobs and flags interrupted Committing jobs for provider reconciliation.
    pub fn recover_after_crash(&mut self) -> Vec<String> {
        let mut recovered = Vec::new();
        let active_ids: BTreeSet<String> = self
            .jobs
            .iter()
            .filter(|(_, e)| {
                matches!(
                    e.phase,
                    JobPhase::Pending | JobPhase::Staging | JobPhase::Verifying | JobPhase::Committing
                )
            })
            .map(|(id, _)| id.clone())
            .collect();

        for id in active_ids {
            if let Some(entry) = self.jobs.get_mut(&id) {
                let (next_phase, msg) = if entry.phase == JobPhase::Committing {
                    (
                        JobPhase::Failed,
                        "Interrupted during commit; inspect target and prior backup before retry",
                    )
                } else {
                    (
                        JobPhase::RolledBack,
                        "Interrupted before commit; cleaned incomplete staging state",
                    )
                };
                entry.phase = next_phase;
                let seq = entry.events.last().map_or(1, |e| e.sequence + 1);
                entry.events.push(JobEvent {
                    sequence: seq,
                    phase: next_phase,
                    bytes_done: 0,
                    bytes_total: None,
                    cancelable: false,
                    message: msg.to_string(),
                    error: Some("recovered_after_crash".to_string()),
                });
                recovered.push(id);
            }
        }
        recovered
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_tuple_change_invalidates_tested_status() {
        let base = RuntimeTuple {
            app_version: "1.0.0".into(),
            image_digest: "sha256:aaa".into(),
            cpu_arch: "x86_64".into(),
            gpu_driver: "mesa-26".into(),
            runtime_version: "wine-11.22".into(),
        };
        let ev = SupportEvidence {
            route: ExecutionRoute::WindowsWine,
            status: SupportStatus::Tested,
            reason: "passed".into(),
            evidence_date: "2026-12-21".into(),
            tuple: base.clone(),
            tested_workflow: "install-open-save-reopen".into(),
            missing_prerequisites: vec![],
            kernel_level_blocker: false,
        };
        assert_eq!(ev.effective_status(&base, &[]), SupportStatus::Tested);

        let mut changed = base.clone();
        changed.runtime_version = "wine-11.23".into();
        assert_eq!(ev.effective_status(&changed, &[]), SupportStatus::Unknown);
        assert_eq!(
            ev.effective_status(&base, &["vulkan".into()]),
            SupportStatus::Unavailable
        );
    }

    #[test]
    fn test_migrate_v1_to_v2_preserves_identity_and_unowned_extern() {
        let v1 = LegacyAppEntryV1 {
            id: "org.gimp.GIMP".into(),
            name: "GIMP".into(),
            version: Some("3.0".into()),
            backend: "flatpak".into(),
            scope: "user".into(),
            flatpak_id: Some("org.gimp.GIMP".into()),
            desktop_id: Some("org.gimp.GIMP.desktop".into()),
            pinned: true,
        };
        let v2 = migrate_v1_to_v2(&v1, "x86_64").unwrap();
        assert_eq!(v2.schema_version, 2);
        assert!(!v2.owned, "migrated external shortcuts must start linked, not owned");
        assert_eq!(v2.exported_desktop_id.as_deref(), Some("org.gimp.GIMP.desktop"));
        assert_eq!(migrate_v1_to_v2(&v1, "x86_64").unwrap().install_id, v2.install_id);
    }

    #[test]
    fn test_journal_idempotency_staging_guard_and_crash_recovery() {
        let watched = vec![PathBuf::from("/tmp/conj_apps_watch")];
        let plan = InstallPlan {
            plan_id: "plan_1".into(),
            caller_uid: 1000,
            offer_key: OfferKey {
                provider: "flatpak".into(),
                origin: "flathub".into(),
                upstream_id: "org.example.App".into(),
                channel: "stable".into(),
                arch: "x86_64".into(),
                scope: "user".into(),
            },
            target_version: "1.2.3".into(),
            expected_sha256: Some("abc".into()),
            required_bytes: 1024,
            rollback_supported: true,
            permission_diff: vec![],
            touched_apps: vec![],
            created_at_ms: 100,
            expires_at_ms: 5000,
        };
        assert!(plan.is_valid_for(1000, 1000).is_ok());
        assert!(plan.is_valid_for(1001, 1000).is_err());
        assert!(plan.is_valid_for(1000, 6000).is_err());

        let mut j = InstallJournal::default();
        assert!(j
            .begin_idempotent(
                "tok-bad",
                &plan,
                Some(PathBuf::from("/tmp/conj_apps_watch/staging")),
                &watched
            )
            .is_err());

        let (id1, created1) = j
            .begin_idempotent(
                "tok-1",
                &plan,
                Some(PathBuf::from("/tmp/conj_stage/job1")),
                &watched,
            )
            .unwrap();
        let (id2, created2) = j.begin_idempotent("tok-1", &plan, None, &watched).unwrap();
        assert!(created1 && !created2 && id1 == id2);

        j.record_event(&id1, JobPhase::Staging, 512, Some(1024), "Downloading", None)
            .unwrap();
        assert_eq!(j.watch(&id1, 1).unwrap().len(), 1);
        let recovered = j.recover_after_crash();
        assert_eq!(recovered, vec![id1.clone()]);
        assert_eq!(j.jobs[&id1].phase, JobPhase::RolledBack);

        assert!(!is_safe_relative_path(Path::new("../escape")));
        assert!(!is_safe_relative_path(Path::new("/abs/path")));
        assert!(is_safe_relative_path(Path::new("Contents/Info.toml")));
    }
}
