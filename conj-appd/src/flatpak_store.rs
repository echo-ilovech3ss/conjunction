//! Runs `flatpak` for the store: per-user Flathub setup, installs/updates with real progress,
//! removal, and plain-English errors.
//!
//! Everything is installed for the current user (`--user`), so nobody is ever asked for an
//! administrator password just to get an app. System-wide apps are still opened, updated and
//! removed correctly when they exist.

use std::collections::BTreeMap;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc;
use std::sync::Mutex;
use std::time::{Duration, Instant};

const FLATHUB_LOCAL: &str = "/etc/flatpak/remotes.d/flathub.flatpakrepo";
const FLATHUB_URL: &str = "https://dl.flathub.org/repo/flathub.flatpakrepo";

/// Target name for "update everything".
pub const ALL_APPS: &str = "all-apps";

/// One flatpak transaction at a time; the others wait and say so.
static FLATPAK_BUSY: Mutex<()> = Mutex::new(());
/// Separate from installs so opening the store never waits for a long download.
static REFRESH_BUSY: Mutex<()> = Mutex::new(());

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum FlatpakError {
    Cancelled,
    /// Already worded for people; the technical text goes to the log.
    Failed(String),
}

fn flatpak() -> Command {
    let mut c = Command::new("flatpak");
    // Progress lines and errors are parsed, so ask for untranslated text.
    c.env("LC_ALL", "C.UTF-8").env("LANGUAGE", "C").stdin(Stdio::null());
    c
}

fn user_root() -> PathBuf {
    if let Some(dir) = std::env::var_os("FLATPAK_USER_DIR") {
        return PathBuf::from(dir);
    }
    match std::env::var_os("XDG_DATA_HOME").filter(|d| !d.is_empty()) {
        Some(d) => PathBuf::from(d).join("flatpak"),
        None => conjunction_core::get_user_home().join(".local/share/flatpak"),
    }
}

/// `--user` or `--system` when the app is installed there.
pub fn installed_scope(id: &str) -> Option<&'static str> {
    if !conjunction_core::package::is_valid_flatpak_id(id) {
        return None;
    }
    if user_root().join("app").join(id).join("current").exists() {
        Some("--user")
    } else if Path::new("/var/lib/flatpak/app").join(id).join("current").exists() {
        Some("--system")
    } else {
        None
    }
}

/// Turns flatpak's stderr into something a person can act on.
pub fn friendly_error(raw: &str) -> String {
    let l = raw.to_lowercase();
    let any = |needles: &[&str]| needles.iter().any(|n| l.contains(n));
    let msg = if any(&["no space left", "not enough disk space", "needs more space", "min-free-space"]) {
        "There isn't enough free space on this computer. Delete some files or remove apps you don't use, then try again."
    } else if any(&[
        "could not resolve", "couldn't resolve", "could not connect", "failed to connect",
        "couldn't connect", "network is unreachable", "timed out", "timeout", "connection reset",
        "temporary failure in name resolution", "no route to host", "unable to connect",
    ]) {
        "You seem to be offline. Check your internet connection, then try again."
    } else if any(&["nothing matches", "no remote refs found", "not found in remote", "no such ref"]) {
        "This app isn't available for this computer right now."
    } else if any(&["not allowed for user", "not authorized", "permission denied", "authentication"]) {
        "You don't have permission to do that. Ask the person who set up this computer."
    } else if any(&["gpg", "signature", "corrupt", "checksum"]) {
        "The download was damaged or couldn't be checked, so nothing was changed. Please try again."
    } else if any(&["502", "503", "504", "500", "server returned", "too many requests", "429"]) {
        "The app download service is busy right now. Please try again in a few minutes."
    } else if any(&["is masked", "end-of-life"]) {
        "This app is no longer offered by its makers."
    } else {
        "Something went wrong and nothing was changed. Please try again."
    };
    msg.to_string()
}

/// Reads "Installing 3/8… ████ 42%" and returns (step, steps, percent of this step).
pub fn parse_progress(line: &str) -> Option<(u32, u32, u32)> {
    let t = line.trim();
    let rest = ["Installing", "Updating", "Uninstalling"]
        .iter()
        .find_map(|p| t.strip_prefix(p))?
        .trim_start();
    let (mut step, mut steps) = (1, 1);
    if let Some((a, b)) = rest.split_once('/') {
        if let Ok(n) = a.trim().parse::<u32>() {
            let digits: String = b.chars().take_while(|c| c.is_ascii_digit()).collect();
            step = n;
            steps = digits.parse().ok()?;
        }
    }
    let pct = match rest.find('%') {
        Some(i) => {
            let rev: String = rest[..i].chars().rev().take_while(|c| c.is_ascii_digit()).collect();
            rev.chars().rev().collect::<String>().parse().unwrap_or(0)
        }
        None => 0,
    };
    (steps > 0 && step > 0 && step <= steps).then_some((step, steps, pct.min(100)))
}

/// Runs one flatpak command, reporting overall percent (0-99) as it goes.
fn run(
    args: &[&str],
    cancel: Option<&AtomicBool>,
    mut on_progress: impl FnMut(u32),
) -> Result<(), FlatpakError> {
    let mut child = flatpak()
        .args(args)
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| {
            log::error!("cannot start flatpak: {}", e);
            FlatpakError::Failed(
                "The app installer is missing on this computer. Install the latest system update, then try again."
                    .to_string(),
            )
        })?;
    let mut stdout = child.stdout.take().expect("piped stdout");
    let mut stderr = child.stderr.take().expect("piped stderr");
    let err_thread = std::thread::spawn(move || {
        let mut s = Vec::new();
        let _ = stderr.read_to_end(&mut s);
        String::from_utf8_lossy(&s).into_owned()
    });
    let (tx, rx) = mpsc::channel::<String>();
    std::thread::spawn(move || {
        let (mut buf, mut line) = ([0u8; 4096], Vec::new());
        while let Ok(n) = stdout.read(&mut buf) {
            if n == 0 {
                break;
            }
            for &b in &buf[..n] {
                // flatpak redraws its progress with either \r or \n depending on version
                if b == b'\n' || b == b'\r' {
                    let _ = tx.send(String::from_utf8_lossy(&line).into_owned());
                    line.clear();
                } else {
                    line.push(b);
                }
            }
        }
    });
    let mut last = 0;
    let status = loop {
        if cancel.is_some_and(|c| c.load(Ordering::Acquire)) {
            let _ = child.kill();
            let _ = child.wait();
            return Err(FlatpakError::Cancelled);
        }
        match rx.recv_timeout(Duration::from_millis(200)) {
            Ok(line) => {
                if let Some((step, steps, pct)) = parse_progress(&line) {
                    let overall = (((step - 1) * 100 + pct) / steps).min(99);
                    if overall > last {
                        last = overall;
                        on_progress(overall);
                    }
                }
            }
            Err(mpsc::RecvTimeoutError::Timeout) => {}
            Err(mpsc::RecvTimeoutError::Disconnected) => break child.wait(),
        }
    };
    let err = err_thread.join().unwrap_or_default();
    match status {
        Ok(s) if s.success() => Ok(()),
        _ => {
            log::warn!("flatpak {:?} failed: {}", args, err.trim());
            Err(FlatpakError::Failed(friendly_error(&err)))
        }
    }
}

/// Makes sure this user can install from Flathub without administrator rights.
/// (The image only configures the system-wide remote, which `--user` installs can't see.)
pub fn ensure_flathub() -> Result<(), FlatpakError> {
    let known = flatpak()
        .args(["remotes", "--user", "--columns=name"])
        .output()
        .map(|o| String::from_utf8_lossy(&o.stdout).lines().any(|l| l.trim() == "flathub"))
        .unwrap_or(false);
    if known {
        return Ok(());
    }
    let from = if Path::new(FLATHUB_LOCAL).is_file() { FLATHUB_LOCAL } else { FLATHUB_URL };
    run(&["remote-add", "--user", "--if-not-exists", "flathub", from], None, |_| {})
}

/// Downloads the app list and icons.
pub fn refresh_app_list() -> Result<(), FlatpakError> {
    let _guard = REFRESH_BUSY.lock().unwrap_or_else(|p| p.into_inner());
    ensure_flathub()?;
    run(&["update", "--user", "--appstream", "flathub"], None, |_| {})
}

/// Installs or updates. `on_wait` is called once when another install is still running.
pub fn transact(
    provider: &str,
    target: &str,
    cancel: &AtomicBool,
    mut on_wait: impl FnMut(),
    mut on_progress: impl FnMut(u32),
) -> Result<(), FlatpakError> {
    let mut told = false;
    let _guard = loop {
        match FLATPAK_BUSY.try_lock() {
            Ok(g) => break g,
            Err(std::sync::TryLockError::Poisoned(p)) => break p.into_inner(),
            Err(std::sync::TryLockError::WouldBlock) => {}
        }
        if cancel.load(Ordering::Acquire) {
            return Err(FlatpakError::Cancelled);
        }
        if !told {
            told = true;
            on_wait();
        }
        std::thread::sleep(Duration::from_millis(250));
    };
    if provider == "flatpak" {
        if installed_scope(target).is_some() {
            return Ok(());
        }
        ensure_flathub()?;
        run(&["install", "--user", "-y", "flathub", target], Some(cancel), on_progress)?;
        // Trust the disk, not the exit code: "Open" must work after this.
        return if installed_scope(target).is_some() {
            Ok(())
        } else {
            Err(FlatpakError::Failed(friendly_error("")))
        };
    }
    if target != ALL_APPS {
        let scope = installed_scope(target).ok_or_else(|| {
            FlatpakError::Failed("This app is no longer installed on this computer.".to_string())
        })?;
        return run(&["update", scope, "-y", target], Some(cancel), on_progress);
    }
    let has_system = std::fs::read_dir("/var/lib/flatpak/app")
        .map(|mut d| d.next().is_some())
        .unwrap_or(false);
    let share = if has_system { 2 } else { 1 };
    run(&["update", "--user", "-y"], Some(cancel), |p| on_progress(p / share))?;
    if has_system {
        run(&["update", "--system", "-y", "--noninteractive"], Some(cancel), |p| {
            on_progress(50 + p / 2)
        })?;
    }
    Ok(())
}

/// Uninstalls one app. Settings in `~/.var/app` stay, so reinstalling picks up where it left off.
pub fn remove(id: &str) -> Result<(), FlatpakError> {
    let Some(scope) = installed_scope(id) else {
        return Ok(());
    };
    // Don't hold the user up behind a long install; flatpak has its own locking.
    run(&["uninstall", scope, "-y", id], None, |_| {})
}

/// Apps with a newer version available: id -> new version (may be empty).
pub fn pending_updates() -> Result<BTreeMap<String, String>, FlatpakError> {
    let mut out = BTreeMap::new();
    let mut error = None;
    let started = Instant::now();
    for scope in ["--user", "--system"] {
        let res = flatpak()
            .args(["remote-ls", "--updates", "--app", scope, "--columns=application,version"])
            .output();
        match res {
            Ok(o) if o.status.success() => {
                for line in String::from_utf8_lossy(&o.stdout).lines() {
                    let mut cols = line.split('\t');
                    let id = cols.next().unwrap_or("").trim();
                    if installed_scope(id).is_some() {
                        out.insert(id.to_string(), cols.next().unwrap_or("").trim().to_string());
                    }
                }
            }
            Ok(o) => {
                let raw = String::from_utf8_lossy(&o.stderr).into_owned();
                log::warn!("update check ({}) failed: {}", scope, raw.trim());
                error = Some(FlatpakError::Failed(friendly_error(&raw)));
            }
            Err(e) => {
                log::warn!("update check failed: {}", e);
                error = Some(FlatpakError::Failed(friendly_error("")));
            }
        }
    }
    log::debug!("update check took {:?}", started.elapsed());
    match error {
        Some(e) if out.is_empty() => Err(e),
        _ => Ok(out),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_real_flatpak_progress() {
        assert_eq!(parse_progress("Installing 1/8… ███▏   11%"), Some((1, 8, 11)));
        assert_eq!(
            parse_progress("Installing 8/8… ████████████████████ 100%  2.5\u{a0}MB/s  00:00"),
            Some((8, 8, 100))
        );
        assert_eq!(parse_progress("Installing 2/8…"), Some((2, 8, 0)));
        assert_eq!(parse_progress("Updating… 40%"), Some((1, 1, 40)));
        assert_eq!(parse_progress("Looking for matches…"), None);
        assert_eq!(parse_progress("Installation complete."), None);
    }

    #[test]
    fn errors_never_show_technical_text() {
        let raw = "error: Unable to load summary from remote flathub: While fetching https://dl.flathub.org/repo/summary.idx: [6] Could not resolve hostname";
        let m = friendly_error(raw);
        assert!(m.contains("offline"), "{}", m);
        assert!(friendly_error("error: Nothing matches org.x.Y in remote flathub").contains("isn't available"));
        for r in [raw, "error: weird", "No space left on device"] {
            let f = friendly_error(r).to_lowercase();
            for bad in ["flatpak", "error:", "remote", "runtime"] {
                assert!(!f.contains(bad), "{:?} leaks {:?}", f, bad);
            }
        }
    }
}
