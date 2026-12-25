#!/usr/bin/env python3
"""Sync Bluetooth Classic Link Keys & BLE LTK/ERand/EDIV/IRK from Windows to BlueZ.

Solves dual-boot single-device Bluetooth peripherals (e.g., Lenovo WL310 BLE mouse)
so they seamlessly reconnect in both Windows 11 and Conjunction OS without re-pairing.

Usage in Conjunction OS, with the Windows drive mounted (read-only is enough):
    sudo python3 sync-bt-keys-from-windows.py --auto-find --apply
    sudo python3 sync-bt-keys-from-windows.py --hive /mnt/Windows/System32/config/SYSTEM --apply
The hive is only ever read. A drive locked by BitLocker has to be unlocked first.

Or export the keys from Windows (elevated cmd/PowerShell) and use that file:
    psexec -s -i reg export HKLM\\SYSTEM\\CurrentControlSet\\Services\\BTHPORT\\Parameters\\Keys C:\\bt-keys.reg /y
    sudo python3 sync-bt-keys-from-windows.py --reg /path/to/bt-keys.reg --apply

Without --apply nothing is written.
"""

from __future__ import annotations

import argparse
import configparser
import importlib.util
import io
import os
from pathlib import Path
import re
import sys
import tempfile
from typing import Dict, Iterable, Iterator, List, NamedTuple, Optional, Tuple

BTHPORT_KEYS = "Services\\BTHPORT\\Parameters\\Keys"
HIVE_PARTS = ("Windows", "System32", "config", "SYSTEM")
AUTO_FIND_ROOTS = (Path("/mnt"), Path("/run/media"), Path("/media"))
AUTO_FIND_DEPTH = 2  # /run/media/<user>/<drive>

# Device values that are used, with the exact names Windows writes and .reg exports carry.
BINARY_VALUES = ("LinkKey", "LTK", "ERand", "IRK", "CSRK", "CSRKInbound")
NUMBER_VALUES = ("KeyLength", "EDIV", "AddressType", "OutboundSignCounter", "InboundSignCounter")
VALUE_NAMES = {name.upper(): name for name in BINARY_VALUES + NUMBER_VALUES}
SECRET_VALUES = ("LinkKey", "LTK", "IRK", "CSRK", "CSRKInbound")
ADAPTER_IRK_NAMES = ("CentralIRK", "MasterIRK")

Entries = Dict[Tuple[str, str], Dict[str, object]]


def normalize_mac(raw: str) -> str:
    clean = re.sub(r"[^0-9A-Fa-f]", "", raw).upper()
    if len(clean) != 12:
        raise ValueError(f"Invalid Bluetooth MAC: {raw!r}")
    return ":".join(clean[i : i + 2] for i in range(0, 12, 2))


def decode_reg_text(raw_bytes: bytes) -> str:
    if raw_bytes.startswith(b"\xff\xfe") or raw_bytes.startswith(b"\xfe\xff"):
        return raw_bytes.decode("utf-16")
    return raw_bytes.decode("utf-8", errors="replace")


def parse_windows_bt_reg(reg_text: str) -> Dict[Tuple[str, str], Dict[str, object]]:
    """Parse an exported Windows BTHPORT\\Parameters\\Keys .reg file."""
    # Unfold backslash-continued lines from Windows regedit exports
    unfolded = re.sub(r"\\\r?\n[ \t]*", "", reg_text)
    entries: Dict[Tuple[str, str], Dict[str, object]] = {}

    cur_adapter: str | None = None
    cur_device: str | None = None

    key_hdr_re = re.compile(
        r"^\[.*\\BTHPORT\\Parameters\\Keys\\([0-9A-Fa-f]{12})(?:\\([0-9A-Fa-f]{12}))?\]\s*$",
        re.IGNORECASE,
    )
    kv_re = re.compile(r'^"([^"]+)"=(.+?)\s*$')

    for line in unfolded.splitlines():
        line = line.strip()
        if not line:
            continue
        m = key_hdr_re.match(line)
        if m:
            cur_adapter = normalize_mac(m.group(1))
            cur_device = normalize_mac(m.group(2)) if m.group(2) else None
            if cur_device:
                entries.setdefault((cur_adapter, cur_device), {})
            continue
        if line.startswith("["):
            cur_adapter = None
            cur_device = None
            continue
        if not cur_adapter:
            continue

        kvm = kv_re.match(line)
        if not kvm:
            continue
        name, val = kvm.group(1), kvm.group(2)

        if cur_device is None:
            # Classic Bluetooth link keys live directly under <Adapter> with key name = <12hex>
            if re.fullmatch(r"[0-9A-Fa-f]{12}", name) and val.lower().startswith("hex:"):
                dev_mac = normalize_mac(name)
                raw = bytes(int(b, 16) for b in val[4:].split(",") if b)
                entries.setdefault((cur_adapter, dev_mac), {})["LinkKey"] = raw
        else:
            dev_map = entries.setdefault((cur_adapter, cur_device), {})
            low = val.lower()
            if low.startswith("dword:"):
                dev_map[name] = int(val[6:], 16)
            elif re.match(r"hex(?:\([0-9a-f]+\))?:", low):
                hex_part = val.split(":", 1)[1]
                dev_map[name] = bytes(int(b, 16) for b in hex_part.split(",") if b)

    return entries


def load_win_regf():
    """Import win_regf.py from next to this script, or from where the OS image keeps it."""
    if "win_regf" in sys.modules:
        return sys.modules["win_regf"]
    for folder in (Path(__file__).resolve().parent, Path("/usr/lib/conjunction")):
        path = folder / "win_regf.py"
        if path.is_file():
            spec = importlib.util.spec_from_file_location("win_regf", path)
            module = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(module)
            sys.modules["win_regf"] = module
            return module
    raise FileNotFoundError("win_regf.py is not installed, so Windows hives cannot be read. Use --reg instead.")


class HiveKeys(NamedTuple):
    entries: Entries
    adapter_irks: Dict[str, bytes]  # the PC's own identity key, per adapter
    control_set: Optional[str]  # None if the hive has no Bluetooth keys at all
    dirty: bool
    notes: List[str]


def _is_mac_name(name: str) -> bool:
    return re.fullmatch(r"[0-9A-Fa-f]{12}", name) is not None


def read_windows_hive(path: Path) -> HiveKeys:
    """Read Bluetooth keys from an offline SYSTEM hive, in the same form as parse_windows_bt_reg."""
    regf = load_win_regf()
    hive = regf.RegistryHive(path)
    entries: Entries = {}
    adapter_irks: Dict[str, bytes] = {}
    notes: List[str] = []

    control_set, keys = None, None
    for name in hive.control_sets():
        keys = hive.key(f"{name}\\{BTHPORT_KEYS}")
        if keys is not None:
            control_set = name
            break

    for adapter_key in keys.subkeys() if keys is not None else ():
        if not _is_mac_name(adapter_key.name):
            continue
        adapter = normalize_mac(adapter_key.name)
        for value in adapter_key.values():
            if value.type != regf.REG_BINARY:
                continue
            if _is_mac_name(value.name):
                entries.setdefault((adapter, normalize_mac(value.name)), {})["LinkKey"] = value.data
            elif value.name.upper() in map(str.upper, ADAPTER_IRK_NAMES) and len(value.data) == 16:
                adapter_irks[adapter] = value.data

        for device_key in adapter_key.subkeys():
            if not _is_mac_name(device_key.name):
                continue
            device = normalize_mac(device_key.name)
            dev_map = entries.setdefault((adapter, device), {})
            for value in device_key.values():
                name = VALUE_NAMES.get(value.name.upper())
                if name in BINARY_VALUES:
                    dev_map[name] = value.data
                elif name in NUMBER_VALUES:
                    dev_map[name] = value.as_int()
            # Windows can store 0 here. The kernel uses only EncSize bytes of the key and zeroes
            # the rest, so 0 would turn a good key into an all-zero one. Valid sizes are 7-16.
            size = dev_map.get("KeyLength")
            if size is not None and not 7 <= size <= 16:
                del dev_map["KeyLength"]
                notes.append(f"{adapter} / {device}: Windows gives key length {size}, using the full 16 bytes")

    return HiveKeys(entries, adapter_irks, control_set, hive.dirty, notes)


def _child_ignoring_case(folder: Path, name: str) -> Optional[Path]:
    """NTFS names can differ in case (WINDOWS, system32), and Linux mounts are case-sensitive."""
    exact = folder / name
    try:
        if exact.exists():
            return exact
        return next((p for p in sorted(folder.iterdir()) if p.name.lower() == name.lower()), None)
    except OSError:
        return None


def _hive_in(folder: Path) -> Optional[Path]:
    path: Optional[Path] = folder
    for part in HIVE_PARTS:
        path = _child_ignoring_case(path, part)
        if path is None:
            return None
    try:
        return path if path.is_file() else None
    except OSError:
        return None


def find_system_hives(roots: Optional[Iterable[Path]] = None) -> List[Path]:
    """SYSTEM hives of the Windows drives mounted at or up to two folders below the mount roots."""

    def scan(folder: Path, depth: int) -> Iterator[Path]:
        hive = _hive_in(folder)
        if hive is not None:
            yield hive  # a Windows drive: nothing below it (such as Windows.old) is of interest
            return
        if depth == 0:
            return
        try:
            children = sorted(p for p in folder.iterdir() if p.is_dir() and not p.is_symlink())
        except OSError:
            return
        for child in children:
            yield from scan(child, depth - 1)

    found: Dict[Path, Path] = {}
    for root in AUTO_FIND_ROOTS if roots is None else roots:
        for hive in scan(Path(root), AUTO_FIND_DEPTH):
            found.setdefault(hive.resolve(), hive)  # /media can be a link to /run/media
    return list(found.values())


def build_bluez_updates(win_data: Dict[str, object]) -> Dict[str, Dict[str, str]]:
    """Convert parsed Windows BTHPORT key dictionary into BlueZ `info` INI sections."""
    updates: Dict[str, Dict[str, str]] = {}

    if isinstance(win_data.get("LinkKey"), (bytes, bytearray)) and len(win_data["LinkKey"]) == 16:
        updates["LinkKey"] = {"Key": bytes(win_data["LinkKey"]).hex().upper()}

    if isinstance(win_data.get("LTK"), (bytes, bytearray)) and len(win_data["LTK"]) == 16:
        enc_size = int(win_data.get("KeyLength", 16))
        ediv = int(win_data.get("EDIV", 0))
        erand_raw = win_data.get("ERand", b"\x00" * 8)
        erand = int.from_bytes(bytes(erand_raw)[:8].ljust(8, b"\x00"), "little")
        updates["LongTermKey"] = {
            "Key": bytes(win_data["LTK"]).hex().upper(),
            "Authenticated": "0",
            "EncSize": str(enc_size),
            "EDiv": str(ediv),
            "Rand": str(erand),
        }

    if isinstance(win_data.get("IRK"), (bytes, bytearray)) and len(win_data["IRK"]) == 16:
        updates["IdentityResolvingKey"] = {"Key": bytes(win_data["IRK"]).hex().upper()}

    return updates


def build_extended_updates(win_data: Dict[str, object]) -> Dict[str, Dict[str, str]]:
    """BlueZ sections for the values build_bluez_updates leaves out (--extended)."""
    updates: Dict[str, Dict[str, str]] = {}

    if win_data.get("AddressType") in (0, 1):
        updates["General"] = {"AddressType": "static" if win_data["AddressType"] else "public"}

    for name, counter, section in (
        ("CSRK", "OutboundSignCounter", "LocalSignatureKey"),
        ("CSRKInbound", "InboundSignCounter", "RemoteSignatureKey"),
    ):
        key = win_data.get(name)
        if isinstance(key, (bytes, bytearray)) and len(key) == 16:
            updates[section] = {
                "Key": bytes(key).hex().upper(),
                "Counter": str(win_data.get(counter, 0)),
                "Authenticated": "false",
            }

    return updates


def write_private_file(path: Path, text: str) -> None:
    """Replace path in one step, readable by its owner only. A crash leaves the old file."""
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)  # created as 0600
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
            fh.flush()
            os.fsync(fh.fileno())
        os.replace(tmp_name, path)
    except BaseException:
        os.unlink(tmp_name)
        raise


def merge_bluez_info_file(info_path: Path, sections: Dict[str, Dict[str, str]]) -> None:
    cfg = configparser.RawConfigParser()
    cfg.optionxform = str
    cfg.read(info_path, encoding="utf-8")
    for sec, kv in sections.items():
        if not cfg.has_section(sec):
            cfg.add_section(sec)
        elif "Counter" in kv and cfg.get(sec, "Key", fallback="").upper() == kv["Key"]:
            # Devices reject a signing counter that goes backwards, so keep the higher one.
            kv = {**kv, "Counter": str(max(int(kv["Counter"]), cfg.getint(sec, "Counter", fallback=0)))}
        for k, v in kv.items():
            cfg.set(sec, k, v)
    buf = io.StringIO()
    cfg.write(buf, space_around_delimiters=False)
    write_private_file(info_path, buf.getvalue())


def apply_to_bluez(
    bluez_root: Path,
    entries: Dict[Tuple[str, str], Dict[str, object]],
    apply: bool,
    *,
    extended: bool = False,
    show_keys: bool = False,
) -> int:
    changed = 0
    for (adapter, device), win_data in sorted(entries.items()):
        sections = build_bluez_updates(win_data)
        if extended and sections:
            sections.update(build_extended_updates(win_data))
        if not sections:
            continue
        info_path = bluez_root / adapter / device / "info"
        print(f"{adapter} / {device} -> {list(sections.keys())} ({info_path})")
        if show_keys:
            for name in SECRET_VALUES:
                if isinstance(win_data.get(name), (bytes, bytearray)):
                    print(f"  {name}: {bytes(win_data[name]).hex().upper()}")
        if not apply:
            continue
        if not info_path.exists():
            print(f"  SKIP: Pair {device} once in Conjunction OS first so {info_path} exists.", file=sys.stderr)
            continue

        merge_bluez_info_file(info_path, sections)
        changed += 1
    return changed


def load_from_hive(args: argparse.Namespace) -> Optional[Entries]:
    """Entries for --hive/--auto-find, or None after printing why there are none."""
    path = args.hive
    if path is None:
        found = find_system_hives()
        if not found:
            places = ", ".join(str(root) for root in AUTO_FIND_ROOTS)
            print(f"No Windows drive found under {places}. Mount (and unlock) it first.", file=sys.stderr)
            return None
        if len(found) > 1:
            print("Found more than one Windows installation. Choose one with --hive:", file=sys.stderr)
            for hive in found:
                print(f"  {hive}", file=sys.stderr)
            return None
        path = found[0]

    try:
        result = read_windows_hive(path)
    except (OSError, ValueError) as exc:
        print(f"Cannot read the Windows registry: {exc}", file=sys.stderr)
        return None

    print(f"Windows registry: {path} ({result.control_set or 'no Bluetooth keys'}, read-only)")
    if result.dirty:
        print(
            "WARNING: Windows has not finished saving this registry, so recent pairings may be missing. "
            "If a device does not connect, start Windows, restart it once, then run this again.",
            file=sys.stderr,
        )
    for note in result.notes:
        print(f"NOTE: {note}")
    for adapter, irk in sorted(result.adapter_irks.items()):
        shown = f": {irk.hex().upper()}" if args.show_keys else ""
        print(f"NOTE: {adapter} has its own identity key (CentralIRK) in Windows; it is not copied{shown}")
    if not args.extended:
        for (adapter, device), win_data in sorted(result.entries.items()):
            extra = [n for n in ("CSRK", "CSRKInbound", "AddressType") if n in win_data]
            if extra:
                print(f"NOTE: {adapter} / {device} also has {', '.join(extra)}; add --extended to copy")
    if not result.entries:
        print("No Bluetooth keys found in the Windows registry.", file=sys.stderr)
        return None
    return result.entries


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Sync Windows Bluetooth keys into BlueZ for dual-boot.")
    source = ap.add_mutually_exclusive_group(required=True)
    source.add_argument("--reg", type=Path, help="Path to exported Windows BTHPORT Keys .reg file")
    source.add_argument("--hive", type=Path, help="Path to Windows/System32/config/SYSTEM on a mounted Windows drive")
    source.add_argument("--auto-find", action="store_true", help="Look for the SYSTEM hive on mounted drives")
    ap.add_argument("--bluez-root", type=Path, default=Path("/var/lib/bluetooth"), help="BlueZ state directory")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--apply", action="store_true", help="Write keys to /var/lib/bluetooth (default: dry run)")
    mode.add_argument("--dry-run", action="store_true", help="Only show what would be written (the default)")
    ap.add_argument("--extended", action="store_true", help="Also copy signing keys (CSRK) and the address type")
    ap.add_argument("--show-keys", action="store_true", help="Print the secret keys (keep the output private)")
    args = ap.parse_args(argv)

    if args.reg is not None:
        entries = parse_windows_bt_reg(decode_reg_text(args.reg.read_bytes()))
        if not entries:
            print("No Bluetooth keys found in .reg file.", file=sys.stderr)
            return 1
    else:
        entries = load_from_hive(args)
        if entries is None:
            return 1
    apply_to_bluez(args.bluez_root, entries, args.apply, extended=args.extended, show_keys=args.show_keys)
    if args.apply:
        print("Done. Run: sudo systemctl restart bluetooth")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
