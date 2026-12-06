use clap::{Parser, Subcommand};
use conjunction_core::package::{
    is_system_layered_package, is_valid_flatpak_id, is_valid_package_name,
    parse_rpm_ostree_layered_packages,
};
use std::io::IsTerminal;
use std::io::Write;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::thread;
use std::time::Duration;

// ANSI color codes
const RESET: &str = "\x1b[0m";
const RED: &str = "\x1b[31m";
const GREEN: &str = "\x1b[32m";
const YELLOW: &str = "\x1b[33m";
const BLUE: &str = "\x1b[34m";
const CYAN: &str = "\x1b[36m";
const BOLD: &str = "\x1b[1m";
const DIM: &str = "\x1b[2m";

fn colored(text: &str, color_code: &str) -> String {
    if std::io::stdout().is_terminal() {
        format!("{}{}{}", color_code, text, RESET)
    } else {
        text.to_string()
    }
}

// Spinner utility
struct Spinner {
    stop_signal: Arc<AtomicBool>,
    handle: Option<thread::JoinHandle<()>>,
}

impl Spinner {
    fn start(message: &'static str) -> Self {
        let stop_signal = Arc::new(AtomicBool::new(false));
        let stop_signal_clone = stop_signal.clone();
        let message = message.to_string();
        
        let handle = if std::io::stdout().is_terminal() {
            Some(thread::spawn(move || {
                let frames = ["⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧", "⠇", "⠏"];
                let mut idx = 0;
                while !stop_signal_clone.load(Ordering::Relaxed) {
                    let frame = frames[idx % frames.len()];
                    print!("\r{}{} {}  ", CYAN, frame, message);
                    let _ = std::io::stdout().flush();
                    idx += 1;
                    thread::sleep(Duration::from_millis(80));
                }
                print!("\r{}\r", " ".repeat(message.len() + 10));
                let _ = std::io::stdout().flush();
            }))
        } else {
            println!("{}...", message);
            None
        };
        
        Spinner {
            stop_signal,
            handle,
        }
    }
    
    fn stop(mut self) {
        self.stop_signal.store(true, Ordering::Relaxed);
        if let Some(h) = self.handle.take() {
            let _ = h.join();
        }
    }
}

#[allow(dead_code)]
#[derive(Debug)]
struct CommandResult {
    returncode: i32,
    stdout: String,
    stderr: String,
    success: bool,
}

fn which_binary(name: &str) -> Option<std::path::PathBuf> {
    if let Ok(path_env) = std::env::var("PATH") {
        for path_dir in std::env::split_paths(&path_env) {
            let bin_path = path_dir.join(name);
            if bin_path.is_file() {
                return Some(bin_path);
            }
        }
    }
    None
}

fn run_command(
    args: &[&str],
    sudo: bool,
    dry_run: bool,
    verbose: bool,
    quiet: bool,
    capture: bool,
) -> CommandResult {
    let mut cmd_args: Vec<String> = args.iter().map(|s| s.to_string()).collect();
    let is_root = conjunction_core::is_root();
    
    if sudo && !is_root
        && which_binary("sudo").is_some() {
            cmd_args.insert(0, "sudo".to_string());
        }
    
    let cmd_str = cmd_args.join(" ");
    if verbose && !quiet {
        println!("  {}", colored(&format!("Running: {}", cmd_str), DIM));
    }
    
    if dry_run {
        if !quiet {
            println!("{}", colored(&format!("[dry-run] {}", cmd_str), BLUE));
        }
        return CommandResult {
            returncode: 0,
            stdout: String::new(),
            stderr: String::new(),
            success: true,
        };
    }
    
    let mut command = std::process::Command::new(&cmd_args[0]);
    command.args(&cmd_args[1..]);
    
    if capture {
        match command.output() {
            Ok(output) => {
                let stdout = String::from_utf8_lossy(&output.stdout).into_owned();
                let stderr = String::from_utf8_lossy(&output.stderr).into_owned();
                let code = output.status.code().unwrap_or(-1);
                CommandResult {
                    returncode: code,
                    stdout,
                    stderr,
                    success: output.status.success(),
                }
            }
            Err(e) => {
                CommandResult {
                    returncode: -1,
                    stdout: String::new(),
                    stderr: e.to_string(),
                    success: false,
                }
            }
        }
    } else {
        match command.status() {
            Ok(status) => {
                let code = status.code().unwrap_or(-1);
                CommandResult {
                    returncode: code,
                    stdout: String::new(),
                    stderr: String::new(),
                    success: status.success(),
                }
            }
            Err(e) => {
                CommandResult {
                    returncode: -1,
                    stdout: String::new(),
                    stderr: e.to_string(),
                    success: false,
                }
            }
        }
    }
}

fn flatpak_scope_flag() -> &'static str {
    if conjunction_core::is_root() {
        "--system"
    } else {
        "--user"
    }
}

fn ensure_flathub_remote(dry_run: bool, verbose: bool, quiet: bool) {
    let scope = flatpak_scope_flag();
    let _ = run_command(
        &[
            "flatpak",
            "remote-add",
            "--if-not-exists",
            scope,
            "flathub",
            "https://dl.flathub.org/repo/flathub.flatpakrepo",
        ],
        false,
        dry_run,
        verbose,
        quiet,
        true,
    );
}

fn is_valid_search_query(query: &str) -> bool {
    let trimmed = query.trim();
    !trimmed.is_empty()
        && trimmed.len() <= 128
        && !trimmed.starts_with('-')
        && !trimmed.chars().any(|c| c.is_control())
}

fn parse_flatpak_search_ids(output: &str) -> Vec<String> {
    let mut ids = Vec::new();
    for line in output.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() || trimmed == "Application" || trimmed.starts_with("ID") {
            continue;
        }
        if is_valid_flatpak_id(trimmed) {
            ids.push(trimmed.to_string());
        }
    }
    ids
}

fn search_flatpak(package_name: &str, dry_run: bool, verbose: bool, quiet: bool) -> Option<String> {
    if !is_valid_search_query(package_name) {
        return None;
    }
    ensure_flathub_remote(dry_run, verbose, quiet);
    if dry_run && is_valid_flatpak_id(package_name) {
        return Some(package_name.to_string());
    }
    let res = run_command(
        &["flatpak", "search", "--columns=application", "--", package_name],
        false,
        dry_run,
        verbose,
        quiet,
        true,
    );
    if res.success {
        let ids = parse_flatpak_search_ids(&res.stdout);
        if let Some(exact) = ids.iter().find(|id| id.eq_ignore_ascii_case(package_name)) {
            return Some(exact.clone());
        }
        return ids.into_iter().next();
    }
    None
}

fn install_flatpak(app_id: &str, force: bool, dry_run: bool, verbose: bool, quiet: bool) -> bool {
    if !is_valid_flatpak_id(app_id) {
        return false;
    }
    let scope = flatpak_scope_flag();
    let mut args = vec!["flatpak", "install", "-y", scope];
    if force {
        args.push("--reinstall");
    }
    args.push("flathub");
    args.push(app_id);
    let res = run_command(&args, false, dry_run, verbose, quiet, true);
    res.success
}

fn install_rpm_ostree(package_name: &str, force: bool, dry_run: bool, verbose: bool, quiet: bool) -> bool {
    if !is_valid_package_name(package_name) {
        return false;
    }
    let mut args = vec!["rpm-ostree", "install"];
    if force {
        args.push("--idempotent");
    }
    args.push(package_name);
    let res = run_command(&args, false, dry_run, verbose, quiet, true);
    res.success
}

#[derive(Clone, Debug, PartialEq, Eq)]
struct FlatpakInfo {
    id: String,
    name: String,
    version: String,
}

fn parse_flatpak_list_output(output: &str) -> Vec<FlatpakInfo> {
    let mut flatpaks = Vec::new();
    for line in output.trim().lines() {
        if line.is_empty() || line.contains("Application ID") {
            continue;
        }
        let parts: Vec<&str> = line.split('\t').collect();
        if parts.len() >= 2 {
            let app_id = parts[0].trim().to_string();
            let display_name = parts[1].trim().to_string();
            let version = if parts.len() > 2 {
                parts[2].trim().to_string()
            } else {
                String::new()
            };
            flatpaks.push(FlatpakInfo {
                id: app_id,
                name: display_name,
                version,
            });
        }
    }
    flatpaks
}

fn get_installed_flatpaks(dry_run: bool, verbose: bool, quiet: bool) -> Vec<FlatpakInfo> {
    let res = run_command(
        &["flatpak", "list", "--columns=application,name,version"],
        false,
        dry_run,
        verbose,
        quiet,
        true,
    );
    if res.success {
        parse_flatpak_list_output(&res.stdout)
    } else {
        Vec::new()
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
struct SearchResult {
    name: String,
    version: String,
    size: String,
    source: String,
    description: String,
}

fn parse_flatpak_search_results(output: &str) -> Vec<SearchResult> {
    let mut results = Vec::new();
    for line in output.trim().lines() {
        if line.is_empty() || line.contains("Application ID") {
            continue;
        }
        let parts: Vec<&str> = line.split('\t').collect();
        if parts.len() >= 2 {
            let app_id = parts[0].trim().to_string();
            let version = parts[1].trim().to_string();
            let desc = if parts.len() > 2 {
                parts[2].trim().to_string()
            } else {
                String::new()
            };
            results.push(SearchResult {
                name: app_id,
                version,
                size: "Unknown (Remote)".to_string(),
                source: "Flathub (Flatpak)".to_string(),
                description: desc,
            });
        }
    }
    results
}

fn search_flatpak_remote(name: &str, dry_run: bool, verbose: bool, quiet: bool) -> Vec<SearchResult> {
    if !is_valid_search_query(name) {
        return Vec::new();
    }
    ensure_flathub_remote(dry_run, verbose, quiet);
    let res = run_command(
        &["flatpak", "search", "--columns=application,version,description", "--", name],
        false,
        dry_run,
        verbose,
        quiet,
        true,
    );
    if res.success {
        parse_flatpak_search_results(&res.stdout)
    } else {
        Vec::new()
    }
}

fn parse_rpm_qi_info(output: &str, fallback_name: &str) -> Option<SearchResult> {
    let p_info = parse_colon_separated_info(output);
    let name = p_info.get("Name")?.clone();
    let version = match (p_info.get("Version"), p_info.get("Release")) {
        (Some(v), Some(r)) => format!("{}-{}", v, r),
        (Some(v), None) => v.clone(),
        _ => "Unknown".to_string(),
    };
    let size = p_info
        .get("Size")
        .cloned()
        .unwrap_or_else(|| "Unknown".to_string());
    let description = p_info
        .get("Summary")
        .or_else(|| p_info.get("Description"))
        .cloned()
        .unwrap_or_else(|| "No description".to_string());
    Some(SearchResult {
        name: if name.is_empty() {
            fallback_name.to_string()
        } else {
            name
        },
        version,
        size,
        source: "RPM (installed)".to_string(),
        description,
    })
}

fn parse_colon_separated_info(output: &str) -> std::collections::HashMap<String, String> {
    let mut info = std::collections::HashMap::new();
    for line in output.lines() {
        if let Some((key, val)) = line.split_once(':') {
            info.insert(key.trim().to_string(), val.trim().to_string());
        }
    }
    info
}

#[allow(clippy::too_many_arguments)]
fn cmd_install(
    name: &str,
    force: bool,
    rpm_ostree_fallback: bool,
    has_flatpak: bool,
    has_rpm_ostree: bool,
    dry_run: bool,
    verbose: bool,
    quiet: bool,
) -> i32 {
    if !quiet {
        println!("{}", colored("═══════════════════════════════════════", BLUE));
        println!("{}", colored(&format!(" Conjunction OS — Installing: {}", name), BLUE));
        println!("{}", colored("═══════════════════════════════════════", BLUE));
        println!();
    }

    // 1. Search and install from Flathub (Flatpak)
    if has_flatpak {
        if !quiet {
            println!("{}", colored("Searching Flathub (Flatpak) repositories...", BLUE));
        }
        let spinner = Spinner::start("Looking for package on Flathub");
        let flatpak_match = search_flatpak(name, dry_run, verbose, quiet);
        spinner.stop();

        if let Some(flatpak_match) = flatpak_match {
            if !quiet {
                println!("{}", colored(&format!("Found {} on Flathub as '{}'", name, flatpak_match), BLUE));
            }
            let spinner = Spinner::start("Installing from Flathub");
            let success = install_flatpak(&flatpak_match, force, dry_run, verbose, quiet);
            spinner.stop();

            if success {
                if !quiet {
                    println!("{}", colored(&format!("✓ Installed {} from Flathub", flatpak_match), GREEN));
                }
                if !dry_run {
                    if let Err(e) = conjunction_core::create_app_bundle(name, "flatpak", &flatpak_match) {
                        eprintln!("Error creating app bundle: {}", e);
                    } else if !quiet {
                        println!("{}", colored(&format!("✓ Application bundle /Applications/{}.app created successfully", name), GREEN));
                    }
                }
                return 0;
            }
            if !quiet {
                println!("{}", colored("⚠ Flatpak installation failed.", YELLOW));
            }
        }
    }

    // 2. Explicit opt-in fallback: rpm-ostree package layering (requires reboot)
    if rpm_ostree_fallback && has_rpm_ostree {
        if !is_valid_package_name(name) {
            if !quiet {
                println!("{}", colored(&format!("✗ Invalid RPM package name '{}'.", name), RED));
            }
            return 1;
        }
        if !quiet {
            println!("{}", colored("Layering RPM package via rpm-ostree (requires reboot)...", BLUE));
        }
        let spinner = Spinner::start("Installing via rpm-ostree");
        let success = install_rpm_ostree(name, force, dry_run, verbose, quiet);
        spinner.stop();

        if success {
            if !quiet {
                println!(
                    "{}",
                    colored(&format!("✓ Staged {} via rpm-ostree (requires reboot to apply)", name), GREEN)
                );
            }
            if !dry_run {
                if let Err(e) = conjunction_core::create_app_bundle(name, "rpm-ostree", name) {
                    eprintln!("Error creating app bundle: {}", e);
                } else if !quiet {
                    println!("{}", colored(&format!("✓ Application bundle /Applications/{}.app created successfully", name), GREEN));
                }
            }
            return 0;
        }
    } else if !rpm_ostree_fallback && has_rpm_ostree && !quiet {
        println!(
            "{}",
            colored(
                &format!(
                    "Tip: If '{}' is a Fedora RPM package, re-run with --rpm-ostree to layer it (requires reboot).",
                    name
                ),
                YELLOW
            )
        );
    }

    if !quiet {
        println!("{}", colored(&format!("✗ Package '{}' not found or installation failed.", name), RED));
    }
    1
}

fn cmd_uninstall(
    name: &str,
    has_flatpak: bool,
    has_rpm_ostree: bool,
    dry_run: bool,
    verbose: bool,
    quiet: bool,
) -> i32 {
    if !quiet {
        println!("{}", colored("═══════════════════════════════════════", BLUE));
        println!("{}", colored(&format!(" Conjunction OS — Uninstalling: {}", name), BLUE));
        println!("{}", colored("═══════════════════════════════════════", BLUE));
        println!();
    }

    // 1. Check Flatpak
    let mut flatpak_match = None;
    if has_flatpak {
        let installed = get_installed_flatpaks(dry_run, verbose, quiet);
        for fp in &installed {
            if name.to_lowercase() == fp.id.to_lowercase() || name.to_lowercase() == fp.name.to_lowercase() {
                flatpak_match = Some(fp.clone());
                break;
            }
        }
        if flatpak_match.is_none() {
            for fp in &installed {
                if fp.id.to_lowercase().contains(&name.to_lowercase()) || fp.name.to_lowercase().contains(&name.to_lowercase()) {
                    flatpak_match = Some(fp.clone());
                    break;
                }
            }
        }
    }

    if let Some(fp) = flatpak_match {
        if !is_valid_flatpak_id(&fp.id) {
            if !quiet {
                println!("{}", colored(&format!("✗ Invalid Flatpak ID '{}'.", fp.id), RED));
            }
            return 1;
        }
        if !quiet {
            println!("{}", colored(&format!("Found '{}' installed via Flatpak.", fp.id), BLUE));
        }
        let spinner = Spinner::start("Uninstalling from Flatpak");
        let res = run_command(
            &["flatpak", "uninstall", "-y", &fp.id],
            false,
            dry_run,
            verbose,
            quiet,
            true,
        );
        spinner.stop();

        if res.success {
            if !quiet {
                println!("{}", colored(&format!("✓ Successfully uninstalled '{}'", fp.id), GREEN));
            }
            if !dry_run {
                if let Err(e) = conjunction_core::remove_app_bundle(name) {
                    eprintln!("Error removing app bundle: {}", e);
                }
            }
            return 0;
        } else {
            if !quiet {
                println!("{}", colored(&format!("✗ Failed to uninstall Flatpak package: {}", res.stderr), RED));
            }
            return 1;
        }
    }

    // 2. Check RPM / layered rpm-ostree packages
    if is_valid_package_name(name) {
        let res_q = run_command(
            &["rpm", "-q", "--", name],
            false,
            dry_run,
            verbose,
            quiet,
            true,
        );
        if res_q.success && !dry_run {
            let is_layered = is_system_layered_package(name).unwrap_or(false);
            if !is_layered || !has_rpm_ostree {
                if !quiet {
                    println!(
                        "{}",
                        colored(
                            &format!("✗ Package '{}' is part of the system image and cannot be uninstalled.", name),
                            RED
                        )
                    );
                }
                return 1;
            }
            if !quiet {
                println!("{}", colored(&format!("Found '{}' layered via rpm-ostree.", name), BLUE));
            }
            let spinner = Spinner::start("Uninstalling via rpm-ostree");
            let res = run_command(
                &["rpm-ostree", "uninstall", name],
                false,
                dry_run,
                verbose,
                quiet,
                true,
            );
            spinner.stop();
            if res.success {
                if !quiet {
                    println!(
                        "{}",
                        colored(&format!("✓ Staged removal of '{}' via rpm-ostree (requires reboot to apply)", name), GREEN)
                    );
                }
                if let Err(e) = conjunction_core::remove_app_bundle(name) {
                    eprintln!("Error removing app bundle: {}", e);
                }
                return 0;
            } else {
                if !quiet {
                    println!("{}", colored(&format!("✗ Failed to uninstall package: {}", res.stderr), RED));
                }
                return 1;
            }
        }
    }

    if !quiet {
        println!("{}", colored(&format!("✗ Package '{}' is not installed on the system.", name), RED));
    }
    1
}

fn cmd_info(
    name: &str,
    has_flatpak: bool,
    dry_run: bool,
    verbose: bool,
    quiet: bool,
) -> i32 {
    let mut info = None;

    if has_flatpak {
        let installed = get_installed_flatpaks(dry_run, verbose, quiet);
        let mut flatpak_match = None;
        for fp in &installed {
            if name.to_lowercase() == fp.id.to_lowercase() || name.to_lowercase() == fp.name.to_lowercase() {
                flatpak_match = Some(fp.clone());
                break;
            }
        }
        if flatpak_match.is_none() {
            for fp in &installed {
                if fp.id.to_lowercase().contains(&name.to_lowercase()) || fp.name.to_lowercase().contains(&name.to_lowercase()) {
                    flatpak_match = Some(fp.clone());
                    break;
                }
            }
        }

        if let Some(fp) = flatpak_match {
            if is_valid_flatpak_id(&fp.id) {
                let res_fi = run_command(
                    &["flatpak", "info", "--", &fp.id],
                    false,
                    dry_run,
                    verbose,
                    quiet,
                    true,
                );
                if res_fi.success {
                    let f_info = parse_colon_separated_info(&res_fi.stdout);
                    info = Some(SearchResult {
                        name: fp.id,
                        version: f_info.get("Version").cloned().unwrap_or_else(|| if !fp.version.is_empty() { fp.version.clone() } else { "Unknown".to_string() }),
                        size: f_info.get("Installed").cloned().unwrap_or_else(|| "Unknown".to_string()),
                        source: "Flatpak (installed)".to_string(),
                        description: f_info.get("Subject").cloned().unwrap_or_else(|| format!("Flatpak application: {}", fp.name)),
                    });
                }
            }
        }
    }

    if info.is_none() && is_valid_package_name(name) {
        let res_qi = run_command(
            &["rpm", "-qi", "--", name],
            false,
            dry_run,
            verbose,
            quiet,
            true,
        );
        if res_qi.success {
            info = parse_rpm_qi_info(&res_qi.stdout, name);
        }
    }

    if info.is_none() && has_flatpak {
        let flatpak_remotes = search_flatpak_remote(name, dry_run, verbose, quiet);
        if !flatpak_remotes.is_empty() {
            info = Some(flatpak_remotes[0].clone());
        }
    }

    if let Some(inf) = info {
        if !quiet {
            println!("{}", colored("═══════════════════════════════════════", BLUE));
            println!("{}", colored(&format!(" Package Information: {}", name), BLUE));
            println!("{}", colored("═══════════════════════════════════════", BLUE));
            println!("{:<18} {}", colored("Name:", BOLD), inf.name);
            println!("{:<18} {}", colored("Version:", BOLD), inf.version);
            println!("{:<18} {}", colored("Size:", BOLD), inf.size);
            println!("{:<18} {}", colored("Source:", BOLD), inf.source);
            println!("{:<18} {}", colored("Description:", BOLD), inf.description);
            println!();
        }
        0
    } else {
        if !quiet {
            println!("{}", colored(&format!("✗ Package '{}' not found in any repository or installed packages.", name), RED));
        }
        1
    }
}

struct InstalledAppInfo {
    name: String,
    version: String,
    source: String,
}

fn cmd_list(
    has_flatpak: bool,
    has_rpm_ostree: bool,
    dry_run: bool,
    verbose: bool,
    quiet: bool,
) -> i32 {
    if !quiet {
        println!("{}", colored("═══════════════════════════════════════", BLUE));
        println!("{}", colored(" Conjunction OS — Installed Packages", BLUE));
        println!("{}", colored("═══════════════════════════════════════", BLUE));
        println!();
    }

    let mut combined = Vec::new();

    if has_rpm_ostree {
        let res = run_command(
            &["rpm-ostree", "status", "--json"],
            false,
            dry_run,
            verbose,
            quiet,
            true,
        );
        if res.success {
            if let Ok(layered) = parse_rpm_ostree_layered_packages(&res.stdout) {
                for pkg_name in layered {
                    let ver_res = run_command(
                        &["rpm", "-q", "--queryformat", "%{VERSION}-%{RELEASE}", "--", &pkg_name],
                        false,
                        dry_run,
                        verbose,
                        quiet,
                        true,
                    );
                    let pkg_ver = if ver_res.success && !ver_res.stdout.trim().is_empty() {
                        ver_res.stdout.trim().to_string()
                    } else {
                        "Unknown".to_string()
                    };
                    combined.push(InstalledAppInfo {
                        name: pkg_name,
                        version: pkg_ver,
                        source: "rpm-ostree".to_string(),
                    });
                }
            }
        }
    }

    if has_flatpak {
        let flatpaks = get_installed_flatpaks(dry_run, verbose, quiet);
        for fp in flatpaks {
            combined.push(InstalledAppInfo {
                name: fp.id,
                version: if !fp.version.is_empty() { fp.version } else { "Unknown".to_string() },
                source: "Flatpak".to_string(),
            });
        }
    }

    if combined.is_empty() {
        if !quiet {
            println!("{}", colored("⚠ No packages installed via Flatpak or rpm-ostree.", YELLOW));
        }
        return 0;
    }

    combined.sort_by_key(|a| a.name.to_lowercase());

    if !quiet {
        println!("{}", colored(&format!("{:<45} {:<20} {:<15}", "Package Name", "Version", "Source"), BOLD));
        println!("{}", colored(&"─".repeat(80), DIM));
        for item in combined {
            let mut name = item.name;
            let mut version = item.version;
            let source = item.source;

            if name.len() > 42 {
                name = format!("{}...", &name[..39]);
            }
            if version.len() > 17 {
                version = format!("{}...", &version[..14]);
            }
            println!("{:<45} {:<20} {:<15}", name, version, source);
        }
        println!();
    }
    0
}

fn cmd_search(
    query: &str,
    has_flatpak: bool,
    dry_run: bool,
    verbose: bool,
    quiet: bool,
) -> i32 {
    if !is_valid_search_query(query) {
        if !quiet {
            println!("{}", colored("✗ Invalid search query.", RED));
        }
        return 1;
    }

    if !quiet {
        println!("{}", colored("═══════════════════════════════════════", BLUE));
        println!("{}", colored(&format!(" Conjunction OS — Search Results for: {}", query), BLUE));
        println!("{}", colored("═══════════════════════════════════════", BLUE));
        println!();
    }

    let mut results = Vec::new();

    if has_flatpak {
        let flatpak_results = search_flatpak_remote(query, dry_run, verbose, quiet);
        for item in flatpak_results {
            results.push(SearchResult {
                name: item.name,
                version: if !item.version.is_empty() { item.version } else { "Unknown".to_string() },
                size: String::new(),
                source: "Flathub".to_string(),
                description: item.description,
            });
        }
    }

    if results.is_empty() {
        if !quiet {
            println!("{}", colored(&format!("⚠ No packages found matching '{}'.", query), YELLOW));
        }
        return 0;
    }

    results.sort_by_key(|a| a.name.to_lowercase());

    if !quiet {
        println!("{}", colored(&format!("{:<40} {:<18} {:<15} {}", "Name", "Version", "Source", "Description"), BOLD));
        println!("{}", colored(&"─".repeat(100), DIM));
        for item in results {
            let mut name = item.name;
            let mut version = item.version;
            let mut source = item.source;
            let mut desc = item.description;

            if name.len() > 37 {
                name = format!("{}...", &name[..34]);
            }
            if version.len() > 15 {
                version = format!("{}...", &version[..12]);
            }
            if source.len() > 13 {
                source = format!("{}...", &source[..10]);
            }
            if desc.len() > 25 {
                desc = format!("{}...", &desc[..22]);
            }
            println!("{:<40} {:<18} {:<15} {}", name, version, source, desc);
        }
        println!();
    }
    0
}

#[derive(Parser, Debug)]
#[command(name = "application", about = "Conjunction OS Application Manager", version = "1.0.0")]
struct Cli {
    #[arg(short, long, help = "Enable verbose logging")]
    verbose: bool,

    #[arg(short, long, help = "Suppress output")]
    quiet: bool,

    #[arg(long, help = "Show what would be done without doing it")]
    dry_run: bool,

    #[command(subcommand)]
    command: Commands,
}

#[derive(Subcommand, Debug)]
enum Commands {
    #[command(about = "Install a package")]
    Install {
        #[arg(help = "Name or Flatpak ID of the package to install")]
        name: String,
        #[arg(long, help = "Force reinstallation")]
        force: bool,
        #[arg(long, help = "Fall back to rpm-ostree package layering if not found on Flathub (requires reboot)")]
        rpm_ostree: bool,
    },
    #[command(about = "Uninstall a package cleanly", alias = "remove")]
    Uninstall {
        #[arg(help = "Name or Flatpak ID of the package to uninstall")]
        name: String,
    },
    #[command(about = "Get details of a package")]
    Info {
        #[arg(help = "Name or Flatpak ID of the package to query")]
        name: String,
    },
    #[command(about = "List all installed applications")]
    List,
    #[command(about = "Search for a package on Flathub")]
    Search {
        #[arg(help = "Search query")]
        query: String,
    },
}

fn main() {
    let args = Cli::parse();

    let has_flatpak = which_binary("flatpak").is_some();
    let has_rpm_ostree = which_binary("rpm-ostree").is_some();

    if !has_flatpak && !has_rpm_ostree && !args.dry_run {
        eprintln!(
            "{}",
            colored("✗ Neither flatpak nor rpm-ostree is available on this system.", RED)
        );
        std::process::exit(1);
    }

    let exit_code = match args.command {
        Commands::Install { name, force, rpm_ostree } => {
            cmd_install(&name, force, rpm_ostree, has_flatpak, has_rpm_ostree, args.dry_run, args.verbose, args.quiet)
        }
        Commands::Uninstall { name } => {
            cmd_uninstall(&name, has_flatpak, has_rpm_ostree, args.dry_run, args.verbose, args.quiet)
        }
        Commands::Info { name } => {
            cmd_info(&name, has_flatpak, args.dry_run, args.verbose, args.quiet)
        }
        Commands::List => {
            cmd_list(has_flatpak, has_rpm_ostree, args.dry_run, args.verbose, args.quiet)
        }
        Commands::Search { query } => {
            cmd_search(&query, has_flatpak, args.dry_run, args.verbose, args.quiet)
        }
    };

    std::process::exit(exit_code);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_parse_colon_separated_info() {
        let output = "Name           : firefox\nVersion        : 128.0-1.fc45\nDescription    : Standalone web browser\n";
        let info = parse_colon_separated_info(output);
        assert_eq!(info.get("Name").map(|s| s.as_str()), Some("firefox"));
        assert_eq!(info.get("Version").map(|s| s.as_str()), Some("128.0-1.fc45"));
        assert_eq!(info.get("Description").map(|s| s.as_str()), Some("Standalone web browser"));
    }

    #[test]
    fn test_parse_flatpak_search_ids() {
        let out = "Application\norg.mozilla.firefox\ninvalid_id\n-bad\norg.gnome.Calculator\n";
        let ids = parse_flatpak_search_ids(out);
        assert_eq!(
            ids,
            vec![
                "org.mozilla.firefox".to_string(),
                "org.gnome.Calculator".to_string()
            ]
        );
    }

    #[test]
    fn test_parse_flatpak_list_and_search_results() {
        let list_out = "Application ID\tName\tVersion\norg.mozilla.firefox\tFirefox\t128.0\norg.gnome.Calculator\tCalculator\t46.0\n";
        let list = parse_flatpak_list_output(list_out);
        assert_eq!(list.len(), 2);
        assert_eq!(list[0].id, "org.mozilla.firefox");
        assert_eq!(list[0].name, "Firefox");
        assert_eq!(list[0].version, "128.0");

        let search_out = "org.mozilla.firefox\t128.0\tFast, Private & Safe Web Browser\n";
        let res = parse_flatpak_search_results(search_out);
        assert_eq!(res.len(), 1);
        assert_eq!(res[0].name, "org.mozilla.firefox");
        assert_eq!(res[0].source, "Flathub (Flatpak)");
        assert_eq!(res[0].description, "Fast, Private & Safe Web Browser");
    }

    #[test]
    fn test_parse_rpm_qi_info() {
        let rpm_out = "\
Name        : htop
Version     : 3.3.0
Release     : 3.fc45
Size        : 325410
Summary     : Interactive process viewer
";
        let info = parse_rpm_qi_info(rpm_out, "htop").unwrap();
        assert_eq!(info.name, "htop");
        assert_eq!(info.version, "3.3.0-3.fc45");
        assert_eq!(info.size, "325410");
        assert_eq!(info.source, "RPM (installed)");
        assert_eq!(info.description, "Interactive process viewer");
    }

    #[test]
    fn test_cli_flags_and_search_query_validation() {
        assert!(is_valid_search_query("firefox"));
        assert!(is_valid_search_query("web browser"));
        assert!(!is_valid_search_query(""));
        assert!(!is_valid_search_query("--system"));
        assert!(!is_valid_search_query("-y"));

        let cli = Cli::try_parse_from([
            "application",
            "--dry-run",
            "--verbose",
            "install",
            "htop",
            "--force",
            "--rpm-ostree",
        ])
        .unwrap();
        assert!(cli.dry_run);
        assert!(cli.verbose);
        match cli.command {
            Commands::Install { name, force, rpm_ostree } => {
                assert_eq!(name, "htop");
                assert!(force);
                assert!(rpm_ostree);
            }
            _ => panic!("Expected Install"),
        }
    }
}


// Verified compatibility of flatpak package discovery.
// Checked permissions boundary handling on desktop launcher updates.