"""Shared helpers for conj-update and conj-hardware (installed in /usr/lib/conjunction).

`bootc status` needs root, so every privileged run leaves a small world-readable
summary in STATE_FILE and the unprivileged `status` commands read that.
"""
import contextlib
import datetime
import json
import os
import re
import subprocess
import tempfile

try:
    import fcntl
except ImportError:  # Windows (unit tests only)
    fcntl = None

IMAGE = "ghcr.io/echo-ilovech3ss/conjunction"
STATE_DIR = "/var/lib/conjunction"
STATE_FILE = "os-state.json"
LOCK_FILE = "/run/conj-update.lock"

BUSY = "Another system change is already running. Please wait for it to finish."
NOT_ROOT = "This needs administrator permission."


class PlainError(Exception):
    """An error whose text can be shown to the user as it is."""


def emit(obj):
    """Print one protocol line. A closed window must never abort an update."""
    try:
        print(json.dumps(obj, ensure_ascii=False), flush=True)
    except (BrokenPipeError, ValueError):
        with contextlib.suppress(OSError):
            os.dup2(os.open(os.devnull, os.O_WRONLY), 1)


def progress(value, message):
    emit({"progress": value, "message": message})


def is_root():
    return getattr(os, "geteuid", lambda: 1)() == 0


def now():
    return datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds")


@contextlib.contextmanager
def lock():
    if fcntl is None:
        yield
        return
    with open(LOCK_FILE, "w", encoding="utf-8") as handle:
        try:
            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            raise PlainError(BUSY) from None
        yield


def plain_error(text):
    """Translate bootc/skopeo output into something a person can act on."""
    low = text.lower()
    if any(s in low for s in ("no space left", "min-free-space", "disk quota")):
        return "There is not enough free space on this PC. Delete some files and try again."
    if any(s in low for s in ("no such host", "name resolution", "resolve host", "network is unreachable",
                              "no route to host", "connection refused", "connection reset", "timed out",
                              "timeout", "dial tcp", "tls handshake", "unexpected eof")):
        return "Could not reach the update server. Check your internet connection and try again."
    if any(s in low for s in ("unauthorized", "denied", "manifest unknown", "not found")):
        return "The update server does not have this version right now. Please try again later."
    if "signature" in low:
        return "The download could not be verified, so it was not installed."
    return "Something went wrong and nothing was changed. Your PC still works as before."


# --- status -------------------------------------------------------------------

def _image(entry):
    """Flatten one bootc deployment or cachedUpdate object."""
    if not entry:
        return None
    status = entry if "imageDigest" in entry else entry.get("image")
    if not status:
        return None
    ref = status.get("image") or {}
    return {
        "image": ref.get("image", ""),
        "transport": ref.get("transport", "registry"),
        "version": status.get("version") or "",
        "digest": status.get("imageDigest") or "",
        "built": (status.get("timestamp") or "")[:10],
    }


def query_bootc():
    try:
        out = subprocess.run(["bootc", "status", "--format", "json", "--format-version", "1"],
                             capture_output=True, text=True, timeout=120)
        host = json.loads(out.stdout)
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return None
    return host if out.returncode == 0 else None


def read_state():
    try:
        with open(os.path.join(STATE_DIR, STATE_FILE), encoding="utf-8") as handle:
            data = json.load(handle)
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def write_state(state):
    os.makedirs(STATE_DIR, mode=0o755, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=STATE_DIR, prefix=".os-state")
    with os.fdopen(fd, "w", encoding="utf-8") as handle:
        json.dump(state, handle)
    os.chmod(tmp, 0o644)
    os.replace(tmp, os.path.join(STATE_DIR, STATE_FILE))


def refresh_state(**extra):
    """Query bootc as root, save the summary and return it."""
    old = read_state()
    host = query_bootc()
    if host is None:
        raise PlainError("This copy of Conjunction can not read its own update information.")
    status = host.get("status") or {}
    booted = status.get("booted") or {}
    state = {
        "booted": _image(booted),
        "staged": _image(status.get("staged")),
        "rollback": _image(status.get("rollback")),
        "rollback_queued": bool(status.get("rollbackQueued")),
        "available": _image(booted.get("cachedUpdate")),
        "last_checked": old.get("last_checked"),
    }
    if not state["available"] and digest(old.get("booted")) == digest(state["booted"]):
        state["available"] = old.get("available")
    state.update(extra)
    write_state(state)
    return state


def digest(entry):
    return (entry or {}).get("digest") or None


def label(entry, other=None):
    """Version text; adds the build date when two builds share one version."""
    if not entry:
        return ""
    version = entry.get("version") or entry.get("built") or ""
    if other and version == other.get("version") and entry.get("built"):
        return f"{version} ({entry['built']})"
    return version


def reboot_required(state):
    return bool(state.get("staged") or state.get("rollback_queued"))


# --- running bootc ------------------------------------------------------------

def percent(event):
    """Overall percentage for one bootc --progress-fd event, or None."""
    kind = event.get("type")
    if kind == "ProgressBytes":
        done, total = event.get("bytes") or 0, event.get("bytesTotal") or 0
        if not total:
            done, total = event.get("steps") or 0, event.get("stepsTotal") or 0
        return int(5 + 80 * min(done / total, 1)) if total else None
    if kind == "ProgressSteps":
        total = event.get("stepsTotal") or 0
        return int(85 + 14 * min((event.get("steps") or 0) / total, 1)) if total else None
    return None


def _spawn(args, downloading, installing):
    """Run bootc once, relaying its progress. Returns (returncode, output)."""
    read_fd, write_fd = os.pipe()
    with tempfile.TemporaryFile("w+", encoding="utf-8", errors="replace") as log:
        try:
            proc = subprocess.Popen(["bootc", *args, "--progress-fd", str(write_fd)],
                                    stdout=log, stderr=log, stdin=subprocess.DEVNULL,
                                    pass_fds=(write_fd,))
        except OSError:
            os.close(read_fd)
            raise PlainError("This copy of Conjunction does not support system updates.") from None
        finally:
            os.close(write_fd)
        last = 0
        with os.fdopen(read_fd, encoding="utf-8", errors="replace") as events:
            for line in events:
                try:
                    event = json.loads(line)
                    value = percent(event)
                except (ValueError, AttributeError, TypeError):
                    continue
                if value is not None and value > last:
                    last = value
                    progress(value, downloading if event["type"] == "ProgressBytes" else installing)
        code = proc.wait()
        log.seek(0)
        return code, log.read()


def run_bootc(args, downloading, installing="Installing. You can keep using your PC."):
    progress(None, downloading)
    code, output = _spawn(args, downloading, installing)
    if code != 0:
        os.write(2, output.encode("utf-8", "replace"))  # full detail for the journal
        raise PlainError(plain_error(output))
    return output


def check_registry():
    """Ask the registry for a newer image (metadata only) and save the answer."""
    try:
        out = subprocess.run(["bootc", "upgrade", "--check"], capture_output=True, text=True, timeout=600)
    except subprocess.TimeoutExpired:
        raise PlainError(plain_error("timed out")) from None
    except OSError:
        raise PlainError("This copy of Conjunction does not support system updates.") from None
    if out.returncode != 0:
        os.write(2, (out.stdout + out.stderr).encode("utf-8", "replace"))
        raise PlainError(plain_error(out.stdout + out.stderr))
    state = refresh_state(last_checked=now())
    if not re.search(r"update available", out.stdout, re.I) and state["available"]:
        state["available"] = None
        write_state(state)
    return state


def require_online_origin(state):
    booted = state.get("booted")
    if not booted or booted["transport"] != "registry" or booted["image"].startswith("localhost"):
        raise PlainError("This copy of Conjunction was not installed from the internet, "
                         "so it can not update itself.")


def finish(func):
    """Run func() -> state under the lock and print the final protocol line."""
    if not is_root():
        emit({"done": False, "error": NOT_ROOT})
        return 1
    try:
        with lock():
            state = func()
    except PlainError as err:
        emit({"done": False, "error": str(err)})
        return 1
    except Exception as err:  # the caller must always get a final line
        os.write(2, f"{type(err).__name__}: {err}\n".encode())
        emit({"done": False, "error": plain_error("")})
        return 1
    emit({"done": True, "reboot_required": reboot_required(state)})
    return 0
