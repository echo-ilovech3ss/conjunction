#!/usr/bin/env python3
"""Safe Windows drive check and mount for Conjunction (run by /usr/bin/conj-ntfs-check).

Windows "Shut down" normally means Fast Startup: the kernel is hibernated and Windows
still has the drive's metadata cached in memory. Writing to such a drive from Linux can
destroy files. This tool looks for that state before anything is mounted:

* hiberfil.sys starting with "hibr"/"HIBR" (hibernation or Fast Startup, system drive)
* a $LogFile kept open or in the 2.0 format (Fast Startup or an unsafe removal; this is
  the only sign on data drives, which have no hiberfil.sys)
* the volume's dirty flag (Windows wants to run chkdsk)

The inspection is a small NTFS reader that opens the device read-only. Anything it can
not read counts as unsafe for writing. Mounts are read-only unless --rw is given, and
--rw is refused unless every check passed. No code path uses ntfs-3g's
remove_hiberfile/recover options, ntfsfix, or anything else that "repairs" a volume.

Exit codes: 0 fine, 1 error, 2 refused (writing is not safe), 3 locked by BitLocker,
4 not a mountable NTFS volume.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
from typing import BinaryIO, Dict, List, Optional, Set, Tuple

EXIT_OK, EXIT_ERROR, EXIT_REFUSED, EXIT_BITLOCKER, EXIT_NOT_NTFS = range(5)

# Raw LDM (Windows dynamic disk) partitions: GPT type GUIDs and the MBR type.
LDM_PARTTYPES = {
    "5808c8aa-7e8f-42e0-85d2-e1e90434cfb3",
    "af9b60a0-1431-4f62-bc68-3311714a69ad",
    "0x42",
}

HIBERNATED = (
    "Windows is hibernated on this drive (Fast Startup does this on every normal shut down). "
    "It still has unsaved changes to this drive in memory."
)
FAST_STARTUP = "Windows still has this drive's data cached (Fast Startup, hibernation or an unsafe removal)."
UNCLEAN = "This drive was not closed properly the last time it was used."
DIRTY = "Windows marked this drive as needing a disk check (chkdsk)."
HOW_TO_FIX = (
    "To allow writing: start Windows, turn off Fast Startup (run `powercfg /h off` as administrator), "
    "let any disk check finish, then shut Windows down normally.\n"
    "To only read your files now, use --ro. That is always safe."
)


class NtfsError(ValueError):
    """The NTFS structures could not be read, so nothing can be promised about them."""


class CheckError(RuntimeError):
    """A plain error message for the person running the command."""


# --------------------------------------------------------------------------- NTFS reader

AT_ATTRIBUTE_LIST, AT_VOLUME_INFORMATION, AT_DATA = 0x20, 0x70, 0x80
AT_INDEX_ROOT, AT_INDEX_ALLOCATION, AT_END = 0x90, 0xA0, 0xFFFFFFFF
REC_LOGFILE, REC_VOLUME, REC_ROOT = 2, 3, 5
VOLUME_IS_DIRTY = 0x0001
LOGFILE_NO_CLIENT = 0xFFFF
RESTART_VOLUME_IS_CLEAN = 0x0002
MAX_LOGFILE = 0x100000000
MAX_ATTRIBUTE_LIST = 256 * 1024  # NTFS limit
HIBERFILE_HEADER = 4096
MREF_MASK = 0xFFFFFFFFFFFF


@dataclass
class Attribute:
    type: int
    name: str
    flags: int = 0
    value: Optional[bytes] = None  # resident attributes only
    lowest_vcn: int = 0
    runs: List[Tuple[int, int, Optional[int]]] = field(default_factory=list)  # (vcn, length, lcn)
    size: int = 0
    initialized: int = 0


def _apply_fixups(block: bytes) -> bytes:
    """Undo NTFS multi-sector protection; a mismatch means a torn or corrupt block."""
    usa_ofs, usa_count = struct.unpack_from("<HH", block, 4)
    if usa_count < 2 or (usa_count - 1) * 512 > len(block) or usa_ofs + 2 * usa_count > 510:
        raise NtfsError("bad update sequence array")
    out = bytearray(block)
    usn = block[usa_ofs : usa_ofs + 2]
    for i in range(1, usa_count):
        end = i * 512
        if block[end - 2 : end] != usn:
            raise NtfsError("torn write detected")
        out[end - 2 : end] = block[usa_ofs + 2 * i : usa_ofs + 2 * i + 2]
    return bytes(out)


def _decode_runs(data: bytes, vcn: int) -> List[Tuple[int, int, Optional[int]]]:
    runs: List[Tuple[int, int, Optional[int]]] = []
    pos = lcn = 0
    while pos < len(data) and data[pos]:
        len_size, ofs_size = data[pos] & 0xF, data[pos] >> 4
        pos += 1
        if not 1 <= len_size <= 8 or ofs_size > 8 or pos + len_size + ofs_size > len(data):
            raise NtfsError("bad run list")
        length = int.from_bytes(data[pos : pos + len_size], "little")
        pos += len_size
        if ofs_size:
            lcn += int.from_bytes(data[pos : pos + ofs_size], "little", signed=True)
            pos += ofs_size
        if length <= 0 or lcn < 0:
            raise NtfsError("bad run list")
        runs.append((vcn, length, lcn if ofs_size else None))
        vcn += length
    return runs


class NtfsVolume:
    """Just enough read-only NTFS to answer "is Windows finished with this drive?"."""

    def __init__(self, handle: BinaryIO):
        self.handle = handle
        boot = self._pread(0, 512)
        if boot[3:11] != b"NTFS    ":
            raise NtfsError("no NTFS boot sector")
        bytes_per_sector, spc = struct.unpack_from("<HB", boot, 11)
        sectors = spc if spc <= 0x80 else 1 << (256 - spc)
        self.cluster = bytes_per_sector * sectors
        clusters_per_record = struct.unpack_from("<b", boot, 0x40)[0]
        self.record_size = (
            clusters_per_record * self.cluster if clusters_per_record > 0 else 1 << -clusters_per_record
        )
        if not 512 <= self.cluster <= 1 << 21 or self.cluster & (self.cluster - 1):
            raise NtfsError("bad cluster size")
        if not 1024 <= self.record_size <= 65536 or self.record_size & (self.record_size - 1):
            raise NtfsError("bad MFT record size")
        mft_lcn = struct.unpack_from("<Q", boot, 0x30)[0]
        # Enough of a mapping to read record 0, which then describes the whole MFT.
        self.mft = Attribute(AT_DATA, "", runs=[(0, max(1, self.record_size // self.cluster), mft_lcn)])
        self.mft.size = self.mft.initialized = self.record_size
        self.mft = self._find(self._parse(self._record(0)), AT_DATA)
        self.mft = self.attribute(0, AT_DATA)  # again, now following any attribute list

    def _pread(self, offset: int, size: int) -> bytes:
        try:
            self.handle.seek(offset)
            data = self.handle.read(size)
        except (OSError, ValueError, OverflowError) as exc:
            raise NtfsError(f"read error at {offset}: {exc}") from exc
        if len(data) != size:
            raise NtfsError(f"short read at {offset}")
        return data

    def _record(self, number: int) -> bytes:
        raw = self.read(self.mft, number * self.record_size, self.record_size)
        if len(raw) != self.record_size or raw[:4] != b"FILE":
            raise NtfsError(f"bad MFT record {number}")
        record = _apply_fixups(raw)
        if not struct.unpack_from("<H", record, 22)[0] & 1:
            raise NtfsError(f"MFT record {number} is not in use")
        return record

    @staticmethod
    def _parse(record: bytes) -> List[Attribute]:
        attrs: List[Attribute] = []
        pos = struct.unpack_from("<H", record, 20)[0]
        while True:
            kind = struct.unpack_from("<I", record, pos)[0]
            if kind == AT_END:
                return attrs
            length, nonresident, name_len, name_ofs, flags = struct.unpack_from("<IBBHH", record, pos + 4)
            raw = record[pos : pos + length]
            if length < 24 or len(raw) != length:
                raise NtfsError("bad attribute length")
            name = raw[name_ofs : name_ofs + 2 * name_len].decode("utf-16-le", "replace")
            attr = Attribute(kind, name, flags)
            if nonresident:
                attr.lowest_vcn = struct.unpack_from("<Q", raw, 16)[0]
                attr.runs = _decode_runs(raw[struct.unpack_from("<H", raw, 32)[0] :], attr.lowest_vcn)
                if attr.lowest_vcn == 0:  # sizes are only valid in the first extent
                    attr.size, attr.initialized = struct.unpack_from("<QQ", raw, 48)
            else:
                size, offset = struct.unpack_from("<IH", raw, 16)
                attr.value = raw[offset : offset + size]
                if len(attr.value) != size:
                    raise NtfsError("bad resident attribute")
                attr.size = attr.initialized = size
            attrs.append(attr)
            pos += length

    @staticmethod
    def _find(attrs: List[Attribute], kind: int, name: str = "") -> Attribute:
        found = sorted((a for a in attrs if a.type == kind and a.name == name), key=lambda a: a.lowest_vcn)
        if not found or found[0].lowest_vcn != 0:
            raise NtfsError(f"attribute {kind:#x} not found")
        first = found[0]
        for extent in found[1:]:
            first.runs = first.runs + extent.runs
        return first

    def attribute(self, record: int, kind: int, name: str = "") -> Attribute:
        attrs = self._parse(self._record(record))
        if any(a.type == AT_ATTRIBUTE_LIST for a in attrs):
            listing = self._find(attrs, AT_ATTRIBUTE_LIST)
            if listing.size > MAX_ATTRIBUTE_LIST:
                raise NtfsError("bad attribute list")
            data = self.read(listing, 0, listing.size)
            others: Set[int] = set()
            pos = 0
            while pos + 24 <= len(data):
                entry_kind, length = struct.unpack_from("<IH", data, pos)
                if length < 24:
                    raise NtfsError("bad attribute list")
                if entry_kind == kind:
                    others.add(struct.unpack_from("<Q", data, pos + 16)[0] & MREF_MASK)
                pos += length
            for other in sorted(others - {record}):
                attrs += self._parse(self._record(other))
        return self._find(attrs, kind, name)

    def read(self, attr: Attribute, offset: int, size: int) -> bytes:
        size = max(0, min(size, attr.size - offset))
        if attr.value is not None:
            return attr.value[offset : offset + size]
        if attr.flags & 0x40FF:
            raise NtfsError("compressed or encrypted system file")
        out = bytearray()
        for vcn, length, lcn in attr.runs:
            start, end = vcn * self.cluster, (vcn + length) * self.cluster
            pos = offset + len(out)
            if len(out) < size and start <= pos < end:
                chunk = min(size - len(out), end - pos)
                out += bytes(chunk) if lcn is None else self._pread(lcn * self.cluster + pos - start, chunk)
        if len(out) != size:
            raise NtfsError("incomplete run list")
        valid = max(0, attr.initialized - offset)
        if valid < size:  # Windows never wrote this part, so its content is defined as zero
            out[valid:] = bytes(size - valid)
        return bytes(out)

    def find_in_root(self, wanted: str) -> Optional[int]:
        """MFT record number of a file in the root folder, or None. Reads the whole index."""
        root = self.attribute(REC_ROOT, AT_INDEX_ROOT, "$I30").value
        if root is None:
            raise NtfsError("bad root folder index")
        block_size = struct.unpack_from("<I", root, 8)[0]
        if not 512 <= block_size <= 65536:
            raise NtfsError("bad index block size")
        vcn_size = self.cluster if self.cluster <= block_size else 512
        allocation: Optional[Attribute] = None
        seen: Set[int] = set()
        nodes = [(root, 16)]
        while nodes:
            node, header = nodes.pop()
            pos = header + struct.unpack_from("<I", node, header)[0]
            while True:
                ref, length, key_len, flags = struct.unpack_from("<QHHH", node, pos)
                if length < 16 or pos + length > len(node):
                    raise NtfsError("bad index entry")
                if flags & 1:  # this entry has a child node
                    vcn = struct.unpack_from("<Q", node, pos + length - 8)[0]
                    if vcn in seen:
                        raise NtfsError("loop in folder index")
                    seen.add(vcn)
                    allocation = allocation or self.attribute(REC_ROOT, AT_INDEX_ALLOCATION, "$I30")
                    raw = self.read(allocation, vcn * vcn_size, block_size)
                    if len(raw) != block_size or raw[:4] != b"INDX":
                        raise NtfsError("bad index block")
                    nodes.append((_apply_fixups(raw), 24))
                if flags & 2:  # last entry carries no name
                    break
                key = node[pos + 16 : pos + 16 + key_len]
                name = key[66 : 66 + 2 * key[64]].decode("utf-16-le", "replace")
                if name.lower() == wanted.lower():
                    return ref & MREF_MASK
                pos += length
        return None

    def is_dirty(self) -> bool:
        info = self.attribute(REC_VOLUME, AT_VOLUME_INFORMATION).value or b""
        return bool(struct.unpack_from("<H", info, 10)[0] & VOLUME_IS_DIRTY)

    def is_hibernated(self) -> bool:
        """Same rule as ntfs-3g's ntfs_volume_check_hiberfile()."""
        record = self.find_in_root("hiberfil.sys")
        if record is None:
            return False
        head = self.read(self.attribute(record, AT_DATA), 0, HIBERFILE_HEADER)
        return len(head) < HIBERFILE_HEADER or head[:4] in (b"hibr", b"HIBR")

    def journal_state(self) -> str:
        """"clean", "unclean" or "cached" (2.0 format), following ntfs-3g's logfile.c."""
        log = self.attribute(REC_LOGFILE, AT_DATA)
        size = min(log.size, MAX_LOGFILE)
        pages: List[Tuple[int, bytes, int]] = []  # (lsn, page, restart area offset)
        empty, pos = True, 0
        while pos < size and len(pages) < 2:
            head = self.read(log, pos, 512)
            magic = head[:4]
            if magic != b"\xff\xff\xff\xff":
                empty = False
            elif not empty:
                break
            if magic == b"RCRD":
                break
            if magic in (b"RSTR", b"CHKD"):
                chkdsk_lsn, page_size, _, area = struct.unpack_from("<QIIH", head, 8)
                try:
                    if not 512 <= page_size <= 65536 or area + 16 > 510:
                        raise NtfsError("bad restart page")
                    page = _apply_fixups(self.read(log, pos, page_size))
                    lsn = struct.unpack_from("<Q", page, area)[0] if magic == b"RSTR" else chkdsk_lsn
                    pages.append((lsn, page, area))
                except NtfsError:
                    pass  # the other copy may still be good
            pos = pos * 2 or 512
        if empty:
            return "clean"
        if not pages:
            return "unclean"
        _, page, area = max(pages, key=lambda p: p[0])
        minor, major = struct.unpack_from("<hh", page, 26)
        if (major, minor) == (2, 0):
            return "cached"
        in_use, flags = struct.unpack_from("<HH", page, area + 12)
        closed = in_use == LOGFILE_NO_CLIENT or flags & RESTART_VOLUME_IS_CLEAN
        return "clean" if closed and (major, minor) == (1, 1) else "unclean"


# --------------------------------------------------------------------------- system access


class System:
    """Every contact with the real machine, so tests can replace it."""

    def run(self, cmd: List[str]) -> subprocess.CompletedProcess:
        try:
            return subprocess.run(cmd, capture_output=True, text=True, errors="replace")
        except OSError as exc:
            return subprocess.CompletedProcess(cmd, 127, "", str(exc))

    def open_device(self, device: str) -> BinaryIO:
        return open(device, "rb")

    def is_root(self) -> bool:
        return getattr(os, "geteuid", lambda: 1)() == 0

    def mounts(self) -> List[Tuple[str, str, List[str]]]:
        """(source, mount point, options) for everything mounted now."""
        try:
            text = Path("/proc/self/mounts").read_text(encoding="utf-8", errors="surrogateescape")
        except OSError:
            return []
        return parse_mounts(text)

    def owner(self) -> Tuple[int, int]:
        """The person behind sudo/pkexec, who should own the files on the mounted drive."""
        try:
            if "SUDO_UID" in os.environ:
                return int(os.environ["SUDO_UID"]), int(os.environ["SUDO_GID"])
            if "PKEXEC_UID" in os.environ:
                import pwd

                uid = int(os.environ["PKEXEC_UID"])
                return uid, pwd.getpwuid(uid).pw_gid
        except (ImportError, KeyError, ValueError):
            pass
        return 0, 0


def parse_mounts(text: str) -> List[Tuple[str, str, List[str]]]:
    def unescape(value: str) -> str:
        return re.sub(r"\\([0-7]{3})", lambda m: chr(int(m.group(1), 8)), value)

    rows = (line.split(" ") for line in text.splitlines())
    return [(unescape(r[0]), unescape(r[1]), r[3].split(",")) for r in rows if len(r) >= 4]


def parse_blkid_export(text: str) -> Dict[str, str]:
    """Parse `blkid -p -o export DEVICE` (shell-escaped KEY=value lines)."""
    pairs = (line.split("=", 1) for line in text.splitlines() if "=" in line)
    return {key: re.sub(r"\\(.)", r"\1", value) for key, value in pairs}


def find_mount(system: System, device: str) -> Optional[Tuple[str, List[str]]]:
    real = os.path.realpath(device)
    for source, target, options in system.mounts():
        if source == device or (source.startswith("/") and os.path.realpath(source) == real):
            return target, options
    return None


# --------------------------------------------------------------------------- inspection


@dataclass
class NtfsReport:
    device: str
    fstype: str = ""
    label: str = ""
    ldm_member: bool = False
    hibernated: Optional[bool] = None  # None = could not be determined
    dirty: Optional[bool] = None
    journal: Optional[str] = None
    mounted_at: str = ""
    problems: List[str] = field(default_factory=list)  # reasons writing is not safe

    @property
    def bitlocker(self) -> bool:
        return self.fstype == "BitLocker"

    @property
    def ro_ok(self) -> bool:
        return self.fstype == "ntfs" and not self.ldm_member

    @property
    def rw_ok(self) -> bool:
        checked = (self.hibernated, self.dirty, self.journal) == (False, False, "clean")
        return self.ro_ok and checked and not self.problems

    def as_dict(self) -> dict:
        return {
            "device": self.device,
            "fstype": self.fstype,
            "label": self.label,
            "bitlocker": self.bitlocker,
            "ldm_member": self.ldm_member,
            "hibernated": self.hibernated,
            "dirty": self.dirty,
            "journal": self.journal,
            "mounted_at": self.mounted_at,
            "read_only_ok": self.ro_ok,
            "read_write_ok": self.rw_ok,
            "problems": self.problems,
        }


def inspect(device: str, system: System) -> NtfsReport:
    """Look at a device without changing it. Unknown always ends up as "not safe to write"."""
    report = NtfsReport(device)
    try:
        handle = system.open_device(device)
    except PermissionError:
        raise CheckError(f"Reading {device} needs administrator permission. Run this with sudo.") from None
    except OSError as exc:
        raise CheckError(f"Can not open {device}: {exc.strerror or exc}") from None

    with handle:
        try:
            magic = handle.read(512)[3:11]
        except OSError as exc:
            raise CheckError(f"Can not read {device}: {exc.strerror or exc}") from None
        probe = system.run(["blkid", "-p", "-o", "export", device])
        info = parse_blkid_export(probe.stdout or "") if probe.returncode == 0 else {}
        report.label = info.get("LABEL", "")
        report.ldm_member = info.get("PART_ENTRY_TYPE", "").lower() in LDM_PARTTYPES
        report.fstype = info.get("TYPE", "")
        if magic == b"-FVE-FS-" or report.fstype.lower() == "bitlocker":
            report.fstype = "BitLocker"
        elif not report.fstype and magic == b"NTFS    ":
            report.fstype = "ntfs"
        mounted = find_mount(system, device)
        report.mounted_at = mounted[0] if mounted else ""
        if not report.ro_ok:
            return report
        if probe.returncode not in (0, 127):  # 127: blkid missing, our own reader still decides
            report.problems.append("The type of this drive could not be confirmed.")

        try:
            volume = NtfsVolume(handle)
            report.hibernated = volume.is_hibernated()
            report.dirty = volume.is_dirty()
            report.journal = volume.journal_state()
        except (NtfsError, struct.error, IndexError, RecursionError) as exc:
            report.problems.append(f"This drive could not be checked completely ({exc}).")
    if report.hibernated:
        report.problems.append(HIBERNATED)
    elif report.journal == "cached":
        report.problems.append(FAST_STARTUP)
    elif report.journal == "unclean":
        report.problems.append(UNCLEAN)
    if report.dirty:
        report.problems.append(DIRTY)
    return report


def bitlocker_help(device: str) -> str:
    name = "bitlk-" + re.sub(r"[^A-Za-z0-9_-]", "_", os.path.basename(device))
    return (
        f"{device} is locked by BitLocker. Unlock it first with your BitLocker password or the 48-digit "
        "recovery key (account.microsoft.com/devices/recoverykey):\n"
        f"  sudo cryptsetup open --type bitlk --readonly {device} {name}\n"
        f"  sudo conj-ntfs-check /dev/mapper/{name} --mount /run/media/{name}\n"
        f"or open the drive in Files, or run: udisksctl unlock -b {device} --read-only"
    )


def why_not_mountable(report: NtfsReport) -> Tuple[int, str]:
    if report.ldm_member:
        return EXIT_NOT_NTFS, (
            f"{report.device} is part of a Windows dynamic disk and must not be mounted directly. "
            "Use conj-ldm-mount instead."
        )
    if report.bitlocker:
        return EXIT_BITLOCKER, bitlocker_help(report.device)
    return EXIT_NOT_NTFS, f"{report.device} is not a Windows NTFS drive (found: {report.fstype or 'nothing known'})."


# --------------------------------------------------------------------------- mounting


def mount_command(device: str, point: str, rw: bool, owner: Tuple[int, int]) -> List[str]:
    options = ["rw", "norecover"] if rw else ["ro"]  # norecover: never replace an unclean journal
    options += ["nosuid", "nodev", "windows_names", f"uid={owner[0]}", f"gid={owner[1]}", "umask=022"]
    return ["mount", "-t", "ntfs-3g", "-o", ",".join(options), device, point]


def check_mountpoint(point: str, system: System) -> None:
    """The mount point must be new or an empty folder, so nothing gets hidden under it."""
    path = Path(point)
    if not path.is_absolute() or ".." in path.parts:
        raise CheckError(f"The mount folder must be a full path: {point}")
    if path.is_symlink() or (path.exists() and not path.is_dir()):
        raise CheckError(f"{point} is not a folder.")
    if any(target == str(path) for _, target, _ in system.mounts()):
        raise CheckError(f"Something is already mounted on {point}.")
    if path.is_dir() and any(path.iterdir()):
        raise CheckError(f"{point} is not empty.")


def mount_volume(report: NtfsReport, point: str, rw: bool, system: System) -> str:
    """Mount an inspected volume and return the mode it really got ("ro" or "rw")."""
    if not report.ro_ok or (rw and not report.rw_ok):
        raise CheckError(f"Refusing to mount {report.device}: the safety check did not pass.")
    if report.mounted_at:
        raise CheckError(f"{report.device} is already mounted on {report.mounted_at}.")
    check_mountpoint(point, system)
    created = not os.path.isdir(point)
    os.makedirs(point, mode=0o755, exist_ok=True)
    result = system.run(mount_command(report.device, point, rw, system.owner()))
    if result.returncode != 0:
        if created:
            os.rmdir(point)
        detail = (result.stderr or result.stdout or "").strip()
        raise CheckError(f"Could not mount {report.device}: {detail or f'mount failed ({result.returncode})'}")
    # ntfs-3g does its own check and silently falls back to read-only, so look at the result.
    options = next((o for _, target, o in reversed(system.mounts()) if target == point), [])
    return "rw" if "rw" in options else "ro"


# --------------------------------------------------------------------------- command line


def describe(report: NtfsReport) -> str:
    lines = [f"{report.device}: NTFS" + (f' "{report.label}"' if report.label else "")]
    if report.mounted_at:
        lines.append(f"  Mounted on {report.mounted_at}")
    if report.rw_ok:
        lines.append("  Windows closed this drive cleanly. Reading and writing are both safe.")
    else:
        lines.append("  Safe to read (--ro). NOT safe to write:")
        lines += [f"  - {problem}" for problem in report.problems]
    return "\n".join(lines)


def main(argv: Optional[List[str]] = None, system: Optional[System] = None) -> int:
    ap = argparse.ArgumentParser(
        prog="conj-ntfs-check",
        description="Check whether a Windows drive is safe to use, and mount it (read-only by default).",
    )
    ap.add_argument("device", help="partition to check, e.g. /dev/nvme0n1p3")
    ap.add_argument("--mount", metavar="FOLDER", help="mount the drive on this folder")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--ro", action="store_true", help="read-only (the default)")
    mode.add_argument("--rw", action="store_true", help="allow writing; refused unless every check passes")
    ap.add_argument("--dry-run", action="store_true", help="check only and show the mount command")
    ap.add_argument("--json", action="store_true", help="machine-readable output")
    args = ap.parse_args(argv)
    system = system or System()

    out: dict = {"device": args.device, "requested": "rw" if args.rw else "ro"}

    def finish(code: int, message: str) -> int:
        out.update(ok=code == EXIT_OK, message=message)
        if args.json:
            print(json.dumps(out, indent=2, ensure_ascii=False))
        else:
            print(message, file=sys.stdout if code == EXIT_OK else sys.stderr)
        return code

    try:
        report = inspect(args.device, system)
        out.update(report.as_dict())
        if not report.ro_ok:
            return finish(*why_not_mountable(report))
        if args.rw and not report.rw_ok:
            reasons = "\n".join(f"- {p}" for p in report.problems)
            return finish(
                EXIT_REFUSED,
                f"REFUSED: writing to {args.device} could damage your Windows files.\n{reasons}\n{HOW_TO_FIX}",
            )
        if not args.mount:
            return finish(EXIT_OK, describe(report))
        if args.dry_run:
            check_mountpoint(args.mount, system)
            command = mount_command(args.device, args.mount, args.rw, system.owner())
            out["command"] = command
            return finish(EXIT_OK, f"{describe(report)}\n(dry run) {' '.join(command)}")
        if not system.is_root():
            raise CheckError("Mounting needs administrator permission. Run this with sudo.")
        got = mount_volume(report, args.mount, args.rw, system)
        out["mounted_at"], out["mode"] = args.mount, got
        if args.rw and got != "rw":
            return finish(EXIT_REFUSED, f"{args.device} was mounted on {args.mount}, but only for reading: "
                                        "the NTFS driver found it unsafe to write.")
        note = "for reading and writing" if got == "rw" else "read-only"
        return finish(EXIT_OK, f"{args.device} is mounted on {args.mount} ({note}).")
    except (CheckError, OSError) as exc:
        return finish(EXIT_ERROR, f"conj-ntfs-check: {exc}")


if __name__ == "__main__":
    raise SystemExit(main())
