use crate::bundle::{Bundle, BUNDLE_FORMAT_V2};
use crate::desktop_entry::is_executable_available;
use crate::registry::{user_applications_dir, AppRegistry};
use crate::security::sha256_bytes;
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

pub const PROVISION_MARKER_V2: &str = ".conjunction-provisioned-v2";

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct WindowsCompatCapabilities {
    pub ntsync_available: bool,
    pub wine_binary: Option<String>,
    pub wine_version: Option<String>,
    pub umu_available: bool,
    pub proton_available: bool,
    pub dxvk_dir: Option<PathBuf>,
    pub vkd3d_dir: Option<PathBuf>,
    pub vulkan_hardware_available: bool,
    pub gamemode_available: bool,
    pub mangohud_available: bool,
    pub gamescope_available: bool,
    pub winetricks_available: bool,
    pub icoutils_available: bool,
}

impl WindowsCompatCapabilities {
    pub fn probe() -> Self {
        let wine_binary = if is_executable_available("wine") {
            Some("wine".to_string())
        } else if is_executable_available("wine64") {
            Some("wine64".to_string())
        } else {
            None
        };

        let wine_version = wine_binary.as_deref().and_then(|bin| {
            Command::new(bin)
                .arg("--version")
                .output()
                .ok()
                .filter(|o| o.status.success())
                .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
        });

        let dxvk_dir = find_dxvk_dir();
        let vkd3d_dir = find_vkd3d_dir();

        Self {
            ntsync_available: Path::new("/dev/ntsync").exists(),
            wine_binary,
            wine_version,
            umu_available: is_executable_available("umu-run"),
            proton_available: is_executable_available("proton"),
            dxvk_dir,
            vkd3d_dir,
            vulkan_hardware_available: detect_hardware_vulkan(),
            gamemode_available: is_executable_available("gamemoderun"),
            mangohud_available: is_executable_available("mangohud"),
            gamescope_available: is_executable_available("gamescope"),
            winetricks_available: is_executable_available("winetricks"),
            icoutils_available: is_executable_available("wrestool") && is_executable_available("icotool"),
        }
    }

    pub fn to_json_pretty(&self) -> Result<String, String> {
        serde_json::to_string_pretty(self).map_err(|e| e.to_string())
    }
}

pub fn find_dxvk_dir() -> Option<PathBuf> {
    let candidates = [
        "/usr/lib64/wine-wow64/wine/x86_64-windows",
        "/usr/lib64/wine/x86_64-windows",
        "/usr/share/wine/dxvk",
        "/usr/lib64/wine/dxvk",
        "/usr/share/dxvk",
        "/usr/share/conjunction/dxvk",
    ];
    for c in &candidates {
        let p = Path::new(c);
        if p.join("dxvk-d3d11.dll").is_file()
            || p.join("x64/d3d11.dll").is_file()
            || p.join("x86_64-windows/d3d11.dll").is_file()
            || p.join("d3d11.dll").is_file()
        {
            return Some(p.to_path_buf());
        }
    }
    None
}

pub fn find_vkd3d_dir() -> Option<PathBuf> {
    let candidates = [
        "/usr/share/conjunction/vkd3d-proton",
        "/usr/share/vkd3d-proton",
        "/usr/share/wine/vkd3d-proton",
    ];
    for c in &candidates {
        let p = Path::new(c);
        if p.is_dir() {
            return Some(p.to_path_buf());
        }
    }
    None
}

/// Detects whether a real hardware Vulkan GPU ICD is available (not llvmpipe/lavapipe).
/// On VirGL-only VMs without Venus Vulkan passthrough, returns false so we automatically
/// keep WineD3D OpenGL active instead of crashing Direct3D apps with a broken Vulkan ICD.
pub fn detect_hardware_vulkan() -> bool {
    if std::env::var("CONJUNCTION_FORCE_VULKAN").as_deref() == Ok("1") {
        return true;
    }
    if std::env::var("CONJUNCTION_DISABLE_VULKAN").as_deref() == Ok("1") {
        return false;
    }
    if !Path::new("/dev/dri/renderD128").exists() {
        return false;
    }
    // Check kernel driver name for renderD128 — virtio_gpu without venus has no hardware Vulkan
    let driver_link = Path::new("/sys/class/drm/renderD128/device/driver");
    if let Ok(target) = fs::read_link(driver_link) {
        if let Some(drv) = target.file_name().and_then(|s| s.to_str()) {
            if drv == "virtio-pci" || drv == "virtio_gpu" || drv == "bochs-drm" || drv == "qxl" || drv == "vmwgfx" {
                // Only enable Vulkan on virtio-gpu if venus ICD exists and vulkaninfo confirms a non-CPU GPU
                if is_executable_available("vulkaninfo") {
                    if let Ok(out) = Command::new("vulkaninfo").arg("--summary").output() {
                        let s = String::from_utf8_lossy(&out.stdout);
                        if s.contains("PHYSICAL_DEVICE_TYPE_DISCRETE_GPU")
                            || s.contains("PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU")
                            || s.contains("PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU")
                        {
                            return true;
                        }
                    }
                }
                return false;
            }
        }
    }
    let icd_dir = Path::new("/usr/share/vulkan/icd.d");
    if let Ok(entries) = fs::read_dir(icd_dir) {
        for e in entries.flatten() {
            let name = e.file_name().to_string_lossy().to_ascii_lowercase();
            if name.ends_with(".json")
                && !name.contains("lvp")
                && !name.contains("swrast")
                && !name.contains("virtio")
            {
                return true;
            }
        }
    }
    false
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct WindowsAppProfile {
    #[serde(default)]
    pub isolated_prefix: bool,
    #[serde(default)]
    pub prefix_name: Option<String>,
    /// "auto" | "wine" | "umu" | "proton"
    #[serde(default)]
    pub runner: Option<String>,
    /// "win11" | "win10" | "win7"
    #[serde(default)]
    pub windows_version: Option<String>,
    /// "auto" | "on" | "off"
    #[serde(default)]
    pub dxvk: Option<String>,
    /// "auto" | "on" | "off"
    #[serde(default)]
    pub vkd3d: Option<String>,
    #[serde(default)]
    pub gamemode: bool,
    #[serde(default)]
    pub mangohud: bool,
    #[serde(default)]
    pub gamescope: Option<String>,
    #[serde(default)]
    pub wayland_driver: bool,
    #[serde(default)]
    pub virtual_desktop: Option<String>,
    #[serde(default)]
    pub dll_overrides: Option<String>,
    #[serde(default)]
    pub extra_env: BTreeMap<String, String>,
    #[serde(default)]
    pub extra_args: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, Default)]
pub struct WindowsProfilesFile {
    #[serde(default)]
    pub default_windows_version: Option<String>,
    #[serde(default)]
    pub default_wayland_driver: bool,
    #[serde(default)]
    pub profiles: BTreeMap<String, WindowsAppProfile>,
}

pub fn windows_profiles_path() -> PathBuf {
    crate::registry::user_config_dir().join("conjunction/windows-profiles.json")
}

pub fn load_windows_profiles() -> WindowsProfilesFile {
    let p = windows_profiles_path();
    let mut cfg: WindowsProfilesFile = fs::read_to_string(&p)
        .ok()
        .and_then(|raw| serde_json::from_str(&raw).ok())
        .unwrap_or_default();

    // Also inherit global toggles written by conjunction-settings WindowsCompatPage
    let ini_path = crate::registry::user_config_dir().join("conjunction/windows.ini");
    if let Ok(ini) = fs::read_to_string(&ini_path) {
        for line in ini.lines() {
            let trimmed = line.trim();
            if let Some((k, v)) = trimmed.split_once('=') {
                let k = k.trim();
                let v = v.trim();
                if k == "windowsVersion" && cfg.default_windows_version.is_none() && !v.is_empty() {
                    cfg.default_windows_version = Some(v.to_string());
                } else if k == "waylandDriver" {
                    cfg.default_wayland_driver = v.eq_ignore_ascii_case("true") || v == "1";
                }
            }
        }
    }
    cfg
}

pub fn resolve_profile_for_exe(exe_path: &Path) -> WindowsAppProfile {
    let cfg = load_windows_profiles();
    let key = exe_path
        .file_name()
        .and_then(|s| s.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    let mut prof = cfg.profiles.get(&key).cloned().unwrap_or_default();
    if prof.windows_version.is_none() {
        prof.windows_version = cfg.default_windows_version.or_else(|| Some("win11".to_string()));
    }
    if !prof.wayland_driver && cfg.default_wayland_driver {
        prof.wayland_driver = true;
    }
    prof
}

/// Reads user's current Dark/Light mode from `~/.config/conjunction/settings.ini` (default dark).
pub fn read_system_is_dark() -> bool {
    let ini = crate::registry::user_config_dir().join("conjunction/settings.ini");
    if let Ok(text) = fs::read_to_string(&ini) {
        for line in text.lines() {
            if let Some((k, v)) = line.split_once('=') {
                if k.trim() == "mode" {
                    return v.trim().eq_ignore_ascii_case("dark");
                }
            }
        }
    }
    true
}

/// Reads display scale factor from `~/.config/conjunction/settings.ini` and converts to Windows DPI LogPixels.
pub fn read_system_log_pixels() -> u32 {
    let ini = crate::registry::user_config_dir().join("conjunction/settings.ini");
    if let Ok(text) = fs::read_to_string(&ini) {
        for line in text.lines() {
            if let Some((k, v)) = line.split_once('=') {
                if k.trim() == "scale" {
                    if let Ok(sc) = v.trim().parse::<f64>() {
                        return ((96.0 * sc.clamp(1.0, 2.5)).round() as u32).clamp(96, 240);
                    }
                }
            }
        }
    }
    96
}

/// Generates a clean Wine `.reg` patch configuring Windows version, modern font substitutes,
/// ClearType RGB antialiasing, Dark/Light theme, HiDPI LogPixels, and KWin window decorations.
pub fn build_prefix_registry_patch(
    windows_version: &str,
    is_dark: bool,
    log_pixels: u32,
    wayland_driver: bool,
    virtual_desktop: Option<&str>,
) -> String {
    let light_val = if is_dark { 0 } else { 1 };
    let (prod_name, cur_ver, cur_build, major, minor) = match windows_version {
        "win7" => ("Windows 7", "6.1", "7601", 6, 1),
        "win10" => ("Windows 10 Pro", "10.0", "19045", 10, 0),
        _ => ("Windows 11 Pro", "10.0", "22631", 10, 0),
    };

    let mut reg = format!(
        "Windows Registry Editor Version 5.00\r\n\r\n\
[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows NT\\CurrentVersion]\r\n\
\"ProductName\"=\"{prod_name}\"\r\n\
\"CurrentVersion\"=\"{cur_ver}\"\r\n\
\"CurrentBuild\"=\"{cur_build}\"\r\n\
\"CurrentBuildNumber\"=\"{cur_build}\"\r\n\
\"CurrentMajorVersionNumber\"=dword:{major:08x}\r\n\
\"CurrentMinorVersionNumber\"=dword:{minor:08x}\r\n\r\n\
[HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize]\r\n\
\"AppsUseLightTheme\"=dword:{light_val:08x}\r\n\
\"SystemUsesLightTheme\"=dword:{light_val:08x}\r\n\r\n\
[HKEY_CURRENT_USER\\Control Panel\\Desktop]\r\n\
\"FontSmoothing\"=\"2\"\r\n\
\"FontSmoothingType\"=dword:00000002\r\n\
\"FontSmoothingOrientation\"=dword:00000001\r\n\
\"FontSmoothingGamma\"=dword:00000578\r\n\
\"LogPixels\"=dword:{log_pixels:08x}\r\n\r\n\
[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows NT\\CurrentVersion\\FontSubstitutes]\r\n\
\"Segoe UI\"=\"Inter\"\r\n\
\"Segoe UI Variable\"=\"Inter\"\r\n\
\"Segoe UI Semibold\"=\"Inter\"\r\n\
\"MS Shell Dlg\"=\"Inter\"\r\n\
\"MS Shell Dlg 2\"=\"Inter\"\r\n\
\"Consolas\"=\"JetBrains Mono\"\r\n\
\"Cascadia Mono\"=\"JetBrains Mono\"\r\n\
\"Calibri\"=\"Carlito\"\r\n\
\"Cambria\"=\"Caladea\"\r\n\
\"Arial\"=\"Liberation Sans\"\r\n\
\"Times New Roman\"=\"Liberation Serif\"\r\n\
\"Courier New\"=\"Liberation Mono\"\r\n\r\n\
[HKEY_CURRENT_USER\\Software\\Wine\\X11 Driver]\r\n\
\"Managed\"=\"Y\"\r\n\
\"Decorated\"=\"Y\"\r\n\r\n"
    );

    if wayland_driver {
        reg.push_str("[HKEY_CURRENT_USER\\Software\\Wine\\Drivers]\r\n\"Graphics\"=\"wayland,x11\"\r\n\r\n");
    } else {
        // Prefer X11 (XWayland) so KWin draws macOS Liquid Glass titlebars & traffic lights,
        // while keeping Wayland fallback if DISPLAY is unavailable.
        reg.push_str("[HKEY_CURRENT_USER\\Software\\Wine\\Drivers]\r\n\"Graphics\"=\"x11,wayland\"\r\n\r\n");
    }

    if let Some(res) = virtual_desktop {
        reg.push_str(&format!(
            "[HKEY_CURRENT_USER\\Software\\Wine\\Explorer]\r\n\"Desktop\"=\"Default\"\r\n\r\n\
[HKEY_CURRENT_USER\\Software\\Wine\\Explorer\\Desktops]\r\n\"Default\"=\"{res}\"\r\n\r\n"
        ));
    }

    reg
}

/// Applies the Wine registry patch and optional DXVK/VKD3D-Proton DLLs to a prefix idempotently.
pub fn ensure_prefix_provisioned(
    prefix: &Path,
    profile: &WindowsAppProfile,
    caps: &WindowsCompatCapabilities,
    force: bool,
) -> Result<bool, String> {
    fs::create_dir_all(prefix).map_err(|e| format!("failed to create prefix {}: {}", prefix.display(), e))?;
    let marker = prefix.join(PROVISION_MARKER_V2);
    if !force && marker.exists() {
        return Ok(false);
    }

    let Some(ref wine_bin) = caps.wine_binary else {
        return Err("Wine is not installed".to_string());
    };

    let win_ver = profile.windows_version.as_deref().unwrap_or("win11");
    let is_dark = read_system_is_dark();
    let log_pixels = read_system_log_pixels();
    let reg_content = build_prefix_registry_patch(
        win_ver,
        is_dark,
        log_pixels,
        profile.wayland_driver,
        profile.virtual_desktop.as_deref(),
    );

    let reg_path = prefix.join(".conjunction-init.reg");
    fs::write(&reg_path, &reg_content).map_err(|e| format!("failed to write reg patch: {}", e))?;
    // Wine's regedit treats leading '/' as command-line switches; convert to Z:\... Windows path!
    let win_reg_path = format!("Z:{}", reg_path.to_string_lossy().replace('/', "\\"));

    let mut boot_cmd = Command::new(wine_bin);
    boot_cmd
        .args(["wineboot", "--init"])
        .env("WINEPREFIX", prefix)
        .env("WINEDEBUG", "-all")
        .env("DISPLAY", std::env::var("DISPLAY").unwrap_or_default());
    if caps.ntsync_available {
        boot_cmd.env("WINE_NTSYNC", "1");
    }
    let _ = boot_cmd.status();

    let mut reg_cmd = Command::new(wine_bin);
    reg_cmd
        .args(["regedit", "/S", &win_reg_path])
        .env("WINEPREFIX", prefix)
        .env("WINEDEBUG", "-all");
    if caps.ntsync_available {
        reg_cmd.env("WINE_NTSYNC", "1");
    }
    let _ = reg_cmd.status();
    if is_executable_available("wineserver") {
        // Wait briefly for wineserver to flush registry edits on a fresh prefix,
        // without hanging indefinitely if another Windows app is already running.
        if let Ok(mut child) = Command::new("wineserver")
            .arg("-w")
            .env("WINEPREFIX", prefix)
            .spawn()
        {
            for _ in 0..25 {
                if let Ok(Some(_)) = child.try_wait() {
                    break;
                }
                std::thread::sleep(std::time::Duration::from_millis(120));
            }
            let _ = child.kill();
            let _ = child.wait();
        }
    }
    let _ = fs::remove_file(&reg_path);

    // Install DXVK & VKD3D-Proton DLLs ONLY when hardware Vulkan is available (or explicitly forced)
    let want_dxvk = match profile.dxvk.as_deref() {
        Some("on") => true,
        Some("off") => false,
        _ => caps.vulkan_hardware_available,
    };
    if want_dxvk {
        if let Some(ref dxvk_dir) = caps.dxvk_dir {
            let _ = install_dll_overlay(prefix, dxvk_dir, &["d3d8.dll", "d3d9.dll", "d3d10core.dll", "d3d11.dll", "dxgi.dll"]);
        }
    }

    let want_vkd3d = match profile.vkd3d.as_deref() {
        Some("on") => true,
        Some("off") => false,
        _ => caps.vulkan_hardware_available,
    };
    if want_vkd3d {
        if let Some(ref vkd3d_dir) = caps.vkd3d_dir {
            let _ = install_dll_overlay(prefix, vkd3d_dir, &["d3d12.dll", "d3d12core.dll"]);
        }
    }

    let _ = fs::write(
        &marker,
        format!(
            "version=2\nwindows_version={}\ndxvk={}\nvkd3d={}\n",
            win_ver, want_dxvk, want_vkd3d
        ),
    );
    Ok(true)
}

fn install_dll_overlay(prefix: &Path, src_root: &Path, dlls: &[&str]) -> std::io::Result<()> {
    let sys32 = prefix.join("drive_c/windows/system32");
    let syswow = prefix.join("drive_c/windows/syswow64");
    let x64_candidates = [
        src_root.join("x64"),
        src_root.join("x86_64-windows"),
        src_root.to_path_buf(),
    ];
    let x86_candidates = [
        src_root.join("x86"),
        src_root.join("x32"),
        src_root.join("i386-windows"),
        src_root.parent().map(|p| p.join("i386-windows")).unwrap_or_else(|| src_root.join("i386-windows")),
    ];

    let copy_one = |dir: &Path, dest_dir: &Path, dll: &str| {
        let direct = dir.join(dll);
        let prefixed = dir.join(format!("dxvk-{}", dll));
        if direct.is_file() {
            let _ = fs::copy(&direct, dest_dir.join(dll));
        } else if prefixed.is_file() {
            let _ = fs::copy(&prefixed, dest_dir.join(dll));
        }
    };

    if sys32.is_dir() {
        if let Some(src64) = x64_candidates.iter().find(|p| p.is_dir()) {
            for dll in dlls {
                copy_one(src64, &sys32, dll);
            }
        }
    }
    if syswow.is_dir() {
        if let Some(src86) = x86_candidates.iter().find(|p| p.is_dir()) {
            for dll in dlls {
                copy_one(src86, &syswow, dll);
            }
        }
    }
    Ok(())
}

/// Fast non-destructive live Dark/Light theme sync into an existing Wine prefix.
pub fn sync_wine_theme(prefix: &Path, is_dark: bool) -> Result<(), String> {
    if !prefix.join("user.reg").exists() {
        return Ok(());
    }
    let wine_bin = if is_executable_available("wine") {
        "wine"
    } else if is_executable_available("wine64") {
        "wine64"
    } else {
        return Ok(());
    };
    let light_val = if is_dark { 0 } else { 1 };
    let patch = format!(
        "Windows Registry Editor Version 5.00\r\n\r\n\
[HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize]\r\n\
\"AppsUseLightTheme\"=dword:{light_val:08x}\r\n\
\"SystemUsesLightTheme\"=dword:{light_val:08x}\r\n"
    );
    let tmp = prefix.join(".conjunction-theme.reg");
    fs::write(&tmp, patch).map_err(|e| e.to_string())?;
    let win_tmp = format!("Z:{}", tmp.to_string_lossy().replace('/', "\\"));
    let mut cmd = Command::new(wine_bin);
    cmd.args(["regedit", "/S", &win_tmp])
        .env("WINEPREFIX", prefix)
        .env("WINEDEBUG", "-all");
    if Path::new("/dev/ntsync").exists() {
        cmd.env("WINE_NTSYNC", "1");
    }
    let _ = cmd.status();
    let _ = fs::remove_file(&tmp);
    Ok(())
}

/// Parsed MS-SHLLINK (`.lnk`) target metadata.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParsedLnk {
    pub windows_target: String,
    pub working_dir: Option<String>,
    pub arguments: Option<String>,
}

/// Pure-Rust MS-SHLLINK (`.lnk`) binary parser — extracts LocalBasePath + CommonPathSuffix,
/// WorkingDir, and Arguments safely without invoking any external Windows binary.
pub fn parse_lnk_bytes(data: &[u8]) -> Option<ParsedLnk> {
    if data.len() < 0x4C {
        return None;
    }
    let header_size = u32::from_le_bytes(data[0..4].try_into().ok()?);
    if header_size != 0x4C {
        return None;
    }
    // Standard ShellLink CLSID: {00021401-0000-0000-C000-000000000046}
    const LNK_CLSID: [u8; 16] = [
        0x01, 0x14, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46,
    ];
    if data[4..20] != LNK_CLSID {
        return None;
    }
    let flags = u32::from_le_bytes(data[20..24].try_into().ok()?);
    let has_id_list = (flags & 0x01) != 0;
    let has_link_info = (flags & 0x02) != 0;
    let has_name = (flags & 0x04) != 0;
    let has_rel_path = (flags & 0x08) != 0;
    let has_work_dir = (flags & 0x10) != 0;
    let has_args = (flags & 0x20) != 0;
    let is_unicode = (flags & 0x80) != 0;

    let mut pos = 0x4Cusize;

    if has_id_list {
        if pos + 2 > data.len() {
            return None;
        }
        let id_len = u16::from_le_bytes(data[pos..pos + 2].try_into().ok()?) as usize;
        pos = pos.checked_add(2 + id_len)?;
        if pos > data.len() {
            return None;
        }
    }

    let mut local_base = String::new();
    let mut common_suffix = String::new();
    if has_link_info {
        if pos + 4 > data.len() {
            return None;
        }
        let info_size = u32::from_le_bytes(data[pos..pos + 4].try_into().ok()?) as usize;
        if info_size >= 28 && pos + info_size <= data.len() {
            let info = &data[pos..pos + info_size];
            let info_flags = u32::from_le_bytes(info[8..12].try_into().ok()?);
            let local_off = u32::from_le_bytes(info[16..20].try_into().ok()?) as usize;
            let suffix_off = u32::from_le_bytes(info[24..28].try_into().ok()?) as usize;
            if (info_flags & 0x01) != 0 && local_off < info.len() {
                local_base = read_c_string(&info[local_off..]);
            }
            if suffix_off < info.len() {
                common_suffix = read_c_string(&info[suffix_off..]);
            }
        }
        pos = pos.checked_add(info_size)?;
    }

    let read_counted = |buf: &[u8], off: &mut usize| -> Option<String> {
        if *off + 2 > buf.len() {
            return None;
        }
        let count = u16::from_le_bytes(buf[*off..*off + 2].try_into().ok()?) as usize;
        *off += 2;
        if is_unicode {
            let byte_len = count.checked_mul(2)?;
            if *off + byte_len > buf.len() {
                return None;
            }
            let u16s: Vec<u16> = buf[*off..*off + byte_len]
                .chunks_exact(2)
                .map(|c| u16::from_le_bytes([c[0], c[1]]))
                .collect();
            *off += byte_len;
            Some(String::from_utf16_lossy(&u16s))
        } else {
            if *off + count > buf.len() {
                return None;
            }
            let s = String::from_utf8_lossy(&buf[*off..*off + count]).into_owned();
            *off += count;
            Some(s)
        }
    };

    if has_name {
        let _ = read_counted(data, &mut pos);
    }
    let rel_path = if has_rel_path { read_counted(data, &mut pos) } else { None };
    let working_dir = if has_work_dir { read_counted(data, &mut pos) } else { None };
    let arguments = if has_args { read_counted(data, &mut pos) } else { None };

    let target = if !local_base.is_empty() {
        if !common_suffix.is_empty() {
            format!("{}\\{}", local_base.trim_end_matches('\\'), common_suffix.trim_start_matches('\\'))
        } else {
            local_base
        }
    } else if let Some(rel) = rel_path {
        rel
    } else {
        return None;
    };

    Some(ParsedLnk {
        windows_target: target,
        working_dir,
        arguments,
    })
}

fn read_c_string(slice: &[u8]) -> String {
    let end = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
    String::from_utf8_lossy(&slice[..end]).into_owned()
}

/// Resolves a Windows `C:\...` path inside a Wine prefix to a Unix path.
pub fn resolve_windows_path_in_prefix(win_path: &str, prefix: &Path) -> PathBuf {
    let norm = win_path.replace('\\', "/");
    if norm.len() >= 3 && norm.as_bytes()[1] == b':' {
        let drive = (norm.as_bytes()[0] as char).to_ascii_lowercase();
        let rest = norm[2..].trim_start_matches('/');
        if drive == 'c' {
            return prefix.join("drive_c").join(rest);
        }
        if drive == 'z' {
            return PathBuf::from("/").join(rest);
        }
        return prefix.join("dosdevices").join(format!("{}:", drive)).join(rest);
    }
    PathBuf::from(norm)
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct WineCrashDiagnostic {
    pub missing_component: String,
    pub recommended_runtime: String,
    pub user_message: String,
}

/// Inspects Wine stderr for common missing Windows runtime DLLs and recommends exact one-click fixes.
pub fn diagnose_wine_stderr(stderr: &str) -> Option<WineCrashDiagnostic> {
    let low = stderr.to_ascii_lowercase();
    if low.contains("vcruntime140") || low.contains("msvcp140") || low.contains("concrt140") || low.contains("api-ms-win-crt") {
        return Some(WineCrashDiagnostic {
            missing_component: "Visual C++ 2015-2022 Redistributable".to_string(),
            recommended_runtime: "vcrun2022".to_string(),
            user_message: "This Windows app requires the Microsoft Visual C++ 2022 runtime (vcrun2022). Run `conj-open --install-runtime vcrun2022` or install it in System Settings → Windows Apps.".to_string(),
        });
    }
    if low.contains("hostfxr.dll") || low.contains("mscoree.dll") || low.contains(".net desktop runtime") {
        return Some(WineCrashDiagnostic {
            missing_component: ".NET Desktop Runtime".to_string(),
            recommended_runtime: "dotnetdesktop8".to_string(),
            user_message: "This Windows app requires the .NET Desktop Runtime. Run `conj-open --install-runtime dotnetdesktop8` or install it in System Settings → Windows Apps.".to_string(),
        });
    }
    if low.contains("d3dcompiler_47") || low.contains("d3dx9_") || low.contains("xinput1_3") {
        return Some(WineCrashDiagnostic {
            missing_component: "DirectX Shader Compiler / XInput".to_string(),
            recommended_runtime: "d3dcompiler_47".to_string(),
            user_message: "This Windows app requires DirectX runtime libraries. Run `conj-open --install-runtime d3dcompiler_47`.".to_string(),
        });
    }
    if low.contains("webview2loader") {
        return Some(WineCrashDiagnostic {
            missing_component: "Microsoft Edge WebView2 Runtime".to_string(),
            recommended_runtime: "webview2".to_string(),
            user_message: "This Windows app requires WebView2 Runtime. Run `conj-open --install-runtime webview2`.".to_string(),
        });
    }
    if low.contains("mfplat.dll") || low.contains("mfreadwrite.dll") {
        return Some(WineCrashDiagnostic {
            missing_component: "Windows Media Foundation".to_string(),
            recommended_runtime: "mf".to_string(),
            user_message: "This Windows app requires Media Foundation codecs. Run `conj-open --install-runtime mf`.".to_string(),
        });
    }
    None
}

/// Installs a curated Windows runtime into the prefix using `winetricks`.
pub fn install_windows_runtime(prefix: &Path, runtime_id: &str) -> Result<(), String> {
    const ALLOWED: &[&str] = &[
        "vcrun2022",
        "vcrun2019",
        "dotnetdesktop8",
        "dotnet48",
        "d3dcompiler_47",
        "corefonts",
        "webview2",
        "mf",
        "dxvk",
        "vkd3d",
    ];
    if !ALLOWED.contains(&runtime_id) {
        return Err(format!(
            "unsupported runtime '{}'; allowed: {}",
            runtime_id,
            ALLOWED.join(", ")
        ));
    }
    if !is_executable_available("winetricks") {
        return Err("winetricks is not installed on this system".to_string());
    }
    fs::create_dir_all(prefix).map_err(|e| e.to_string())?;
    let status = Command::new("winetricks")
        .args(["-q", runtime_id])
        .env("WINEPREFIX", prefix)
        .env("WINEDEBUG", "-all")
        .status()
        .map_err(|e| format!("failed to launch winetricks: {}", e))?;
    if !status.success() {
        return Err(format!("winetricks {} exited with {}", runtime_id, status));
    }
    Ok(())
}

/// Extracts the highest-resolution PNG icon from a Windows PE executable using `wrestool` + `icotool`.
pub fn extract_pe_icon(exe_path: &Path, dest_png: &Path) -> Option<PathBuf> {
    if !is_executable_available("wrestool") || !is_executable_available("icotool") {
        return None;
    }
    let tmp_dir = std::env::temp_dir().join(format!(
        "conj-peicon-{}",
        &sha256_bytes(exe_path.to_string_lossy().as_bytes())[..12]
    ));
    let _ = fs::remove_dir_all(&tmp_dir);
    fs::create_dir_all(&tmp_dir).ok()?;
    let ico_path = tmp_dir.join("app.ico");

    let wr = Command::new("wrestool")
        .args(["-x", "-t", "14", "-o", &ico_path.to_string_lossy()])
        .arg(exe_path)
        .output()
        .ok()?;
    if !wr.status.success() || !ico_path.is_file() {
        let _ = fs::remove_dir_all(&tmp_dir);
        return None;
    }

    let ic = Command::new("icotool")
        .args(["-x", "-o", &tmp_dir.to_string_lossy()])
        .arg(&ico_path)
        .output()
        .ok()?;
    if !ic.status.success() {
        let _ = fs::remove_dir_all(&tmp_dir);
        return None;
    }

    // Pick the largest extracted PNG file (highest resolution)
    let best = fs::read_dir(&tmp_dir)
        .ok()?
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|e| e.eq_ignore_ascii_case("png")))
        .max_by_key(|p| p.metadata().map(|m| m.len()).unwrap_or(0));

    let result = if let Some(src) = best {
        if let Some(parent) = dest_png.parent() {
            let _ = fs::create_dir_all(parent);
        }
        fs::copy(&src, dest_png).ok().map(|_| dest_png.to_path_buf())
    } else {
        None
    };
    let _ = fs::remove_dir_all(&tmp_dir);
    result
}

/// Wraps a Windows `.exe` as a first-class macOS-style `.app` bundle in `~/Applications/<Name>.app`.
pub fn pack_windows_app_bundle(
    exe_path: &Path,
    display_name: Option<&str>,
    isolated: bool,
    output_dir: Option<&Path>,
) -> Result<PathBuf, String> {
    let canon_exe = exe_path
        .canonicalize()
        .map_err(|e| format!("cannot resolve '{}': {}", exe_path.display(), e))?;
    if !canon_exe.is_file() {
        return Err(format!("'{}' is not a file", canon_exe.display()));
    }
    let stem = canon_exe
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("WindowsApp");
    let name = display_name.filter(|s| !s.trim().is_empty()).unwrap_or(stem);
    let clean_id: String = name
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() || c == '-' || c == '_' { c.to_ascii_lowercase() } else { '-' })
        .collect();
    let trimmed = clean_id.trim_matches(|c| c == '-' || c == '_');
    let bundle_id = format!("win.conjunction.{}", if trimmed.is_empty() { "app" } else { trimmed });
    Bundle::validate_id(&bundle_id).map_err(|e| e.to_string())?;

    let root = output_dir
        .map(|p| p.to_path_buf())
        .unwrap_or_else(user_applications_dir);
    let app_dir = root.join(format!("{}.app", name));
    let contents = app_dir.join("Contents");
    let macos = contents.join("MacOS");
    let res = contents.join("Resources");
    let payload = contents.join("WindowsPayload");
    fs::create_dir_all(&macos).map_err(|e| e.to_string())?;
    fs::create_dir_all(&res).map_err(|e| e.to_string())?;
    fs::create_dir_all(&payload).map_err(|e| e.to_string())?;

    let exe_name = canon_exe.file_name().ok_or("invalid executable name")?;
    let bundled_exe = payload.join(exe_name);
    fs::copy(&canon_exe, &bundled_exe).map_err(|e| format!("failed to copy executable: {}", e))?;

    // Extract embedded PE icon if possible
    let icon_rel = if extract_pe_icon(&canon_exe, &res.join("icon.png")).is_some() {
        Some("Contents/Resources/icon.png".to_string())
    } else {
        None
    };

    let prefix_rel = if isolated {
        "Contents/WinePrefix"
    } else {
        "Contents/WinePrefix"
    };
    let icon_line = icon_rel
        .as_ref()
        .map(|i| format!("icon = \"{}\"\n", i))
        .unwrap_or_default();
    let info_toml = format!(
        "bundle_format = \"{BUNDLE_FORMAT_V2}\"\n\
id = \"{bundle_id}\"\n\
name = \"{name}\"\n\
version = \"1.0.0\"\n\
category = \"Windows Apps\"\n\
executable = \"Contents/WindowsPayload/{exe}\"\n\
architectures = [\"x86_64\", \"aarch64\"]\n\
runtime = \"wine\"\n\
{icon_line}\n\
[wine]\n\
prefix = \"{prefix_rel}\"\n\
target_exe = \"Contents/WindowsPayload/{exe}\"\n\
arch = \"win64\"\n\
esync = true\n\
fsync = true\n",
        exe = exe_name.to_string_lossy()
    );
    fs::write(contents.join("Info.toml"), info_toml).map_err(|e| e.to_string())?;

    let mut reg = AppRegistry::default_for_user();
    let _ = reg.reconcile();
    Ok(app_dir)
}

/// Detects Windows kernel-level blockers (ring-0 anti-cheat or `.sys` kernel drivers)
/// so Conjunction honestly reports Unavailable instead of looping or crashing silently.
pub fn detect_kernel_level_blocker(text: &str) -> Option<&'static str> {
    let lower = text.to_ascii_lowercase();
    if lower.contains("vgk.sys") || lower.contains("vanguard") {
        return Some("Requires Riot Vanguard ring-0 Windows kernel driver (unsupported in Wine/Linux userspace)");
    }
    if lower.contains("bedaisy.sys") || lower.contains("battleye_service") && lower.contains("kernel") {
        return Some("Requires BattlEye ring-0 Windows kernel driver (only games enabling Proton/Linux runtime support work)");
    }
    if lower.contains("easyanticheat_eos.sys") || lower.contains("easyanticheat.sys") {
        return Some("Requires Easy Anti-Cheat kernel driver (works only when the publisher enables Linux/Wine EAC)");
    }
    if lower.contains("faceit.sys") || lower.contains("eseadriver") || lower.contains("ricochet") {
        return Some("Requires a Windows ring-0 anti-cheat kernel driver (unsupported in Wine/Linux userspace)");
    }
    if lower.contains("ntoskrnl.exe") && lower.contains(".sys") {
        return Some("Loads a Windows kernel-mode driver (.sys); ring-0 drivers cannot run in Wine userspace");
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_registry_patch_contains_fonts_cleartype_theme_and_decorations() {
        let dark = build_prefix_registry_patch("win11", true, 144, false, None);
        assert!(dark.contains("\"ProductName\"=\"Windows 11 Pro\""));
        assert!(dark.contains("\"AppsUseLightTheme\"=dword:00000000"));
        assert!(dark.contains("\"Segoe UI\"=\"Inter\""));
        assert!(dark.contains("\"Consolas\"=\"JetBrains Mono\""));
        assert!(dark.contains("\"FontSmoothingType\"=dword:00000002"));
        assert!(dark.contains("\"LogPixels\"=dword:00000090"));
        assert!(dark.contains("\"Managed\"=\"Y\""));
        assert!(dark.contains("\"Decorated\"=\"Y\""));

        let light = build_prefix_registry_patch("win10", false, 96, true, Some("1280x720"));
        assert!(light.contains("\"AppsUseLightTheme\"=dword:00000001"));
        assert!(light.contains("\"Graphics\"=\"wayland,x11\""));
        assert!(light.contains("\"Default\"=\"1280x720\""));
        assert!(dark.contains("\"Graphics\"=\"x11,wayland\""));
    }

    #[test]
    fn test_diagnose_wine_stderr_detects_missing_runtimes() {
        let vc = diagnose_wine_stderr("err:module:import_dll Library VCRUNTIME140_1.dll not found").unwrap();
        assert_eq!(vc.recommended_runtime, "vcrun2022");

        let net = diagnose_wine_stderr("err:module:import_dll Library hostfxr.dll not found").unwrap();
        assert_eq!(net.recommended_runtime, "dotnetdesktop8");

        let dx = diagnose_wine_stderr("err:module:import_dll Library d3dcompiler_47.dll not found").unwrap();
        assert_eq!(dx.recommended_runtime, "d3dcompiler_47");

        assert!(diagnose_wine_stderr("normal output without errors").is_none());
    }

    #[test]
    fn test_parse_lnk_bytes_extracts_target_and_args() {
        // Construct a minimal valid MS-SHLLINK v1 binary with LinkInfo + Unicode WorkingDir + Arguments
        let mut buf = vec![0u8; 0x4C];
        buf[0..4].copy_from_slice(&0x4Cu32.to_le_bytes());
        buf[4..20].copy_from_slice(&[
            0x01, 0x14, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46,
        ]);
        // Flags: HasLinkInfo (0x02) | HasWorkingDir (0x10) | HasArguments (0x20) | IsUnicode (0x80)
        buf[20..24].copy_from_slice(&(0x02u32 | 0x10 | 0x20 | 0x80).to_le_bytes());

        // Build LinkInfo block
        let base_str = b"C:\\Program Files\\Demo\\demo.exe\0";
        let suffix_str = b"\0";
        let header_len = 28u32;
        let local_off = header_len;
        let suffix_off = local_off + base_str.len() as u32;
        let total_info = suffix_off + suffix_str.len() as u32;
        buf.extend_from_slice(&total_info.to_le_bytes());
        buf.extend_from_slice(&header_len.to_le_bytes());
        buf.extend_from_slice(&1u32.to_le_bytes()); // VolumeIDAndLocalBasePath
        buf.extend_from_slice(&0u32.to_le_bytes()); // VolumeIDOffset
        buf.extend_from_slice(&local_off.to_le_bytes());
        buf.extend_from_slice(&0u32.to_le_bytes()); // CommonNetworkRelativeLinkOffset
        buf.extend_from_slice(&suffix_off.to_le_bytes());
        buf.extend_from_slice(base_str);
        buf.extend_from_slice(suffix_str);

        // WorkingDir (UTF-16LE)
        let wd: Vec<u16> = "C:\\Program Files\\Demo".encode_utf16().collect();
        buf.extend_from_slice(&(wd.len() as u16).to_le_bytes());
        for ch in wd {
            buf.extend_from_slice(&ch.to_le_bytes());
        }
        // Arguments (UTF-16LE)
        let args: Vec<u16> = "--portable".encode_utf16().collect();
        buf.extend_from_slice(&(args.len() as u16).to_le_bytes());
        for ch in args {
            buf.extend_from_slice(&ch.to_le_bytes());
        }

        let parsed = parse_lnk_bytes(&buf).expect("should parse valid .lnk");
        assert_eq!(parsed.windows_target, "C:\\Program Files\\Demo\\demo.exe");
        assert_eq!(parsed.working_dir.as_deref(), Some("C:\\Program Files\\Demo"));
        assert_eq!(parsed.arguments.as_deref(), Some("--portable"));

        let resolved = resolve_windows_path_in_prefix(&parsed.windows_target, Path::new("/tmp/pfx"));
        assert_eq!(resolved, PathBuf::from("/tmp/pfx/drive_c/Program Files/Demo/demo.exe"));
    }

    #[test]
    fn test_detect_kernel_level_blocker() {
        assert!(detect_kernel_level_blocker("failed to load vgk.sys").is_some());
        assert!(detect_kernel_level_blocker("ntoskrnl.exe missing for foo.sys").is_some());
        assert!(detect_kernel_level_blocker("notepad.exe started fine").is_none());
    }
}
