#!/usr/bin/env python3
"""Sync Bluetooth Classic Link Keys & BLE LTK/ERand/EDIV/IRK from Windows to BlueZ.

Solves dual-boot single-device Bluetooth peripherals (e.g., Lenovo WL310 BLE mouse)
so they seamlessly reconnect in both Windows 11 and Conjunction OS without re-pairing.

Usage from Windows (Step 1, elevated cmd/PowerShell):
    psexec -s -i reg export HKLM\\SYSTEM\\CurrentControlSet\\Services\\BTHPORT\\Parameters\\Keys C:\\bt-keys.reg /y
(Or mount Windows C: read-only in Conjunction and use chntpw/hivex to export.)

Usage in Conjunction OS (Step 2):
    sudo python3 sync-bt-keys-from-windows.py --reg /path/to/bt-keys.reg --apply
"""

from __future__ import annotations

import argparse
import configparser
from pathlib import Path
import re
import sys
from typing import Dict, Tuple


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


def merge_bluez_info_file(info_path: Path, sections: Dict[str, Dict[str, str]]) -> None:
    cfg = configparser.RawConfigParser()
    cfg.optionxform = str
    cfg.read(info_path, encoding="utf-8")
    for sec, kv in sections.items():
        if not cfg.has_section(sec):
            cfg.add_section(sec)
        for k, v in kv.items():
            cfg.set(sec, k, v)
    with info_path.open("w", encoding="utf-8") as fh:
        cfg.write(fh, space_around_delimiters=False)


def apply_to_bluez(bluez_root: Path, entries: Dict[Tuple[str, str], Dict[str, object]], apply: bool) -> int:
    changed = 0
    for (adapter, device), win_data in sorted(entries.items()):
        sections = build_bluez_updates(win_data)
        if not sections:
            continue
        info_path = bluez_root / adapter / device / "info"
        print(f"{adapter} / {device} -> {list(sections.keys())} ({info_path})")
        if not apply:
            continue
        if not info_path.exists():
            print(f"  SKIP: Pair {device} once in Conjunction OS first so {info_path} exists.", file=sys.stderr)
            continue

        merge_bluez_info_file(info_path, sections)
        changed += 1
    return changed


def main() -> int:
    ap = argparse.ArgumentParser(description="Sync Windows Bluetooth keys into BlueZ for dual-boot.")
    ap.add_argument("--reg", required=True, type=Path, help="Path to exported Windows BTHPORT Keys .reg file")
    ap.add_argument("--bluez-root", type=Path, default=Path("/var/lib/bluetooth"), help="BlueZ state directory")
    ap.add_argument("--apply", action="store_true", help="Write keys to /var/lib/bluetooth (default: dry run)")
    args = ap.parse_args()

    text = decode_reg_text(args.reg.read_bytes())
    entries = parse_windows_bt_reg(text)
    if not entries:
        print("No Bluetooth keys found in .reg file.", file=sys.stderr)
        return 1
    apply_to_bluez(args.bluez_root, entries, args.apply)
    if args.apply:
        print("Done. Run: sudo systemctl restart bluetooth")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
