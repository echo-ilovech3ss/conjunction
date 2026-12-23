#!/usr/bin/env python3
"""Strict partition-layout safety validator for Conjunction bare-metal installs.

Prevents accidental wipes of Windows Dynamic Disk (LDM) volumes or NVMe Windows OS
drives when replacing a single pre-existing Linux partition on a shared GPT disk.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
import sys
from typing import Any, Dict, List, Optional, Sequence, Tuple

GPT_EFI_SYSTEM = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
GPT_LDM_METADATA = "5808c8aa-7e8f-42e0-85d2-e1e90434cfb3"
GPT_LDM_DATA = "af9b60a0-1431-4f62-bc68-3311714a69ad"
GPT_MS_RESERVED = "e3c9e316-0b5c-4db8-817d-f92df00215ae"
GPT_MS_BASIC_DATA = "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"
GPT_WIN_RECOVERY = "de94bba4-06d1-4d40-a16a-bfd50179d6ac"

FORBIDDEN_ROOT_PARTTYPES = {
    GPT_EFI_SYSTEM: "EFI System Partition",
    GPT_LDM_METADATA: "Windows LDM Metadata",
    GPT_LDM_DATA: "Windows LDM Data (B:/E:)",
    GPT_MS_RESERVED: "Microsoft Reserved (MSR)",
    GPT_MS_BASIC_DATA: "Microsoft Basic Data",
    GPT_WIN_RECOVERY: "Windows Recovery",
}

FORBIDDEN_ROOT_FSTYPES = {
    "ntfs",
    "vfat",
    "fat32",
    "fat16",
    "exfat",
    "ldm",
    "LVM2_member",
    "crypto_LUKS",
    "linux_raid_member",
    "BitLocker",
}

GIB = 1024**3
MIB = 1024**2

# Default bounds tuned to Shreyas's observed 512.0 GiB Linux partition & 1.0 GiB EFI:
DEFAULT_ROOT_MIN_BYTES = 500 * GIB
DEFAULT_ROOT_MAX_BYTES = 525 * GIB
DEFAULT_EFI_MIN_BYTES = 900 * MIB
DEFAULT_EFI_MAX_BYTES = int(1.3 * GIB)


class PartitionSafetyError(ValueError):
    """Raised whenever any partition-guard safety invariant fails."""


@dataclass(frozen=True)
class PartitionInfo:
    name: str
    path: str
    dev_type: str
    size_bytes: int
    parttype: str
    fstype: str
    pkname: str
    mountpoints: Tuple[str, ...]
    partuuid: str
    label: str


@dataclass(frozen=True)
class DiskInfo:
    name: str
    path: str
    pttype: str
    model: str
    tran: str
    size_bytes: int
    partitions: Tuple[PartitionInfo, ...]


def _norm_guid(val: Optional[str]) -> str:
    return (val or "").strip().lower()


def _norm_dev_path(name_or_path: str) -> str:
    s = (name_or_path or "").strip()
    if not s:
        return ""
    return s if s.startswith("/dev/") else f"/dev/{s}"


def _extract_mountpoints(node: Dict[str, Any]) -> Tuple[str, ...]:
    mps: List[str] = []
    if node.get("mountpoints") and isinstance(node["mountpoints"], list):
        mps.extend(str(m) for m in node["mountpoints"] if m)
    elif node.get("mountpoint"):
        mps.append(str(node["mountpoint"]))
    return tuple(mps)


def _flatten_children(
    node: Dict[str, Any], parent_disk_name: str, out: List[PartitionInfo]
) -> None:
    for child in node.get("children") or []:
        dev_type = (child.get("type") or "").strip().lower()
        name = (child.get("name") or "").strip()
        path = _norm_dev_path(child.get("path") or name)
        if dev_type == "part":
            out.append(
                PartitionInfo(
                    name=name,
                    path=path,
                    dev_type=dev_type,
                    size_bytes=int(child.get("size") or 0),
                    parttype=_norm_guid(child.get("parttype")),
                    fstype=(child.get("fstype") or "").strip(),
                    pkname=(child.get("pkname") or parent_disk_name).strip(),
                    mountpoints=_extract_mountpoints(child),
                    partuuid=_norm_guid(child.get("partuuid")),
                    label=(child.get("label") or "").strip(),
                )
            )
        elif dev_type in {"ldm", "lvm", "dm", "crypt", "raid"}:
            # Propagate live mountpoints on LDM/DM children back so disk isn't modified while active
            if _extract_mountpoints(child):
                out.append(
                    PartitionInfo(
                        name=name,
                        path=path,
                        dev_type=dev_type,
                        size_bytes=int(child.get("size") or 0),
                        parttype=_norm_guid(child.get("parttype")),
                        fstype=(child.get("fstype") or "").strip(),
                        pkname=parent_disk_name,
                        mountpoints=_extract_mountpoints(child),
                        partuuid="",
                        label="",
                    )
                )
        _flatten_children(child, parent_disk_name, out)


def parse_lsblk_json(raw_json: str, *, allow_loop: bool = False) -> List[DiskInfo]:
    """Parse `lsblk --json --bytes --output NAME,PATH,TYPE,SIZE,PTTYPE,PARTTYPE,FSTYPE,PKNAME,MOUNTPOINTS,PARTUUID,LABEL,MODEL,TRAN`."""
    data = json.loads(raw_json)
    allowed_types = {"disk", "loop"} if allow_loop else {"disk"}
    disks: List[DiskInfo] = []
    for dev in data.get("blockdevices") or []:
        if (dev.get("type") or "").strip().lower() not in allowed_types:
            continue
        name = (dev.get("name") or "").strip()
        path = _norm_dev_path(dev.get("path") or name)
        parts: List[PartitionInfo] = []
        _flatten_children(dev, name, parts)
        disks.append(
            DiskInfo(
                name=name,
                path=path,
                pttype=(dev.get("pttype") or "").strip().lower(),
                model=(dev.get("model") or "").strip(),
                tran=(dev.get("tran") or "").strip().lower(),
                size_bytes=int(dev.get("size") or 0),
                partitions=tuple(parts),
            )
        )
    return disks


def validate_targets(
    disks: Sequence[DiskInfo],
    root_path: str,
    efi_path: str,
    *,
    root_min_bytes: int = DEFAULT_ROOT_MIN_BYTES,
    root_max_bytes: int = DEFAULT_ROOT_MAX_BYTES,
    efi_min_bytes: int = DEFAULT_EFI_MIN_BYTES,
    efi_max_bytes: int = DEFAULT_EFI_MAX_BYTES,
    require_ldm_siblings: bool = True,
) -> Tuple[DiskInfo, PartitionInfo, PartitionInfo]:
    """Strictly validate root + EFI targets and refuse any hazardous disk/partition."""
    norm_root = _norm_dev_path(root_path)
    norm_efi = _norm_dev_path(efi_path)
    if not norm_root or not norm_efi:
        raise PartitionSafetyError("Both root and EFI partition device paths are required.")
    if norm_root == norm_efi:
        raise PartitionSafetyError(f"Root and EFI cannot be the same device ({norm_root}).")

    part_lookup: Dict[str, Tuple[DiskInfo, PartitionInfo]] = {}
    for d in disks:
        if d.path in {norm_root, norm_efi}:
            raise PartitionSafetyError(
                f"Target {d.path} is a whole disk, not a partition. Whole-disk targets are forbidden."
            )
        for p in d.partitions:
            if p.dev_type == "part":
                part_lookup[p.path] = (d, p)

    if norm_root not in part_lookup:
        raise PartitionSafetyError(f"Root partition not found: {norm_root}")
    if norm_efi not in part_lookup:
        raise PartitionSafetyError(f"EFI partition not found: {norm_efi}")

    root_disk, root_part = part_lookup[norm_root]
    efi_disk, efi_part = part_lookup[norm_efi]

    if root_disk.path != efi_disk.path:
        raise PartitionSafetyError(
            f"Root ({norm_root} on {root_disk.path}) and EFI ({norm_efi} on {efi_disk.path}) must live on the same disk."
        )

    if root_disk.pttype != "gpt":
        raise PartitionSafetyError(
            f"Disk {root_disk.path} has partition table '{root_disk.pttype or 'unknown'}', expected 'gpt'."
        )

    # Reject mounted volumes or active LDM/NTFS mounts anywhere on target disk
    for node in root_disk.partitions:
        if node.mountpoints:
            raise PartitionSafetyError(
                f"Target disk {root_disk.path} has active mount(s) on {node.path}: {node.mountpoints}. Unmount first."
            )

    # Forbid targeting NVMe/Windows OS drives holding Microsoft Basic Data or Windows Recovery
    for sibling in root_disk.partitions:
        if sibling.dev_type != "part":
            continue
        if sibling.parttype in {GPT_MS_BASIC_DATA, GPT_WIN_RECOVERY}:
            raise PartitionSafetyError(
                f"Refusing disk {root_disk.path} ({root_disk.model}): contains Windows OS partition {sibling.path} ({sibling.parttype})."
            )

    if require_ldm_siblings:
        sibling_types = {p.parttype for p in root_disk.partitions if p.dev_type == "part"}
        if GPT_LDM_METADATA not in sibling_types or GPT_LDM_DATA not in sibling_types:
            raise PartitionSafetyError(
                f"Disk {root_disk.path} does not match expected LDM dual-boot layout "
                f"(missing LDM Metadata {GPT_LDM_METADATA} or LDM Data {GPT_LDM_DATA})."
            )

    # Verify target ROOT partition
    if root_part.parttype in FORBIDDEN_ROOT_PARTTYPES:
        raise PartitionSafetyError(
            f"Refusing root target {root_part.path}: protected partition type {FORBIDDEN_ROOT_PARTTYPES[root_part.parttype]} ({root_part.parttype})."
        )
    if root_part.fstype in FORBIDDEN_ROOT_FSTYPES or root_part.fstype.lower() in FORBIDDEN_ROOT_FSTYPES:
        raise PartitionSafetyError(
            f"Refusing root target {root_part.path}: protected filesystem '{root_part.fstype}'."
        )
    if not (root_min_bytes <= root_part.size_bytes <= root_max_bytes):
        raise PartitionSafetyError(
            f"Refusing root target {root_part.path}: size {root_part.size_bytes / GIB:.2f} GiB "
            f"is outside allowed bounds [{root_min_bytes / GIB:.2f}, {root_max_bytes / GIB:.2f}] GiB."
        )

    # Verify target EFI partition
    if efi_part.parttype != GPT_EFI_SYSTEM:
        raise PartitionSafetyError(
            f"Refusing EFI target {efi_part.path}: PARTTYPE is '{efi_part.parttype}', expected EFI System ({GPT_EFI_SYSTEM})."
        )
    if efi_part.fstype.lower() != "vfat":
        raise PartitionSafetyError(
            f"Refusing EFI target {efi_part.path}: FSTYPE is '{efi_part.fstype or 'empty'}', expected 'vfat' (refusing to reformat EFI)."
        )
    if not (efi_min_bytes <= efi_part.size_bytes <= efi_max_bytes):
        raise PartitionSafetyError(
            f"Refusing EFI target {efi_part.path}: size {efi_part.size_bytes / MIB:.1f} MiB "
            f"is outside allowed bounds [{efi_min_bytes / MIB:.1f} MiB, {efi_max_bytes / GIB:.2f} GiB] "
            f"(protects against picking the 100 MiB Windows NVMe EFI)."
        )

    return root_disk, root_part, efi_part


def auto_detect_targets(
    disks: Sequence[DiskInfo],
    *,
    root_min_bytes: int = DEFAULT_ROOT_MIN_BYTES,
    root_max_bytes: int = DEFAULT_ROOT_MAX_BYTES,
    efi_min_bytes: int = DEFAULT_EFI_MIN_BYTES,
    efi_max_bytes: int = DEFAULT_EFI_MAX_BYTES,
    require_ldm_siblings: bool = True,
) -> Tuple[DiskInfo, PartitionInfo, PartitionInfo]:
    """Deterministically find the single safe (disk, 512 GiB root, 1 GiB EFI) tuple."""
    matches: List[Tuple[DiskInfo, PartitionInfo, PartitionInfo]] = []
    reasons: List[str] = []

    for d in disks:
        if d.pttype != "gpt":
            continue
        efis = [
            p
            for p in d.partitions
            if p.dev_type == "part"
            and p.parttype == GPT_EFI_SYSTEM
            and efi_min_bytes <= p.size_bytes <= efi_max_bytes
        ]
        roots = [
            p
            for p in d.partitions
            if p.dev_type == "part"
            and p.parttype not in FORBIDDEN_ROOT_PARTTYPES
            and p.fstype.lower() not in FORBIDDEN_ROOT_FSTYPES
            and root_min_bytes <= p.size_bytes <= root_max_bytes
        ]
        if len(efis) == 1 and len(roots) == 1:
            try:
                matches.append(
                    validate_targets(
                        disks,
                        roots[0].path,
                        efis[0].path,
                        root_min_bytes=root_min_bytes,
                        root_max_bytes=root_max_bytes,
                        efi_min_bytes=efi_min_bytes,
                        efi_max_bytes=efi_max_bytes,
                        require_ldm_siblings=require_ldm_siblings,
                    )
                )
            except PartitionSafetyError as exc:
                reasons.append(f"{d.path}: {exc}")

    if len(matches) != 1:
        detail = "; ".join(reasons) if reasons else f"found {len(matches)} matching layout(s)"
        raise PartitionSafetyError(
            f"Could not unambiguously auto-detect target (1 GiB EFI + Linux root): {detail}"
        )
    return matches[0]


def main() -> int:
    ap = argparse.ArgumentParser(description="Validate safe dual-boot install target partitions.")
    ap.add_argument("--lsblk-json", required=True, help="Path to JSON file from `lsblk -J -b ...` (or '-')")
    ap.add_argument("--root", help="Explicit root partition path (e.g. /dev/sda2)")
    ap.add_argument("--efi", help="Explicit EFI partition path (e.g. /dev/sda1)")
    ap.add_argument("--auto", action="store_true", help="Auto-detect unique safe (disk, root, efi)")
    ap.add_argument("--root-min-bytes", type=int, default=DEFAULT_ROOT_MIN_BYTES)
    ap.add_argument("--root-max-bytes", type=int, default=DEFAULT_ROOT_MAX_BYTES)
    ap.add_argument("--efi-min-bytes", type=int, default=DEFAULT_EFI_MIN_BYTES)
    ap.add_argument("--efi-max-bytes", type=int, default=DEFAULT_EFI_MAX_BYTES)
    ap.add_argument("--allow-no-ldm", action="store_true", help="Do not require LDM Metadata+Data siblings")
    ap.add_argument("--allow-loop", action="store_true", help="Allow loop-backed virtual disks for harness testing")
    ap.add_argument("--format", choices=("json", "shell"), default="json")
    args = ap.parse_args()

    raw = sys.stdin.read() if args.lsblk_json == "-" else open(args.lsblk_json, "r", encoding="utf-8").read()
    disks = parse_lsblk_json(raw, allow_loop=args.allow_loop)

    try:
        if args.auto:
            disk, root_p, efi_p = auto_detect_targets(
                disks,
                root_min_bytes=args.root_min_bytes,
                root_max_bytes=args.root_max_bytes,
                efi_min_bytes=args.efi_min_bytes,
                efi_max_bytes=args.efi_max_bytes,
                require_ldm_siblings=not args.allow_no_ldm,
            )
        else:
            if not args.root or not args.efi:
                raise PartitionSafetyError("Specify --auto or both --root and --efi.")
            disk, root_p, efi_p = validate_targets(
                disks,
                args.root,
                args.efi,
                root_min_bytes=args.root_min_bytes,
                root_max_bytes=args.root_max_bytes,
                efi_min_bytes=args.efi_min_bytes,
                efi_max_bytes=args.efi_max_bytes,
                require_ldm_siblings=not args.allow_no_ldm,
            )
    except PartitionSafetyError as exc:
        print(f"SAFETY ABORT: {exc}", file=sys.stderr)
        return 2

    payload = {
        "disk": disk.path,
        "disk_model": disk.model,
        "root_part": root_p.path,
        "root_partuuid": root_p.partuuid,
        "root_size_bytes": root_p.size_bytes,
        "root_fstype": root_p.fstype,
        "efi_part": efi_p.path,
        "efi_partuuid": efi_p.partuuid,
        "efi_size_bytes": efi_p.size_bytes,
    }
    if args.format == "shell":
        for k, v in payload.items():
            escaped = str(v).replace("'", "'\"'\"'")
            print(f"GUARD_{k.upper()}='{escaped}'")
    else:
        print(json.dumps(payload, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
