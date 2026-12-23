use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, BTreeSet};

/// Power profile driving runtime grace deadlines (per E2).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum PowerProfile {
    Balanced,
    Saver,
    Performance,
}

impl PowerProfile {
    pub fn idle_grace_ms(self) -> u64 {
        match self {
            PowerProfile::Balanced => 30_000,
            PowerProfile::Saver => 5_000,
            PowerProfile::Performance => 60_000,
        }
    }
}

/// Reasons a session or shared runtime must stay alive even when unfocused or closed.
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum LeaseKind {
    Foreground,
    Audio,
    Call,
    Transfer,
    Installer,
    UnsavedWindow,
    UserGrantedBackground,
}

impl LeaseKind {
    pub fn label(self) -> &'static str {
        match self {
            LeaseKind::Foreground => "Active window",
            LeaseKind::Audio => "Playing audio",
            LeaseKind::Call => "Ongoing call",
            LeaseKind::Transfer => "File transfer",
            LeaseKind::Installer => "Running installer",
            LeaseKind::UnsavedWindow => "Unsaved document",
            LeaseKind::UserGrantedBackground => "Background permission",
        }
    }
}

/// System memory pressure classification (per E2 PSI thresholds).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum PressureState {
    Normal,
    SoftThrottle,
    HardDefer,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct MemorySample {
    pub now_ms: u64,
    pub some_stall_ms_per_2s: u64,
    pub full_stall_ms_per_2s: u64,
    pub available_pct: u8,
}

/// Hysteretic PSI pressure controller — avoids oscillation (E2 / P07).
#[derive(Debug, Clone)]
pub struct PressurePolicy {
    state: PressureState,
    consecutive_soft: u8,
    calm_since_ms: Option<u64>,
}

impl Default for PressurePolicy {
    fn default() -> Self {
        Self {
            state: PressureState::Normal,
            consecutive_soft: 0,
            calm_since_ms: None,
        }
    }
}

impl PressurePolicy {
    pub fn state(&self) -> PressureState {
        self.state
    }

    pub fn update(&mut self, s: MemorySample) -> PressureState {
        let is_hard = s.full_stall_ms_per_2s > 100 || s.available_pct < 5;
        let is_soft = s.some_stall_ms_per_2s > 200 || s.available_pct < 10;
        let is_calm = s.some_stall_ms_per_2s <= 200
            && s.full_stall_ms_per_2s <= 100
            && s.available_pct > 15;

        if is_hard {
            self.state = PressureState::HardDefer;
            self.consecutive_soft = 0;
            self.calm_since_ms = None;
            return self.state;
        }

        if is_soft {
            self.calm_since_ms = None;
            self.consecutive_soft = self.consecutive_soft.saturating_add(1);
            if self.consecutive_soft >= 2 && self.state == PressureState::Normal {
                self.state = PressureState::SoftThrottle;
            }
            return self.state;
        }

        self.consecutive_soft = 0;
        if is_calm && self.state != PressureState::Normal {
            let since = *self.calm_since_ms.get_or_insert(s.now_ms);
            if s.now_ms.saturating_sub(since) >= 30_000 {
                self.state = PressureState::Normal;
                self.calm_since_ms = None;
            }
        } else {
            self.calm_since_ms = None;
        }
        self.state
    }

    pub fn defer_heavy_launch_reason(&self) -> Option<&'static str> {
        match self.state {
            PressureState::HardDefer => {
                Some("Memory is critically low (<5% free or PSI full stall >100ms/2s). Save work or close an app before launching.")
            }
            PressureState::SoftThrottle | PressureState::Normal => None,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct RuntimeSession {
    pub unit_id: String,
    pub runtime_key: String,
    pub owner_uid: u32,
    pub started_at_ms: u64,
    pub leases: BTreeMap<String, BTreeSet<LeaseKind>>,
    pub idle_grace_deadline_ms: Option<u64>,
    pub starting: bool,
    pub stop_failed: bool,
    pub blocking_process: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum StartOutcome {
    StartedNew { unit_id: String },
    JoinedExisting { unit_id: String },
    Deferred { reason: String },
}

/// Monotonic session and lease tracker implementing E2's zero-idle-runtime contract.
#[derive(Debug, Clone)]
pub struct SessionLeaseTracker {
    pub profile: PowerProfile,
    pub pressure: PressurePolicy,
    sessions: BTreeMap<String, RuntimeSession>,
    next_unit_seq: u64,
}

impl Default for SessionLeaseTracker {
    fn default() -> Self {
        Self {
            profile: PowerProfile::Balanced,
            pressure: PressurePolicy::default(),
            sessions: BTreeMap::new(),
            next_unit_seq: 0,
        }
    }
}

impl SessionLeaseTracker {
    pub fn sessions(&self) -> &BTreeMap<String, RuntimeSession> {
        &self.sessions
    }

    /// Acquires a single start lock per runtime_key. Two concurrent starts join ONE session.
    pub fn acquire_start(
        &mut self,
        runtime_key: &str,
        owner_uid: u32,
        install_id: &str,
        now_ms: u64,
    ) -> StartOutcome {
        if let Some(reason) = self.pressure.defer_heavy_launch_reason() {
            return StartOutcome::Deferred {
                reason: reason.to_string(),
            };
        }
        if let Some(existing) = self.sessions.get_mut(runtime_key) {
            if existing.owner_uid != owner_uid {
                return StartOutcome::Deferred {
                    reason: "Runtime is isolated to another user session".to_string(),
                };
            }
            existing.idle_grace_deadline_ms = None;
            existing
                .leases
                .entry(install_id.to_string())
                .or_default()
                .insert(LeaseKind::Foreground);
            return StartOutcome::JoinedExisting {
                unit_id: existing.unit_id.clone(),
            };
        }
        self.next_unit_seq += 1;
        let unit_id = format!("conj-rt-{}-{:04}", owner_uid, self.next_unit_seq);
        let mut leases = BTreeMap::new();
        let mut set = BTreeSet::new();
        set.insert(LeaseKind::Foreground);
        leases.insert(install_id.to_string(), set);
        self.sessions.insert(
            runtime_key.to_string(),
            RuntimeSession {
                unit_id: unit_id.clone(),
                runtime_key: runtime_key.to_string(),
                owner_uid,
                started_at_ms: now_ms,
                leases,
                idle_grace_deadline_ms: None,
                starting: true,
                stop_failed: false,
                blocking_process: None,
            },
        );
        StartOutcome::StartedNew { unit_id }
    }

    pub fn mark_ready(&mut self, runtime_key: &str) {
        if let Some(s) = self.sessions.get_mut(runtime_key) {
            s.starting = false;
        }
    }

    pub fn grant_lease(&mut self, runtime_key: &str, install_id: &str, kind: LeaseKind) {
        if let Some(s) = self.sessions.get_mut(runtime_key) {
            s.leases
                .entry(install_id.to_string())
                .or_default()
                .insert(kind);
            s.idle_grace_deadline_ms = None;
        }
    }

    pub fn revoke_lease(
        &mut self,
        runtime_key: &str,
        install_id: &str,
        kind: LeaseKind,
        now_ms: u64,
    ) {
        if let Some(s) = self.sessions.get_mut(runtime_key) {
            if let Some(set) = s.leases.get_mut(install_id) {
                set.remove(&kind);
                if set.is_empty() {
                    s.leases.remove(install_id);
                }
            }
            if s.leases.is_empty() && s.idle_grace_deadline_ms.is_none() {
                s.idle_grace_deadline_ms = Some(now_ms.saturating_add(self.profile.idle_grace_ms()));
            }
        }
    }

    /// Returns runtime keys whose monotonic grace deadline has expired and carry zero leases.
    pub fn due_for_stop(&self, now_ms: u64) -> Vec<String> {
        self.sessions
            .iter()
            .filter(|(_, s)| {
                s.leases.is_empty()
                    && s.idle_grace_deadline_ms.is_some_and(|dl| now_ms >= dl)
                    && !s.stop_failed
            })
            .map(|(k, _)| k.clone())
            .collect()
    }

    pub fn complete_stop(&mut self, runtime_key: &str, owner_uid: u32) -> bool {
        match self.sessions.get(runtime_key) {
            Some(s) if s.owner_uid == owner_uid && s.leases.is_empty() => {
                self.sessions.remove(runtime_key);
                true
            }
            _ => false,
        }
    }

    pub fn record_stop_failure(&mut self, runtime_key: &str, blocking_process: impl Into<String>) {
        if let Some(s) = self.sessions.get_mut(runtime_key) {
            s.stop_failed = true;
            s.blocking_process = Some(blocking_process.into());
        }
    }

    /// On resume/reboot reconciliation, drop stale sessions no longer present in systemd.
    pub fn reconcile_live_units(&mut self, live_unit_ids: &BTreeSet<String>) -> Vec<String> {
        let stale: Vec<String> = self
            .sessions
            .iter()
            .filter(|(_, s)| !live_unit_ids.contains(&s.unit_id))
            .map(|(k, _)| k.clone())
            .collect();
        for k in &stale {
            self.sessions.remove(k);
        }
        stale
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_two_starts_join_one_session_and_respect_leases_and_grace() {
        let mut t = SessionLeaseTracker::default();
        let a = t.acquire_start("waydroid-1000", 1000, "app.one", 1_000);
        let b = t.acquire_start("waydroid-1000", 1000, "app.two", 1_200);
        let u1 = match a {
            StartOutcome::StartedNew { unit_id } => unit_id,
            other => panic!("unexpected {:?}", other),
        };
        assert_eq!(b, StartOutcome::JoinedExisting { unit_id: u1 });
        // Cross-user isolation
        assert!(matches!(
            t.acquire_start("waydroid-1000", 1001, "app.evil", 1_300),
            StartOutcome::Deferred { .. }
        ));

        // Audio keeps session alive after window closes
        t.grant_lease("waydroid-1000", "app.two", LeaseKind::Audio);
        t.revoke_lease("waydroid-1000", "app.one", LeaseKind::Foreground, 2_000);
        t.revoke_lease("waydroid-1000", "app.two", LeaseKind::Foreground, 2_500);
        assert!(t.due_for_stop(100_000).is_empty());

        // Revoke audio -> Balanced 30s grace deadline starts
        t.revoke_lease("waydroid-1000", "app.two", LeaseKind::Audio, 10_000);
        assert!(t.due_for_stop(39_999).is_empty());
        assert_eq!(t.due_for_stop(40_000), vec!["waydroid-1000".to_string()]);

        // Reopen cancels deadline
        t.acquire_start("waydroid-1000", 1000, "app.one", 35_000);
        assert!(t.due_for_stop(100_000).is_empty());

        // Final close + stop succeeds
        t.revoke_lease("waydroid-1000", "app.one", LeaseKind::Foreground, 50_000);
        assert_eq!(t.due_for_stop(80_000), vec!["waydroid-1000".to_string()]);
        assert!(!t.complete_stop("waydroid-1000", 1001));
        assert!(t.complete_stop("waydroid-1000", 1000));
        assert!(t.sessions().is_empty());
    }

    #[test]
    fn test_pressure_policy_hysteresis() {
        let mut p = PressurePolicy::default();
        assert_eq!(
            p.update(MemorySample {
                now_ms: 0,
                some_stall_ms_per_2s: 250,
                full_stall_ms_per_2s: 0,
                available_pct: 9,
            }),
            PressureState::Normal
        );
        assert_eq!(
            p.update(MemorySample {
                now_ms: 2_000,
                some_stall_ms_per_2s: 260,
                full_stall_ms_per_2s: 0,
                available_pct: 8,
            }),
            PressureState::SoftThrottle
        );
        assert_eq!(
            p.update(MemorySample {
                now_ms: 4_000,
                some_stall_ms_per_2s: 300,
                full_stall_ms_per_2s: 150,
                available_pct: 4,
            }),
            PressureState::HardDefer
        );
        assert!(p.defer_heavy_launch_reason().is_some());
        assert_eq!(
            p.update(MemorySample {
                now_ms: 10_000,
                some_stall_ms_per_2s: 0,
                full_stall_ms_per_2s: 0,
                available_pct: 25,
            }),
            PressureState::HardDefer
        );
        assert_eq!(
            p.update(MemorySample {
                now_ms: 40_000,
                some_stall_ms_per_2s: 0,
                full_stall_ms_per_2s: 0,
                available_pct: 25,
            }),
            PressureState::Normal
        );
    }
}
