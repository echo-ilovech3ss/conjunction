use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::process::Command;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SystemPackageInfo {
    pub package_name: String,
    pub package_version: Option<String>,
}

pub trait PackageManagerQuery: Send + Sync {
    fn query_file_owner(&self, path: &Path) -> Option<SystemPackageInfo> {
        let mut map = self.query_files_owners(&[path]);
        map.remove(path)
    }

    fn query_files_owners(&self, paths: &[&Path]) -> HashMap<PathBuf, SystemPackageInfo> {
        let mut map = HashMap::new();
        for p in paths {
            if let Some(info) = self.query_file_owner(p) {
                map.insert(p.to_path_buf(), info);
            }
        }
        map
    }
}

pub struct SystemRpmQuery;

impl PackageManagerQuery for SystemRpmQuery {
    fn query_file_owner(&self, path: &Path) -> Option<SystemPackageInfo> {
        let output = Command::new("rpm")
            .args(["-qf", "--queryformat", "%{NAME}\t%{VERSION}-%{RELEASE}\n", "--"])
            .arg(path.as_os_str())
            .output()
            .ok()?;

        if !output.status.success() {
            return None;
        }

        let stdout = String::from_utf8_lossy(&output.stdout);
        parse_rpm_qf_output(&stdout)
    }

    fn query_files_owners(&self, paths: &[&Path]) -> HashMap<PathBuf, SystemPackageInfo> {
        if paths.is_empty() {
            return HashMap::new();
        }

        let mut results = HashMap::new();
        for chunk in paths.chunks(50) {
            let mut cmd = Command::new("rpm");
            cmd.args(["-qf", "--queryformat", "%{NAME}\t%{VERSION}-%{RELEASE}\n", "--"]);
            for p in chunk {
                cmd.arg(p.as_os_str());
            }

            if let Ok(output) = cmd.output() {
                let stdout = String::from_utf8_lossy(&output.stdout);
                let line_count = stdout.lines().filter(|l| !l.trim().is_empty()).count();
                if line_count == chunk.len() {
                    results.extend(parse_rpm_qf_multi_output(chunk, &stdout));
                } else {
                    for p in chunk {
                        if let Some(info) = self.query_file_owner(p) {
                            results.insert(p.to_path_buf(), info);
                        }
                    }
                }
            }
        }
        results
    }
}

/// Parses one or more lines of `rpm -qf --queryformat '%{NAME}\t%{VERSION}-%{RELEASE}\n'` output.
/// Returns `None` for unowned/error lines such as `"file ... is not owned by any package"`.
pub fn parse_rpm_qf_output(output: &str) -> Option<SystemPackageInfo> {
    for line in output.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty()
            || trimmed.starts_with("error:")
            || (trimmed.starts_with("file ") && trimmed.contains("is not owned by any package"))
        {
            continue;
        }
        if let Some((name, ver)) = trimmed.split_once('\t') {
            let pkg_name = name.trim();
            let pkg_ver = ver.trim();
            if !pkg_name.is_empty() && !pkg_name.contains(char::is_whitespace) {
                return Some(SystemPackageInfo {
                    package_name: pkg_name.to_string(),
                    package_version: if pkg_ver.is_empty() {
                        None
                    } else {
                        Some(pkg_ver.to_string())
                    },
                });
            }
        }
    }
    None
}

/// Maps multi-path `rpm -qf --queryformat '%{NAME}\t%{VERSION}-%{RELEASE}\n'` output
/// back to the corresponding input paths in order.
pub fn parse_rpm_qf_multi_output(paths: &[&Path], output: &str) -> HashMap<PathBuf, SystemPackageInfo> {
    let mut map = HashMap::new();
    let lines = output.lines().filter(|l| !l.trim().is_empty());
    for (path, line) in paths.iter().zip(lines) {
        if let Some(info) = parse_rpm_qf_output(line) {
            map.insert(path.to_path_buf(), info);
        }
    }
    map
}

/// Validates an RPM package name (`[A-Za-z0-9._+-]+`, starting with ASCII alphanumeric).
pub fn is_valid_package_name(name: &str) -> bool {
    if name.is_empty() || name.len() > 128 {
        return false;
    }
    let mut chars = name.chars();
    let first = match chars.next() {
        Some(c) => c,
        None => return false,
    };
    if !first.is_ascii_alphanumeric() {
        return false;
    }
    chars.all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '.' || c == '+' || c == '-')
}

/// Validates a reverse-DNS Flatpak application ID (e.g. `org.mozilla.firefox`).
pub fn is_valid_flatpak_id(id: &str) -> bool {
    if id.is_empty() || id.len() > 255 {
        return false;
    }
    let segments: Vec<&str> = id.split('.').collect();
    if segments.len() < 3 {
        return false;
    }
    let mut first_segment = true;
    for seg in segments {
        if seg.is_empty() {
            return false;
        }
        let mut chars = seg.chars();
        let first = match chars.next() {
            Some(c) => c,
            None => return false,
        };
        if first_segment {
            if !first.is_ascii_alphabetic() {
                return false;
            }
            first_segment = false;
        } else if !first.is_ascii_alphanumeric() {
            return false;
        }
        if !chars.all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-') {
            return false;
        }
    }
    true
}

/// Extracts layered package names from `rpm-ostree status --json` (`deployments[booted].requested-packages`).
pub fn parse_rpm_ostree_layered_packages(json_str: &str) -> Result<Vec<String>, String> {
    let val: serde_json::Value = serde_json::from_str(json_str)
        .map_err(|e| format!("failed to parse rpm-ostree status JSON: {}", e))?;
    let deployments = val
        .get("deployments")
        .and_then(|d| d.as_array())
        .ok_or_else(|| "missing deployments array in rpm-ostree status JSON".to_string())?;
    let booted = deployments
        .iter()
        .find(|d| d.get("booted").and_then(|b| b.as_bool()) == Some(true))
        .ok_or_else(|| "no booted deployment found in rpm-ostree status JSON".to_string())?;
    let pkgs = match booted.get("requested-packages") {
        Some(arr) => arr
            .as_array()
            .ok_or_else(|| "requested-packages is not an array".to_string())?
            .iter()
            .filter_map(|v| v.as_str().map(String::from))
            .collect(),
        None => Vec::new(),
    };
    Ok(pkgs)
}

/// Checks whether `package_name` is present in `deployments[booted].requested-packages`.
pub fn is_layered_package_in_status(json_str: &str, package_name: &str) -> Result<bool, String> {
    let layered = parse_rpm_ostree_layered_packages(json_str)?;
    Ok(layered.iter().any(|p| p == package_name))
}

/// Queries `rpm-ostree status --json` to determine whether `package_name` is a user-layered package.
pub fn is_system_layered_package(package_name: &str) -> Result<bool, String> {
    if !is_valid_package_name(package_name) {
        return Err(format!("invalid package name '{}'", package_name));
    }
    let output = Command::new("rpm-ostree")
        .args(["status", "--json"])
        .output()
        .map_err(|e| format!("failed to execute rpm-ostree status: {}", e))?;
    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr);
        return Err(format!("rpm-ostree status failed: {}", stderr.trim()));
    }
    let stdout = String::from_utf8_lossy(&output.stdout);
    is_layered_package_in_status(&stdout, package_name)
}

pub struct MultiAppDetector;

impl MultiAppDetector {
    pub fn compute_sibling_map(apps: &[(String, Option<String>)]) -> HashMap<String, Vec<String>> {
        // apps is a slice of (app_id, Option<package_name>)
        let mut pkg_to_apps: HashMap<String, Vec<String>> = HashMap::new();
        for (app_id, pkg) in apps {
            if let Some(p) = pkg {
                pkg_to_apps.entry(p.clone()).or_default().push(app_id.clone());
            }
        }

        let mut app_to_siblings: HashMap<String, Vec<String>> = HashMap::new();
        for (_pkg, app_list) in pkg_to_apps {
            for app in &app_list {
                let siblings: Vec<String> = app_list
                    .iter()
                    .filter(|a| *a != app)
                    .cloned()
                    .collect();
                app_to_siblings.insert(app.clone(), siblings);
            }
        }
        app_to_siblings
    }
}

pub fn request_sysd_remove_package(package_name: &str, socket_override: Option<&Path>) -> Result<(), String> {
    #[cfg(unix)]
    {
        use std::io::{BufRead, BufReader, Write};
        use std::os::unix::net::UnixStream;

        let sock_path = socket_override
            .map(|p| p.to_path_buf())
            .unwrap_or_else(|| PathBuf::from("/run/conjunction/sysd.sock"));

        if !sock_path.exists() {
            return Err(format!(
                "privileged system package service (conj-sysd) is not running (socket {} not found)",
                sock_path.display()
            ));
        }

        let mut stream = UnixStream::connect(&sock_path)
            .map_err(|e| format!("cannot connect to conj-sysd at {}: {}", sock_path.display(), e))?;

        let req = serde_json::json!({
            "action": "RemoveRpmPackage",
            "package": package_name
        });

        let req_str = serde_json::to_string(&req).map_err(|e| e.to_string())?;
        stream.write_all(req_str.as_bytes()).map_err(|e| e.to_string())?;
        stream.write_all(b"\n").map_err(|e| e.to_string())?;
        stream.flush().map_err(|e| e.to_string())?;

        let mut reader = BufReader::new(stream);
        let mut line = String::new();
        reader.read_line(&mut line).map_err(|e| e.to_string())?;

        let resp: serde_json::Value = serde_json::from_str(&line).map_err(|e| e.to_string())?;
        if resp.get("success").and_then(|s| s.as_bool()).unwrap_or(false) {
            Ok(())
        } else {
            let err = resp.get("error").and_then(|e| e.as_str()).unwrap_or("unknown sysd error");
            Err(err.to_string())
        }
    }

    #[cfg(not(unix))]
    {
        let _ = (package_name, socket_override);
        Err("conj-sysd is not supported on non-unix platforms".to_string())
    }
}

#[cfg(test)]
pub struct MockPackageQuery {
    pub map: HashMap<PathBuf, SystemPackageInfo>,
}

#[cfg(test)]
impl PackageManagerQuery for MockPackageQuery {
    fn query_file_owner(&self, path: &Path) -> Option<SystemPackageInfo> {
        self.map.get(path).cloned()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_parse_rpm_qf_output() {
        let out = "firefox\t128.0-1.fc45\n";
        let info = parse_rpm_qf_output(out).unwrap();
        assert_eq!(info.package_name, "firefox");
        assert_eq!(info.package_version.as_deref(), Some("128.0-1.fc45"));
    }

    #[test]
    fn test_parse_rpm_qf_not_owned() {
        let out = "file /home/user/.local/share/applications/custom.desktop is not owned by any package\n";
        assert!(parse_rpm_qf_output(out).is_none());
    }

    #[test]
    fn test_parse_rpm_qf_multi_output() {
        let paths = [
            Path::new("/usr/share/applications/firefox.desktop"),
            Path::new("/home/user/.local/share/applications/custom.desktop"),
            Path::new("/usr/share/applications/org.gnome.Calculator.desktop"),
        ];
        let out = "\
firefox\t128.0-1.fc45
file /home/user/.local/share/applications/custom.desktop is not owned by any package
gnome-calculator\t46.0-2.fc45
";
        let parsed = parse_rpm_qf_multi_output(&paths, out);
        assert_eq!(parsed.len(), 2);
        assert_eq!(
            parsed.get(Path::new("/usr/share/applications/firefox.desktop")),
            Some(&SystemPackageInfo {
                package_name: "firefox".to_string(),
                package_version: Some("128.0-1.fc45".to_string()),
            })
        );
        assert!(parsed
            .get(Path::new("/home/user/.local/share/applications/custom.desktop"))
            .is_none());
        assert_eq!(
            parsed.get(Path::new("/usr/share/applications/org.gnome.Calculator.desktop")),
            Some(&SystemPackageInfo {
                package_name: "gnome-calculator".to_string(),
                package_version: Some("46.0-2.fc45".to_string()),
            })
        );
    }

    #[test]
    fn test_valid_package_names() {
        assert!(is_valid_package_name("conjunction-phase3-demo"));
        assert!(is_valid_package_name("firefox"));
        assert!(is_valid_package_name("gcc-c++"));
        assert!(is_valid_package_name("glibc"));
        assert!(is_valid_package_name("python3.12"));

        assert!(!is_valid_package_name(""));
        assert!(!is_valid_package_name("-rf"));
        assert!(!is_valid_package_name(".hidden"));
        assert!(!is_valid_package_name("pkg; touch /tmp/pwned"));
        assert!(!is_valid_package_name("pkg|cat"));
        assert!(!is_valid_package_name("../evil"));
        assert!(!is_valid_package_name("pkg$var"));
        assert!(!is_valid_package_name("pkg@3.10"));
    }

    #[test]
    fn test_valid_flatpak_ids() {
        assert!(is_valid_flatpak_id("org.mozilla.firefox"));
        assert!(is_valid_flatpak_id("org.gnome.Calculator"));
        assert!(is_valid_flatpak_id("io.github.foo_bar-1"));
        assert!(is_valid_flatpak_id("com.1password.1Password"));
        assert!(is_valid_flatpak_id("com.example.App2"));

        assert!(!is_valid_flatpak_id(""));
        assert!(!is_valid_flatpak_id("firefox"));
        assert!(!is_valid_flatpak_id("org.firefox"));
        assert!(!is_valid_flatpak_id("-y"));
        assert!(!is_valid_flatpak_id("org..firefox"));
        assert!(!is_valid_flatpak_id("org.mozilla.firefox;rm"));
        assert!(!is_valid_flatpak_id("org.mozilla.-bad"));
    }

    #[test]
    fn test_parse_rpm_ostree_layered_packages() {
        let status_json = r#"{
            "deployments": [
                {
                    "booted": false,
                    "requested-packages": ["old-pkg"]
                },
                {
                    "booted": true,
                    "requested-packages": ["htop", "neovim"]
                }
            ]
        }"#;
        let pkgs = parse_rpm_ostree_layered_packages(status_json).unwrap();
        assert_eq!(pkgs, vec!["htop".to_string(), "neovim".to_string()]);
        assert!(is_layered_package_in_status(status_json, "htop").unwrap());
        assert!(!is_layered_package_in_status(status_json, "firefox").unwrap());
        assert!(!is_layered_package_in_status(status_json, "old-pkg").unwrap());

        assert!(parse_rpm_ostree_layered_packages("{}").is_err());
        assert!(parse_rpm_ostree_layered_packages(r#"{"deployments":[{"booted":false}]}"#).is_err());
    }

    #[test]
    fn test_multi_app_package_detection() {
        let app_list = vec![
            ("demo_a".to_string(), Some("conjunction-phase3-suite".to_string())),
            ("demo_b".to_string(), Some("conjunction-phase3-suite".to_string())),
            ("standalone".to_string(), Some("other-pkg".to_string())),
            ("user_app".to_string(), None),
        ];

        let siblings = MultiAppDetector::compute_sibling_map(&app_list);
        assert_eq!(siblings.get("demo_a").unwrap(), &vec!["demo_b".to_string()]);
        assert_eq!(siblings.get("demo_b").unwrap(), &vec!["demo_a".to_string()]);
        assert!(siblings.get("standalone").unwrap().is_empty());
        assert!(siblings.get("user_app").is_none());
    }
}
