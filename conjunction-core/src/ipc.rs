use serde::{Deserialize, Serialize};
use std::path::{Path, PathBuf};

/// Current IPC protocol version. Legacy clients omitting `version` stay accepted.
pub const IPC_PROTOCOL_VERSION: u32 = 2;

/// Hard upper bound for any single IPC request frame (64 KiB, per S4).
pub const MAX_IPC_FRAME_BYTES: usize = 64 * 1024;

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "snake_case")]
pub enum RemovalMode {
    TrashBundle,
    RemoveShortcut,
    UninstallProvider,
    EraseAppData,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(tag = "action")]
pub enum AppdRequest {
    List,
    Inspect { id: String },
    Install { path: PathBuf },
    Uninstall {
        id: String,
        #[serde(default)]
        yes: bool,
        #[serde(default)]
        with_data: bool,
    },
    Launch { target: String, args: Vec<String> },
    Reconcile,
    ListLeftovers,
    PurgeLeftovers { id: String },
    Ping,
    // Protocol v2 (S4 / I03 / I04)
    Resolve {
        target: String,
        #[serde(default)]
        provider: Option<String>,
        #[serde(default)]
        scope: Option<String>,
        #[serde(default)]
        version: Option<u32>,
    },
    Apply {
        plan_id: String,
        idempotency_token: String,
        #[serde(default)]
        confirmed: bool,
    },
    Watch {
        job_id: String,
        #[serde(default)]
        after_sequence: u64,
    },
    Cancel { job_id: String },
    Remove {
        id: String,
        mode: RemovalMode,
        #[serde(default)]
        confirmed: bool,
    },
    ListJobs {
        #[serde(default)]
        offset: usize,
        #[serde(default = "default_page_limit")]
        limit: usize,
    },
    SessionStatus,
    CompatibilityProbe,
    CatalogSearch {
        query: String,
        #[serde(default)]
        category: Option<String>,
        #[serde(default)]
        offset: usize,
        #[serde(default = "default_page_limit")]
        limit: usize,
    },
    CatalogRefresh,
    AcquireRuntimeSession {
        runtime_key: String,
        install_id: String,
    },
    ReleaseRuntimeSession {
        runtime_key: String,
        install_id: String,
    },
}

fn default_page_limit() -> usize {
    40
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "snake_case")]
pub enum IpcErrorCode {
    InvalidRequest,
    FrameTooLarge,
    UnauthorizedPeer,
    StalePlan,
    PathTraversal,
    UnsupportedAbi,
    MissingPrerequisite,
    NotConfirmed,
    NotFound,
    Conflict,
    Internal,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AppdResponse {
    pub success: bool,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub protocol_version: Option<u32>,
    pub data: Option<serde_json::Value>,
    pub error: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub error_code: Option<IpcErrorCode>,
}

impl AppdResponse {
    pub fn ok(data: serde_json::Value) -> Self {
        AppdResponse {
            success: true,
            protocol_version: Some(IPC_PROTOCOL_VERSION),
            data: Some(data),
            error: None,
            error_code: None,
        }
    }

    pub fn err<S: Into<String>>(msg: S) -> Self {
        AppdResponse {
            success: false,
            protocol_version: Some(IPC_PROTOCOL_VERSION),
            data: None,
            error: Some(msg.into()),
            error_code: None,
        }
    }

    pub fn err_coded<S: Into<String>>(code: IpcErrorCode, msg: S) -> Self {
        AppdResponse {
            success: false,
            protocol_version: Some(IPC_PROTOCOL_VERSION),
            data: None,
            error: Some(msg.into()),
            error_code: Some(code),
        }
    }
}

/// Validates a raw IPC request line against the 64 KiB frame limit.
pub fn validate_frame_len(raw: &[u8]) -> Result<(), IpcErrorCode> {
    if raw.len() > MAX_IPC_FRAME_BYTES {
        Err(IpcErrorCode::FrameTooLarge)
    } else {
        Ok(())
    }
}

/// Verifies on Unix that the peer connected to our per-user socket has the same UID.
#[cfg(target_os = "linux")]
pub fn peer_uid_matches(stream: &std::os::unix::net::UnixStream, expected_uid: u32) -> bool {
    use std::os::unix::io::AsRawFd;
    let mut cred = libc::ucred {
        pid: 0,
        uid: u32::MAX,
        gid: u32::MAX,
    };
    let mut len = std::mem::size_of::<libc::ucred>() as libc::socklen_t;
    let rc = unsafe {
        libc::getsockopt(
            stream.as_raw_fd(),
            libc::SOL_SOCKET,
            libc::SO_PEERCRED,
            &mut cred as *mut libc::ucred as *mut libc::c_void,
            &mut len,
        )
    };
    rc == 0 && cred.uid == expected_uid
}

#[cfg(not(target_os = "linux"))]
pub fn peer_uid_matches(_stream: &std::os::unix::net::UnixStream, _expected_uid: u32) -> bool {
    true
}

pub fn appd_runtime_dir() -> Result<PathBuf, String> {
    if let Ok(runtime_dir) = std::env::var("XDG_RUNTIME_DIR") {
        if !runtime_dir.is_empty() {
            let p = PathBuf::from(runtime_dir);
            #[cfg(unix)]
            {
                if let Ok(meta) = std::fs::symlink_metadata(&p) {
                    if meta.file_type().is_symlink() {
                        return Err(format!(
                            "security error: XDG_RUNTIME_DIR '{}' is a symlink",
                            p.display()
                        ));
                    }
                }
            }
            return Ok(p);
        }
    }

    // Secure fallback: /tmp/conjunction-run-<UID>
    let uid = get_effective_uid();
    let fallback = PathBuf::from(format!("/tmp/conjunction-run-{}", uid));

    #[cfg(unix)]
    {
        use std::os::unix::fs::{MetadataExt, PermissionsExt};
        if fallback.exists() {
            let meta = std::fs::symlink_metadata(&fallback).map_err(|e| {
                format!(
                    "cannot inspect fallback runtime dir {}: {}",
                    fallback.display(),
                    e
                )
            })?;

            if meta.file_type().is_symlink() {
                return Err(format!(
                    "security error: fallback runtime path '{}' is a symlink",
                    fallback.display()
                ));
            }
            if !meta.is_dir() {
                return Err(format!(
                    "security error: fallback runtime path '{}' is not a directory",
                    fallback.display()
                ));
            }
            if meta.uid() != uid {
                return Err(format!(
                    "security error: fallback runtime dir '{}' is owned by UID {}, expected UID {}",
                    fallback.display(),
                    meta.uid(),
                    uid
                ));
            }
            let mode = meta.mode() & 0o777;
            if mode != 0o700 {
                let _ = std::fs::set_permissions(&fallback, std::fs::Permissions::from_mode(0o700));
            }
        } else {
            std::fs::create_dir(&fallback).map_err(|e| {
                format!(
                    "cannot create fallback runtime dir {}: {}",
                    fallback.display(),
                    e
                )
            })?;
            std::fs::set_permissions(&fallback, std::fs::Permissions::from_mode(0o700))
                .map_err(|e| format!("cannot set mode 0700 on {}: {}", fallback.display(), e))?;
        }
    }

    #[cfg(not(unix))]
    {
        let _ = std::fs::create_dir_all(&fallback);
    }

    Ok(fallback)
}

pub fn appd_socket_path() -> PathBuf {
    if let Ok(p) = std::env::var("CONJUNCTION_APPD_SOCKET") {
        if !p.is_empty() {
            return PathBuf::from(p);
        }
    }
    match appd_runtime_dir() {
        Ok(dir) => dir.join("conjunction").join("appd.sock"),
        Err(_) => {
            let uid = get_effective_uid();
            PathBuf::from(format!("/tmp/conjunction-run-{}/conjunction/appd.sock", uid))
        }
    }
}

pub fn get_effective_uid() -> u32 {
    #[cfg(unix)]
    {
        unsafe { libc_getuid() }
    }
    #[cfg(not(unix))]
    {
        1000
    }
}

#[cfg(unix)]
extern "C" {
    fn getuid() -> u32;
}

#[cfg(unix)]
unsafe fn libc_getuid() -> u32 {
    getuid()
}

pub fn send_appd_request(req: &AppdRequest) -> Result<AppdResponse, String> {
    let sock_path = appd_socket_path();
    send_appd_request_to_path(&sock_path, req)
}

pub fn send_appd_request_to_path(sock_path: &Path, req: &AppdRequest) -> Result<AppdResponse, String> {
    #[cfg(unix)]
    {
        use std::io::Write;
        use std::os::unix::net::UnixStream;
        let mut stream = UnixStream::connect(sock_path).map_err(|e| {
            format!(
                "cannot connect to conj-appd daemon at {}: {} (is conj-appd running?)",
                sock_path.display(),
                e
            )
        })?;

        let req_json = serde_json::to_string(req).map_err(|e| format!("serialization error: {}", e))?;
        stream
            .write_all(req_json.as_bytes())
            .map_err(|e| format!("write error: {}", e))?;
        stream.write_all(b"\n").map_err(|e| format!("write error: {}", e))?;
        stream.flush().map_err(|e| format!("flush error: {}", e))?;

        let mut reader = std::io::BufReader::new(stream);
        let mut line = String::new();
        std::io::BufRead::read_line(&mut reader, &mut line).map_err(|e| format!("read error: {}", e))?;

        let resp: AppdResponse =
            serde_json::from_str(&line).map_err(|e| format!("deserialization error: {}", e))?;
        Ok(resp)
    }

    #[cfg(not(unix))]
    {
        let _ = (sock_path, req);
        Err("Unix domain sockets are not supported on this platform".to_string())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_ipc_request_serialization() {
        let req = AppdRequest::Inspect {
            id: "dev.conjunction.test.hello".to_string(),
        };
        let json = serde_json::to_string(&req).unwrap();
        assert!(json.contains("Inspect"));
        assert!(json.contains("dev.conjunction.test.hello"));

        let res = AppdResponse::ok(serde_json::json!({"exit_code": 0}));
        let res_json = serde_json::to_string(&res).unwrap();
        assert!(res_json.contains("\"success\":true"));
    }

    #[test]
    fn test_appd_socket_path_resolution() {
        let path = appd_socket_path();
        let s = path.to_string_lossy();
        assert!(s.ends_with("appd.sock"));
    }
}
