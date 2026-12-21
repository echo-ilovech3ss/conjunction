use serde::{Deserialize, Serialize};
use std::collections::BTreeSet;
use std::fs::File;
use std::io::{Read, Seek, SeekFrom};
use std::path::Path;

/// Classifies disk images and application bundles so Apple `.dmg` / `.app` NEVER enter
/// Conjunction's Linux `.cdmg` parser or Linux ELF launcher (S3 / S9 / I05 / M04).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum ImageOrBundleKind {
    ConjunctionCdmg,
    AppleUdifDmg,
    ConjunctionLinuxApp,
    AppleMacApp,
    AmbiguousFolder,
    UnknownFile,
}

/// Checks if a file carries the Apple UDIF `koly` trailer (last 512 bytes start with `b"koly"`).
pub fn is_apple_udif_dmg(path: &Path) -> bool {
    let Ok(mut f) = File::open(path) else {
        return false;
    };
    let Ok(meta) = f.metadata() else {
        return false;
    };
    if meta.len() < 512 {
        return false;
    }
    if f.seek(SeekFrom::End(-512)).is_err() {
        return false;
    }
    let mut magic = [0u8; 4];
    if f.read_exact(&mut magic).is_err() {
        return false;
    }
    &magic == b"koly"
}

/// Distinguishes a Conjunction Linux `.app` (`Contents/Info.toml`) from an Apple macOS `.app`
/// (`Contents/Info.plist`), refusing to execute Apple bundles locally as Linux apps.
pub fn classify_app_path(path: &Path) -> ImageOrBundleKind {
    if path.is_file() {
        let ext = path
            .extension()
            .and_then(|e| e.to_str())
            .map(|s| s.to_ascii_lowercase());
        if ext.as_deref() == Some("cdmg") && !is_apple_udif_dmg(path) {
            return ImageOrBundleKind::ConjunctionCdmg;
        }
        if is_apple_udif_dmg(path) || ext.as_deref() == Some("dmg") {
            return ImageOrBundleKind::AppleUdifDmg;
        }
        return ImageOrBundleKind::UnknownFile;
    }
    if path.is_dir() {
        let has_conj = path.join("Contents/Info.toml").is_file();
        let has_apple = path.join("Contents/Info.plist").is_file();
        if has_conj && !has_apple {
            return ImageOrBundleKind::ConjunctionLinuxApp;
        }
        if has_apple && !has_conj {
            return ImageOrBundleKind::AppleMacApp;
        }
        return ImageOrBundleKind::AmbiguousFolder;
    }
    ImageOrBundleKind::UnknownFile
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct MachOInspection {
    pub is_macho: bool,
    pub is_universal_fat: bool,
    pub arch: Option<String>,
    pub kernel_extension_hint: bool,
}

/// Reads the first 8 bytes of a binary to detect Mach-O / Fat Universal headers (read-only).
pub fn inspect_macho_header(path: &Path) -> MachOInspection {
    let ext = path
        .extension()
        .and_then(|e| e.to_str())
        .map(|s| s.to_ascii_lowercase());
    let kernel_extension_hint = matches!(ext.as_deref(), Some("kext") | Some("dext"));

    let Ok(mut f) = File::open(path) else {
        return MachOInspection {
            is_macho: false,
            is_universal_fat: false,
            arch: None,
            kernel_extension_hint,
        };
    };
    let mut hdr = [0u8; 8];
    if f.read_exact(&mut hdr).is_err() {
        return MachOInspection {
            is_macho: false,
            is_universal_fat: false,
            arch: None,
            kernel_extension_hint,
        };
    }
    let magic_be = u32::from_be_bytes([hdr[0], hdr[1], hdr[2], hdr[3]]);
    let magic_le = u32::from_le_bytes([hdr[0], hdr[1], hdr[2], hdr[3]]);
    let cputype_le = u32::from_le_bytes([hdr[4], hdr[5], hdr[6], hdr[7]]);

    if magic_be == 0xCAFE_BABE || magic_be == 0xCAFE_BABF {
        return MachOInspection {
            is_macho: true,
            is_universal_fat: true,
            arch: Some("universal".to_string()),
            kernel_extension_hint,
        };
    }
    if magic_le == 0xFEED_FACF || magic_le == 0xFEED_FACE {
        let arch = match cputype_le {
            0x0100_000C => "arm64",
            0x0100_0007 => "x86_64",
            0x0000_0007 => "x86",
            0x0000_000C => "arm",
            _ => "unknown",
        };
        return MachOInspection {
            is_macho: true,
            is_universal_fat: false,
            arch: Some(arch.to_string()),
            kernel_extension_hint,
        };
    }
    MachOInspection {
        is_macho: false,
        is_universal_fat: false,
        arch: None,
        kernel_extension_hint,
    }
}

/// Fixed allowlist of remote operations accepted by a Mac-side companion helper (M02-M04 / S9).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum MacCompanionOp {
    HostCapabilities,
    InspectDmg { sha256: String, size_bytes: u64 },
    OpenDmgReadOnly { sha256: String, session_id: String, vm_mode: bool },
    LaunchRemoteApp { bundle_id: String, session_id: String },
    EjectDmg { session_id: String },
    ReturnFile { session_id: String, remote_name: String, expected_sha256: String },
    RevokePairing,
}

/// Pinned peer identity for an authenticated paired Mac (never stores Apple passwords).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct MacPairingRecord {
    pub pairing_id: String,
    pub display_name: String,
    pub pinned_fingerprint_sha256: String,
    pub supports_virtualization_framework: bool,
    pub expires_at_epoch_s: u64,
    pub revoked: bool,
    #[serde(default)]
    pub seen_nonces: BTreeSet<String>,
}

impl MacPairingRecord {
    /// Fail-closed authorization check for wrong peer, expired invite, replay, or revocation.
    pub fn authorize_request(
        &mut self,
        presented_fingerprint_sha256: &str,
        nonce: &str,
        now_epoch_s: u64,
    ) -> Result<(), &'static str> {
        if self.revoked {
            return Err("Mac pairing has been revoked");
        }
        if now_epoch_s > self.expires_at_epoch_s {
            return Err("Mac pairing expired; pair again on both devices");
        }
        if presented_fingerprint_sha256 != self.pinned_fingerprint_sha256 {
            return Err("Peer identity fingerprint mismatch (possible MITM or wrong Mac)");
        }
        if nonce.is_empty() || self.seen_nonces.contains(nonce) {
            return Err("Rejected missing or replayed request nonce");
        }
        self.seen_nonces.insert(nonce.to_string());
        Ok(())
    }

    pub fn revoke(&mut self) {
        self.revoked = true;
        self.seen_nonces.clear();
    }
}

/// Explicit boundary for local Apple Silicon macOS guest emulation (M01 / S9).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LocalMacGuestStatus {
    pub stock_enabled: bool,
    pub paired_mac_enabled: bool,
    pub reason: String,
    pub upstream_research_ref: String,
}

pub fn local_mac_guest_status() -> LocalMacGuestStatus {
    LocalMacGuestStatus {
        stock_enabled: false,
        paired_mac_enabled: true,
        reason: "Local Apple Silicon macOS emulation on generic Linux remains research-only in stock due to Apple macOS SLA section 2B(iii), graphics/hardware emulation gaps, and missing performance/energy validation. Use a paired eligible Mac (direct or Virtualization.framework VM) for macOS apps and DMGs.".to_string(),
        upstream_research_ref: "docs/stock/mac-feasibility.md".to_string(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;

    #[test]
    fn test_apple_dmg_never_classified_as_cdmg_and_macho_detected() {
        let dir = std::env::temp_dir().join(format!(
            "conj_mac_test_{}",
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        std::fs::create_dir_all(&dir).unwrap();

        let fake_dmg = dir.join("Installer.dmg");
        let mut buf = vec![0u8; 1024];
        buf[512..516].copy_from_slice(b"koly");
        File::create(&fake_dmg).unwrap().write_all(&buf).unwrap();
        assert_eq!(classify_app_path(&fake_dmg), ImageOrBundleKind::AppleUdifDmg);

        // Even if someone renames an Apple DMG to .cdmg, refuse to treat it as .cdmg
        let disguised = dir.join("Disguised.cdmg");
        File::create(&disguised).unwrap().write_all(&buf).unwrap();
        assert_eq!(classify_app_path(&disguised), ImageOrBundleKind::AppleUdifDmg);

        // Apple .app with Info.plist must never be treated as Conjunction Linux .app
        let mac_app = dir.join("TextEdit.app");
        std::fs::create_dir_all(mac_app.join("Contents")).unwrap();
        std::fs::write(mac_app.join("Contents/Info.plist"), "<plist/>").unwrap();
        assert_eq!(classify_app_path(&mac_app), ImageOrBundleKind::AppleMacApp);

        // Mach-O arm64 detection
        let macho = dir.join("app.bin");
        let mut mh = [0u8; 8];
        mh[0..4].copy_from_slice(&0xFEED_FACFu32.to_le_bytes());
        mh[4..8].copy_from_slice(&0x0100_000Cu32.to_le_bytes());
        File::create(&macho).unwrap().write_all(&mh).unwrap();
        let info = inspect_macho_header(&macho);
        assert!(info.is_macho && info.arch.as_deref() == Some("arm64"));

        // Pairing fail-closed checks (wrong peer, replay, expired, revoked)
        let mut pair = MacPairingRecord {
            pairing_id: "p1".into(),
            display_name: "Studio Mac".into(),
            pinned_fingerprint_sha256: "fp_good".into(),
            supports_virtualization_framework: true,
            expires_at_epoch_s: 1000,
            revoked: false,
            seen_nonces: BTreeSet::new(),
        };
        assert!(pair.authorize_request("fp_evil", "n1", 500).is_err());
        assert!(pair.authorize_request("fp_good", "n1", 500).is_ok());
        assert!(pair.authorize_request("fp_good", "n1", 500).is_err());
        assert!(pair.authorize_request("fp_good", "n2", 2000).is_err());
        pair.revoke();
        assert!(pair.authorize_request("fp_good", "n3", 500).is_err());

        let _ = std::fs::remove_dir_all(&dir);
    }
}
