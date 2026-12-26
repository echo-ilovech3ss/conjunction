#!/usr/bin/env python3
"""Conjunction dual-boot helper (installed as /usr/bin/conj-dualboot).

Handles the two Windows dual-boot pain points without ever touching Windows:

* Firmware boot order: keeps both the Windows Boot Manager and Conjunction
  (shim/GRUB from bootupd) NVRAM entries, puts the configured default OS first,
  and uses one-shot BootNext for switching. It NEVER deletes a boot entry:
  every BootOrder rewrite is checked to be a superset of the old order.
* Hardware clock: Windows keeps the RTC in local time, so when Windows is
  present Conjunction does the same (/etc/adjtime LOCAL) while NTP stays on.

Pure functions are unit-tested in tests/test_dualboot.py; the CLI wraps them.

Subcommands:
  status                         JSON summary of firmware entries + detection
  boot-order [--default OS]      show/apply BootOrder policy (--apply to write,
                                 --save to also make OS the saved default)
  reboot-windows                 BootNext -> Windows Boot Manager, then reboot
  others                         JSON list of the other installed systems
  reboot-to NUM                  BootNext -> one of those systems, then reboot
  rtc                            decide/write the RTC mode (/etc/adjtime)
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Dict, Iterable, List, Optional

GPT_MS_BASIC_DATA = "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"
GPT_EFI_SYSTEM = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
WINDOWS_FSTYPES = {"ntfs", "bitlocker"}

# bootupd installs shim + GRUB under \EFI\<vendor>\ where vendor is "fedora"
# on Fedora-based images (Conjunction is built on fedora-kinoite).
CONJUNCTION_LOADER_RE = re.compile(r"\\efi\\fedora\\(shim|grub)(x64|aa64)\.efi$", re.IGNORECASE)
WINDOWS_LOADER_RE = re.compile(r"\\efi\\microsoft\\boot\\bootmgfw\.efi$", re.IGNORECASE)

ADMIN_CONFIG = Path("/etc/conjunction/dual-boot.conf")
CONFIG_PATHS = (
    Path("/usr/share/conjunction/dual-boot.conf"),  # image defaults
    ADMIN_CONFIG,  # admin overrides
)
DEFAULT_CONFIG = {"DEFAULT_OS": "windows", "RTC_MODE": "auto", "ENFORCE_BOOT_ORDER": "yes"}
RTC_MARKER = Path("/var/lib/conjunction/rtc-configured")
RTC_SWITCHED_FLAG = Path("/run/conjunction/rtc-switched-this-boot")


class DualBootError(RuntimeError):
    pass


# --------------------------------------------------------------------------- efibootmgr


@dataclass
class BootEntry:
    num: str
    active: bool
    label: str
    device_path: str = ""

    @property
    def loader(self) -> str:
        # efibootmgr < 18: .../File(\EFI\x\y.efi)   efibootmgr >= 18: .../\EFI\x\y.efi
        m = re.search(r"(\\[^\s()]*?\.efi)", self.device_path, re.IGNORECASE)
        return m.group(1) if m else ""

    @property
    def partuuid(self) -> str:
        m = re.search(r"HD\(\d+,GPT,([0-9a-fA-F-]{36})", self.device_path)
        return m.group(1).lower() if m else ""


@dataclass
class EfiState:
    boot_current: Optional[str] = None
    boot_next: Optional[str] = None
    order: List[str] = field(default_factory=list)
    entries: Dict[str, BootEntry] = field(default_factory=dict)


def parse_efibootmgr(text: str) -> EfiState:
    """Parse `efibootmgr -v` output (old and new device-path formats)."""
    st = EfiState()
    for raw in text.splitlines():
        line = raw.rstrip("\r\n")
        if line.startswith("BootCurrent:"):
            st.boot_current = line.split(":", 1)[1].strip().upper() or None
        elif line.startswith("BootNext:"):
            st.boot_next = line.split(":", 1)[1].strip().upper() or None
        elif line.startswith("BootOrder:"):
            st.order = [x.strip().upper() for x in line.split(":", 1)[1].split(",") if x.strip()]
        else:
            m = re.match(r"^Boot([0-9A-Fa-f]{4})(\*?)\s+(.*)$", line)
            if not m:
                continue
            rest = m.group(3)
            if "\t" in rest:
                label, dev = rest.split("\t", 1)
            else:
                # Some builds separate with two+ spaces before the device path.
                parts = re.split(r"\s{2,}(?=(?:HD|PciRoot|BBS|VenHw|VenMsg|MAC|FvVol|\\))", rest, maxsplit=1)
                label, dev = (parts[0], parts[1]) if len(parts) == 2 else (rest, "")
            num = m.group(1).upper()
            st.entries[num] = BootEntry(num, m.group(2) == "*", label.strip(), dev.strip())
    return st


def find_windows_entry(st: EfiState) -> Optional[str]:
    """Windows Boot Manager entry, verified by its loader path when one is shown."""
    candidates = []
    for num, e in st.entries.items():
        if e.loader:
            if WINDOWS_LOADER_RE.search(e.loader):
                candidates.append(num)
        elif "windows boot manager" in e.label.lower():
            candidates.append(num)
    return _first_in_order(st, candidates)


def find_conjunction_entry(st: EfiState, esp_partuuid: Optional[str] = None) -> Optional[str]:
    """The shim/GRUB entry bootupd created for Conjunction.

    Prefers BootCurrent (when running Conjunction we booted through it), then a
    partuuid match on Conjunction's own ESP, then the first match in BootOrder.
    """
    candidates = [n for n, e in st.entries.items() if e.loader and CONJUNCTION_LOADER_RE.search(e.loader)]
    if esp_partuuid:
        candidates = [n for n in candidates if st.entries[n].partuuid == esp_partuuid.lower()]
    if st.boot_current in candidates:
        return st.boot_current
    return _first_in_order(st, candidates)


def _first_in_order(st: EfiState, candidates: Iterable[str]) -> Optional[str]:
    cands = list(candidates)
    for n in st.order:
        if n in cands:
            return n
    return sorted(cands)[0] if cands else None


# Loader folder on the EFI partition -> name people know. Anything else falls back
# to the firmware label, so systems not listed here still show up.
OS_NAMES = {
    "microsoft": "Windows",
    "ubuntu": "Ubuntu or Linux Mint",  # Mint installs under the same folder and label
    "fedora": "Fedora",
    "debian": "Debian",
    "opensuse": "openSUSE",
    "arch": "Arch Linux",
    "manjaro": "Manjaro",
    "endeavouros": "EndeavourOS",
    "cachyos": "CachyOS",
    "nixos": "NixOS",
    "nixos-boot": "NixOS",
    "kali": "Kali Linux",
    "zorin": "Zorin OS",
    "elementary": "elementary OS",
    "gentoo": "Gentoo",
    "centos": "CentOS",
    "redhat": "Red Hat Enterprise Linux",
    "rocky": "Rocky Linux",
    "almalinux": "AlmaLinux",
    "steamos": "SteamOS",
    "freebsd": "FreeBSD",
    "oc": "macOS (OpenCore)",
    "clover": "macOS (Clover)",
    "systemd": "Linux",
}
# Firmware tools and generic fallbacks, not operating systems.
NOT_AN_OS_RE = re.compile(
    r"\\efi\\(boot|tools|memtest86|fwupd)\\|(shell(x64|aa64)?|fwupd(x64|aa64)|mm(x64|aa64)|fbx64|memtest\w*)\.efi$",
    re.IGNORECASE,
)


def find_other_systems(
    st: EfiState, conjunction: Optional[str], partuuids: Optional[Iterable[str]] = None
) -> List[dict]:
    """Other operating systems in the firmware boot menu, in boot order.

    `partuuids` are the partitions present right now; entries left behind by a
    removed disk are skipped. Conjunction's own entry (and duplicates of it) are
    never listed.
    """
    present = None if partuuids is None else {p.lower() for p in partuuids}
    own = st.entries.get(conjunction or "")
    seen, found = set(), []
    for num in st.order + sorted(set(st.entries) - set(st.order)):
        e = st.entries.get(num)
        if e is None or num == conjunction or not e.partuuid or not e.loader:
            continue
        if NOT_AN_OS_RE.search(e.loader) or (present is not None and e.partuuid not in present):
            continue
        parts = e.loader.lower().strip("\\").split("\\")
        folder = parts[1] if len(parts) > 2 else ""
        if own and own.partuuid == e.partuuid and own.loader.lower().split("\\")[2:3] == [folder]:
            continue
        if (e.partuuid, folder) in seen:
            continue
        seen.add((e.partuuid, folder))
        generic = {"", "linux boot manager", "grub"}
        name = OS_NAMES.get(folder) or (e.label if e.label.lower() not in generic else "Linux")
        # Pop!_OS and friends put an ID in the folder name but a clear name in the label.
        found.append({"entry": num, "name": name, "windows": folder == "microsoft"})
    names = [f["name"] for f in found]
    for f in found:
        if names.count(f["name"]) > 1:
            f["name"] = f"{f['name']} (Boot{f['entry']})"
    return found


def plan_boot_order(
    st: EfiState, default_os: str, windows: Optional[str], conjunction: Optional[str]
) -> Optional[List[str]]:
    """Return the new BootOrder, or None when nothing should change.

    The result always contains every entry of the current order (no removals).
    """
    if default_os not in ("windows", "conjunction"):
        raise DualBootError(f"DEFAULT_OS must be 'windows' or 'conjunction', not {default_os!r}")
    head = [windows, conjunction] if default_os == "windows" else [conjunction, windows]
    head = [h for h in head if h]
    if not head:
        return None
    new = head + [n for n in st.order if n not in head]
    assert_order_superset(st.order, new)
    return None if new == st.order else new


def assert_order_superset(old: List[str], new: List[str]) -> None:
    missing = set(old) - set(new)
    if missing:
        raise DualBootError(f"refusing BootOrder change that would drop {sorted(missing)}")
    if len(new) != len(set(new)):
        raise DualBootError(f"refusing BootOrder with duplicates: {new}")


# --------------------------------------------------------------------------- Windows / RTC


def detect_windows(lsblk: Optional[dict], st: Optional[EfiState]) -> List[str]:
    """Return human-readable reasons Windows is believed to be installed (empty = none)."""
    reasons: List[str] = []
    if st is not None:
        win = find_windows_entry(st)
        if win:
            reasons.append(f"firmware entry Boot{win} ({st.entries[win].label})")
    for disk in (lsblk or {}).get("blockdevices") or []:
        # A Windows *system* disk has an NTFS/BitLocker basic-data partition next to
        # an EFI System Partition. A plain NTFS USB stick has no ESP, so it is ignored.
        parts = disk.get("children") or []
        has_esp = any((p.get("parttype") or "").lower() == GPT_EFI_SYSTEM for p in parts)
        for p in parts:
            fstype = (p.get("fstype") or "").lower()
            if has_esp and fstype in WINDOWS_FSTYPES and (p.get("parttype") or "").lower() == GPT_MS_BASIC_DATA:
                reasons.append(f"{p.get('path') or p.get('name')} is {p.get('fstype')} on a disk with an ESP")
                break
    return reasons


def decide_rtc_mode(configured: str, windows_reasons: List[str]) -> str:
    configured = (configured or "auto").lower()
    if configured in ("local", "utc"):
        return configured
    if configured != "auto":
        raise DualBootError(f"RTC_MODE must be auto, local or utc, not {configured!r}")
    return "local" if windows_reasons else "utc"


def read_adjtime_mode(text: str) -> Optional[str]:
    lines = text.splitlines()
    if len(lines) >= 3 and lines[2].strip().upper() in ("LOCAL", "UTC"):
        return lines[2].strip().lower()
    return None


def render_adjtime(existing: Optional[str], mode: str) -> str:
    """Keep hwclock's drift lines if present; only set line 3 (LOCAL/UTC)."""
    lines = (existing or "").splitlines()
    if len(lines) < 2:
        lines = ["0.0 0 0.0", "0"]
    return "\n".join([lines[0], lines[1], mode.upper()]) + "\n"


def load_config(paths: Iterable[Path] = CONFIG_PATHS) -> Dict[str, str]:
    cfg = dict(DEFAULT_CONFIG)
    for p in paths:
        try:
            text = p.read_text(encoding="utf-8")
        except OSError:
            continue
        for line in text.splitlines():
            line = line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            k, v = line.split("=", 1)
            cfg[k.strip()] = v.strip().strip('"').strip("'")
    return cfg


def render_default_os(existing: Optional[str], default_os: str) -> str:
    """`existing` with DEFAULT_OS set; comments and every other line are kept."""
    if default_os not in ("windows", "conjunction"):
        raise DualBootError(f"DEFAULT_OS must be 'windows' or 'conjunction', not {default_os!r}")
    setting = f"DEFAULT_OS={default_os}"
    if not (existing or "").strip():
        return f"# Written by conj-dualboot; defaults in /usr/share/conjunction/dual-boot.conf\n{setting}\n"
    lines = existing.split("\n")
    if lines[-1] == "":
        lines.pop()
    out, written = [], False
    for line in lines:
        key, eq, _ = line.partition("=")
        if eq and key.strip() == "DEFAULT_OS":
            if not written:
                out.append(setting)
            written = True  # load_config takes the last value, so drop repeats
            continue
        out.append(line)
    if not written:
        out.append(setting)
    return "\n".join(out) + "\n"


class StagedConfig:
    """The new config, fully written next to the old one and waiting to replace it.

    Everything that is likely to fail (unreadable file, read-only or full disk) fails in
    the constructor, before the caller touches the firmware. commit() is one rename.
    """

    def __init__(self, path: Path, default_os: str):
        self.path, self._tmp = path, None
        try:
            existing = path.read_bytes().decode("utf-8", "surrogateescape") if path.exists() else None
            data = render_default_os(existing, default_os).encode("utf-8", "surrogateescape")
            missing = [p for p in (path.parent, *path.parent.parents) if not p.exists()]
            for folder in reversed(missing):
                folder.mkdir()
                folder.chmod(0o755)  # readable by Settings whatever root's umask is
            fd, self._tmp = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
            with os.fdopen(fd, "wb") as f:
                f.write(data)
                f.flush()
                os.fsync(f.fileno())
            os.chmod(self._tmp, 0o644)
        except OSError as exc:
            self.discard()
            raise DualBootError(f"cannot save {path}: {exc}") from exc

    def commit(self) -> None:
        try:
            os.replace(self._tmp, self.path)
        except OSError as exc:
            self.discard()
            raise DualBootError(f"cannot save {self.path}: {exc}") from exc
        self._tmp = None

    def discard(self) -> None:
        if self._tmp:
            try:
                os.unlink(self._tmp)
            except OSError:
                pass
            self._tmp = None


# --------------------------------------------------------------------------- system access


def _run(cmd: List[str], check: bool = True) -> str:
    res = subprocess.run(cmd, capture_output=True, text=True)
    if check and res.returncode != 0:
        raise DualBootError(f"{' '.join(cmd)} failed ({res.returncode}): {res.stderr.strip()}")
    return res.stdout


def read_efi_state() -> EfiState:
    if not Path("/sys/firmware/efi").is_dir():
        raise DualBootError("not booted in UEFI mode")
    if not shutil.which("efibootmgr"):
        raise DualBootError("efibootmgr is not installed")
    return parse_efibootmgr(_run(["efibootmgr", "-v"]))


def read_lsblk() -> Optional[dict]:
    if not shutil.which("lsblk"):
        return None
    out = _run(["lsblk", "-J", "-b", "-o", "NAME,PATH,TYPE,FSTYPE,PARTTYPE,SIZE"], check=False)
    try:
        return json.loads(out)
    except ValueError:
        return None


def read_partuuids() -> Optional[List[str]]:
    try:
        return os.listdir("/dev/disk/by-partuuid")
    except OSError:
        return None


def _other_systems(st: EfiState) -> List[dict]:
    return find_other_systems(st, find_conjunction_entry(st), read_partuuids())


def _require_root() -> None:
    if os.geteuid() != 0:
        raise DualBootError("must run as root")


# --------------------------------------------------------------------------- commands


def cmd_status(args: argparse.Namespace) -> int:
    cfg = load_config()
    st = read_efi_state()
    win, conj = find_windows_entry(st), find_conjunction_entry(st, args.esp_partuuid)
    print(
        json.dumps(
            {
                "boot_current": st.boot_current,
                "boot_next": st.boot_next,
                "boot_order": st.order,
                "windows_entry": win,
                "conjunction_entry": conj,
                "entries": {n: {"label": e.label, "loader": e.loader} for n, e in st.entries.items()},
                "config": cfg,
                "windows_detected": detect_windows(read_lsblk(), st),
            },
            indent=2,
        )
    )
    return 0


def cmd_boot_order(args: argparse.Namespace) -> int:
    cfg = load_config()
    default_os = args.default or cfg["DEFAULT_OS"]
    if args.from_config and cfg.get("ENFORCE_BOOT_ORDER", "yes").lower() not in ("yes", "true", "1"):
        print("ENFORCE_BOOT_ORDER is off; leaving firmware boot order alone.")
        return 0
    st = read_efi_state()
    win, conj = find_windows_entry(st), find_conjunction_entry(st, args.esp_partuuid)
    if not win:
        print("WARNING: no Windows Boot Manager entry found; not changing anything.", file=sys.stderr)
        return 0 if args.from_config else 1
    if not conj:
        print("WARNING: no Conjunction (\\EFI\\fedora\\shimx64.efi) entry found.", file=sys.stderr)
        if args.save and default_os == "conjunction":
            raise DualBootError("Conjunction has no firmware entry, so it cannot be the default; nothing was changed")
    new = plan_boot_order(st, default_os, win, conj)
    print(f"Windows=Boot{win} Conjunction=Boot{conj} default={default_os}")
    print(f"current BootOrder: {','.join(st.order)}")
    if new is None:
        print("BootOrder already matches policy.")
        if not args.save:
            return 0
    else:
        print(f"new BootOrder:     {','.join(new)}")
    if not args.apply:
        print("(dry run; pass --apply to write)")
        return 0
    _require_root()
    # Firmware first, config second: a failed firmware write must not leave a saved
    # default that conj-boot-order.service would then apply at the next start.
    staged = StagedConfig(args.config, default_os) if args.save else None
    try:
        if new is not None:
            _write_boot_order(new, win)
            print("BootOrder updated.")
        if staged:
            try:
                staged.commit()
            except DualBootError as exc:
                raise DualBootError(
                    f"{exc}. The firmware order is set to {default_os}, but the saved default is unchanged"
                ) from exc
            print(f"DEFAULT_OS={default_os} saved to {args.config}")
    finally:
        if staged:
            staged.discard()
    return 0


def _write_boot_order(new: List[str], win: str) -> None:
    _run(["efibootmgr", "-q", "-o", ",".join(new)])
    after = read_efi_state()
    if win not in after.entries:
        raise DualBootError("Windows Boot Manager entry vanished after BootOrder write; investigate NOW")
    if after.order[:1] != new[:1]:
        raise DualBootError(f"the firmware ignored the new BootOrder (still {','.join(after.order)})")


def cmd_reboot_windows(args: argparse.Namespace) -> int:
    st = read_efi_state()
    win = find_windows_entry(st)
    if not win:
        raise DualBootError("Windows Boot Manager UEFI entry not found")
    if args.check:
        print(f"Boot{win}")
        return 0
    if args.dry_run:
        print(f"efibootmgr --bootnext {win} && systemctl reboot")
        return 0
    _require_root()
    _run(["efibootmgr", "-q", "--bootnext", win])
    if args.no_reboot:
        print(f"BootNext set to Boot{win}; Windows starts on the next restart.")
        return 0
    os.execvp("systemctl", ["systemctl", "reboot"])
    return 0  # unreachable


def cmd_others(args: argparse.Namespace) -> int:
    try:
        others = _other_systems(read_efi_state())
    except DualBootError:
        others = []  # legacy BIOS: the firmware has no list to offer
    print(json.dumps(others))
    return 0


def cmd_reboot_to(args: argparse.Namespace) -> int:
    target = args.entry.upper()
    # Only systems we would list ourselves: this runs through polkit without a password.
    match = next((o for o in _other_systems(read_efi_state()) if o["entry"] == target), None)
    if not match:
        raise DualBootError(f"Boot{target} is not another installed system")
    if args.dry_run:
        print(f"efibootmgr --bootnext {target} && systemctl reboot  # {match['name']}")
        return 0
    _require_root()
    _run(["efibootmgr", "-q", "--bootnext", target])
    os.execvp("systemctl", ["systemctl", "reboot"])
    return 0  # unreachable


def cmd_rtc(args: argparse.Namespace) -> int:
    root = Path(args.root)
    adjtime = root / "etc/adjtime"
    if args.service_stop:
        # First boot after switching to LOCAL: the kernel's 11-minute mode may have
        # written UTC to the RTC this boot. Re-save it as local time once NTP is good.
        if RTC_SWITCHED_FLAG.exists():
            synced = _run(["timedatectl", "show", "-p", "NTPSynchronized", "--value"], check=False).strip()
            if synced == "yes" and shutil.which("hwclock"):
                _run(["hwclock", "--systohc", "--localtime"], check=False)
        return 0

    cfg = load_config([root / "usr/share/conjunction/dual-boot.conf", root / "etc/conjunction/dual-boot.conf"])
    configured = args.mode or cfg.get("RTC_MODE", "auto")
    if args.lsblk_json:
        lsblk = json.loads(Path(args.lsblk_json).read_text(encoding="utf-8"))
    else:
        lsblk = read_lsblk()
    st = None
    try:
        st = read_efi_state()
    except DualBootError:
        pass
    reasons = detect_windows(lsblk, st)
    mode = decide_rtc_mode(configured, reasons)
    existing = adjtime.read_text(encoding="utf-8") if adjtime.exists() else None
    current = read_adjtime_mode(existing or "") or "utc"
    print(f"RTC_MODE={configured} windows={'yes' if reasons else 'no'} -> {mode} (currently {current})")
    for r in reasons:
        print(f"  windows evidence: {r}")
    if args.apply and mode != current:
        adjtime.parent.mkdir(parents=True, exist_ok=True)
        adjtime.write_text(render_adjtime(existing, mode), encoding="utf-8")
        print(f"wrote {adjtime}")
        if args.service_start and mode == "local":
            RTC_SWITCHED_FLAG.parent.mkdir(parents=True, exist_ok=True)
            RTC_SWITCHED_FLAG.touch()
    if args.service_start:
        RTC_MARKER.parent.mkdir(parents=True, exist_ok=True)
        RTC_MARKER.write_text(f"{mode}\n", encoding="utf-8")
    return 0


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(prog="conj-dualboot", description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("status")
    p.add_argument("--esp-partuuid")
    p.set_defaults(fn=cmd_status)

    p = sub.add_parser("boot-order")
    p.add_argument("--default", choices=("windows", "conjunction"))
    p.add_argument("--esp-partuuid", help="PARTUUID of Conjunction's ESP (used by the installer)")
    p.add_argument("--apply", action="store_true")
    p.add_argument("--from-config", action="store_true", help="boot-time mode: honour ENFORCE_BOOT_ORDER, never fail")
    p.add_argument("--save", action="store_true",
                   help="also store --default as DEFAULT_OS once the firmware accepted it (needs --default and --apply)")
    p.add_argument("--config", type=Path, default=ADMIN_CONFIG, metavar="PATH",
                   help="file --save writes (default: %(default)s)")
    p.set_defaults(fn=cmd_boot_order)

    p = sub.add_parser("reboot-windows")
    p.add_argument("--check", action="store_true")
    p.add_argument("--dry-run", action="store_true")
    p.add_argument("--no-reboot", action="store_true")
    p.set_defaults(fn=cmd_reboot_windows)

    p = sub.add_parser("others")
    p.set_defaults(fn=cmd_others)

    p = sub.add_parser("reboot-to")
    p.add_argument("entry", help="firmware entry number from `others`, e.g. 0004")
    p.add_argument("--dry-run", action="store_true")
    p.set_defaults(fn=cmd_reboot_to)

    p = sub.add_parser("rtc")
    p.add_argument("--mode", choices=("auto", "local", "utc"))
    p.add_argument("--root", default="/", help="target root (installer passes the new deployment)")
    p.add_argument("--lsblk-json")
    p.add_argument("--apply", action="store_true")
    p.add_argument("--service-start", action="store_true", help=argparse.SUPPRESS)
    p.add_argument("--service-stop", action="store_true", help=argparse.SUPPRESS)
    p.set_defaults(fn=cmd_rtc)

    args = ap.parse_args(argv)
    if getattr(args, "save", False) and (args.from_config or not (args.apply and args.default)):
        ap.error("--save needs --default OS and --apply, and cannot be combined with --from-config")
    try:
        return args.fn(args)
    except DualBootError as exc:
        print(f"conj-dualboot: {exc}", file=sys.stderr)
        return 0 if getattr(args, "from_config", False) else 1


if __name__ == "__main__":
    raise SystemExit(main())
