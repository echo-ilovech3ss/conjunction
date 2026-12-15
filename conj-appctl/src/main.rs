use clap::{Parser, Subcommand};
use conjunction_core::{
    appd_socket_path, ipc::send_appd_request_to_path, AppRegistry, AppdRequest, InstalledApp,
    LeftoverRecord, RegistryItem,
};
use std::path::PathBuf;
use std::process::ExitCode;

#[derive(Parser, Debug)]
#[command(
    name = "conj-appctl",
    version = "0.2.0",
    about = "Conjunction Application Services control interface"
)]
struct Cli {
    #[arg(long, help = "Custom daemon socket path")]
    socket: Option<PathBuf>,

    #[arg(
        long,
        help = "Execute directly without daemon (standalone recovery mode)"
    )]
    standalone: bool,

    #[command(subcommand)]
    command: Commands,
}

#[derive(Subcommand, Debug)]
enum Commands {
    #[command(about = "List installed Conjunction applications")]
    List {
        #[arg(long, help = "Print active applications as a JSON array")]
        json: bool,
    },

    #[command(about = "Inspect an installed application by ID")]
    Inspect {
        #[arg(help = "Application reverse-DNS identifier")]
        id: String,
    },

    #[command(about = "Install a Conjunction .app bundle into user Applications")]
    Install {
        #[arg(help = "Path to .app bundle")]
        path: PathBuf,
    },

    #[command(about = "Uninstall a Conjunction application by ID")]
    Uninstall {
        #[arg(help = "Application reverse-DNS identifier")]
        id: String,

        #[arg(short, long, help = "Confirm removal of package providing multiple applications")]
        yes: bool,

        #[arg(long, help = "Also remove user application data directories")]
        with_data: bool,
    },

    #[command(about = "Launch a Conjunction application by ID or bundle path")]
    Launch {
        #[arg(help = "Application reverse-DNS ID or path to .app bundle")]
        target: String,

        #[arg(
            trailing_var_arg = true,
            allow_hyphen_values = true,
            help = "Arguments to pass to application"
        )]
        args: Vec<String>,
    },

    #[command(about = "List or purge leftover cache/config directories of removed bundles")]
    Leftovers {
        #[command(subcommand)]
        action: LeftoversAction,
    },

    #[command(about = "Reconcile application registry from filesystem state")]
    Reconcile,

    #[command(about = "Ping the conj-appd daemon")]
    Ping,
}

#[derive(Subcommand, Debug)]
enum LeftoversAction {
    #[command(about = "List recorded leftover application data")]
    List,
    #[command(about = "Remove recorded leftover data for an uninstalled bundle ID")]
    Purge {
        #[arg(help = "Bundle ID")]
        id: String,
    },
}

fn main() -> ExitCode {
    let cli = Cli::parse();
    let sock_path = cli.socket.unwrap_or_else(appd_socket_path);

    if cli.standalone {
        return run_standalone(cli.command);
    }

    let req = match &cli.command {
        Commands::List { .. } => AppdRequest::List,
        Commands::Inspect { id } => AppdRequest::Inspect { id: id.clone() },
        Commands::Install { path } => AppdRequest::Install { path: path.clone() },
        Commands::Uninstall { id, yes, with_data } => AppdRequest::Uninstall {
            id: id.clone(),
            yes: *yes,
            with_data: *with_data,
        },
        Commands::Launch { target, args } => AppdRequest::Launch {
            target: target.clone(),
            args: args.clone(),
        },
        Commands::Leftovers { action } => match action {
            LeftoversAction::List => AppdRequest::ListLeftovers,
            LeftoversAction::Purge { id } => AppdRequest::PurgeLeftovers { id: id.clone() },
        },
        Commands::Reconcile => AppdRequest::Reconcile,
        Commands::Ping => AppdRequest::Ping,
    };

    let resp = match send_appd_request_to_path(&sock_path, &req) {
        Ok(r) => r,
        Err(err) => {
            eprintln!("error: {}", err);
            return ExitCode::FAILURE;
        }
    };

    if !resp.success {
        if let Some(err) = resp.error {
            eprintln!("error: {}", err);
        } else {
            eprintln!("error: operation failed");
        }
        return ExitCode::FAILURE;
    }

    match cli.command {
        Commands::List { json } => {
            let items: Vec<RegistryItem> = resp
                .data
                .map(|data| serde_json::from_value(data).unwrap_or_default())
                .unwrap_or_default();
            print_list(&items, json)
        }

        Commands::Inspect { .. } => {
            if let Some(data) = resp.data {
                match serde_json::from_value::<RegistryItem>(data) {
                    Ok(item) => print_inspected_item(&item),
                    Err(e) => {
                        eprintln!("error: failed to parse response: {}", e);
                        ExitCode::FAILURE
                    }
                }
            } else {
                ExitCode::FAILURE
            }
        }

        Commands::Install { .. } => {
            if let Some(data) = resp.data {
                if let Ok(app) = serde_json::from_value::<InstalledApp>(data) {
                    println!("Installed '{}' ({}) successfully", app.name, app.id);
                    println!("Bundle: {}", app.bundle_path.display());
                }
            }
            ExitCode::SUCCESS
        }

        Commands::Uninstall { id, .. } => {
            println!("Uninstalled '{}' successfully", id);
            ExitCode::SUCCESS
        }

        Commands::Launch { .. } => {
            if let Some(data) = resp.data {
                if let Some(stdout) = data.get("stdout").and_then(|s| s.as_str()) {
                    print!("{}", stdout);
                }
                if let Some(stderr) = data.get("stderr").and_then(|s| s.as_str()) {
                    eprint!("{}", stderr);
                }
                let code = data.get("exit_code").and_then(|c| c.as_i64()).unwrap_or(0);
                if code == 0 {
                    ExitCode::SUCCESS
                } else {
                    ExitCode::from(code as u8)
                }
            } else {
                ExitCode::SUCCESS
            }
        }

        Commands::Leftovers { action } => match action {
            LeftoversAction::List => {
                if let Some(data) = resp.data {
                    let records: Vec<LeftoverRecord> = serde_json::from_value(data).unwrap_or_default();
                    print_leftovers(&records);
                }
                ExitCode::SUCCESS
            }
            LeftoversAction::Purge { id } => {
                let count = resp
                    .data
                    .and_then(|d| d.get("removed").and_then(|c| c.as_u64()))
                    .unwrap_or(0);
                println!("Purged {} leftover path(s) for '{}'", count, id);
                ExitCode::SUCCESS
            }
        },

        Commands::Reconcile => {
            println!("Reconciliation complete.");
            ExitCode::SUCCESS
        }

        Commands::Ping => {
            println!("pong");
            ExitCode::SUCCESS
        }
    }
}

fn print_list(items: &[RegistryItem], json: bool) -> ExitCode {
    if !json {
        print_registry_items(items);
        return ExitCode::SUCCESS;
    }
    // Conflicts have no single bundle to launch, so only active apps are listed.
    let apps: Vec<&InstalledApp> = items
        .iter()
        .filter_map(|item| match item {
            RegistryItem::Active(app) => Some(app),
            RegistryItem::Conflict(_) => None,
        })
        .collect();
    match serde_json::to_string(&apps) {
        Ok(text) => {
            println!("{}", text);
            ExitCode::SUCCESS
        }
        Err(e) => {
            eprintln!("error: failed to encode applications: {}", e);
            ExitCode::FAILURE
        }
    }
}

fn print_registry_items(items: &[RegistryItem]) {
    if items.is_empty() {
        println!("No applications installed.");
        return;
    }
    for item in items {
        match item {
            RegistryItem::Active(app) => {
                println!(
                    "{:<32} {:<20} {:<10} [{}] [{}] {}",
                    app.id,
                    app.name,
                    app.version,
                    app.scope,
                    app.backend,
                    app.bundle_path.display()
                );
            }
            RegistryItem::Conflict(conflict) => {
                println!("{:<32} [CONFLICT DETECTED]", conflict.id);
                for candidate in &conflict.candidate_paths {
                    println!("    -> candidate: {}", candidate.display());
                }
            }
        }
    }
}

fn print_inspected_item(item: &RegistryItem) -> ExitCode {
    match item {
        RegistryItem::Active(app) => {
            println!("Application ID:   {}", app.id);
            println!("Name:             {}", app.name);
            println!("Version:          {}", app.version);
            println!("Scope:            {}", app.scope);
            println!("Backend:          {}", app.backend);
            println!("Bundle Path:      {}", app.bundle_path.display());
            println!("Executable Path:  {}", app.executable_path.display());
            if let Some(pkg) = &app.package_name {
                let ver_str = app.package_version.as_deref().map(|v| format!(" {}", v)).unwrap_or_default();
                println!("Package:          {}{}", pkg, ver_str);
            }
            if !app.sibling_apps.is_empty() {
                println!("Sibling Apps:     {}", app.sibling_apps.join(", "));
            }
            if let Some(fp_id) = &app.flatpak_id {
                println!("Flatpak ID:       {}", fp_id);
            }
            if let Some(icon) = &app.icon {
                println!("Icon:             {}", icon);
            }
            if !app.mime_types.is_empty() {
                println!("MIME Types:       {}", app.mime_types.join(", "));
            }
            if !app.url_schemes.is_empty() {
                println!("URL Schemes:      {}", app.url_schemes.join(", "));
            }
            ExitCode::SUCCESS
        }
        RegistryItem::Conflict(conflict) => {
            eprintln!(
                "Conflict: application ID '{}' has multiple candidate bundles:",
                conflict.id
            );
            for candidate in &conflict.candidate_paths {
                eprintln!("  - {}", candidate.display());
            }
            ExitCode::FAILURE
        }
    }
}

fn print_leftovers(records: &[LeftoverRecord]) {
    if records.is_empty() {
        println!("No leftover application data recorded.");
        return;
    }
    for rec in records {
        println!(
            "{:<32} {:<20} {} bytes (removed {})",
            rec.bundle_id, rec.app_name, rec.total_bytes, rec.removed_at
        );
        for p in &rec.paths {
            println!("    [{}] {} ({} B)", p.kind, p.path.display(), p.size_bytes);
        }
    }
}

fn run_standalone(cmd: Commands) -> ExitCode {
    let mut registry = AppRegistry::default_for_user();
    match cmd {
        Commands::List { json } => {
            if let Err(e) = registry.scan_readonly() {
                eprintln!("error: {}", e);
                return ExitCode::FAILURE;
            }
            print_list(&registry.list(), json)
        }
        Commands::Inspect { id } => {
            let _ = registry.scan_readonly();
            match registry.inspect(&id) {
                Ok(item) => print_inspected_item(&item),
                Err(e) => {
                    eprintln!("error: {}", e);
                    ExitCode::FAILURE
                }
            }
        }
        Commands::Install { .. } => {
            eprintln!(
                "error: mutating operation 'install' cannot be performed in standalone mode; start conj-appd to mutate application state"
            );
            ExitCode::FAILURE
        }
        Commands::Uninstall { .. } => {
            eprintln!(
                "error: mutating operation 'uninstall' cannot be performed in standalone mode; start conj-appd to mutate application state"
            );
            ExitCode::FAILURE
        }
        Commands::Reconcile => {
            eprintln!(
                "error: mutating operation 'reconcile' cannot be performed in standalone mode; start conj-appd to mutate application state"
            );
            ExitCode::FAILURE
        }
        Commands::Leftovers { action } => match action {
            LeftoversAction::List => {
                print_leftovers(&registry.list_leftovers());
                ExitCode::SUCCESS
            }
            LeftoversAction::Purge { .. } => {
                eprintln!(
                    "error: mutating operation 'leftovers purge' cannot be performed in standalone mode; start conj-appd"
                );
                ExitCode::FAILURE
            }
        },
        Commands::Launch { target, args } => {
            let _ = registry.scan_readonly();
            match registry.launch_captured(&target, &args) {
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
                    eprintln!("error: {}", e);
                    ExitCode::FAILURE
                }
            }
        }
        Commands::Ping => {
            println!("pong (standalone)");
            ExitCode::SUCCESS
        }
    }
}
