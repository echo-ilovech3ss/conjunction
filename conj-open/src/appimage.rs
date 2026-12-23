//! Turns a downloaded `.AppImage` into an ordinary app in `~/Applications`.

use conjunction_core::bundle::{host_arch, Bundle};
use std::fs;
use std::io::Read;
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

pub fn is_appimage(path: &Path) -> bool {
    path.is_file() && path.extension().is_some_and(|e| e.eq_ignore_ascii_case("appimage"))
}

/// The processor an ELF file was built for, or None when it isn't a program at all.
pub fn elf_arch(path: &Path) -> Option<&'static str> {
    let mut head = [0u8; 20];
    fs::File::open(path).ok()?.read_exact(&mut head).ok()?;
    if &head[..4] != b"\x7fELF" {
        return None;
    }
    Some(match u16::from_le_bytes([head[18], head[19]]) {
        62 => "x86_64",
        183 => "aarch64",
        _ => "other",
    })
}

#[derive(Debug, PartialEq)]
pub struct AppInfo {
    pub name: String,
    pub id: String,
    pub version: String,
    /// What the app's windows call themselves, so the Dock can match them to it.
    pub window_class: String,
}

fn slug(s: &str) -> String {
    let mut out = String::new();
    for c in s.chars() {
        if c.is_ascii_alphanumeric() {
            out.push(c.to_ascii_lowercase());
        } else if !out.ends_with('-') {
            out.push('-');
        }
    }
    out.trim_matches('-').to_string()
}

/// A name that is safe to use as a folder name.
fn folder_name(s: &str) -> String {
    let clean: String = s.chars().map(|c| if c == '/' || c.is_control() { ' ' } else { c }).collect();
    clean.trim().trim_start_matches('.').trim().chars().take(80).collect()
}

/// Reads name and version from the app's own menu entry; falls back to the file name.
pub fn app_info(desktop: Option<&str>, file_stem: &str) -> AppInfo {
    let mut in_entry = false;
    let (mut name, mut version, mut window_class) = (String::new(), String::new(), String::new());
    for line in desktop.unwrap_or("").lines().map(str::trim) {
        if line.starts_with('[') {
            in_entry = line == "[Desktop Entry]";
        } else if let (true, Some((key, value))) = (in_entry, line.split_once('=')) {
            match key.trim() {
                "Name" => name = folder_name(value),
                "StartupWMClass" => window_class = value.trim().chars().filter(|c| !c.is_control()).collect(),
                "X-AppImage-Version" => version = value.trim().chars().filter(|c| !c.is_control()).collect(),
                _ => {}
            }
        }
    }
    if name.is_empty() {
        // "Some_App-1.2.3-x86_64" -> "Some App"
        let base = file_stem.split(['-', '_']).take_while(|p| !p.starts_with(|c: char| c.is_ascii_digit()));
        name = folder_name(&base.collect::<Vec<_>>().join(" "));
    }
    if name.is_empty() {
        name = "App".into();
    }
    let mut tail = slug(&name);
    if tail.is_empty() {
        tail = "app".into();
    }
    AppInfo { id: format!("appimage.{tail}"), name, version: if version.is_empty() { "1.0".into() } else { version }, window_class }
}

/// Finds the app's picture inside an extracted AppImage, never following links out of it.
fn find_icon(root: &Path) -> Option<(PathBuf, &'static str)> {
    let real_root = root.canonicalize().ok()?;
    let mut candidates = vec![root.join(".DirIcon")];
    let mut rest: Vec<_> = fs::read_dir(root).ok()?.flatten().map(|e| e.path()).collect();
    rest.sort();
    candidates.extend(rest.into_iter().filter(|p| p.extension().is_some_and(|e| e == "svg" || e == "png")));
    candidates.into_iter().find_map(|p| {
        let real = p.canonicalize().ok().filter(|r| r.starts_with(&real_root) && r.is_file())?;
        let mut head = Vec::new();
        fs::File::open(&real).ok()?.take(512).read_to_end(&mut head).ok()?;
        if head.starts_with(b"\x89PNG") {
            Some((real, "png"))
        } else if String::from_utf8_lossy(&head).trim_start().starts_with('<') {
            Some((real, "svg"))
        } else {
            None
        }
    })
}

/// Where dangling links at the top of an extracted AppImage point, as paths inside it.
fn missing_link_targets(root: &Path) -> Vec<String> {
    let mut found: Vec<String> = fs::read_dir(root)
        .into_iter()
        .flatten()
        .flatten()
        .map(|e| e.path())
        .filter(|p| !p.exists())
        .filter_map(|p| {
            let mut target = fs::read_link(p).ok()?;
            while let Ok(next) = fs::read_link(root.join(&target)) {
                target = target.parent()?.join(next);
            }
            let plain = target.components().all(|c| matches!(c, std::path::Component::Normal(_)));
            plain.then(|| target.to_str().map(String::from)).flatten()
        })
        .collect();
    found.sort();
    found.dedup();
    found
}

fn toml_str(s: &str) -> String {
    let clean: String = s.chars().filter(|c| !c.is_control()).collect();
    format!("\"{}\"", clean.replace('\\', "\\\\").replace('"', "\\\""))
}

/// Writes the bundle files around an already copied payload.
fn write_bundle(stage: &Path, info: &AppInfo, extracted: &Path) -> Result<(), String> {
    let icon = match find_icon(extracted) {
        Some((src, ext)) => {
            let rel = format!("Contents/Resources/icon.{ext}");
            fs::create_dir_all(stage.join("Contents/Resources")).map_err(|e| e.to_string())?;
            fs::copy(src, stage.join(&rel)).map_err(|e| e.to_string())?;
            format!("icon = \"{rel}\"\n")
        }
        None => "icon = \"application-x-executable\"\n".into(),
    };
    let toml = format!(
        "bundle_format = \"conjunction.app/2\"\nid = {}\nname = {}\nversion = {}\nexecutable = \"{PAYLOAD}\"\n\
         architectures = [{}]\nruntime = \"appimage\"\nwindow_class = {}\n{icon}\n[appimage]\npayload = \"{PAYLOAD}\"\n\
         extract_and_run_fallback = true\n",
        toml_str(&info.id),
        toml_str(&info.name),
        toml_str(&info.version),
        toml_str(host_arch()),
        toml_str(&info.window_class),
    );
    fs::write(stage.join("Contents/Info.toml"), toml).map_err(|e| e.to_string())
}

const PAYLOAD: &str = "Contents/MacOS/app.AppImage";

/// Copies the AppImage into `applications` as `<Name>.app` and returns the new app.
/// Adding a newer download of the same app replaces the old one.
pub fn add_to_applications(source: &Path, applications: &Path) -> Result<PathBuf, String> {
    fs::create_dir_all(applications).map_err(|e| e.to_string())?;
    // No ".app" ending yet, so nothing picks up a half-copied app.
    let stage = applications.join(format!(".adding-{}", std::process::id()));
    let result = stage_and_move(source, applications, &stage);
    let _ = fs::remove_dir_all(&stage);
    result
}

fn stage_and_move(source: &Path, applications: &Path, stage: &Path) -> Result<PathBuf, String> {
    let bundle_dir = stage.join("bundle");
    let payload = bundle_dir.join(PAYLOAD);
    fs::create_dir_all(payload.parent().unwrap()).map_err(|e| e.to_string())?;
    fs::copy(source, &payload).map_err(|e| e.to_string())?;
    fs::set_permissions(&payload, fs::Permissions::from_mode(0o755)).map_err(|e| e.to_string())?;

    // AppImages can unpack parts of themselves; that needs no FUSE. A failure only costs us the
    // nice name and picture.
    let unpack = |pattern: &str| {
        let _ = Command::new(&payload)
            .args(["--appimage-extract", pattern])
            .current_dir(stage)
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .status();
    };
    for pattern in ["*.desktop", ".DirIcon", "*.png", "*.svg"] {
        unpack(pattern);
    }
    let extracted = stage.join("squashfs-root");
    // The picture is often a link to usr/share/icons/..., sometimes through a second link.
    for _ in 0..2 {
        for target in missing_link_targets(&extracted) {
            unpack(&target);
        }
    }
    let desktop = fs::read_dir(&extracted).ok().and_then(|dir| {
        dir.flatten()
            .map(|e| e.path())
            .find(|p| p.extension().is_some_and(|e| e == "desktop"))
            .and_then(|p| fs::read_to_string(p).ok())
    });
    let stem = source.file_stem().and_then(|s| s.to_str()).unwrap_or("App");
    let info = app_info(desktop.as_deref(), stem);
    write_bundle(&bundle_dir, &info, &extracted)?;
    Bundle::open(&bundle_dir_named(&bundle_dir, stage, &info)?)
        .and_then(|b| b.validate())
        .map_err(|e| e.to_string())?;

    let target = applications.join(format!("{}.app", info.name));
    let ready = stage.join(format!("{}.app", info.name));
    if target.exists() {
        let same = Bundle::open(&target).is_ok_and(|b| b.manifest().id == info.id);
        if !same {
            return Err(format!("You already have a different app called '{}' in Applications.", info.name));
        }
        fs::rename(&target, stage.join("old")).map_err(|e| e.to_string())?;
        if let Err(e) = fs::rename(&ready, &target) {
            let _ = fs::rename(stage.join("old"), &target);
            return Err(e.to_string());
        }
    } else {
        fs::rename(&ready, &target).map_err(|e| e.to_string())?;
    }
    Ok(target)
}

/// Bundles must end in ".app" to be valid, so give the staged one its final name.
fn bundle_dir_named(dir: &Path, stage: &Path, info: &AppInfo) -> Result<PathBuf, String> {
    let named = stage.join(format!("{}.app", info.name));
    fs::rename(dir, &named).map_err(|e| e.to_string())?;
    Ok(named)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn temp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("conj-appimage-{name}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        fs::create_dir_all(&d).unwrap();
        d
    }

    #[test]
    fn reads_the_name_from_the_menu_entry() {
        let entry = "[Desktop Entry]\nName=Cool App\nName[de]=Kühl\nX-AppImage-Version=2.1\nStartupWMClass=cool\n[Desktop Action new]\nName=New Window\n";
        let info = app_info(Some(entry), "whatever");
        assert_eq!(info, AppInfo { name: "Cool App".into(), id: "appimage.cool-app".into(), version: "2.1".into(), window_class: "cool".into() });
    }

    #[test]
    fn falls_back_to_the_file_name() {
        assert_eq!(app_info(None, "Some_App-1.2.3-x86_64").name, "Some App");
        assert_eq!(app_info(None, "123").name, "App");
        // A name can never leave the Applications folder.
        assert!(!app_info(Some("[Desktop Entry]\nName=../../etc/x\n"), "a").name.contains('/'));
    }

    /// A shell script stands in for the AppImage: it answers --appimage-extract like the real runtime.
    fn fake(dir: &Path, version: &str) -> PathBuf {
        let p = dir.join("Fake.AppImage");
        let script = format!(
            "#!/bin/sh\n[ \"$1\" = --appimage-extract ] || exit 0\nmkdir -p squashfs-root\n\
             printf '[Desktop Entry]\\nName=Fake App\\nX-AppImage-Version={version}\\n' > squashfs-root/fake.desktop\n\
             case \"$2\" in\n\
             .DirIcon) ln -sf usr/share/icons/fake.svg squashfs-root/.DirIcon;;\n\
             usr/share/icons/fake.svg) mkdir -p squashfs-root/usr/share/icons; printf '<svg/>' > squashfs-root/$2;;\n\
             esac\n"
        );
        fs::write(&p, script).unwrap();
        p
    }

    #[test]
    fn adds_updates_and_leaves_nothing_behind() {
        let dir = temp("add");
        let apps = dir.join("Applications");
        let app = add_to_applications(&fake(&dir, "1.0"), &apps).unwrap();
        assert_eq!(app, apps.join("Fake App.app"));
        assert!(app.join("Contents/Resources/icon.svg").is_file());

        add_to_applications(&fake(&dir, "2.0"), &apps).unwrap();
        assert_eq!(Bundle::open(&app).unwrap().manifest().version, "2.0");
        assert_eq!(fs::read_dir(&apps).unwrap().count(), 1);
        fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn keeps_a_different_app_with_the_same_name() {
        let dir = temp("clash");
        let apps = dir.join("Applications");
        fs::create_dir_all(apps.join("Fake App.app")).unwrap();
        assert!(add_to_applications(&fake(&dir, "1.0"), &apps).unwrap_err().contains("already have"));
        assert_eq!(fs::read_dir(&apps).unwrap().count(), 1);
        fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn icons_never_come_from_outside() {
        let dir = temp("icon");
        fs::write(dir.join("secret.svg"), "<svg/>").unwrap();
        let root = dir.join("root");
        fs::create_dir_all(&root).unwrap();
        std::os::unix::fs::symlink("../secret.svg", root.join(".DirIcon")).unwrap();
        assert!(find_icon(&root).is_none());
        fs::remove_dir_all(dir).unwrap();
    }
}
