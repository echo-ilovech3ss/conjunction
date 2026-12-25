#!/usr/bin/env python3
"""Mount volumes from Windows dynamic disks (LDM), run by /usr/bin/conj-ldm-mount.

Linux sees a dynamic disk only as opaque LDM partitions. `ldmtool` reads the Windows LDM
database and creates /dev/mapper/ldm_vol_* devices for the volumes in it (B: and E: on the
owner's PC). It has no code to change that database, and neither does this script.

* Mounts are read-only unless --rw is given.
* With --rw every volume must first pass the hibernation/dirty check in conj_ntfs_check.
* Mirrored and RAID-5 volumes are skipped: ldmtool assembles them with the kernel's RAID
  driver without "nosync", so just creating the device can start a resync that writes to
  the member disks.
* unmount uses plain `umount` (never lazy or forced), then `ldmtool remove all`, which only
  drops the /dev/mapper devices.

Subcommands: list, mount, unmount. Exit codes: 0 fine, 1 error, 2 a volume was refused
because writing to it is not safe.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import glob
import json
import os
from pathlib import Path
import re
import sys
from typing import Any, Iterable, List, Optional, Set
import unicodedata

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import conj_ntfs_check as nc  # noqa: E402

DEFAULT_ROOT = "/run/media/conjunction-ldm"
MAPPER_PREFIX = "/dev/mapper/ldm_vol_"
GUID_RE = re.compile(r"^[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}$")
PLAIN_TYPES = {"simple", "spanned", "striped"}  # device-mapper only remaps reads and writes
SECTOR = 512
MAX_NAME_BYTES = 100


class LdmError(nc.CheckError):
    pass


class LdmSystem(nc.System):
    def ldm_nodes(self) -> List[str]:
        return sorted(glob.glob(MAPPER_PREFIX + "*"))


@dataclass
class Volume:
    name: str
    group: str  # disk group GUID
    guid: str = ""
    type: str = ""
    size_bytes: int = 0
    letter: str = ""
    device: str = ""
    label: str = ""
    status: str = "available"
    mountpoint: str = ""
    mode: str = ""
    reasons: List[str] = field(default_factory=list)

    @property
    def title(self) -> str:
        return f"{self.name} ({self.letter}:)" if self.letter else self.name


# --------------------------------------------------------------------------- ldmtool


def parse_ldmtool_json(text: str) -> Any:
    """ldmtool prints JSON, but its log messages can appear on stdout before it."""
    decoder = json.JSONDecoder()
    for match in re.finditer(r"^[ \t]*(?=[\[{])", text or "", re.MULTILINE):
        try:
            return decoder.raw_decode(text, match.end())[0]
        except ValueError:
            continue
    raise LdmError("ldmtool did not return any usable data.")


def ldmtool(system: LdmSystem, *args: str) -> Any:
    result = system.run(["ldmtool", *args])
    if result.returncode == 127:
        raise LdmError("ldmtool is not installed (Fedora package: libldm).")
    if result.returncode != 0:
        raise LdmError(f"ldmtool {' '.join(args)} failed: {(result.stderr or '').strip() or 'no details'}")
    return parse_ldmtool_json(result.stdout)


def device_path(value: Optional[str]) -> str:
    """ldmtool shows either the device name or its full path. Accept nothing but LDM volumes."""
    if not value:
        return ""
    path = value if value.startswith("/") else f"/dev/mapper/{value}"
    if not path.startswith(MAPPER_PREFIX) or "/" in path[len(MAPPER_PREFIX) :]:
        raise LdmError(f"Unexpected device from ldmtool: {value!r}")
    return path


def show_volume(system: LdmSystem, group: str, name: str) -> Volume:
    data = ldmtool(system, "show", "volume", group, name)
    letter = re.match(r"^([A-Za-z]):\\?$", data.get("hint") or "")
    return Volume(
        name=name,
        group=group,
        guid=data.get("guid") or "",
        type=(data.get("type") or "").lower(),
        size_bytes=int(data.get("size") or 0) * SECTOR,
        letter=letter.group(1).upper() if letter else "",
        device=device_path(data.get("device")),
    )


def discover(system: LdmSystem) -> List[Volume]:
    """Read the LDM database of every disk. Creates nothing."""
    volumes: List[Volume] = []
    for group in ldmtool(system, "scan"):
        if not GUID_RE.match(str(group)):
            raise LdmError(f"Unexpected disk group from ldmtool: {group!r}")
        for name in ldmtool(system, "show", "diskgroup", group).get("volumes") or []:
            if str(name).startswith("-"):  # would be read as an option
                raise LdmError(f"Unexpected volume name from ldmtool: {name!r}")
            volumes.append(show_volume(system, group, str(name)))
    for volume in volumes:
        mounted = nc.find_mount(system, volume.device) if volume.device else None
        if mounted:
            volume.status, volume.mountpoint = "mounted", mounted[0]
            volume.mode = "rw" if "rw" in mounted[1] else "ro"
        elif volume.type not in PLAIN_TYPES:
            volume.status = "skipped"
            volume.reasons = [f"{volume.type or 'unknown'} volumes are not supported: "
                              "assembling one on Linux could write to its disks."]
    return volumes


def create_commands(volumes: Iterable[Volume]) -> List[List[str]]:
    volumes = list(volumes)
    wanted = [v for v in volumes if v.status == "available" and not v.device]
    if not wanted:
        return []
    if all(v.type in PLAIN_TYPES for v in volumes):
        return [["ldmtool", "create", "all"]]
    return [["ldmtool", "create", "volume", v.group, v.name] for v in wanted]


# --------------------------------------------------------------------------- names


def safe_name(text: str) -> str:
    """Turn a drive label (untrusted: it comes from the disk) into one plain folder name."""
    text = unicodedata.normalize("NFC", text or "")
    kept = "".join(c if c.isalnum() or unicodedata.combining(c) or c in " -_.()&+" else "_" for c in text)
    kept = re.sub(r"\s+", " ", kept).strip(" .")
    kept = kept.encode("utf-8")[:MAX_NAME_BYTES].decode("utf-8", "ignore").strip(" .")
    return kept if any(c.isalnum() for c in kept) else ""


def folder_name(volume: Volume, used: Set[str]) -> str:
    base = safe_name(volume.label) or (f"Drive {volume.letter}" if volume.letter else safe_name(volume.name)) or "Volume"
    choices = [base] + ([f"{base} ({volume.letter})"] if volume.letter else [])
    number = 2
    while choices[0].casefold() in used:
        choices.pop(0)
        if not choices:
            choices.append(f"{base} {number}")
            number += 1
    used.add(choices[0].casefold())
    return choices[0]


def check_root(root: str) -> Path:
    path = Path(root)
    if not path.is_absolute() or ".." in path.parts or path == Path(path.anchor):
        raise LdmError(f"--mount-root must be a full path to a folder: {root}")
    if path.is_symlink() or (path.exists() and not path.is_dir()):
        raise LdmError(f"{root} is not a folder.")
    return path


# --------------------------------------------------------------------------- commands


def cmd_list(args: argparse.Namespace, system: LdmSystem, out: dict) -> int:
    out["volumes"] = discover(system)
    return 0


def cmd_mount(args: argparse.Namespace, system: LdmSystem, out: dict) -> int:
    root = check_root(args.mount_root)
    volumes = out["volumes"] = discover(system)
    commands = create_commands(volumes)
    out["commands"] = list(commands)
    if not args.dry_run:
        for command in commands:
            result = system.run(command)
            if result.returncode != 0:
                out["warnings"].append(f"{' '.join(command)}: {(result.stderr or '').strip()}")

    # Look at every volume before the first one is mounted.
    ready = []
    for volume in volumes:
        if volume.status == "mounted" and args.rw and volume.mode != "rw":
            volume.status = "error"
            volume.reasons = ["Already mounted read-only. Unmount it first to mount it for writing."]
        if volume.status != "available":
            continue
        if not volume.device and not args.dry_run:
            volume.device = show_volume(system, volume.group, volume.name).device
        if not volume.device:
            volume.status = "planned" if args.dry_run else "error"
            volume.reasons = ["Its safety check runs once the device exists." if args.dry_run
                              else "ldmtool could not create a device for it. Is one of its disks missing?"]
            continue
        try:
            report = nc.inspect(volume.device, system)
        except nc.CheckError as exc:
            volume.status, volume.reasons = "error", [str(exc)]
            continue
        volume.label = report.label
        if not report.ro_ok:
            volume.status, volume.reasons = "skipped", [nc.why_not_mountable(report)[1]]
        elif args.rw and not report.rw_ok:
            volume.status, volume.reasons = "refused", list(report.problems)
        else:
            ready.append((volume, report))

    used = {Path(target).name.casefold() for _, target, _ in system.mounts() if Path(target).parent == root}
    for volume, report in ready:
        point = str(root / folder_name(volume, used))
        if Path(point).parent != root:  # safe_name() already guarantees this
            raise LdmError(f"Unsafe folder name for {volume.title}.")
        volume.mountpoint = point
        out["commands"].append(nc.mount_command(volume.device, point, args.rw, system.owner()))
        if args.dry_run:
            volume.status, volume.mode = "planned", "rw" if args.rw else "ro"
            continue
        try:
            volume.mode = nc.mount_volume(report, point, args.rw, system)
            volume.status = "mounted"
        except (nc.CheckError, OSError) as exc:
            volume.status, volume.mountpoint, volume.reasons = "error", "", [str(exc)]
            continue
        if args.rw and volume.mode != "rw":
            volume.reasons = ["Mounted read-only: the NTFS driver found it unsafe to write."]

    if any(v.status == "error" for v in volumes):
        return nc.EXIT_ERROR
    downgraded = args.rw and any(v.status == "mounted" and v.mode != "rw" for v in volumes)
    return nc.EXIT_REFUSED if downgraded or any(v.status == "refused" for v in volumes) else nc.EXIT_OK


def cmd_unmount(args: argparse.Namespace, system: LdmSystem, out: dict) -> int:
    root = check_root(args.mount_root)
    nodes = {os.path.realpath(node) for node in system.ldm_nodes()}
    targets = [
        target
        for source, target, _ in system.mounts()
        if source.startswith(MAPPER_PREFIX) or (source.startswith("/dev/") and os.path.realpath(source) in nodes)
    ]
    out["unmounted"] = []
    remove = ["ldmtool", "remove", "all"]
    if args.dry_run:
        out["commands"] = [["umount", t] for t in reversed(targets)] + [remove]
        return nc.EXIT_OK

    for target in reversed(targets):  # newest first, in case one is mounted inside another
        command = ["umount", target]
        out["commands"].append(command)
        result = system.run(command)
        if result.returncode != 0:
            out["warnings"].append(f"{target} is still in use: {(result.stderr or '').strip()}")
            continue
        out["unmounted"].append(target)
        if Path(target).parent == root:
            try:
                os.rmdir(target)  # only ever removes an empty folder
            except OSError:
                pass
    if len(out["unmounted"]) != len(targets):
        out["warnings"].append("Close the programs using these drives, then run this again.")
        return nc.EXIT_ERROR

    out["commands"].append(remove)
    ldmtool(system, *remove[1:])
    left = system.ldm_nodes()  # ldmtool reports success even when a device was busy
    if left:
        out["warnings"].append(f"Still in use: {', '.join(left)}")
        return nc.EXIT_ERROR
    return nc.EXIT_OK


# --------------------------------------------------------------------------- output


def volume_dict(volume: Volume) -> dict:
    return {
        "name": volume.name,
        "guid": volume.guid,
        "disk_group": volume.group,
        "type": volume.type,
        "size_bytes": volume.size_bytes,
        "drive_letter": volume.letter,
        "device": volume.device,
        "label": volume.label,
        "status": volume.status,
        "mountpoint": volume.mountpoint,
        "mode": volume.mode,
        "reasons": volume.reasons,
    }


def print_text(args: argparse.Namespace, out: dict) -> None:
    if args.action == "unmount":
        for target in out.get("unmounted", []):
            print(f"Unmounted {target}")
    elif not out.get("volumes"):
        print("No Windows dynamic disk volumes were found.")
    for volume in out.get("volumes", []):
        line = f"{volume.title}: {volume.size_bytes / 1024**3:.1f} GiB, {volume.type}, {volume.status}"
        if volume.mountpoint:
            line += f" on {volume.mountpoint} ({'read-only' if volume.mode == 'ro' else 'read and write'})"
        print(line)
        for reason in volume.reasons:
            print(f"  - {reason}")
    if any(v.status == "refused" for v in out.get("volumes", [])):
        print(nc.HOW_TO_FIX.replace("use --ro", "run this again without --rw"))
    if args.dry_run:
        for command in out["commands"]:
            print(f"(dry run) {' '.join(command)}")
    for warning in out["warnings"]:
        print(f"conj-ldm-mount: {warning}", file=sys.stderr)


def main(argv: Optional[List[str]] = None, system: Optional[LdmSystem] = None) -> int:
    ap = argparse.ArgumentParser(
        prog="conj-ldm-mount",
        description="Open the volumes on Windows dynamic disks (read-only by default).",
    )
    ap.add_argument("action", choices=("list", "mount", "unmount"))
    ap.add_argument("--mount-root", default=DEFAULT_ROOT, help=f"folder for the drives (default: {DEFAULT_ROOT})")
    ap.add_argument("--rw", action="store_true", help="allow writing; refused for drives Windows has not closed")
    ap.add_argument("--dry-run", action="store_true", help="show what would be done")
    ap.add_argument("--json", action="store_true", help="machine-readable output")
    args = ap.parse_args(argv)
    if args.rw and args.action != "mount":
        ap.error("--rw only works with mount")
    system = system or LdmSystem()

    out: dict = {"action": args.action, "dry_run": args.dry_run, "commands": [], "warnings": []}
    try:
        if not system.is_root():  # ldmtool just reports "no disks" when it can not read them
            raise LdmError("This needs administrator permission. Run it with sudo.")
        code = {"list": cmd_list, "mount": cmd_mount, "unmount": cmd_unmount}[args.action](args, system, out)
    except (nc.CheckError, OSError) as exc:
        out["warnings"].append(str(exc))
        code = nc.EXIT_ERROR
    if args.json:
        volumes = [volume_dict(v) for v in out.get("volumes", [])]
        print(json.dumps({**out, "volumes": volumes, "ok": code == 0}, indent=2, ensure_ascii=False))
    else:
        print_text(args, out)
    return code


if __name__ == "__main__":
    raise SystemExit(main())
