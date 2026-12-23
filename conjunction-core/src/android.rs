use serde::{Deserialize, Serialize};
use std::collections::BTreeSet;
use std::fs::{self, File};
use std::io::{Read, Seek, SeekFrom};
use std::path::Path;

/// Non-mutating Waydroid host readiness report (A01 / S8).
/// Never disables SELinux, never mutates /dev permissions, never starts Android at boot.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct AndroidReadinessReport {
    pub eligible: bool,
    pub host_arch: String,
    pub kernel_release: String,
    pub waydroid_installed: bool,
    pub wayland_session: bool,
    pub binder_present: bool,
    pub memfd_supported: bool,
    pub selinux_enforcing: Option<bool>,
    pub gpu_render_node: bool,
    pub software_rendering_only: bool,
    pub boot_autostart_enabled: bool,
    pub blocking_reasons: Vec<String>,
    pub warnings: Vec<String>,
}

pub fn probe_android_readiness() -> AndroidReadinessReport {
    let host_arch = crate::bundle::host_arch().to_string();
    let kernel_release = fs::read_to_string("/proc/sys/kernel/osrelease")
        .map(|s| s.trim().to_string())
        .unwrap_or_else(|_| "unknown".to_string());
    let waydroid_installed = crate::desktop_entry::is_executable_available("waydroid");
    let wayland_session = std::env::var_os("WAYLAND_DISPLAY").is_some_and(|v| !v.is_empty());

    let binder_present = Path::new("/dev/binder").exists()
        || Path::new("/dev/binderfs/binder").exists()
        || fs::read_to_string("/proc/filesystems")
            .is_ok_and(|s| s.contains("binder"));

    let memfd_supported = cfg!(target_os = "linux");

    let selinux_enforcing = fs::read_to_string("/sys/fs/selinux/enforce")
        .ok()
        .and_then(|s| match s.trim() {
            "1" => Some(true),
            "0" => Some(false),
            _ => None,
        });

    let gpu_render_node = fs::read_dir("/dev/dri")
        .ok()
        .is_some_and(|rd| {
            rd.flatten()
                .any(|e| e.file_name().to_string_lossy().starts_with("renderD"))
        });

    let software_rendering_only = !gpu_render_node;
    let boot_autostart_enabled =
        Path::new("/etc/systemd/system/multi-user.target.wants/waydroid-container.service")
            .exists();

    let mut blocking_reasons = Vec::new();
    let mut warnings = Vec::new();

    if !cfg!(target_os = "linux") {
        blocking_reasons.push("Waydroid requires a Linux kernel".to_string());
    }
    if !waydroid_installed {
        blocking_reasons.push("Waydroid runtime is not installed yet (first-use setup required)".to_string());
    }
    if !binder_present {
        blocking_reasons.push("Kernel binder/binderfs interface is unavailable".to_string());
    }
    if !wayland_session {
        blocking_reasons.push("An active Wayland session is required for Android windows".to_string());
    }
    if software_rendering_only {
        warnings.push("No DRM render node found; software rendering requires explicit opt-in and uses significantly more battery".to_string());
    }
    if boot_autostart_enabled {
        warnings.push("waydroid-container.service is enabled at boot; disable autostart to meet zero-idle-runtime policy".to_string());
    }

    AndroidReadinessReport {
        eligible: blocking_reasons.is_empty(),
        host_arch,
        kernel_release,
        waydroid_installed,
        wayland_session,
        binder_present,
        memfd_supported,
        selinux_enforcing,
        gpu_render_node,
        software_rendering_only,
        boot_autostart_enabled,
        blocking_reasons,
        warnings,
    }
}

/// Pure-Rust APK metadata extracted by inspecting the ZIP central directory WITHOUT executing anything.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ApkInspection {
    pub valid_zip: bool,
    pub has_manifest: bool,
    pub has_dex: bool,
    pub has_v2_or_v1_sig_artifact: bool,
    pub entry_count: usize,
    pub abis: Vec<String>,
    pub compatible_with_host: bool,
    pub abi_mismatch_reason: Option<String>,
    pub is_split_candidate: bool,
    pub play_services_hint: bool,
    pub sha256: String,
}

const EOCD_SIG: u32 = 0x06054b50;
const CDH_SIG: u32 = 0x02014b50;
const MAX_APK_ENTRIES: usize = 50_000;

/// Safely inspects an APK archive (ZIP central directory scan, bounded entries, zero execution).
pub fn inspect_apk_file(path: &Path, host_arch: &str) -> Result<ApkInspection, String> {
    let mut f = File::open(path).map_err(|e| format!("cannot open APK {}: {}", path.display(), e))?;
    let file_len = f.metadata().map_err(|e| e.to_string())?.len();
    if file_len < 22 {
        return Err("file is too small to be a valid APK/ZIP archive".to_string());
    }

    let tail_len = file_len.min(65_557) as usize;
    f.seek(SeekFrom::End(-(tail_len as i64)))
        .map_err(|e| e.to_string())?;
    let mut tail = vec![0u8; tail_len];
    f.read_exact(&mut tail).map_err(|e| e.to_string())?;

    let mut eocd_off = None;
    for i in (0..=tail.len().saturating_sub(22)).rev() {
        let sig = u32::from_le_bytes([tail[i], tail[i + 1], tail[i + 2], tail[i + 3]]);
        if sig == EOCD_SIG {
            eocd_off = Some(i);
            break;
        }
    }
    let eocd_pos = eocd_off.ok_or_else(|| "missing ZIP End-of-Central-Directory record".to_string())?;
    let total_entries = u16::from_le_bytes([tail[eocd_pos + 10], tail[eocd_pos + 11]]) as usize;
    if total_entries > MAX_APK_ENTRIES {
        return Err(format!(
            "APK entry count {} exceeds safety limit {}",
            total_entries, MAX_APK_ENTRIES
        ));
    }
    let cd_size = u32::from_le_bytes([
        tail[eocd_pos + 12],
        tail[eocd_pos + 13],
        tail[eocd_pos + 14],
        tail[eocd_pos + 15],
    ]) as u64;
    let cd_offset = u32::from_le_bytes([
        tail[eocd_pos + 16],
        tail[eocd_pos + 17],
        tail[eocd_pos + 18],
        tail[eocd_pos + 19],
    ]) as u64;

    if cd_offset.saturating_add(cd_size) > file_len || cd_size > 16 * 1024 * 1024 {
        return Err("APK central directory bounds are invalid".to_string());
    }

    f.seek(SeekFrom::Start(cd_offset)).map_err(|e| e.to_string())?;
    let mut cd = vec![0u8; cd_size as usize];
    f.read_exact(&mut cd).map_err(|e| e.to_string())?;

    let mut pos = 0usize;
    let mut has_manifest = false;
    let mut has_dex = false;
    let mut has_sig = false;
    let mut abis = BTreeSet::new();
    let mut play_services_hint = false;
    let mut parsed_entries = 0usize;

    while pos + 46 <= cd.len() && parsed_entries < total_entries {
        let sig = u32::from_le_bytes([cd[pos], cd[pos + 1], cd[pos + 2], cd[pos + 3]]);
        if sig != CDH_SIG {
            break;
        }
        let name_len = u16::from_le_bytes([cd[pos + 28], cd[pos + 29]]) as usize;
        let extra_len = u16::from_le_bytes([cd[pos + 30], cd[pos + 31]]) as usize;
        let comment_len = u16::from_le_bytes([cd[pos + 32], cd[pos + 33]]) as usize;
        let name_start = pos + 46;
        let name_end = name_start + name_len;
        if name_end > cd.len() {
            return Err("truncated APK entry filename".to_string());
        }
        let name = String::from_utf8_lossy(&cd[name_start..name_end]);
        if name.contains("..") || name.starts_with('/') {
            return Err(format!("unsafe path inside APK: {}", name));
        }
        if name == "AndroidManifest.xml" {
            has_manifest = true;
        } else if name.ends_with(".dex") && !name.contains('/') {
            has_dex = true;
        } else if name.starts_with("META-INF/")
            && (name.ends_with(".RSA") || name.ends_with(".DSA") || name.ends_with(".EC"))
        {
            has_sig = true;
        } else if let Some(rest) = name.strip_prefix("lib/") {
            if let Some(abi) = rest.split('/').next() {
                if !abi.is_empty() {
                    abis.insert(abi.to_string());
                }
            }
        }
        if name.contains("com/google/android/gms") || name.contains("play-services") {
            play_services_hint = true;
        }
        parsed_entries += 1;
        pos = name_end + extra_len + comment_len;
    }

    let abi_list: Vec<String> = abis.into_iter().collect();
    let (compatible_with_host, abi_mismatch_reason) = check_apk_abi_compat(&abi_list, host_arch);
    let is_split_candidate = has_manifest && !has_dex && !abi_list.is_empty();
    let sha256 = crate::security::sha256_file(path).map_err(|e| e.to_string())?;

    Ok(ApkInspection {
        valid_zip: true,
        has_manifest,
        has_dex,
        has_v2_or_v1_sig_artifact: has_sig,
        entry_count: parsed_entries,
        abis: abi_list,
        compatible_with_host,
        abi_mismatch_reason,
        is_split_candidate,
        play_services_hint,
        sha256,
    })
}

/// Pure ABI compatibility gate (never assumes ARM-only native code runs on x86_64 without bridge).
pub fn check_apk_abi_compat(abis: &[String], host_arch: &str) -> (bool, Option<String>) {
    if abis.is_empty() {
        return (true, None);
    }
    let allowed: &[&str] = match host_arch {
        "x86_64" | "amd64" => &["x86_64", "x86"],
        "aarch64" | "arm64" => &["arm64-v8a", "armeabi-v7a"],
        _ => &[],
    };
    if abis.iter().any(|a| allowed.contains(&a.as_str())) {
        (true, None)
    } else {
        (
            false,
            Some(format!(
                "APK only ships native libraries for [{}] which does not match host CPU '{}'",
                abis.join(", "),
                host_arch
            )),
        )
    }
}

/// Verifies that an upgrade APK preserves the installed signing certificate fingerprint.
pub fn verify_signer_continuity(
    installed_signer_sha256: Option<&str>,
    candidate_signer_sha256: &str,
) -> Result<(), &'static str> {
    if let Some(prev) = installed_signer_sha256 {
        if prev != candidate_signer_sha256 {
            return Err("APK signing certificate changed; refusing unsafe upgrade");
        }
    }
    Ok(())
}

/// Minimal F-Droid v2/v1 JSON package record (A03 / S5).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct FDroidPackageRecord {
    pub package_name: String,
    pub name: String,
    pub summary: String,
    pub license: String,
    pub version_name: String,
    pub version_code: u64,
    pub signer_sha256: String,
    pub apk_sha256: String,
    pub size_bytes: u64,
    #[serde(default)]
    pub abis: Vec<String>,
}

/// Android image provisioning state machine (A02 — rollback safe, never starts on boot).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum ProvisionState {
    Unprovisioned,
    Downloading,
    Verifying,
    Ready,
    RollbackAvailable,
    Failed,
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;

    fn build_minimal_zip(entries: &[&str]) -> Vec<u8> {
        let mut data = Vec::new();
        let mut cd = Vec::new();
        for name in entries {
            let lfh_off = data.len() as u32;
            let nb = name.as_bytes();
            // Local file header
            data.extend_from_slice(&0x04034b50u32.to_le_bytes());
            data.extend_from_slice(&20u16.to_le_bytes());
            data.extend_from_slice(&0u16.to_le_bytes());
            data.extend_from_slice(&0u16.to_le_bytes());
            data.extend_from_slice(&0u16.to_le_bytes());
            data.extend_from_slice(&0u16.to_le_bytes());
            data.extend_from_slice(&0u32.to_le_bytes());
            data.extend_from_slice(&0u32.to_le_bytes());
            data.extend_from_slice(&0u32.to_le_bytes());
            data.extend_from_slice(&(nb.len() as u16).to_le_bytes());
            data.extend_from_slice(&0u16.to_le_bytes());
            data.extend_from_slice(nb);
            // Central directory header
            cd.extend_from_slice(&CDH_SIG.to_le_bytes());
            cd.extend_from_slice(&20u16.to_le_bytes());
            cd.extend_from_slice(&20u16.to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes());
            cd.extend_from_slice(&0u32.to_le_bytes());
            cd.extend_from_slice(&0u32.to_le_bytes());
            cd.extend_from_slice(&0u32.to_le_bytes());
            cd.extend_from_slice(&(nb.len() as u16).to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes());
            cd.extend_from_slice(&0u32.to_le_bytes());
            cd.extend_from_slice(&lfh_off.to_le_bytes());
            cd.extend_from_slice(nb);
        }
        let cd_off = data.len() as u32;
        data.extend_from_slice(&cd);
        data.extend_from_slice(&EOCD_SIG.to_le_bytes());
        data.extend_from_slice(&0u16.to_le_bytes());
        data.extend_from_slice(&0u16.to_le_bytes());
        data.extend_from_slice(&(entries.len() as u16).to_le_bytes());
        data.extend_from_slice(&(entries.len() as u16).to_le_bytes());
        data.extend_from_slice(&(cd.len() as u32).to_le_bytes());
        data.extend_from_slice(&cd_off.to_le_bytes());
        data.extend_from_slice(&0u16.to_le_bytes());
        data
    }

    #[test]
    fn test_apk_inspection_detects_abi_mismatch_and_traversal() {
        let dir = std::env::temp_dir().join(format!(
            "conj_apk_test_{}",
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        fs::create_dir_all(&dir).unwrap();
        let arm_apk = dir.join("arm.apk");
        let bytes = build_minimal_zip(&[
            "AndroidManifest.xml",
            "classes.dex",
            "META-INF/CERT.RSA",
            "lib/arm64-v8a/libapp.so",
        ]);
        File::create(&arm_apk).unwrap().write_all(&bytes).unwrap();

        let on_x86 = inspect_apk_file(&arm_apk, "x86_64").unwrap();
        assert!(on_x86.has_manifest && on_x86.has_dex && on_x86.has_v2_or_v1_sig_artifact);
        assert!(!on_x86.compatible_with_host);
        assert!(on_x86.abi_mismatch_reason.is_some());

        let on_arm = inspect_apk_file(&arm_apk, "aarch64").unwrap();
        assert!(on_arm.compatible_with_host);

        let evil = dir.join("evil.apk");
        let bad = build_minimal_zip(&["AndroidManifest.xml", "../escape.so"]);
        File::create(&evil).unwrap().write_all(&bad).unwrap();
        assert!(inspect_apk_file(&evil, "x86_64").is_err());

        assert!(verify_signer_continuity(Some("aaa"), "bbb").is_err());
        assert!(verify_signer_continuity(Some("aaa"), "aaa").is_ok());

        let _ = fs::remove_dir_all(&dir);
    }
}
