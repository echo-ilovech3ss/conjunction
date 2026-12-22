use crate::bundle::{Bundle, BundleError, RuntimeKind};
use crate::desktop_entry::is_executable_available;
use crate::registry::LaunchResult;
use crate::security::{get_quarantine, sha256_bytes, MANIFEST_SHA256_REL};
use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

#[derive(Debug, Clone)]
pub struct LaunchPlan {
    pub program: PathBuf,
    pub args: Vec<String>,
    pub env: BTreeMap<String, String>,
    pub current_dir: Option<PathBuf>,
}

#[derive(Debug)]
pub enum LaunchError {
    Bundle(BundleError),
    Quarantined { path: PathBuf, origin: Option<String> },
    RuntimeMissing(String),
    Io(String),
}

impl std::fmt::Display for LaunchError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            LaunchError::Bundle(e) => write!(f, "{}", e),
            LaunchError::Quarantined { path, origin } => match origin {
                Some(url) => write!(
                    f,
                    "bundle '{}' is quarantined (downloaded from {}); pass --allow-quarantined or clear quarantine first",
                    path.display(),
                    url
                ),
                None => write!(
                    f,
                    "bundle '{}' is quarantined; pass --allow-quarantined or clear quarantine first",
                    path.display()
                ),
            },
            LaunchError::RuntimeMissing(msg) => write!(f, "{}", msg),
            LaunchError::Io(msg) => write!(f, "I/O error: {}", msg),
        }
    }
}

impl std::error::Error for LaunchError {}

impl From<BundleError> for LaunchError {
    fn from(e: BundleError) -> Self {
        LaunchError::Bundle(e)
    }
}

impl From<std::io::Error> for LaunchError {
    fn from(e: std::io::Error) -> Self {
        LaunchError::Io(e.to_string())
    }
}

pub fn build_bundle_launch_plan(
    bundle: &Bundle,
    user_args: &[String],
    allow_quarantined: bool,
) -> Result<LaunchPlan, LaunchError> {
    if !allow_quarantined {
        if let Ok(q) = get_quarantine(bundle.path()) {
            if q.is_quarantined() {
                return Err(LaunchError::Quarantined {
                    path: bundle.path().to_path_buf(),
                    origin: q.origin_url,
                });
            }
        }
    }

    bundle.validate()?;
    let runtime = bundle.runtime_kind()?;
    let canon_bundle = bundle
        .path()
        .canonicalize()
        .unwrap_or_else(|_| bundle.path().to_path_buf());

    let mut env = BTreeMap::new();
    env.insert(
        "CONJUNCTION_BUNDLE_PATH".to_string(),
        canon_bundle.to_string_lossy().into_owned(),
    );
    env.insert(
        "CONJUNCTION_BUNDLE_ID".to_string(),
        bundle.manifest().id.clone(),
    );
    env.insert(
        "CONJUNCTION_RUNTIME".to_string(),
        runtime.as_str().to_string(),
    );

    let res_dir = canon_bundle.join("Contents/Resources");
    if res_dir.is_dir() {
        env.insert(
            "CONJUNCTION_RESOURCES_PATH".to_string(),
            res_dir.to_string_lossy().into_owned(),
        );
        let share_dir = res_dir.join("share");
        if share_dir.is_dir() {
            let existing = std::env::var("XDG_DATA_DIRS").unwrap_or_else(|_| "/usr/local/share:/usr/share".to_string());
            env.insert(
                "XDG_DATA_DIRS".to_string(),
                format!("{}:{}", share_dir.display(), existing),
            );
        }
    }

    // Inject Contents/Frameworks (and Contents/Libraries) into LD_LIBRARY_PATH
    let fw_dirs = bundle.frameworks_dirs()?;
    if !fw_dirs.is_empty() {
        let mut fw_parts: Vec<String> = fw_dirs
            .iter()
            .map(|d| d.to_string_lossy().into_owned())
            .collect();
        if let Ok(existing_ld) = std::env::var("LD_LIBRARY_PATH") {
            if !existing_ld.is_empty() {
                fw_parts.push(existing_ld);
            }
        }
        let joined = fw_parts.join(":");
        env.insert("LD_LIBRARY_PATH".to_string(), joined.clone());
        #[cfg(target_os = "macos")]
        env.insert("DYLD_LIBRARY_PATH".to_string(), joined);

        if let Some(first_fw) = fw_dirs.first() {
            env.insert(
                "CONJUNCTION_FRAMEWORKS_PATH".to_string(),
                first_fw.to_string_lossy().into_owned(),
            );
        }
    }

    let plugins_qt = canon_bundle.join("Contents/PlugIns/qt6");
    if plugins_qt.is_dir() {
        let existing = std::env::var("QT_PLUGIN_PATH").unwrap_or_default();
        let val = if existing.is_empty() {
            plugins_qt.to_string_lossy().into_owned()
        } else {
            format!("{}:{}", plugins_qt.display(), existing)
        };
        env.insert("QT_PLUGIN_PATH".to_string(), val);
    }

    match runtime {
        RuntimeKind::Conjunction1 | RuntimeKind::Static => {
            let exec_path = bundle.resolve_executable_for_host()?;
            Ok(LaunchPlan {
                program: exec_path,
                args: user_args.to_vec(),
                env,
                current_dir: None,
            })
        }

        RuntimeKind::AppImage => {
            let payload_path = if let Some(ref ai) = bundle.manifest().appimage {
                if let Some(ref rel) = ai.payload {
                    Bundle::validate_relative_path("appimage.payload", rel)?;
                    let p = canon_bundle.join(rel);
                    let canon_p = p.canonicalize().map_err(|_| BundleError::MissingExecutableFile(p))?;
                    if !canon_p.starts_with(&canon_bundle) {
                        return Err(BundleError::ExecutableEscapesBundle(canon_p).into());
                    }
                    canon_p
                } else {
                    bundle.resolve_executable_for_host()?
                }
            } else {
                bundle.resolve_executable_for_host()?
            };

            let allow_extract_fallback = bundle
                .manifest()
                .appimage
                .as_ref()
                .and_then(|a| a.extract_and_run_fallback)
                .unwrap_or(true);

            // If /dev/fuse is missing or inaccessible (e.g. inside containers), enable APPIMAGE_EXTRACT_AND_RUN
            if allow_extract_fallback && !fuse_device_usable() {
                env.insert("APPIMAGE_EXTRACT_AND_RUN".to_string(), "1".to_string());
            }

            Ok(LaunchPlan {
                program: payload_path,
                args: user_args.to_vec(),
                env,
                current_dir: None,
            })
        }

        RuntimeKind::Flatpak => {
            bundle.check_minimum_os()?;
            let fp = bundle.manifest().flatpak.as_ref().ok_or_else(|| {
                BundleError::InvalidSpec("missing [flatpak] section".to_string())
            })?;
            if !is_executable_available("flatpak") {
                return Err(LaunchError::RuntimeMissing(
                    "flatpak is not installed on this system".to_string(),
                ));
            }
            let mut args = vec!["run".to_string()];
            if let Some(ref scope) = fp.scope {
                if scope == "user" {
                    args.push("--user".to_string());
                } else if scope == "system" {
                    args.push("--system".to_string());
                }
            }
            args.push(fp.id.clone());
            args.extend_from_slice(user_args);
            Ok(LaunchPlan {
                program: PathBuf::from("flatpak"),
                args,
                env,
                current_dir: None,
            })
        }

        RuntimeKind::Wine => {
            bundle.check_minimum_os()?;
            let wine_spec = bundle.manifest().wine.as_ref().ok_or_else(|| {
                BundleError::InvalidSpec("missing [wine] section".to_string())
            })?;

            Bundle::validate_relative_path("wine.prefix", &wine_spec.prefix)?;
            Bundle::validate_relative_path("wine.target_exe", &wine_spec.target_exe)?;

            let raw_prefix = canon_bundle.join(&wine_spec.prefix);
            let raw_exe = canon_bundle.join(&wine_spec.target_exe);
            if !raw_exe.exists() {
                return Err(BundleError::MissingExecutableFile(raw_exe).into());
            }
            let canon_exe = raw_exe.canonicalize()?;
            if !canon_exe.starts_with(&canon_bundle) {
                return Err(BundleError::ExecutableEscapesBundle(canon_exe).into());
            }

            // Sealed or read-only bundles are never written to: their prefix is seeded into a
            // per-user state directory, like app state living outside a macOS .app.
            let sealed = canon_bundle.join(MANIFEST_SHA256_REL).exists();
            let prefix_dir = ensure_writable_wine_prefix(
                &canon_bundle,
                &raw_prefix,
                &bundle.manifest().id,
                sealed,
                &wine_state_root(),
            )?;
            let canon_exe = remap_exe_into_prefix(&canon_exe, &raw_prefix, &prefix_dir);

            let wine_arch = wine_spec.arch.as_deref().unwrap_or("win64");
            let win_caps = crate::windows::WindowsCompatCapabilities::probe();
            let win_prof = crate::windows::resolve_profile_for_exe(&canon_exe);
            let _ = crate::windows::ensure_prefix_provisioned(&prefix_dir, &win_prof, &win_caps, false);

            env.insert(
                "WINEPREFIX".to_string(),
                prefix_dir.to_string_lossy().into_owned(),
            );
            env.insert("WINEARCH".to_string(), wine_arch.to_string());
            env.insert(
                "WINEDLLOVERRIDES".to_string(),
                "winemenubuilder.exe=d".to_string(),
            );
            if win_caps.ntsync_available {
                env.insert("WINE_NTSYNC".to_string(), "1".to_string());
                env.insert("PROTON_ENABLE_NTSYNC".to_string(), "1".to_string());
            }
            env.insert(
                "WINEESYNC".to_string(),
                if wine_spec.esync.unwrap_or(true) { "1" } else { "0" }.to_string(),
            );
            env.insert(
                "WINEFSYNC".to_string(),
                if wine_spec.fsync.unwrap_or(true) { "1" } else { "0" }.to_string(),
            );
            env.insert(
                "WINEDEBUG".to_string(),
                wine_spec.wine_debug.clone().unwrap_or_else(|| "-all".to_string()),
            );
            if let Some(ref hud) = wine_spec.dxvk_hud {
                env.insert("DXVK_HUD".to_string(), hud.clone());
            }
            env.insert(
                "DXVK_STATE_CACHE_PATH".to_string(),
                prefix_dir.join("dxvk_state_cache").to_string_lossy().into_owned(),
            );

            // Proton: prefer umu-run, which sets up the Steam runtime, compatdata, DXVK and
            // vkd3d-proton itself. Raw `proton run` needs the STEAM_COMPAT_* variables set.
            let exe_arg = canon_exe.to_string_lossy().into_owned();
            let want_proton = wine_spec.use_proton.unwrap_or(false);
            let (program, mut args) = if want_proton && is_executable_available("umu-run") {
                if std::env::var_os("GAMEID").is_none() {
                    env.insert("GAMEID".to_string(), "0".to_string());
                }
                (PathBuf::from("umu-run"), vec![exe_arg])
            } else if want_proton && is_executable_available("proton") {
                for (k, v) in proton_compat_env(&prefix_dir) {
                    env.insert(k, v);
                }
                (PathBuf::from("proton"), vec!["run".to_string(), exe_arg])
            } else if let Some(wine_bin) = find_wine_binary() {
                (PathBuf::from(wine_bin), vec![exe_arg])
            } else {
                return Err(LaunchError::RuntimeMissing(
                    "neither wine nor proton is installed on this system".to_string(),
                ));
            };

            args.extend(wine_spec.args.clone());
            args.extend_from_slice(user_args);

            Ok(LaunchPlan {
                program,
                args,
                env,
                current_dir: canon_exe.parent().map(|p| p.to_path_buf()),
            })
        }
    }
}

/// A bare Windows file opened from the file manager (not wrapped in a `.app`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum WindowsFileKind {
    Exe,
    Msi,
    Msp,
    Batch,
    Cpl,
    Reg,
    Lnk,
}

/// Classifies a path as a Windows program, installer, script, shortcut, or registry file by
/// extension, falling back to the `MZ` DOS header for executables saved without an extension.
pub fn windows_file_kind(path: &Path) -> Option<WindowsFileKind> {
    if !path.is_file() {
        return None;
    }
    let ext = path
        .extension()
        .and_then(|e| e.to_str())
        .map(|e| e.to_ascii_lowercase());
    match ext.as_deref() {
        Some("exe") | Some("com") | Some("scr") => return Some(WindowsFileKind::Exe),
        Some("msi") => return Some(WindowsFileKind::Msi),
        Some("msp") => return Some(WindowsFileKind::Msp),
        Some("bat") | Some("cmd") => return Some(WindowsFileKind::Batch),
        Some("cpl") => return Some(WindowsFileKind::Cpl),
        Some("reg") => return Some(WindowsFileKind::Reg),
        Some("lnk") => return Some(WindowsFileKind::Lnk),
        Some(_) => return None,
        None => {}
    }
    use std::io::Read;
    let mut magic = [0u8; 2];
    let mut f = fs::File::open(path).ok()?;
    f.read_exact(&mut magic).ok()?;
    (&magic == b"MZ").then_some(WindowsFileKind::Exe)
}

/// Builds the plan for double-clicking a Windows `.exe`/`.msi`/`.lnk`/`.bat`/etc.
///
/// Uses the shared persistent prefix (`<state_root>/default`) by default (or an isolated
/// per-app prefix if configured in `~/.config/conjunction/windows-profiles.json`), automatically
/// provisioning Windows 11 version, Inter/JetBrains Mono font substitutes, ClearType, Dark/Light
/// theme, HiDPI DPI, KWin traffic-light decorations, NTSYNC, and DXVK/VKD3D-Proton when hardware
/// Vulkan is available.
pub fn build_windows_file_launch_plan(
    path: &Path,
    kind: WindowsFileKind,
    user_args: &[String],
    state_root: &Path,
) -> Result<LaunchPlan, LaunchError> {
    let profile = crate::windows::resolve_profile_for_exe(path);
    let runner = match profile.runner.as_deref() {
        Some("umu") if is_executable_available("umu-run") => WindowsRunner::Umu,
        Some("proton") if is_executable_available("proton") => WindowsRunner::Proton,
        _ => {
            if let Some(wine_bin) = find_wine_binary() {
                WindowsRunner::Wine(wine_bin)
            } else if is_executable_available("umu-run") {
                WindowsRunner::Umu
            } else {
                return Err(LaunchError::RuntimeMissing(
                    "Wine is not installed, so Windows programs can't be opened".to_string(),
                ));
            }
        }
    };
    windows_file_plan_with(path, kind, user_args, state_root, runner)
}

#[derive(Debug, Clone, Copy)]
enum WindowsRunner {
    Wine(&'static str),
    Umu,
    Proton,
}

fn windows_file_plan_with(
    path: &Path,
    kind: WindowsFileKind,
    user_args: &[String],
    state_root: &Path,
    runner: WindowsRunner,
) -> Result<LaunchPlan, LaunchError> {
    let file = path.canonicalize()?;
    let profile = crate::windows::resolve_profile_for_exe(&file);
    let caps = crate::windows::WindowsCompatCapabilities::probe();

    let prefix = if let Some(ref custom_name) = profile.prefix_name {
        state_root.join("apps").join(custom_name)
    } else if profile.isolated_prefix {
        let stem = file
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("app")
            .to_ascii_lowercase();
        state_root.join("apps").join(stem)
    } else {
        state_root.join("default")
    };
    fs::create_dir_all(&prefix)?;

    // Idempotently provision prefix on first run (skip during unit tests with fake runners if wine absent)
    if matches!(runner, WindowsRunner::Wine(_)) && caps.wine_binary.is_some()
        && std::env::var("CONJUNCTION_SKIP_PREFIX_PROVISION").as_deref() != Ok("1")
    {
        let _ = crate::windows::ensure_prefix_provisioned(&prefix, &profile, &caps, false);
    }

    let mut env = BTreeMap::new();
    env.insert("WINEPREFIX".to_string(), prefix.to_string_lossy().into_owned());
    env.insert("WINEDEBUG".to_string(), "-all".to_string());
    if caps.ntsync_available {
        env.insert("WINE_NTSYNC".to_string(), "1".to_string());
        env.insert("PROTON_ENABLE_NTSYNC".to_string(), "1".to_string());
    }
    env.insert("WINEESYNC".to_string(), "1".to_string());
    env.insert("WINEFSYNC".to_string(), "1".to_string());
    env.insert(
        "DXVK_STATE_CACHE_PATH".to_string(),
        prefix.join("dxvk_state_cache").to_string_lossy().into_owned(),
    );
    if let Some(ref overrides) = profile.dll_overrides {
        env.insert("WINEDLLOVERRIDES".to_string(), overrides.clone());
    }
    for (k, v) in &profile.extra_env {
        env.insert(k.clone(), v.clone());
    }

    let mut current_dir = file.parent().map(|p| p.to_path_buf());
    let file_arg = file.to_string_lossy().into_owned();
    let mut target = match kind {
        WindowsFileKind::Exe => vec![file_arg],
        WindowsFileKind::Msi => vec!["msiexec".to_string(), "/i".to_string(), file_arg],
        WindowsFileKind::Msp => vec!["msiexec".to_string(), "/p".to_string(), file_arg],
        WindowsFileKind::Batch => vec!["cmd".to_string(), "/c".to_string(), file_arg],
        WindowsFileKind::Cpl => vec!["control".to_string(), file_arg],
        WindowsFileKind::Reg => vec!["regedit".to_string(), file_arg],
        WindowsFileKind::Lnk => {
            if let Ok(bytes) = fs::read(&file) {
                if let Some(lnk) = crate::windows::parse_lnk_bytes(&bytes) {
                    let resolved = crate::windows::resolve_windows_path_in_prefix(&lnk.windows_target, &prefix);
                    if let Some(ref wd) = lnk.working_dir {
                        let wd_path = crate::windows::resolve_windows_path_in_prefix(wd, &prefix);
                        if wd_path.is_dir() {
                            current_dir = Some(wd_path);
                        }
                    } else if let Some(p) = resolved.parent() {
                        if p.is_dir() {
                            current_dir = Some(p.to_path_buf());
                        }
                    }
                    let mut v = vec![resolved.to_string_lossy().into_owned()];
                    if let Some(ref arg_str) = lnk.arguments {
                        for tok in arg_str.split_whitespace() {
                            v.push(tok.to_string());
                        }
                    }
                    v
                } else {
                    vec!["start".to_string(), "/unix".to_string(), file_arg]
                }
            } else {
                vec!["start".to_string(), "/unix".to_string(), file_arg]
            }
        }
    };
    target.extend(profile.extra_args.clone());
    target.extend_from_slice(user_args);

    let (mut program, mut args) = match runner {
        WindowsRunner::Wine(bin) => (PathBuf::from(bin), target),
        WindowsRunner::Umu => {
            env.insert("GAMEID".to_string(), "0".to_string());
            (PathBuf::from("umu-run"), target)
        }
        WindowsRunner::Proton => {
            for (k, v) in proton_compat_env(&prefix) {
                env.insert(k, v);
            }
            let mut a = vec!["run".to_string()];
            a.extend(target);
            (PathBuf::from("proton"), a)
        }
    };

    // Optional gaming/performance wrappers from per-app profile
    if profile.mangohud && caps.mangohud_available {
        let mut wrapped = vec![program.to_string_lossy().into_owned()];
        wrapped.extend(args);
        program = PathBuf::from("mangohud");
        args = wrapped;
    }
    if profile.gamemode && caps.gamemode_available {
        let mut wrapped = vec![program.to_string_lossy().into_owned()];
        wrapped.extend(args);
        program = PathBuf::from("gamemoderun");
        args = wrapped;
    }

    Ok(LaunchPlan {
        program,
        args,
        env,
        current_dir,
    })
}

fn find_wine_binary() -> Option<&'static str> {
    if is_executable_available("wine") {
        Some("wine")
    } else if is_executable_available("wine64") {
        Some("wine64")
    } else {
        None
    }
}

fn fuse_device_usable() -> bool {
    let p = Path::new("/dev/fuse");
    // The AppImage runtime mounts itself through this helper; without it the app never starts.
    if !p.exists() || !is_executable_available("fusermount") {
        return false;
    }
    fs::OpenOptions::new().read(true).write(true).open(p).is_ok()
}

/// Root for per-user Wine state: `$XDG_DATA_HOME/conjunction/wine` (default `~/.local/share`).
pub fn wine_state_root() -> PathBuf {
    let data_home = std::env::var_os("XDG_DATA_HOME")
        .map(PathBuf::from)
        .filter(|p| p.is_absolute())
        .unwrap_or_else(|| crate::get_user_home().join(".local/share"));
    data_home.join("conjunction/wine")
}

/// Pre-2026-12 location of shadow prefixes for read-only bundles (lived in ~/.cache, so it
/// could be wiped along with the user's saves). Migrated into the state root on first use.
fn legacy_ro_wine_dir(canon_bundle: &Path, bundle_id: &str) -> PathBuf {
    crate::get_user_home()
        .join(".cache/conjunction/ro-wine")
        .join(format!(
            "{}-{}",
            bundle_id,
            &sha256_bytes(canon_bundle.to_string_lossy().as_bytes())[..8]
        ))
}

/// Picks the WINEPREFIX for a bundle.
///
/// * Unsealed, writable bundle: the prefix inside the bundle is used in place (portable apps).
/// * Sealed (`Contents/Manifest.sha256`) or read-only bundle (e.g. a mounted `.cdmg`): the
///   bundle is never written, because Wine's writes would break the seal and get the app
///   rejected on its next launch. The shipped prefix is copied once into
///   `<state_root>/<bundle id>` and that copy is used from then on.
fn ensure_writable_wine_prefix(
    canon_bundle: &Path,
    raw_prefix: &Path,
    bundle_id: &str,
    sealed: bool,
    state_root: &Path,
) -> Result<PathBuf, LaunchError> {
    Bundle::validate_id(bundle_id)?;
    let state_dir = state_root.join(bundle_id);

    let seed = if raw_prefix.exists() {
        let canon_prefix = raw_prefix.canonicalize()?;
        if !canon_prefix.starts_with(canon_bundle) {
            return Err(BundleError::PathEscapesBundle {
                field: "wine.prefix".to_string(),
                path: canon_prefix,
            }
            .into());
        }
        if !sealed && is_dir_writable(&canon_prefix) {
            return Ok(canon_prefix);
        }
        Some(canon_prefix)
    } else {
        // Lazy creation for portable .exe bundles with no pre-initialized prefix
        if !sealed && is_dir_writable(canon_bundle) {
            fs::create_dir_all(raw_prefix)?;
            return Ok(raw_prefix.canonicalize().unwrap_or_else(|_| raw_prefix.to_path_buf()));
        }
        None
    };

    if state_dir.exists() {
        return Ok(state_dir);
    }
    fs::create_dir_all(state_root)?;

    let legacy = legacy_ro_wine_dir(canon_bundle, bundle_id);
    if legacy.is_dir() && fs::rename(&legacy, &state_dir).is_ok() {
        return Ok(state_dir);
    }

    match seed {
        Some(seed) => {
            // Copy into a temp sibling and rename, so an interrupted copy is never mistaken
            // for a finished prefix on the next launch.
            let tmp = state_root.join(format!(".{}.seeding-{}", bundle_id, std::process::id()));
            let _ = fs::remove_dir_all(&tmp);
            if let Err(e) = crate::registry::copy_dir_all(&seed, &tmp) {
                let _ = fs::remove_dir_all(&tmp);
                return Err(e.into());
            }
            if let Err(e) = fs::rename(&tmp, &state_dir) {
                let _ = fs::remove_dir_all(&tmp);
                if !state_dir.exists() {
                    return Err(e.into());
                }
            }
        }
        None => fs::create_dir_all(&state_dir)?,
    }
    Ok(state_dir)
}

/// If the target executable ships inside the bundle's prefix (e.g.
/// `Contents/WinePrefix/drive_c/...`), run the copy inside the prefix actually in use, so the
/// app sees its normal `C:\` path and self-updates land in writable state.
fn remap_exe_into_prefix(canon_exe: &Path, raw_prefix: &Path, prefix_dir: &Path) -> PathBuf {
    let Ok(canon_prefix) = raw_prefix.canonicalize() else {
        return canon_exe.to_path_buf();
    };
    match canon_exe.strip_prefix(&canon_prefix) {
        Ok(rel) if canon_prefix != prefix_dir => {
            let candidate = prefix_dir.join(rel);
            if candidate.is_file() {
                candidate
            } else {
                canon_exe.to_path_buf()
            }
        }
        _ => canon_exe.to_path_buf(),
    }
}

/// Environment raw `proton run` requires outside Steam.
fn proton_compat_env(prefix_dir: &Path) -> Vec<(String, String)> {
    let mut out = Vec::new();
    if std::env::var_os("STEAM_COMPAT_DATA_PATH").is_none() {
        out.push((
            "STEAM_COMPAT_DATA_PATH".to_string(),
            prefix_dir.to_string_lossy().into_owned(),
        ));
    }
    if std::env::var_os("STEAM_COMPAT_CLIENT_INSTALL_PATH").is_none() {
        let steam = crate::get_user_home().join(".steam/steam");
        out.push((
            "STEAM_COMPAT_CLIENT_INSTALL_PATH".to_string(),
            steam.to_string_lossy().into_owned(),
        ));
    }
    out
}

fn is_dir_writable(dir: &Path) -> bool {
    let probe = dir.join(format!(".conj_probe_{}", std::process::id()));
    match fs::OpenOptions::new().write(true).create_new(true).open(&probe) {
        Ok(_) => {
            let _ = fs::remove_file(&probe);
            true
        }
        Err(_) => false,
    }
}

pub fn execute_plan_captured(plan: &LaunchPlan) -> Result<LaunchResult, LaunchError> {
    let mut cmd = build_command(plan);
    let output = cmd.output().map_err(|e| {
        LaunchError::Io(format!("failed to execute {}: {}", plan.program.display(), e))
    })?;
    Ok(LaunchResult {
        exit_code: output.status.code().unwrap_or(0),
        stdout: String::from_utf8_lossy(&output.stdout).into_owned(),
        stderr: String::from_utf8_lossy(&output.stderr).into_owned(),
    })
}

#[cfg(unix)]
pub fn exec_plan_replace(plan: &LaunchPlan) -> Result<(), LaunchError> {
    use std::os::unix::process::CommandExt;
    let mut cmd = build_command(plan);
    let err = cmd.exec();
    Err(LaunchError::Io(format!(
        "failed to exec {}: {}",
        plan.program.display(),
        err
    )))
}

pub fn spawn_plan_detached(plan: &LaunchPlan) -> Result<u32, LaunchError> {
    let mut cmd = build_command(plan);
    cmd.stdin(std::process::Stdio::null())
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::null());
    let child = cmd.spawn().map_err(|e| {
        LaunchError::Io(format!("failed to spawn {}: {}", plan.program.display(), e))
    })?;
    Ok(child.id())
}

fn build_command(plan: &LaunchPlan) -> Command {
    let mut cmd = Command::new(&plan.program);
    cmd.args(&plan.args);
    for (k, v) in &plan.env {
        cmd.env(k, v);
    }
    if let Some(ref cwd) = plan.current_dir {
        cmd.current_dir(cwd);
    }
    cmd
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Tmp(PathBuf);
    impl Tmp {
        fn new(tag: &str) -> Self {
            let p = std::env::temp_dir().join(format!(
                "conj_launcher_{}_{}_{}",
                tag,
                std::process::id(),
                std::time::SystemTime::now()
                    .duration_since(std::time::UNIX_EPOCH)
                    .map(|d| d.as_nanos())
                    .unwrap_or(0)
            ));
            fs::create_dir_all(&p).unwrap();
            Tmp(p.canonicalize().unwrap())
        }
    }
    impl Drop for Tmp {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    fn make_bundle(root: &Path) -> (PathBuf, PathBuf, PathBuf) {
        let bundle = root.join("Game.app");
        let prefix = bundle.join("Contents/WinePrefix");
        let exe = prefix.join("drive_c/Game/game.exe");
        fs::create_dir_all(exe.parent().unwrap()).unwrap();
        fs::write(&exe, b"MZ").unwrap();
        (bundle.canonicalize().unwrap(), prefix, exe.canonicalize().unwrap())
    }

    #[test]
    fn unsealed_writable_bundle_uses_prefix_in_place() {
        let t = Tmp::new("inplace");
        let (bundle, prefix, _) = make_bundle(&t.0);
        let state = t.0.join("state");
        let got = ensure_writable_wine_prefix(&bundle, &prefix, "org.example.game", false, &state).unwrap();
        assert_eq!(got, prefix.canonicalize().unwrap());
        assert!(!state.join("org.example.game").exists());
    }

    #[test]
    fn sealed_bundle_prefix_is_seeded_outside_bundle_and_exe_remapped() {
        let t = Tmp::new("sealed");
        let (bundle, prefix, exe) = make_bundle(&t.0);
        let state = t.0.join("state");
        let got = ensure_writable_wine_prefix(&bundle, &prefix, "org.example.game", true, &state).unwrap();
        assert_eq!(got, state.join("org.example.game"));
        assert!(!got.starts_with(&bundle));
        assert!(got.join("drive_c/Game/game.exe").is_file());

        let remapped = remap_exe_into_prefix(&exe, &prefix, &got);
        assert_eq!(remapped, got.join("drive_c/Game/game.exe"));

        // State persists: later writes are kept, not re-seeded from the bundle.
        fs::write(got.join("user.reg"), b"saved").unwrap();
        let again = ensure_writable_wine_prefix(&bundle, &prefix, "org.example.game", true, &state).unwrap();
        assert_eq!(fs::read(again.join("user.reg")).unwrap(), b"saved");
        // No leftover temp seeding dirs.
        let leftovers: Vec<_> = fs::read_dir(&state)
            .unwrap()
            .filter_map(|e| e.ok())
            .filter(|e| e.file_name().to_string_lossy().contains(".seeding-"))
            .collect();
        assert!(leftovers.is_empty());
    }

    #[test]
    fn sealed_bundle_without_prefix_gets_empty_state_dir() {
        let t = Tmp::new("noprefix");
        let bundle = t.0.join("Tool.app");
        fs::create_dir_all(bundle.join("Contents")).unwrap();
        let bundle = bundle.canonicalize().unwrap();
        let prefix = bundle.join("Contents/WinePrefix");
        let state = t.0.join("state");
        let got = ensure_writable_wine_prefix(&bundle, &prefix, "org.example.tool", true, &state).unwrap();
        assert!(got.is_dir());
        assert!(!prefix.exists(), "sealed bundle must not be written to");
    }

    #[test]
    fn invalid_bundle_id_cannot_escape_state_root() {
        let t = Tmp::new("badid");
        let (bundle, prefix, _) = make_bundle(&t.0);
        let state = t.0.join("state");
        assert!(ensure_writable_wine_prefix(&bundle, &prefix, "../../etc", true, &state).is_err());
    }

    #[test]
    fn exe_outside_prefix_is_not_remapped() {
        let t = Tmp::new("outside");
        let (bundle, prefix, _) = make_bundle(&t.0);
        let other = bundle.join("Contents/Resources/run.exe");
        fs::create_dir_all(other.parent().unwrap()).unwrap();
        fs::write(&other, b"MZ").unwrap();
        let other = other.canonicalize().unwrap();
        let state = t.0.join("state");
        let got = ensure_writable_wine_prefix(&bundle, &prefix, "org.example.game", true, &state).unwrap();
        assert_eq!(remap_exe_into_prefix(&other, &prefix, &got), other);
    }

    #[test]
    fn proton_env_sets_compat_paths() {
        let env: BTreeMap<_, _> = proton_compat_env(Path::new("/tmp/pfx")).into_iter().collect();
        if std::env::var_os("STEAM_COMPAT_DATA_PATH").is_none() {
            assert_eq!(env.get("STEAM_COMPAT_DATA_PATH").map(String::as_str), Some("/tmp/pfx"));
        }
        if std::env::var_os("STEAM_COMPAT_CLIENT_INSTALL_PATH").is_none() {
            assert!(env.contains_key("STEAM_COMPAT_CLIENT_INSTALL_PATH"));
        }
    }
    #[test]
    fn classifies_windows_files() {
        let t = Tmp::new("winkind");
        let exe = t.0.join("Setup.EXE");
        let msi = t.0.join("tool.msi");
        let bare = t.0.join("program");
        let txt = t.0.join("notes");
        fs::write(&exe, b"MZ..").unwrap();
        fs::write(&msi, [0xd0u8, 0xcf]).unwrap();
        fs::write(&bare, [0x4du8, 0x5a, 0x90, 0x00]).unwrap();
        fs::write(&txt, b"hello").unwrap();
        assert_eq!(windows_file_kind(&exe), Some(WindowsFileKind::Exe));
        assert_eq!(windows_file_kind(&msi), Some(WindowsFileKind::Msi));
        assert_eq!(windows_file_kind(&bare), Some(WindowsFileKind::Exe));
        assert_eq!(windows_file_kind(&txt), None);
        assert_eq!(windows_file_kind(&t.0), None);
    }

    #[test]
    fn msi_plan_uses_msiexec_in_shared_prefix() {
        let t = Tmp::new("msiplan");
        let msi = t.0.join("tool.msi");
        fs::write(&msi, b"x").unwrap();
        let state = t.0.join("state");
        let plan = windows_file_plan_with(&msi, WindowsFileKind::Msi, &[], &state, WindowsRunner::Wine("wine")).unwrap();
        assert_eq!(plan.program, PathBuf::from("wine"));
        let umu = windows_file_plan_with(&msi, WindowsFileKind::Exe, &[], &state, WindowsRunner::Umu).unwrap();
        assert_eq!(umu.program, PathBuf::from("umu-run"));
        assert_eq!(umu.env.get("GAMEID").map(String::as_str), Some("0"));
        assert_eq!(umu.args, vec![msi.canonicalize().unwrap().to_string_lossy().into_owned()]);
        assert_eq!(plan.env.get("WINEPREFIX").map(PathBuf::from), Some(state.join("default")));
        let i = plan.args.iter().position(|a| a == "msiexec").unwrap();
        assert_eq!(plan.args[i + 1], "/i");
        assert!(!plan.env.contains_key("WINEDLLOVERRIDES"), "menu builder stays on for installers");
    }
}
