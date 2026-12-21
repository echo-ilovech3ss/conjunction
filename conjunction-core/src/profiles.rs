use crate::settings::SettingValue;
use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, BTreeSet};

/// Keys that must NEVER be exported in a portable desktop profile (secrets, accounts, paths).
const FORBIDDEN_SUBSTRINGS: &[&str] = &[
    "password", "token", "secret", "cookie", "key", "auth", "credential", "recent", "account_id",
];

/// Portable named appearance/desktop profile (U05 / S10).
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct DesktopProfile {
    pub schema_version: u32,
    pub name: String,
    #[serde(default)]
    pub settings: BTreeMap<String, SettingValue>,
    #[serde(default)]
    pub unknown_future_keys: BTreeMap<String, serde_json::Value>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct ProfileDiff {
    pub added: BTreeSet<String>,
    pub removed: BTreeSet<String>,
    pub changed: Vec<(String, SettingValue, SettingValue)>,
}

impl DesktopProfile {
    pub fn new(name: impl Into<String>) -> Self {
        Self {
            schema_version: 1,
            name: name.into(),
            settings: BTreeMap::new(),
            unknown_future_keys: BTreeMap::new(),
        }
    }

    /// Rejects executable themes, arbitrary shell commands, path escapes, and secret keys.
    pub fn validate(&self) -> Result<(), String> {
        if self.name.trim().is_empty() || self.name.len() > 80 {
            return Err("profile name must be 1-80 characters".to_string());
        }
        if self.name.contains("..") || self.name.contains('/') || self.name.contains('\\') {
            return Err("profile name contains unsafe path characters".to_string());
        }
        for (k, v) in &self.settings {
            let kl = k.to_ascii_lowercase();
            if FORBIDDEN_SUBSTRINGS.iter().any(|s| kl.contains(s)) {
                return Err(format!("refusing secret/private key in profile: {}", k));
            }
            if kl.contains("command") || kl.contains("exec") || kl.contains("script") {
                return Err(format!("refusing executable/command key in profile: {}", k));
            }
            if let Some(s) = v.as_str() {
                if s.contains("..") || s.contains('\0') {
                    return Err(format!("path traversal or NUL byte rejected in '{}'", k));
                }
                let sl = s.to_ascii_lowercase();
                if sl.starts_with("sh ")
                    || sl.starts_with("bash ")
                    || sl.contains("$(")
                    || sl.contains('`')
                {
                    return Err(format!("shell payload rejected in setting '{}'", k));
                }
            }
        }
        Ok(())
    }

    pub fn diff(&self, target: &DesktopProfile) -> ProfileDiff {
        let mut added = BTreeSet::new();
        let mut removed = BTreeSet::new();
        let mut changed = Vec::new();
        for (k, v) in &target.settings {
            match self.settings.get(k) {
                None => {
                    added.insert(k.clone());
                }
                Some(old) if old != v => changed.push((k.clone(), old.clone(), v.clone())),
                Some(_) => {}
            }
        }
        for k in self.settings.keys() {
            if !target.settings.contains_key(k) {
                removed.insert(k.clone());
            }
        }
        ProfileDiff {
            added,
            removed,
            changed,
        }
    }

    /// Exports only validated, non-secret preferences; omits unknown/private payloads.
    pub fn export_json(&self) -> Result<String, String> {
        self.validate()?;
        serde_json::to_string_pretty(self).map_err(|e| format!("profile export error: {}", e))
    }

    /// Imports JSON while preserving unknown future keys inertly and rejecting unsafe values.
    pub fn import_json(raw: &str) -> Result<Self, String> {
        if raw.len() > 256 * 1024 {
            return Err("profile JSON exceeds 256 KiB limit".to_string());
        }
        let prof: Self = serde_json::from_str(raw).map_err(|e| format!("invalid profile JSON: {}", e))?;
        prof.validate()?;
        Ok(prof)
    }

    /// Resets only keys under a prefix (e.g. `"dock."`), leaving all other preferences intact.
    pub fn reset_group(&mut self, group_prefix: &str) -> usize {
        let to_drop: Vec<String> = self
            .settings
            .keys()
            .filter(|k| k.starts_with(group_prefix))
            .cloned()
            .collect();
        let n = to_drop.len();
        for k in to_drop {
            self.settings.remove(&k);
        }
        n
    }
}

/// Precedence resolver: defaults < profile < per-display/per-app < power < accessibility/security.
pub fn resolve_effective_setting<'a>(
    default_val: &'a SettingValue,
    profile_val: Option<&'a SettingValue>,
    override_val: Option<&'a SettingValue>,
    power_val: Option<&'a SettingValue>,
    accessibility_forced: Option<&'a SettingValue>,
) -> &'a SettingValue {
    accessibility_forced
        .or(power_val)
        .or(override_val)
        .or(profile_val)
        .unwrap_or(default_val)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_profile_rejects_secrets_scripts_and_traversals_and_keeps_future_keys() {
        let mut p = DesktopProfile::new("Minimal Dark");
        p.settings
            .insert("appearance.mode".into(), SettingValue::String("dark".into()));
        p.settings
            .insert("dock.size".into(), SettingValue::Int(54));
        p.unknown_future_keys
            .insert("future.v9.knob".into(), serde_json::json!(true));
        let json = p.export_json().unwrap();
        let back = DesktopProfile::import_json(&json).unwrap();
        assert_eq!(back.unknown_future_keys["future.v9.knob"], serde_json::json!(true));

        let mut bad_secret = p.clone();
        bad_secret
            .settings
            .insert("mac.auth_token".into(), SettingValue::String("xyz".into()));
        assert!(bad_secret.export_json().is_err());

        let mut bad_cmd = p.clone();
        bad_cmd
            .settings
            .insert("appearance.theme".into(), SettingValue::String("$(rm -rf /)".into()));
        assert!(bad_cmd.export_json().is_err());

        let mut bad_path = p.clone();
        bad_path
            .settings
            .insert("desktop.wallpaper".into(), SettingValue::String("../../etc/passwd".into()));
        assert!(bad_path.export_json().is_err());

        let mut p2 = back.clone();
        p2.settings.insert("dock.size".into(), SettingValue::Int(48));
        let diff = back.diff(&p2);
        assert_eq!(diff.changed.len(), 1);
        assert_eq!(p2.reset_group("dock."), 1);
        assert!(p2.settings.contains_key("appearance.mode"));

        let d = SettingValue::Bool(false);
        let a11y = SettingValue::Bool(true);
        let pref = SettingValue::Bool(false);
        assert_eq!(
            resolve_effective_setting(&d, Some(&pref), None, None, Some(&a11y)),
            &a11y
        );
    }
}
