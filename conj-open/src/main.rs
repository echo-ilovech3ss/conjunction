mod appimage;

use clap::Parser;
use conjunction_core::android::{inspect_apk_file, probe_android_readiness};
use conjunction_core::cdmg::{detect_cdmg_filesystem, eject_cdmg, mount_cdmg, MountBackend};
use conjunction_core::desktop_entry::is_executable_available;
use conjunction_core::launcher::{
    build_bundle_launch_plan, build_windows_file_launch_plan, exec_plan_replace,
    execute_plan_captured, wine_state_root, windows_file_kind, LaunchPlan, WindowsFileKind,
};
use conjunction_core::macos::{classify_app_path, ImageOrBundleKind};
use conjunction_core::package::is_valid_flatpak_id;
use conjunction_core::security::{clear_quarantine, get_quarantine};
use conjunction_core::windows::{
    diagnose_wine_stderr, ensure_prefix_provisioned, install_windows_runtime, sync_wine_theme,
    WindowsAppProfile, WindowsCompatCapabilities,
};
use conjunction_core::{
    send_appd_request, AppBackend, AppRegistry, AppdRequest, Bundle, RegistryItem,
};
use std::io::IsTerminal;
use std::path::{Path, PathBuf};
use std::process::{Command, ExitCode};

#[derive(Parser, Debug)]
#[command(name = "conj-open", version = "0.2.0", about = "Conjunction application, bundle, and disk image opener")]
struct Cli {
    #[arg(long, value_names = ["MIME", "DESKTOP_ID"], num_args = 2, help = "Set default application for MIME type or URI scheme")]
    set_default: Option<Vec<String>>,

    #[arg(long, help = "Launch a .app bundle directly (replaces process via exec)")]
    bundle: Option<PathBuf>,

    #[arg(long, help = "Eject a mounted .cdmg disk image by path or mount point")]
    eject: Option<PathBuf>,

    #[arg(long, help = "Allow opening quarantined bundles/disk images (and clear quarantine on confirmation)")]
    allow_quarantined: bool,

    #[arg(long, help = "Do not open file manager after mounting a .cdmg disk image")]
    no_open: bool,

    #[arg(long, help = "Wait and capture output instead of exec-replacing (used for scripts/tests)")]
    wait: bool,

    #[arg(long, help = "Sync dark/light appearance into the default Wine prefix (dark|light)")]
    sync_theme: Option<String>,

    #[arg(long, help = "Provision or re-provision the default Wine prefix with fonts, ClearType, theme, and DXVK/VKD3D")]
    provision_prefix: bool,

    #[arg(long, help = "Install a common Windows runtime via winetricks (e.g. vcrun2022, dotnetdesktop8, corefonts)")]
    install_runtime: Option<String>,

    #[arg(long, help = "Print JSON capabilities of the Conjunction Windows compatibility layer")]
    win_status: bool,

    #[arg(long, help = "Print unified JSON readiness report for Windows, Android, Homebrew, and macOS")]
    compat_report: bool,

    #[arg(help = "Path to .app bundle, .cdmg/.dmg disk image, .apk, file, URI, or application ID", required_unless_present_any = ["set_default", "bundle", "eject", "sync_theme", "provision_prefix", "install_runtime", "win_status", "compat_report"])]
    target: Option<String>,

    #[arg(trailing_var_arg = true, allow_hyphen_values = true, help = "Arguments to pass")]
    args: Vec<String>,
}

fn has_graphical_session() -> bool {
    std::env::var_os("WAYLAND_DISPLAY").is_some() || std::env::var_os("DISPLAY").is_some()
}

/// Shows a plain-English error on stderr and, when opened from Files/desktop (no terminal),
/// in a visible dialog so a double-click never fails silently.
fn report_error(title: &str, msg: &str) {
    eprintln!("error: {}", msg);
    if !std::io::stderr().is_terminal() && has_graphical_session() && is_executable_available("kdialog") {
        let _ = Command::new("kdialog").args(["--error", msg, "--title", title]).status();
    }
}

/// Shows a friendly informational dialog when opened from Files/desktop.
fn report_info(title: &str, msg: &str) {
    println!("{}", msg);
    if !std::io::stdout().is_terminal() && has_graphical_session() && is_executable_available("kdialog") {
        let _ = Command::new("kdialog").args(["--msgbox", msg, "--title", title]).status();
    }
}

fn filename_of(path: &Path) -> &str {
    path.file_name().and_then(|s| s.to_str()).unwrap_or("This file")
}

/// Suggests a one-click Store version when someone double-clicks a well-known Windows installer.
fn store_alternative_hint(path: &Path) -> Option<(&'static str, &'static str)> {
    let name = filename_of(path).to_ascii_lowercase();
    let table: &[(&[&str], &str, &str)] = &[
        (&["chrome"], "Google Chrome", "com.google.Chrome"),
        (&["firefox"], "Firefox", "org.mozilla.firefox"),
        (&["brave"], "Brave", "com.brave.Browser"),
        (&["edge"], "Microsoft Edge", "com.microsoft.Edge"),
        (&["opera"], "Opera", "com.opera.Opera"),
        (&["discord"], "Discord", "com.discordapp.Discord"),
        (&["zoom"], "Zoom", "us.zoom.Zoom"),
        (&["whatsapp"], "ZapZap (WhatsApp)", "com.rtosta.zapzap"),
        (&["telegram"], "Telegram", "org.telegram.desktop"),
        (&["signal"], "Signal", "org.signal.Signal"),
        (&["thunderbird"], "Thunderbird", "org.mozilla.Thunderbird"),
        (&["slack"], "Slack", "com.slack.Slack"),
        (&["teams"], "Portal for Teams", "com.github.IsmaelMartinez.teams_for_linux"),
        (&["spotify"], "Spotify", "com.spotify.Client"),
        (&["vlc"], "VLC", "org.videolan.VLC"),
        (&["obs"], "OBS Studio", "com.obsproject.Studio"),
        (&["audacity"], "Audacity", "org.audacityteam.Audacity"),
        (&["libreoffice"], "LibreOffice", "org.libreoffice.LibreOffice"),
        (&["onlyoffice"], "ONLYOFFICE", "org.onlyoffice.desktopeditors"),
        (&["obsidian"], "Obsidian", "md.obsidian.Obsidian"),
        (&["todoist"], "Todoist", "com.todoist.Todoist"),
        (&["anki"], "Anki", "net.ankiweb.Anki"),
        (&["geogebra"], "GeoGebra", "org.geogebra.GeoGebra"),
        (&["steam"], "Steam", "com.valvesoftware.Steam"),
        (&["epic", "heroic"], "Heroic", "com.heroicgameslauncher.hgl"),
        (&["minecraft"], "Minecraft", "com.mojang.Minecraft"),
        (&["roblox"], "Sober (Roblox)", "org.vinegarhq.Sober"),
        (&["gimp"], "GIMP", "org.gimp.GIMP"),
        (&["krita"], "Krita", "org.kde.krita"),
        (&["kdenlive"], "Kdenlive", "org.kde.kdenlive"),
        (&["shotcut"], "Shotcut", "org.shotcut.Shotcut"),
        (&["inkscape"], "Inkscape", "org.inkscape.Inkscape"),
        (&["blender"], "Blender", "org.blender.Blender"),
        (&["bitwarden"], "Bitwarden", "com.bitwarden.desktop"),
        (&["dropbox"], "Dropbox", "com.dropbox.Client"),
        (&["localsend"], "LocalSend", "org.localsend.localsend_app"),
    ];
    for (needles, app_name, id) in table {
        if needles.iter().any(|n| name.contains(n)) {
            return Some((app_name, id));
        }
    }
    None
}

fn flatpak_scope_on_disk(id: &str) -> Option<&'static str> {
    if !is_valid_flatpak_id(id) {
        return None;
    }
    let user_dir = std::env::var_os("FLATPAK_USER_DIR")
        .map(PathBuf::from)
        .or_else(|| {
            std::env::var_os("XDG_DATA_HOME")
                .filter(|d| !d.is_empty())
                .map(|d| PathBuf::from(d).join("flatpak"))
        })
        .unwrap_or_else(|| conjunction_core::get_user_home().join(".local/share/flatpak"));
    if user_dir.join("app").join(id).join("current").exists() {
        Some("--user")
    } else if Path::new("/var/lib/flatpak/app").join(id).join("current").exists() {
        Some("--system")
    } else {
        None
    }
}

fn confirm_quarantine_open(path: &Path, origin: Option<&str>) -> bool {
    if std::env::var("CONJUNCTION_QUARANTINE_ALLOW").as_deref() == Ok("1") {
        let _ = clear_quarantine(path);
        return true;
    }

    let origin_note = origin
        .map(|u| format!("\n\nDownloaded from: {}", u))
        .unwrap_or_default();
    let msg = format!(
        "'{}' was downloaded from the internet. Only open it if you trust where it came from.{}",
        filename_of(path),
        origin_note
    );

    if is_executable_available("kdialog") && has_graphical_session() {
        if let Ok(status) = Command::new("kdialog")
            .args(["--warningyesno", &msg, "--title", "Open Downloaded App?"])
            .status()
        {
            if status.success() {
                let _ = clear_quarantine(path);
                return true;
            }
            return false;
        }
    }

    if std::io::stdin().is_terminal() {
        eprint!("{} [y/N]: ", msg);
        let mut line = String::new();
        if std::io::stdin().read_line(&mut line).is_ok() {
            let ok = matches!(line.trim().to_ascii_lowercase().as_str(), "y" | "yes");
            if ok {
                let _ = clear_quarantine(path);
            }
            return ok;
        }
    }

    false
}

/// Double-clicked AppImage: ask, put it in Applications as a normal app, then open it.
fn open_appimage(path: &Path, args: &[String], allow_quarantined: bool, wait: bool) -> ExitCode {
    let name = filename_of(path);
    match appimage::elf_arch(path) {
        Some(arch) if arch == conjunction_core::bundle::host_arch() => {}
        Some(_) => {
            report_error(
                "App Isn't Compatible",
                &format!("'{name}' was built for a different type of processor and can't run on this computer.\n\nLook for another download, or search for the app in Software."),
            );
            return ExitCode::FAILURE;
        }
        None => {
            report_error("Can't Open This App", &format!("'{name}' looks damaged or incomplete. Try downloading it again."));
            return ExitCode::FAILURE;
        }
    }
    let allowed = allow_quarantined || std::env::var("CONJUNCTION_QUARANTINE_ALLOW").as_deref() == Ok("1");
    if !allowed {
        let question = format!(
            "Add '{name}' to your Applications and open it?\n\nOnly do this if you trust where it came from. To remove it later, delete it from Applications."
        );
        let yes = has_graphical_session()
            && Command::new("kdialog")
                .args(["--yesno", &question, "--yes-label", "Add to Applications", "--no-label", "Cancel", "--title", "Add App"])
                .status()
                .is_ok_and(|s| s.success());
        if !yes {
            eprintln!("error: '{name}' was not added");
            return ExitCode::FAILURE;
        }
    }
    match appimage::add_to_applications(path, &conjunction_core::get_user_home().join("Applications")) {
        Ok(app) => open_bundle(&app, args, true, wait),
        Err(e) => {
            report_error("Couldn't Add This App", &format!("'{name}' wasn't added to Applications.\n\n{e}"));
            ExitCode::FAILURE
        }
    }
}

fn open_bundle(bundle_path: &Path, args: &[String], allow_quarantined: bool, wait: bool) -> ExitCode {
    let bundle = match Bundle::open(bundle_path) {
        Ok(b) => b,
        Err(e) => {
            report_error(
                "Can't Open This App",
                &format!(
                    "'{}' couldn't be opened because it looks damaged or incomplete.\n\nTry downloading it again, or look for it in Software.\n\nDetails: {}",
                    filename_of(bundle_path),
                    e
                ),
            );
            return ExitCode::FAILURE;
        }
    };

    let mut effective_allow = allow_quarantined;
    if !effective_allow {
        if let Ok(q) = get_quarantine(bundle.path()) {
            if q.is_quarantined() {
                if confirm_quarantine_open(bundle.path(), q.origin_url.as_deref()) {
                    effective_allow = true;
                } else {
                    eprintln!(
                        "error: '{}' is quarantined (origin: {}); open cancelled",
                        bundle.path().display(),
                        q.origin_url.as_deref().unwrap_or("unknown")
                    );
                    if !std::io::stderr().is_terminal() && has_graphical_session() {
                        report_info(
                            "App Not Opened",
                            &format!(
                                "'{}' wasn't opened because you cancelled or it hasn't been approved yet. Double-click it again when you're ready to allow it.",
                                filename_of(bundle.path())
                            ),
                        );
                    }
                    return ExitCode::FAILURE;
                }
            }
        }
    }

    let plan = match build_bundle_launch_plan(&bundle, args, effective_allow) {
        Ok(p) => p,
        Err(e) => {
            report_error(
                "Can't Open This App",
                &format!(
                    "'{}' can't run on this computer.\n\nTry looking for a version in Software instead.\n\nDetails: {}",
                    filename_of(bundle.path()),
                    e
                ),
            );
            return ExitCode::FAILURE;
        }
    };

    run_plan(&plan, wait)
}

/// Opens a bare Windows `.exe`/`.msi`/`.lnk`/`.bat`/`.reg` (double-clicked in Files) with Wine.
fn open_windows_file(path: &Path, kind: WindowsFileKind, args: &[String], allow_quarantined: bool, wait: bool) -> ExitCode {
    if !allow_quarantined {
        if let Ok(q) = get_quarantine(path) {
            if q.is_quarantined() && !confirm_quarantine_open(path, q.origin_url.as_deref()) {
                eprintln!("error: '{}' is quarantined; open cancelled", path.display());
                return ExitCode::FAILURE;
            }
        }
    }
    let name = filename_of(path);
    let alt_tip = store_alternative_hint(path)
        .map(|(app, _)| format!("\n\nTip: {} is available in Software — that version installs in one click and works better here.", app))
        .unwrap_or_default();

    if kind == WindowsFileKind::Reg && !allow_quarantined {
        let prompt = format!(
            "Import Windows settings file '{}' into your Windows apps folder?\n\nOnly do this if you trust where this file came from.",
            name
        );
        let confirmed = if is_executable_available("kdialog") && has_graphical_session() {
            Command::new("kdialog")
                .args(["--warningyesno", &prompt, "--title", "Windows Settings File"])
                .status()
                .map(|s| s.success())
                .unwrap_or(false)
        } else if std::io::stdin().is_terminal() {
            eprint!("{} [y/N]: ", prompt);
            let mut line = String::new();
            std::io::stdin().read_line(&mut line).is_ok()
                && matches!(line.trim().to_ascii_lowercase().as_str(), "y" | "yes")
        } else {
            false
        };
        if !confirmed {
            eprintln!("error: registry import cancelled (pass --allow-quarantined to bypass prompt)");
            return ExitCode::FAILURE;
        }
    }

    // Friendly check before exec when Wine isn't installed
    if !is_executable_available("wine") && !is_executable_available("wine64") {
        let msg = format!(
            "'{}' is a Windows program, and Windows app support isn't ready on this computer yet.\n\nOpen Settings → Windows Apps to check its status, or search for a similar app in Software.{}",
            name, alt_tip
        );
        report_error("Can't Open Windows App", &msg);
        return ExitCode::FAILURE;
    }

    match build_windows_file_launch_plan(path, kind, args, &wine_state_root()) {
        Ok(plan) => {
            if wait {
                match execute_plan_captured(&plan) {
                    Ok(res) => {
                        print!("{}", res.stdout);
                        eprint!("{}", res.stderr);
                        if res.exit_code != 0 {
                            if let Some(diag) = diagnose_wine_stderr(&res.stderr) {
                                eprintln!("hint [{}]: {}", diag.missing_component, diag.user_message);
                                report_error(
                                    "Windows App Needs an Extra Component",
                                    &format!(
                                        "'{}' stopped because it needs something extra.\n\n{}\n\nYou can install common add-ons from Settings → Windows Apps.{}",
                                        name, diag.user_message, alt_tip
                                    ),
                                );
                            } else {
                                report_error(
                                    "Windows App Stopped",
                                    &format!(
                                        "'{}' closed before it finished.\n\nNot all Windows programs work on this computer yet. Check Settings → Windows Apps, or try a version from Software.{}",
                                        name, alt_tip
                                    ),
                                );
                            }
                            return ExitCode::from(res.exit_code as u8);
                        }
                        ExitCode::SUCCESS
                    }
                    Err(e) => {
                        report_error(
                            "Can't Open Windows App",
                            &format!(
                                "'{}' couldn't be started.\n\nOpen Settings → Windows Apps to repair Windows app support.{}\n\nDetails: {}",
                                name, alt_tip, e
                            ),
                        );
                        ExitCode::FAILURE
                    }
                }
            } else {
                // If this looks like a well-known app available in Software, offer a heads-up first
                if !std::io::stdout().is_terminal() && has_graphical_session() {
                    if let Some((app, id)) = store_alternative_hint(path) {
                        if is_executable_available("kdialog") && is_executable_available("conjunction-software") {
                            let prompt = format!(
                                "'{}' is a Windows installer.\n\n{} is available directly in Software — that version is faster and works better here.\n\nOpen Software instead?",
                                name, app
                            );
                            let chose_store = Command::new("kdialog")
                                .args(["--yesno", &prompt, "--yes-label", "Open Software", "--no-label", "Run Windows File", "--title", "App Available in Software"])
                                .status()
                                .map(|s| s.success())
                                .unwrap_or(false);
                            if chose_store {
                                let _ = Command::new("conjunction-software")
                                    .args(["--app", id])
                                    .spawn();
                                return ExitCode::SUCCESS;
                            }
                        }
                    }
                }
                run_plan(&plan, false)
            }
        }
        Err(e) => {
            report_error(
                "Can't Open Windows App",
                &format!(
                    "'{}' can't be opened on this computer.{}\n\nDetails: {}",
                    name, alt_tip, e
                ),
            );
            ExitCode::FAILURE
        }
    }
}

fn run_plan(plan: &LaunchPlan, wait: bool) -> ExitCode {
    if wait {
        match execute_plan_captured(plan) {
            Ok(res) => {
                print!("{}", res.stdout);
                eprint!("{}", res.stderr);
                if res.exit_code == 0 {
                    ExitCode::SUCCESS
                } else {
                    ExitCode::from(res.exit_code as u8)
                }
            }
            Err(e) => {
                report_error("Can't Open This App", &format!("Couldn't start this app.\n\nDetails: {}", e));
                ExitCode::FAILURE
            }
        }
    } else {
        #[cfg(unix)]
        {
            match exec_plan_replace(plan) {
                Ok(()) => ExitCode::SUCCESS,
                Err(e) => {
                    report_error("Can't Open This App", &format!("Couldn't start this app.\n\nDetails: {}", e));
                    ExitCode::FAILURE
                }
            }
        }
        #[cfg(not(unix))]
        {
            match execute_plan_captured(plan) {
                Ok(res) => ExitCode::from(res.exit_code as u8),
                Err(e) => {
                    report_error("Can't Open This App", &format!("Couldn't start this app.\n\nDetails: {}", e));
                    ExitCode::FAILURE
                }
            }
        }
    }
}

fn open_cdmg(cdmg_path: &Path, allow_quarantined: bool, no_open: bool) -> ExitCode {
    if !allow_quarantined {
        if let Ok(q) = get_quarantine(cdmg_path) {
            if q.is_quarantined() && !confirm_quarantine_open(cdmg_path, q.origin_url.as_deref()) {
                eprintln!("error: disk image '{}' is quarantined; mount cancelled", cdmg_path.display());
                return ExitCode::FAILURE;
            }
        }
    }

    let rec = match mount_cdmg(cdmg_path, MountBackend::Auto) {
        Ok(r) => r,
        Err(e) => {
            report_error(
                "Can't Open Disk Image",
                &format!(
                    "'{}' couldn't be opened. The file may be damaged or incomplete — try downloading it again.\n\nDetails: {}",
                    filename_of(cdmg_path),
                    e
                ),
            );
            return ExitCode::FAILURE;
        }
    };

    println!("Mounted '{}' at {}", rec.volume_name, rec.mount_point.display());
    if !no_open && !open_directory_in_file_manager(&rec.mount_point) {
        report_info(
            "Disk Image Opened",
            &format!("'{}' is ready at:\n{}", rec.volume_name, rec.mount_point.display()),
        );
    }
    ExitCode::SUCCESS
}

fn open_directory_in_file_manager(dir: &Path) -> bool {
    for fm in ["conjunction-files", "dolphin", "xdg-open"] {
        if is_executable_available(fm) {
            if Command::new(fm).arg(dir).spawn().is_ok() {
                return true;
            }
        }
    }
    false
}

fn is_cdmg_target(path: &Path) -> bool {
    if !path.is_file() {
        return false;
    }
    if path.extension().is_some_and(|e| e.eq_ignore_ascii_case("cdmg")) {
        return true;
    }
    detect_cdmg_filesystem(path).is_ok()
}

fn main() -> ExitCode {
    let cli = Cli::parse();

    if cli.win_status {
        let caps = WindowsCompatCapabilities::probe();
        match caps.to_json_pretty() {
            Ok(json) => {
                println!("{}", json);
                return ExitCode::SUCCESS;
            }
            Err(e) => {
                eprintln!("error: {}", e);
                return ExitCode::FAILURE;
            }
        }
    }

    if let Some(ref mode) = cli.sync_theme {
        let is_dark = mode.eq_ignore_ascii_case("dark");
        let default_prefix = wine_state_root().join("default");
        if let Err(e) = sync_wine_theme(&default_prefix, is_dark) {
            eprintln!("error: {}", e);
            return ExitCode::FAILURE;
        }
        return ExitCode::SUCCESS;
    }

    if cli.provision_prefix {
        let default_prefix = wine_state_root().join("default");
        let caps = WindowsCompatCapabilities::probe();
        let prof = WindowsAppProfile::default();
        match ensure_prefix_provisioned(&default_prefix, &prof, &caps, true) {
            Ok(_) => {
                println!("Provisioned Windows prefix at {}", default_prefix.display());
                return ExitCode::SUCCESS;
            }
            Err(e) => {
                report_error("Couldn't Set Up Windows Apps", &format!("Windows app setup didn't finish.\n\n{}", e));
                return ExitCode::FAILURE;
            }
        }
    }

    if let Some(ref runtime_id) = cli.install_runtime {
        let default_prefix = wine_state_root().join("default");
        match install_windows_runtime(&default_prefix, runtime_id) {
            Ok(()) => {
                report_info("Component Ready", &format!("'{}' is now installed for your Windows apps.", runtime_id));
                return ExitCode::SUCCESS;
            }
            Err(e) => {
                report_error("Couldn't Install Component", &format!("'{}' couldn't be installed right now.\n\n{}", runtime_id, e));
                return ExitCode::FAILURE;
            }
        }
    }

    if let Some(pair) = cli.set_default {
        let mime = &pair[0];
        let desktop_id = &pair[1];
        let home = conjunction_core::get_user_home();
        if let Err(err) = conjunction_core::mime::set_default_handler(mime, desktop_id, &home) {
            report_error("Couldn't Change Default App", &format!("That change wasn't saved.\n\n{}", err));
            return ExitCode::FAILURE;
        }
        if mime == "x-scheme-handler/http" {
            let _ = conjunction_core::mime::set_default_handler("x-scheme-handler/https", desktop_id, &home);
        } else if mime == "x-scheme-handler/https" {
            let _ = conjunction_core::mime::set_default_handler("x-scheme-handler/http", desktop_id, &home);
        }
        println!("Set default handler for {} to {}", mime, desktop_id);
        return ExitCode::SUCCESS;
    }

    if let Some(ref eject_target) = cli.eject {
        return match eject_cdmg(eject_target) {
            Ok(()) => {
                println!("Ejected {}", eject_target.display());
                ExitCode::SUCCESS
            }
            Err(e) => {
                report_error("Couldn't Eject", &format!("Make sure no files from this disk image are still open, then try again.\n\n{}", e));
                ExitCode::FAILURE
            }
        };
    }

    if let Some(ref bundle_path) = cli.bundle {
        let mut bundle_args = Vec::new();
        if let Some(t) = cli.target {
            bundle_args.push(t);
        }
        bundle_args.extend(cli.args);
        return open_bundle(bundle_path, &bundle_args, cli.allow_quarantined, cli.wait);
    }

    let target = cli.target.unwrap_or_default();
    let target_path = Path::new(&target);

    if cli.compat_report {
        let uid = conjunction_core::ipc::get_effective_uid();
        println!("{}", conjunction_core::compatibility_report_json(uid));
        return ExitCode::SUCCESS;
    }

    // Never feed Apple .app or Apple UDIF .dmg into Linux handlers
    match classify_app_path(target_path) {
        ImageOrBundleKind::AppleMacApp => {
            report_error(
                "This App Is for Mac",
                &format!(
                    "'{}' is made for Apple macOS, so it can't open directly on this computer.\n\nSearch for this app in Software to see if a version for this computer is available.",
                    filename_of(target_path)
                ),
            );
            return ExitCode::FAILURE;
        }
        ImageOrBundleKind::AppleUdifDmg => {
            report_error(
                "This File Is for Mac",
                &format!(
                    "'{}' is an Apple Mac disk image (.dmg), so it can't be opened here.\n\nSearch for the app in Software instead — most popular apps are available with one click.",
                    filename_of(target_path)
                ),
            );
            return ExitCode::FAILURE;
        }
        ImageOrBundleKind::ConjunctionLinuxApp => {
            return open_bundle(target_path, &cli.args, cli.allow_quarantined, cli.wait);
        }
        ImageOrBundleKind::ConjunctionCdmg => {
            return open_cdmg(target_path, cli.allow_quarantined, cli.no_open);
        }
        ImageOrBundleKind::AmbiguousFolder if target.trim_end_matches('/').ends_with(".app") => {
            report_error(
                "Can't Open This Folder",
                &format!(
                    "'{}' ends in .app, but it isn't a valid Conjunction app. Open it in Files if you want to look inside.",
                    filename_of(target_path)
                ),
            );
            return ExitCode::FAILURE;
        }
        _ => {}
    }

    // Plain-English handling for .deb / .rpm installers
    if let Some(ext) = target_path.extension().and_then(|e| e.to_str()) {
        let lower = ext.to_ascii_lowercase();
        if lower == "deb" {
            report_error(
                "Ubuntu/Debian Installer Not Supported",
                &format!(
                    "'{}' is made for Ubuntu or Debian, so it can't be installed on this computer.\n\nOpen Software and search for this app instead — most popular apps are available there with one click.",
                    filename_of(target_path)
                ),
            );
            return ExitCode::FAILURE;
        }
        if lower == "rpm" {
            report_error(
                "System Installer (.rpm)",
                &format!(
                    "'{}' can't be installed by double-clicking because Conjunction OS protects core system files.\n\nOpen Software and search for this app instead — most popular apps are available there safely with one click.",
                    filename_of(target_path)
                ),
            );
            return ExitCode::FAILURE;
        }
        if lower == "dmg" && target_path.is_file() {
            report_error(
                "This File Is for Mac",
                &format!(
                    "'{}' is an Apple Mac disk image (.dmg), so it can't be opened here.\n\nOpen Software and search for this app instead.",
                    filename_of(target_path)
                ),
            );
            return ExitCode::FAILURE;
        }
    }

    if appimage::is_appimage(target_path) {
        return open_appimage(target_path, &cli.args, cli.allow_quarantined, cli.wait);
    }

    // Android APK safe inspection + readiness gate
    if target_path
        .extension()
        .is_some_and(|e| e.eq_ignore_ascii_case("apk"))
        && target_path.is_file()
    {
        let host_arch = conjunction_core::bundle::host_arch();
        match inspect_apk_file(target_path, host_arch) {
            Ok(info) => {
                let readiness = probe_android_readiness();
                if !info.compatible_with_host {
                    report_error(
                        "Android App Isn't Compatible",
                        &format!(
                            "'{}' was built for a different type of processor and can't run on this computer.\n\nSearch for this app in Software to see if there's a version that works here.",
                            filename_of(target_path)
                        ),
                    );
                    return ExitCode::FAILURE;
                }
                if !readiness.eligible {
                    report_error(
                        "Android Apps Aren't Set Up Yet",
                        &format!(
                            "'{}' is an Android phone app, and Android app support isn't ready on this computer yet.\n\nSearch for a similar app in Software instead.",
                            filename_of(target_path)
                        ),
                    );
                    return ExitCode::FAILURE;
                }
                match Command::new("waydroid").args(["app", "install", &target]).output() {
                    Ok(out) if out.status.success() => {
                        report_info(
                            "Android App Installed",
                            &format!("'{}' is installed and ready to open from your apps menu.", filename_of(target_path)),
                        );
                        return ExitCode::SUCCESS;
                    }
                    Ok(out) => {
                        let detail = String::from_utf8_lossy(&out.stderr).trim().to_string();
                        report_error(
                            "Couldn't Install Android App",
                            &format!(
                                "'{}' couldn't be installed right now. Check that the file isn't damaged, or look for it in Software.\n\n{}",
                                filename_of(target_path),
                                detail
                            ),
                        );
                        return ExitCode::FAILURE;
                    }
                    Err(e) => {
                        report_error(
                            "Couldn't Install Android App",
                            &format!(
                                "Android app support isn't available right now.\n\n{}",
                                e
                            ),
                        );
                        return ExitCode::FAILURE;
                    }
                }
            }
            Err(e) => {
                report_error(
                    "Can't Open Android App",
                    &format!(
                        "'{}' looks damaged or isn't a valid Android app file. Try downloading it again.\n\n{}",
                        filename_of(target_path),
                        e
                    ),
                );
                return ExitCode::FAILURE;
            }
        }
    }

    if let Some(kind) = windows_file_kind(target_path) {
        return open_windows_file(target_path, kind, &cli.args, cli.allow_quarantined, cli.wait);
    }

    if is_cdmg_target(target_path) {
        return open_cdmg(target_path, cli.allow_quarantined, cli.no_open);
    }

    // Fast path: launch installed Flatpak directly by app ID
    if let Some(scope) = flatpak_scope_on_disk(&target) {
        let mut cmd = Command::new("flatpak");
        cmd.arg("run").arg(scope).arg(&target).args(&cli.args);
        if cli.wait {
            return match cmd.output() {
                Ok(out) => {
                    print!("{}", String::from_utf8_lossy(&out.stdout));
                    eprint!("{}", String::from_utf8_lossy(&out.stderr));
                    ExitCode::from(out.status.code().unwrap_or(1) as u8)
                }
                Err(e) => {
                    report_error("Couldn't Open App", &format!("Couldn't start this app.\n\n{}", e));
                    ExitCode::FAILURE
                }
            };
        }
        return match cmd.spawn() {
            Ok(_) => ExitCode::SUCCESS,
            Err(e) => {
                report_error("Couldn't Open App", &format!("Couldn't start this app.\n\n{}", e));
                ExitCode::FAILURE
            }
        };
    }

    // Check if target resolves to an installed .app bundle in the registry so we exec directly
    let mut registry = AppRegistry::default_for_user();
    let _ = registry.scan_readonly();
    if let Ok(RegistryItem::Active(app)) = registry.inspect(&target) {
        if matches!(
            app.backend,
            AppBackend::Native | AppBackend::AppImage | AppBackend::Wine
        ) || (app.backend == AppBackend::Flatpak && app.bundle_path.extension().is_some_and(|e| e == "app"))
        {
            return open_bundle(&app.bundle_path, &cli.args, cli.allow_quarantined, cli.wait);
        }
    }

    let req = AppdRequest::Launch {
        target: target.clone(),
        args: cli.args.clone(),
    };

    match send_appd_request(&req) {
        Ok(resp) => {
            if resp.success {
                if let Some(data) = resp.data.as_ref() {
                    if let Some(stdout) = data.get("stdout").and_then(|s| s.as_str()) {
                        print!("{}", stdout);
                    }
                    if let Some(stderr) = data.get("stderr").and_then(|s| s.as_str()) {
                        eprint!("{}", stderr);
                    }
                }
                let code = resp
                    .data
                    .and_then(|d| d.get("exit_code").and_then(|c| c.as_i64()))
                    .unwrap_or(0);
                if code == 0 {
                    ExitCode::SUCCESS
                } else {
                    ExitCode::from(code as u8)
                }
            } else {
                let msg = resp.error.unwrap_or_else(|| "Couldn't open this item.".to_string());
                report_error("Couldn't Open", &msg);
                ExitCode::FAILURE
            }
        }
        Err(_) => match registry.launch_captured(&target, &cli.args) {
            Ok(res) => {
                print!("{}", res.stdout);
                eprint!("{}", res.stderr);
                if res.exit_code == 0 {
                    ExitCode::SUCCESS
                } else {
                    ExitCode::from(res.exit_code as u8)
                }
            }
            Err(err) => {
                report_error(
                    "Couldn't Open",
                    &format!("'{}' couldn't be opened.\n\nTry opening it from Software or your apps menu.\n\nDetails: {}", target, err),
                );
                ExitCode::FAILURE
            }
        },
    }
}
