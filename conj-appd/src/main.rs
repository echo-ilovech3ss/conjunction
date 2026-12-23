mod flatpak_store;

use clap::Parser;
use conjunction_core::android::{inspect_apk_file, probe_android_readiness};
use conjunction_core::catalog::{
    built_in_seed_catalog, refresh_local_catalog, CatalogCategory, CatalogIndex, StoreEntry,
};
use conjunction_core::homebrew::{build_brew_args, probe_homebrew};
use conjunction_core::identity::{InstallJournal, InstallPlan, JobPhase, OfferKey};
use conjunction_core::ipc::{
    get_effective_uid, peer_uid_matches, validate_frame_len, IpcErrorCode, RemovalMode,
    MAX_IPC_FRAME_BYTES,
};
use conjunction_core::macos::local_mac_guest_status;
use conjunction_core::runtime_policy::SessionLeaseTracker;
use conjunction_core::watcher::{run_watch_loop_interruptible, AppWatchConfig, WatchStopHandle};
use conjunction_core::windows::WindowsCompatCapabilities;
use conjunction_core::{
    appd_socket_path, system_applications_dir, user_applications_dir, user_state_dir, AppRegistry,
    AppdRequest, AppdResponse,
};
use std::collections::BTreeMap;
use std::fs;
#[cfg(unix)]
use std::io::{BufRead, BufReader, Read, Write};
use std::path::PathBuf;
use std::process::{Command, ExitCode};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{SystemTime, UNIX_EPOCH};

static PLAN_SEQ: AtomicU64 = AtomicU64::new(1);

struct DaemonState {
    registry: AppRegistry,
    journal: InstallJournal,
    journal_path: PathBuf,
    catalog_path: PathBuf,
    plans: BTreeMap<String, InstallPlan>,
    cancel_flags: BTreeMap<String, Arc<AtomicBool>>,
    sessions: SessionLeaseTracker,
    catalog: CatalogIndex,
}

impl DaemonState {
    fn new() -> Self {
        let now_s = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_secs())
            .unwrap_or(0);
        let state_dir = user_state_dir();
        let journal_path = state_dir.join("install-journal.json");
        let catalog_path = state_dir.join("catalog-index.json");
        let mut journal = InstallJournal::load(&journal_path);
        let recovered = journal.recover_after_crash();
        if !recovered.is_empty() {
            log::warn!("Recovered {} incomplete journal jobs after restart", recovered.len());
            let _ = journal.save_atomic(&journal_path);
        }
        let catalog = CatalogIndex::load_verified(&catalog_path)
            .unwrap_or_else(|_| CatalogIndex::build(built_in_seed_catalog(now_s)));
        Self {
            registry: AppRegistry::default_for_user(),
            journal,
            journal_path,
            catalog_path,
            plans: BTreeMap::new(),
            cancel_flags: BTreeMap::new(),
            sessions: SessionLeaseTracker::default(),
            catalog,
        }
    }
}

#[derive(Parser, Debug)]
#[command(name = "conj-appd", version = "0.2.0", about = "Conjunction Application Services daemon")]
struct Cli {
    #[arg(long, help = "Run single reconciliation and exit")]
    oneshot: bool,

    #[arg(long, help = "Custom socket path")]
    socket: Option<PathBuf>,
}

fn main() -> ExitCode {
    env_logger::init();
    let cli = Cli::parse();

    // Ensure ~/Applications exists so inotify can attach immediately
    let user_apps = user_applications_dir();
    let _ = fs::create_dir_all(&user_apps);

    let daemon = Arc::new(Mutex::new(DaemonState::new()));

    if cli.oneshot {
        log::info!("Running oneshot reconciliation...");
        let mut st = daemon.lock().expect("daemon mutex");
        return match st.registry.reconcile() {
            Ok(()) => ExitCode::SUCCESS,
            Err(e) => {
                log::error!("Reconciliation error: {}", e);
                ExitCode::FAILURE
            }
        };
    }

    let sock_path = cli.socket.unwrap_or_else(appd_socket_path);

    #[cfg(unix)]
    {
        use std::os::unix::net::UnixStream;
        if sock_path.exists() {
            if UnixStream::connect(&sock_path).is_ok() {
                eprintln!(
                    "error: conj-appd is already running for this user/session (socket {})",
                    sock_path.display()
                );
                return ExitCode::FAILURE;
            }
            log::warn!("Removing stale socket at {}", sock_path.display());
            let _ = fs::remove_file(&sock_path);
        }
    }

    if let Some(parent) = sock_path.parent() {
        let _ = fs::create_dir_all(parent);
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            let _ = fs::set_permissions(parent, fs::Permissions::from_mode(0o700));
        }
    }

    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        use std::os::unix::net::UnixListener;

        let listener = match UnixListener::bind(&sock_path) {
            Ok(l) => l,
            Err(e) => {
                eprintln!("error: failed to bind socket {}: {}", sock_path.display(), e);
                return ExitCode::FAILURE;
            }
        };
        let _ = fs::set_permissions(&sock_path, fs::Permissions::from_mode(0o600));

        log::info!(
            "Application Services daemon listening at {}",
            sock_path.display()
        );

        // Rebuild all state strictly from disk on startup (no stale database)
        {
            let mut st = daemon.lock().expect("daemon mutex");
            if let Err(e) = st.registry.reconcile() {
                log::error!("Initial reconciliation error: {}", e);
            } else {
                log::info!("Initial reconciliation complete.");
            }
        }

        // Launch real-time interruptible filesystem watcher (zero idle wakeups on Linux)
        let stop_handle = WatchStopHandle::new();
        let stop_watch = stop_handle.clone();
        let state_watch = Arc::clone(&daemon);
        let watch_dirs = vec![user_apps, system_applications_dir()];
        let _watch_thread = std::thread::spawn(move || {
            let cfg = AppWatchConfig {
                dirs: watch_dirs,
                ..AppWatchConfig::default()
            };
            match run_watch_loop_interruptible(cfg, stop_watch, move || {
                if let Ok(mut st) = state_watch.lock() {
                    if let Err(e) = st.registry.reconcile() {
                        log::error!("Watch reconciliation error: {}", e);
                    }
                }
            }) {
                Ok(backend) => log::info!("Watch loop exited cleanly ({:?})", backend),
                Err(e) => log::error!("Watch loop error: {}", e),
            }
        });

        for stream in listener.incoming() {
            match stream {
                Ok(sock) => {
                    let st = Arc::clone(&daemon);
                    std::thread::spawn(move || serve_connection(sock, &st));
                }
                Err(e) => {
                    log::warn!("Connection failed: {}", e);
                }
            }
        }
        stop_handle.stop();
        let _ = _watch_thread.join();
        ExitCode::SUCCESS
    }

    #[cfg(not(unix))]
    {
        let _ = daemon;
        log::warn!("Daemon IPC socket is disabled on non-unix platforms");
        ExitCode::SUCCESS
    }
}

#[cfg(unix)]
fn serve_connection(mut sock: std::os::unix::net::UnixStream, daemon: &Arc<Mutex<DaemonState>>) {
    let uid = get_effective_uid();
    if !peer_uid_matches(&sock, uid) {
        let resp = AppdResponse::err_coded(
            IpcErrorCode::UnauthorizedPeer,
            "peer UID does not match daemon owner",
        );
        let resp_json = serde_json::to_string(&resp).unwrap_or_default();
        let _ = sock.write_all(resp_json.as_bytes());
        let _ = sock.write_all(b"\n");
        let _ = sock.flush();
        return;
    }

    let Ok(read_half) = sock.try_clone() else {
        return;
    };
    let mut reader = BufReader::new(read_half.take((MAX_IPC_FRAME_BYTES + 1) as u64));
    let mut buf = Vec::new();
    if reader.read_until(b'\n', &mut buf).is_err() || buf.is_empty() {
        return;
    }
    if validate_frame_len(&buf).is_err() {
        let resp = AppdResponse::err_coded(
            IpcErrorCode::FrameTooLarge,
            format!("request exceeds {} byte limit", MAX_IPC_FRAME_BYTES),
        );
        let resp_json = serde_json::to_string(&resp).unwrap_or_default();
        let _ = sock.write_all(resp_json.as_bytes());
        let _ = sock.write_all(b"\n");
        let _ = sock.flush();
        return;
    }
    let line = String::from_utf8_lossy(&buf);
    let resp = match serde_json::from_str::<AppdRequest>(&line) {
        Ok(AppdRequest::Launch { target, args }) => launch_unlocked(daemon, &target, &args),
        Ok(AppdRequest::Apply {
            plan_id,
            idempotency_token,
            confirmed,
        }) => apply_and_spawn(daemon, uid, &plan_id, &idempotency_token, confirmed),
        Ok(AppdRequest::CatalogRefresh) => refresh_catalog_unlocked(daemon),
        Ok(AppdRequest::CatalogSearch {
            query,
            category,
            offset,
            limit,
        }) if category.as_deref() == Some("store_updates") => {
            let _ = (query, offset, limit);
            check_store_updates_unlocked(daemon)
        }
        Ok(AppdRequest::Remove {
            id,
            mode: RemovalMode::UninstallProvider,
            confirmed,
        }) if flatpak_store::installed_scope(&id).is_some() => {
            remove_flatpak_unlocked(daemon, &id, confirmed)
        }
        Ok(req) => match daemon.lock() {
            Ok(mut st) => handle_request(&mut st, uid, req),
            Err(_) => AppdResponse::err_coded(IpcErrorCode::Internal, "daemon state unavailable"),
        },
        Err(e) => AppdResponse::err_coded(
            IpcErrorCode::InvalidRequest,
            format!("invalid request JSON: {}", e),
        ),
    };
    let resp_json = serde_json::to_string(&resp).unwrap_or_default();
    let _ = sock.write_all(resp_json.as_bytes());
    let _ = sock.write_all(b"\n");
    let _ = sock.flush();
}

/// Reconciles under the lock, then runs the app against a read-only snapshot so the shared
/// registry (and the filesystem watcher that updates it) is never blocked by a running app.
#[allow(dead_code)]
fn launch_unlocked(daemon: &Mutex<DaemonState>, target: &str, args: &[String]) -> AppdResponse {
    match daemon.lock() {
        Ok(mut st) => {
            if let Err(e) = st.registry.reconcile() {
                return AppdResponse::err(e.to_string());
            }
        }
        Err(_) => return AppdResponse::err("registry unavailable".to_string()),
    }
    let mut snapshot = AppRegistry::default_for_user();
    if let Err(e) = snapshot.scan_readonly() {
        return AppdResponse::err(e.to_string());
    }
    match snapshot.launch_captured(target, args) {
        Ok(res) => AppdResponse::ok(serde_json::to_value(res).unwrap_or_default()),
        Err(e) => {
            // Fall back to direct `flatpak run` if installed on disk even if not yet in registry
            if let Some(scope) = flatpak_store::installed_scope(target) {
                let mut cmd = Command::new("flatpak");
                cmd.arg("run").arg(scope).arg(target).args(args);
                match cmd.spawn() {
                    Ok(_) => AppdResponse::ok(serde_json::json!({
                        "exit_code": 0,
                        "stdout": "",
                        "stderr": "",
                    })),
                    Err(fe) => {
                        log::warn!("flatpak run {} failed: {}", target, fe);
                        AppdResponse::err("Couldn't open this app right now. Try restarting the computer or reinstalling it.")
                    }
                }
            } else {
                AppdResponse::err(e.to_string())
            }
        }
    }
}

#[cfg(unix)]
fn remove_flatpak_unlocked(daemon: &Mutex<DaemonState>, id: &str, confirmed: bool) -> AppdResponse {
    if !confirmed {
        return AppdResponse::err_coded(
            IpcErrorCode::NotConfirmed,
            "Please confirm before removing this app.",
        );
    }
    match flatpak_store::remove(id) {
        Ok(()) => {
            if let Ok(mut st) = daemon.lock() {
                let _ = st.registry.reconcile();
            }
            AppdResponse::ok(serde_json::json!({
                "id": id,
                "mode": RemovalMode::UninstallProvider,
                "provider_uninstalled": true,
                "documents_preserved": true
            }))
        }
        Err(flatpak_store::FlatpakError::Failed(msg)) => AppdResponse::err(msg),
        Err(flatpak_store::FlatpakError::Cancelled) => AppdResponse::err("Removal cancelled."),
    }
}

#[cfg(unix)]
fn check_store_updates_unlocked(daemon: &Mutex<DaemonState>) -> AppdResponse {
    match flatpak_store::pending_updates() {
        Ok(map) => {
            let st = daemon.lock().ok();
            let updates: Vec<serde_json::Value> = map
                .into_iter()
                .map(|(id, version)| {
                    let entry = st.as_ref().and_then(|s| s.catalog.store_find(&id));
                    serde_json::json!({
                        "id": id,
                        "version": version,
                        "name": entry.as_ref().map(|e| e.name.clone()).unwrap_or_else(|| {
                            id.split('.').last().unwrap_or(&id).to_string()
                        }),
                        "summary": entry.as_ref().map(|e| e.summary.clone()).unwrap_or_default(),
                        "icon": entry.as_ref().map(|e| e.icon.clone()).unwrap_or_else(|| id.clone()),
                    })
                })
                .collect();
            AppdResponse::ok(serde_json::json!({
                "updates": updates,
                "error": serde_json::Value::Null,
            }))
        }
        Err(flatpak_store::FlatpakError::Failed(msg)) => AppdResponse::ok(serde_json::json!({
            "updates": [],
            "error": msg,
        })),
        Err(flatpak_store::FlatpakError::Cancelled) => AppdResponse::ok(serde_json::json!({
            "updates": [],
            "error": "Update check was cancelled.",
        })),
    }
}

/// Atomically records an Apply job and executes the provider transaction on a background thread
/// OUTSIDE the DaemonState mutex so searches, progress polling, and Cancel never block.
#[cfg(unix)]
fn apply_and_spawn(
    daemon: &Arc<Mutex<DaemonState>>,
    caller_uid: u32,
    plan_id: &str,
    idempotency_token: &str,
    confirmed: bool,
) -> AppdResponse {
    if !confirmed {
        return AppdResponse::err_coded(
            IpcErrorCode::NotConfirmed,
            "Apply requires confirmed=true for the resolved plan",
        );
    }
    let (job_id, created, plan, cancel_flag) = {
        let Ok(mut st) = daemon.lock() else {
            return AppdResponse::err_coded(IpcErrorCode::Internal, "daemon state unavailable");
        };
        let Some(plan) = st.plans.get(plan_id).cloned() else {
            return AppdResponse::err_coded(IpcErrorCode::StalePlan, "unknown or expired plan");
        };
        if let Err(msg) = plan.is_valid_for(caller_uid, now_ms()) {
            return AppdResponse::err_coded(IpcErrorCode::StalePlan, msg);
        }
        let watched = vec![user_applications_dir(), system_applications_dir()];
        match st
            .journal
            .begin_idempotent(idempotency_token, &plan, None, &watched)
        {
            Ok((job_id, created)) => {
                let flag = st
                    .cancel_flags
                    .entry(job_id.clone())
                    .or_insert_with(|| Arc::new(AtomicBool::new(false)))
                    .clone();
                if created {
                    let msg = match plan.offer_key.provider.as_str() {
                        "flatpak_update" => "Getting ready to update…",
                        _ => "Getting ready to install…",
                    };
                    let _ = st.journal.record_event(
                        &job_id,
                        JobPhase::Staging,
                        0,
                        Some(plan.required_bytes),
                        msg,
                        None,
                    );
                }
                let _ = st.journal.save_atomic(&st.journal_path);
                (job_id, created, plan, flag)
            }
            Err(e) => return AppdResponse::err_coded(IpcErrorCode::Conflict, e),
        }
    };

    if created {
        let daemon_bg = Arc::clone(daemon);
        let job_bg = job_id.clone();
        std::thread::spawn(move || {
            let _ = run_provider_job(&daemon_bg, caller_uid, &job_bg, &plan, &cancel_flag);
        });
    }

    let phase = daemon
        .lock()
        .ok()
        .and_then(|st| st.journal.jobs.get(&job_id).map(|j| j.phase));
    AppdResponse::ok(serde_json::json!({
        "job_id": job_id,
        "created": created,
        "phase": phase,
    }))
}

#[cfg(unix)]
fn run_provider_job(
    daemon: &Mutex<DaemonState>,
    caller_uid: u32,
    job_id: &str,
    plan: &InstallPlan,
    cancel_flag: &AtomicBool,
) -> Result<(), String> {
    let record = |phase: JobPhase, bytes_done: u64, msg: &str, err: Option<String>| {
        if let Ok(mut st) = daemon.lock() {
            let _ = st.journal.record_event(
                job_id,
                phase,
                bytes_done,
                Some(plan.required_bytes),
                msg,
                err,
            );
            let _ = st.journal.save_atomic(&st.journal_path);
        }
    };

    if cancel_flag.load(Ordering::Acquire) {
        record(JobPhase::Cancelled, 0, "Cancelled before starting.", None);
        return Ok(());
    }

    let prov = plan.offer_key.provider.as_str();
    let target = plan.offer_key.upstream_id.as_str();

    if prov == "flatpak" || prov == "flatpak_update" {
        let is_update = prov == "flatpak_update";
        let res = flatpak_store::transact(
            prov,
            target,
            cancel_flag,
            || record(JobPhase::Pending, 0, "Waiting for another app to finish…", None),
            |pct| {
                let label = if is_update {
                    "Updating…"
                } else {
                    "Downloading and installing…"
                };
                record(JobPhase::Staging, pct as u64, label, None);
            },
        );
        return match res {
            Ok(()) => {
                record(JobPhase::Committing, 99, "Finishing up…", None);
                if let Ok(mut st) = daemon.lock() {
                    let _ = st.registry.reconcile();
                }
                let done_msg = if is_update {
                    "Up to date"
                } else {
                    "Ready to open"
                };
                record(JobPhase::Committed, 100, done_msg, None);
                Ok(())
            }
            Err(flatpak_store::FlatpakError::Cancelled) => {
                record(JobPhase::Cancelled, 0, "Cancelled.", None);
                Ok(())
            }
            Err(flatpak_store::FlatpakError::Failed(msg)) => {
                record(JobPhase::Failed, 0, &msg, Some(msg.clone()));
                Err(msg)
            }
        };
    }

    record(
        JobPhase::Staging,
        0,
        &format!("Starting {} transaction for {}", prov, target),
        None,
    );

    let outcome: Result<String, String> = match prov {
        "homebrew" => {
            let probe = probe_homebrew(caller_uid);
            if !probe.safe_to_use {
                Err(probe.reason)
            } else if let Some(brew_bin) = probe.brew_binary {
                let args = build_brew_args("install", target, false)?;
                let out = Command::new(brew_bin)
                    .args(args)
                    .output()
                    .map_err(|e| format!("failed to launch brew: {}", e))?;
                if out.status.success() {
                    Ok(format!("Installed Homebrew formula {}", target))
                } else {
                    Err(String::from_utf8_lossy(&out.stderr).trim().to_string())
                }
            } else {
                Err("Homebrew binary not found".to_string())
            }
        }
        "bundle" => {
            let path = PathBuf::from(target);
            if !path.exists() {
                Err(format!("local bundle path not found: {}", path.display()))
            } else {
                let mut reg = AppRegistry::default_for_user();
                reg.install(&path)
                    .map(|app| format!("Installed bundle {}", app.name))
                    .map_err(|e| e.to_string())
            }
        }
        "fdroid" | "android" => {
            let path = PathBuf::from(target);
            if !path.is_file() {
                Err("This Android app isn't available to download automatically yet. Open a downloaded .apk file to install it.".to_string())
            } else {
                let info = inspect_apk_file(&path, conjunction_core::bundle::host_arch())?;
                if !info.compatible_with_host {
                    Err(info
                        .abi_mismatch_reason
                        .unwrap_or_else(|| "This Android app isn't compatible with this computer's processor.".to_string()))
                } else {
                    let readiness = probe_android_readiness();
                    if !readiness.eligible {
                        Err("Android app support isn't set up on this computer yet.".to_string())
                    } else {
                        let out = Command::new("waydroid")
                            .args(["app", "install", target])
                            .output()
                            .map_err(|e| format!("failed to launch waydroid: {}", e))?;
                        if out.status.success() {
                            Ok(format!("Installed Android app {}", target))
                        } else {
                            Err(String::from_utf8_lossy(&out.stderr).trim().to_string())
                        }
                    }
                }
            }
        }
        "mac_paired" => Err(
            "This app is made for macOS. Pair a Mac in Settings to use it from here."
                .to_string(),
        ),
        "windows" => Err(format!(
            "To install '{}', download its Windows installer (.exe or .msi) and double-click it.",
            target
        )),
        other => Err(format!("Automatic install isn't supported for '{}' yet.", other)),
    };

    if cancel_flag.load(Ordering::Acquire) {
        record(JobPhase::Cancelled, 0, "Cancelled.", None);
        return Ok(());
    }

    match outcome {
        Ok(msg) => {
            record(JobPhase::Committing, plan.required_bytes, "Finishing up…", None);
            if let Ok(mut st) = daemon.lock() {
                let _ = st.registry.reconcile();
            }
            record(JobPhase::Committed, plan.required_bytes, &msg, None);
            Ok(())
        }
        Err(err) => {
            record(JobPhase::Failed, 0, "Couldn't install this app", Some(err.clone()));
            Err(err)
        }
    }
}

#[cfg(unix)]
fn refresh_catalog_unlocked(daemon: &Mutex<DaemonState>) -> AppdResponse {
    let refresh_error = flatpak_store::refresh_app_list().err().map(|e| match e {
        flatpak_store::FlatpakError::Failed(m) => m,
        flatpak_store::FlatpakError::Cancelled => "Cancelled.".to_string(),
    });
    let prev_gen = daemon.lock().map(|s| s.catalog.generation).unwrap_or(0);
    let now_s = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    let fresh = refresh_local_catalog(prev_gen, now_s);
    let count = fresh.items.len();
    let gen_num = fresh.generation;
    let is_live = if let Ok(mut st) = daemon.lock() {
        let _ = CatalogIndex::save_generation_atomic(&st.catalog_path, fresh.clone());
        st.catalog = CatalogIndex::build(fresh);
        st.catalog.store_is_live()
    } else {
        false
    };
    AppdResponse::ok(serde_json::json!({
        "generation": gen_num,
        "item_count": count,
        "is_live": is_live,
        "refresh_error": refresh_error,
    }))
}

fn store_entry_json(entry: StoreEntry) -> serde_json::Value {
    let installed = entry.provider == "flatpak" && flatpak_store::installed_scope(&entry.id).is_some();
    let mut v = serde_json::to_value(entry).unwrap_or_default();
    if let Some(obj) = v.as_object_mut() {
        obj.insert("installed".to_string(), serde_json::Value::Bool(installed));
    }
    v
}

fn now_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0)
}

#[allow(dead_code)]
fn handle_request(st: &mut DaemonState, caller_uid: u32, req: AppdRequest) -> AppdResponse {
    match req {
        AppdRequest::Ping => AppdResponse::ok(serde_json::json!("pong")),

        AppdRequest::List => match st.registry.reconcile() {
            Ok(()) => {
                let items = st.registry.list();
                AppdResponse::ok(serde_json::to_value(items).unwrap_or_default())
            }
            Err(e) => AppdResponse::err(e.to_string()),
        },

        AppdRequest::Inspect { id } => match st.registry.reconcile() {
            Ok(()) => match st.registry.inspect(&id) {
                Ok(item) => AppdResponse::ok(serde_json::to_value(item).unwrap_or_default()),
                Err(e) => AppdResponse::err(e.to_string()),
            },
            Err(e) => AppdResponse::err(e.to_string()),
        },

        AppdRequest::Install { path } => match st.registry.install(&path) {
            Ok(app) => AppdResponse::ok(serde_json::to_value(app).unwrap_or_default()),
            Err(e) => AppdResponse::err(e.to_string()),
        },

        AppdRequest::Uninstall { id, yes, with_data } => {
            match st.registry.uninstall_with_options_and_data(&id, yes, with_data) {
                Ok(()) => AppdResponse::ok(
                    serde_json::json!({ "uninstalled": id, "with_data": with_data }),
                ),
                Err(e) => AppdResponse::err(e.to_string()),
            }
        }

        AppdRequest::Launch { target, args } => match st.registry.reconcile() {
            Ok(()) => match st.registry.launch_captured(&target, &args) {
                Ok(launch_res) => {
                    AppdResponse::ok(serde_json::to_value(launch_res).unwrap_or_default())
                }
                Err(e) => AppdResponse::err(e.to_string()),
            },
            Err(e) => AppdResponse::err(e.to_string()),
        },

        AppdRequest::Reconcile => match st.registry.reconcile() {
            Ok(()) => AppdResponse::ok(serde_json::json!({ "reconciled": true })),
            Err(e) => AppdResponse::err(e.to_string()),
        },

        AppdRequest::ListLeftovers => {
            let leftovers = st.registry.list_leftovers();
            AppdResponse::ok(serde_json::to_value(leftovers).unwrap_or_default())
        }

        AppdRequest::PurgeLeftovers { id } => match st.registry.purge_leftovers(&id) {
            Ok(count) => AppdResponse::ok(serde_json::json!({ "id": id, "removed": count })),
            Err(e) => AppdResponse::err(e.to_string()),
        },

        AppdRequest::Resolve {
            target,
            provider,
            scope,
            version: _,
        } => {
            let prov = provider.unwrap_or_else(|| "bundle".to_string());
            if prov == "flatpak" && !conjunction_core::package::is_valid_flatpak_id(&target) {
                return AppdResponse::err_coded(
                    IpcErrorCode::InvalidRequest,
                    "This app identifier isn't valid.",
                );
            }
            if prov == "flatpak_update"
                && target != flatpak_store::ALL_APPS
                && !conjunction_core::package::is_valid_flatpak_id(&target)
            {
                return AppdResponse::err_coded(
                    IpcErrorCode::InvalidRequest,
                    "This app identifier isn't valid.",
                );
            }
            if !OfferKey::is_safe_id(&target) && !PathBuf::from(&target).exists() {
                return AppdResponse::err_coded(
                    IpcErrorCode::InvalidRequest,
                    format!("unsafe or invalid target identifier: {}", target),
                );
            }
            let effective_scope = scope.unwrap_or_else(|| "user".to_string());
            if effective_scope != "user" && effective_scope != "system" {
                return AppdResponse::err_coded(
                    IpcErrorCode::InvalidRequest,
                    "scope must be 'user' or 'system'",
                );
            }
            let is_fp = prov == "flatpak" || prov == "flatpak_update";
            let t = now_ms();
            let seq = PLAN_SEQ.fetch_add(1, Ordering::Relaxed);
            let offer_key = OfferKey {
                provider: prov,
                origin: if is_fp {
                    "flathub".to_string()
                } else {
                    "local".to_string()
                },
                upstream_id: target
                    .chars()
                    .map(|c| {
                        if c.is_ascii_alphanumeric() || matches!(c, '.' | '_' | '-') {
                            c
                        } else {
                            '_'
                        }
                    })
                    .collect(),
                channel: "stable".to_string(),
                arch: conjunction_core::bundle::host_arch().to_string(),
                scope: effective_scope,
            };
            if let Err(e) = offer_key.validate() {
                return AppdResponse::err_coded(IpcErrorCode::InvalidRequest, e);
            }
            let plan_id = format!("plan_{}_{}", t, seq);
            let plan = InstallPlan {
                plan_id: plan_id.clone(),
                caller_uid,
                offer_key,
                target_version: "resolved".to_string(),
                expected_sha256: None,
                required_bytes: if is_fp { 100 } else { 0 },
                rollback_supported: true,
                permission_diff: vec![],
                touched_apps: vec![],
                created_at_ms: t,
                expires_at_ms: t.saturating_add(300_000),
            };
            st.plans.insert(plan_id, plan.clone());
            AppdResponse::ok(serde_json::to_value(plan).unwrap_or_default())
        }

        AppdRequest::Apply {
            plan_id,
            idempotency_token,
            confirmed,
        } => {
            if !confirmed {
                return AppdResponse::err_coded(
                    IpcErrorCode::NotConfirmed,
                    "Apply requires confirmed=true for the resolved plan",
                );
            }
            let Some(plan) = st.plans.get(&plan_id).cloned() else {
                return AppdResponse::err_coded(IpcErrorCode::StalePlan, "unknown or expired plan");
            };
            if let Err(msg) = plan.is_valid_for(caller_uid, now_ms()) {
                return AppdResponse::err_coded(IpcErrorCode::StalePlan, msg);
            }
            let watched = vec![user_applications_dir(), system_applications_dir()];
            match st
                .journal
                .begin_idempotent(&idempotency_token, &plan, None, &watched)
            {
                Ok((job_id, created)) => {
                    let _ = st.journal.save_atomic(&st.journal_path);
                    AppdResponse::ok(serde_json::json!({
                        "job_id": job_id,
                        "created": created,
                        "phase": st.journal.jobs.get(&job_id).map(|j| j.phase),
                    }))
                }
                Err(e) => AppdResponse::err_coded(IpcErrorCode::Conflict, e),
            }
        }

        AppdRequest::Watch {
            job_id,
            after_sequence,
        } => match st.journal.watch(&job_id, after_sequence) {
            Ok(events) => AppdResponse::ok(serde_json::to_value(events).unwrap_or_default()),
            Err(e) => AppdResponse::err_coded(IpcErrorCode::NotFound, e),
        },

        AppdRequest::Cancel { job_id } => {
            if let Some(flag) = st.cancel_flags.get(&job_id) {
                flag.store(true, Ordering::Release);
            }
            match st.journal.cancel(&job_id) {
                Ok(staging) => {
                    if let Some(dir) = staging {
                        let _ = fs::remove_dir_all(dir);
                    }
                    let _ = st.journal.save_atomic(&st.journal_path);
                    AppdResponse::ok(serde_json::json!({ "job_id": job_id, "cancelled": true }))
                }
                Err(e) => AppdResponse::err_coded(IpcErrorCode::Conflict, e),
            }
        }

        AppdRequest::Remove {
            id,
            mode,
            confirmed,
        } => {
            if !confirmed && matches!(mode, RemovalMode::UninstallProvider | RemovalMode::EraseAppData)
            {
                return AppdResponse::err_coded(
                    IpcErrorCode::NotConfirmed,
                    "UninstallProvider and EraseAppData require confirmed=true",
                );
            }
            match mode {
                RemovalMode::RemoveShortcut | RemovalMode::TrashBundle => AppdResponse::ok(
                    serde_json::json!({
                        "id": id,
                        "mode": mode,
                        "provider_uninstalled": false,
                        "documents_preserved": true
                    }),
                ),
                RemovalMode::UninstallProvider => {
                    match st.registry.uninstall_with_options_and_data(&id, true, false) {
                        Ok(()) => AppdResponse::ok(serde_json::json!({
                            "id": id,
                            "mode": mode,
                            "provider_uninstalled": true,
                            "documents_preserved": true
                        })),
                        Err(e) => AppdResponse::err(e.to_string()),
                    }
                }
                RemovalMode::EraseAppData => match st.registry.purge_leftovers(&id) {
                    Ok(removed) => AppdResponse::ok(serde_json::json!({
                        "id": id,
                        "mode": mode,
                        "removed_paths": removed
                    })),
                    Err(e) => AppdResponse::err(e.to_string()),
                },
            }
        }

        AppdRequest::ListJobs { offset, limit } => {
            let cap = limit.clamp(1, 200);
            let total = st.journal.jobs.len();
            let page: Vec<_> = st.journal.jobs.values().skip(offset).take(cap).cloned().collect();
            AppdResponse::ok(serde_json::json!({ "total": total, "jobs": page }))
        }

        AppdRequest::SessionStatus => {
            let active: Vec<_> = st.sessions.sessions().values().cloned().collect();
            AppdResponse::ok(serde_json::json!({
                "profile": st.sessions.profile,
                "pressure": st.sessions.pressure.state(),
                "active_sessions": active,
            }))
        }

        AppdRequest::CompatibilityProbe => AppdResponse::ok(serde_json::json!({
            "windows": WindowsCompatCapabilities::probe(),
            "android": probe_android_readiness(),
            "homebrew": probe_homebrew(caller_uid),
            "macos_local_guest": local_mac_guest_status(),
        })),

        AppdRequest::CatalogSearch {
            query,
            category,
            offset,
            limit,
        } => {
            let is_live = st.catalog.store_is_live();
            match category.as_deref() {
                Some("store_home") => {
                    let groups: Vec<serde_json::Value> = st
                        .catalog
                        .store_home()
                        .into_iter()
                        .map(|(id, title, apps)| {
                            let apps_json: Vec<serde_json::Value> =
                                apps.into_iter().map(store_entry_json).collect();
                            serde_json::json!({ "id": id, "title": title, "apps": apps_json })
                        })
                        .collect();
                    let total: usize = groups
                        .iter()
                        .map(|g| g.get("apps").and_then(|a| a.as_array()).map(|a| a.len()).unwrap_or(0))
                        .sum();
                    AppdResponse::ok(serde_json::json!({
                        "generation": st.catalog.generation,
                        "is_live": is_live,
                        "total": total,
                        "groups": groups,
                        "results": [],
                    }))
                }
                Some("store_item") => {
                    let item = st.catalog.store_find(&query).map(store_entry_json);
                    AppdResponse::ok(serde_json::json!({
                        "generation": st.catalog.generation,
                        "is_live": is_live,
                        "item": item,
                    }))
                }
                Some("store") => {
                    let (total, entries) =
                        st.catalog.store_search(&query, None, false, offset, limit, false);
                    let results: Vec<serde_json::Value> =
                        entries.into_iter().map(store_entry_json).collect();
                    AppdResponse::ok(serde_json::json!({
                        "generation": st.catalog.generation,
                        "is_live": is_live,
                        "total": total,
                        "results": results,
                    }))
                }
                Some("store_advanced") => {
                    let (total, entries) =
                        st.catalog.store_search(&query, None, true, offset, limit, false);
                    let results: Vec<serde_json::Value> =
                        entries.into_iter().map(store_entry_json).collect();
                    AppdResponse::ok(serde_json::json!({
                        "generation": st.catalog.generation,
                        "is_live": is_live,
                        "total": total,
                        "results": results,
                    }))
                }
                Some(c) if c.starts_with("store_group:") => {
                    let gid = c.trim_start_matches("store_group:");
                    let (total, entries) =
                        st.catalog.store_search(&query, Some(gid), false, offset, limit, false);
                    let results: Vec<serde_json::Value> =
                        entries.into_iter().map(store_entry_json).collect();
                    AppdResponse::ok(serde_json::json!({
                        "generation": st.catalog.generation,
                        "is_live": is_live,
                        "group": gid,
                        "total": total,
                        "results": results,
                    }))
                }
                _ => {
                    let cat = category.as_deref().and_then(|c| match c {
                        "apps" => Some(CatalogCategory::Apps),
                        "games" => Some(CatalogCategory::Games),
                        "cli" => Some(CatalogCategory::Cli),
                        _ => None,
                    });
                    let (total, results) = st.catalog.search(&query, cat, offset, limit);
                    AppdResponse::ok(serde_json::json!({
                        "generation": st.catalog.generation,
                        "is_live": is_live,
                        "total": total,
                        "results": results,
                    }))
                }
            }
        }

        AppdRequest::CatalogRefresh => {
            let prev_gen = st.catalog.generation;
            let now_s = SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .map(|d| d.as_secs())
                .unwrap_or(0);
            let fresh = refresh_local_catalog(prev_gen, now_s);
            let count = fresh.items.len();
            let gen_num = fresh.generation;
            let _ = CatalogIndex::save_generation_atomic(&st.catalog_path, fresh.clone());
            st.catalog = CatalogIndex::build(fresh);
            AppdResponse::ok(serde_json::json!({
                "generation": gen_num,
                "item_count": count,
                "is_live": st.catalog.store_is_live(),
            }))
        }

        AppdRequest::AcquireRuntimeSession {
            runtime_key,
            install_id,
        } => {
            let out = st
                .sessions
                .acquire_start(&runtime_key, caller_uid, &install_id, now_ms());
            AppdResponse::ok(serde_json::json!({ "outcome": format!("{:?}", out) }))
        }

        AppdRequest::ReleaseRuntimeSession {
            runtime_key,
            install_id,
        } => {
            st.sessions.revoke_lease(
                &runtime_key,
                &install_id,
                conjunction_core::runtime_policy::LeaseKind::Foreground,
                now_ms(),
            );
            let due = st.sessions.due_for_stop(now_ms());
            AppdResponse::ok(serde_json::json!({ "due_for_stop": due }))
        }
    }
}
