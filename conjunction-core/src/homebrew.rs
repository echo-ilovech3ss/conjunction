use serde::{Deserialize, Serialize};
use std::path::{Path, PathBuf};

pub const DEFAULT_LINUXBREW_PREFIX: &str = "/home/linuxbrew/.linuxbrew";

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct HomebrewProbe {
    pub installed: bool,
    pub prefix: Option<PathBuf>,
    pub brew_binary: Option<PathBuf>,
    pub owner_uid: Option<u32>,
    pub owned_by_current_user: bool,
    pub safe_to_use: bool,
    pub isolated_container_recommended: bool,
    pub reason: String,
}

/// Non-mutating Homebrew-on-Linux ownership and prefix probe (C06 / S6).
/// Never runs brew as root and never silently shares a writable prefix across users.
pub fn probe_homebrew(current_uid: u32) -> HomebrewProbe {
    if current_uid == 0 {
        return HomebrewProbe {
            installed: false,
            prefix: None,
            brew_binary: None,
            owner_uid: Some(0),
            owned_by_current_user: false,
            safe_to_use: false,
            isolated_container_recommended: true,
            reason: "Refusing to run Homebrew as root; run as a regular user or inside a toolbox container".to_string(),
        };
    }

    let candidates = [
        std::env::var_os("HOMEBREW_PREFIX").map(PathBuf::from),
        Some(PathBuf::from(DEFAULT_LINUXBREW_PREFIX)),
        Some(crate::get_user_home().join(".linuxbrew")),
    ];

    for maybe_prefix in candidates.into_iter().flatten() {
        let bin = maybe_prefix.join("bin/brew");
        if bin.is_file() {
            #[cfg(unix)]
            let owner_uid = {
                use std::os::unix::fs::MetadataExt;
                std::fs::metadata(&maybe_prefix).ok().map(|m| m.uid())
            };
            #[cfg(not(unix))]
            let owner_uid = Some(current_uid);

            let owned_by_current = owner_uid == Some(current_uid);
            return HomebrewProbe {
                installed: true,
                prefix: Some(maybe_prefix),
                brew_binary: Some(bin),
                owner_uid,
                owned_by_current_user: owned_by_current,
                safe_to_use: owned_by_current,
                isolated_container_recommended: !owned_by_current,
                reason: if owned_by_current {
                    "Homebrew prefix is installed and owned by current user".to_string()
                } else {
                    "Homebrew prefix is owned by another user; refusing shared writable prefix (use an isolated toolbox container instead)".to_string()
                },
            };
        }
    }

    HomebrewProbe {
        installed: false,
        prefix: None,
        brew_binary: None,
        owner_uid: None,
        owned_by_current_user: false,
        safe_to_use: false,
        isolated_container_recommended: false,
        reason: "Homebrew is not installed; offer reviewed user setup or an isolated developer container".to_string(),
    }
}

/// Validates a Homebrew formula ID and rejects option injection or unsafe characters.
pub fn validate_formula_id(formula: &str) -> Result<(), String> {
    if formula.is_empty() || formula.len() > 128 {
        return Err("invalid formula name length".to_string());
    }
    if formula.starts_with('-') {
        return Err(format!("refusing option-like formula argument: {}", formula));
    }
    if !formula
        .chars()
        .all(|c| c.is_ascii_alphanumeric() || matches!(c, '@' | '.' | '_' | '-' | '+' | '/'))
    {
        return Err(format!("unsafe characters in formula identifier: {}", formula));
    }
    if formula.contains("..") || formula.starts_with('/') || formula.ends_with('/') {
        return Err(format!("path-like formula identifier rejected: {}", formula));
    }
    Ok(())
}

/// Builds safe argument arrays for `brew` commands — never pipes scripts or invokes a shell.
pub fn build_brew_args(action: &str, formula: &str, is_cask: bool) -> Result<Vec<String>, String> {
    if is_cask {
        return Err("macOS-only Homebrew casks cannot be installed on Linux".to_string());
    }
    validate_formula_id(formula)?;
    match action {
        "install" => Ok(vec![
            "install".to_string(),
            "--formula".to_string(),
            formula.to_string(),
        ]),
        "upgrade" => Ok(vec![
            "upgrade".to_string(),
            "--formula".to_string(),
            formula.to_string(),
        ]),
        "uninstall" => Ok(vec![
            "uninstall".to_string(),
            "--formula".to_string(),
            formula.to_string(),
        ]),
        "info" => Ok(vec![
            "info".to_string(),
            "--json=v2".to_string(),
            "--formula".to_string(),
            formula.to_string(),
        ]),
        other => Err(format!("unsupported brew action: {}", other)),
    }
}

pub fn check_prefix_persistence(prefix: &Path) -> bool {
    let s = prefix.to_string_lossy();
    s.starts_with("/home/") || s.starts_with("/var/home/")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_homebrew_guards_root_option_injection_and_mac_casks() {
        assert!(!probe_homebrew(0).safe_to_use);
        assert!(validate_formula_id("--HEAD").is_err());
        assert!(validate_formula_id("-f").is_err());
        assert!(validate_formula_id("../evil").is_err());
        assert!(validate_formula_id("ripgrep").is_ok());
        assert!(validate_formula_id("python@3.13").is_ok());
        assert!(build_brew_args("install", "firefox", true).is_err());
        assert_eq!(
            build_brew_args("install", "ripgrep", false).unwrap(),
            vec!["install", "--formula", "ripgrep"]
        );
        assert!(check_prefix_persistence(Path::new("/home/linuxbrew/.linuxbrew")));
        assert!(check_prefix_persistence(Path::new("/var/home/linuxbrew/.linuxbrew")));
        assert!(!check_prefix_persistence(Path::new("/usr/local")));
    }
}
