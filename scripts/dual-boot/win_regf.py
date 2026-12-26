"""Read-only parser for offline Windows registry hives (the binary "regf" format).

Only what is needed to look up keys and values: nk, vk, lf/lh/li/ri and db cells. The file is
opened with mode "rb", read once into memory and closed; there is no code here that writes.

Every offset and count comes from the file, so each one is checked before it is used. Anything
that does not add up raises RegfError (a ValueError) instead of returning partial data.

Transaction logs (SYSTEM.LOG1/LOG2) are not replayed. `RegistryHive.dirty` tells the caller that
Windows had changes there that are not in the hive file yet.
"""

from __future__ import annotations

from bisect import bisect_right
from pathlib import Path
import re
import struct
from typing import Iterator, List, Optional, Set, Tuple, Union

REG_SZ = 1
REG_EXPAND_SZ = 2
REG_BINARY = 3
REG_DWORD = 4
REG_DWORD_BIG_ENDIAN = 5
REG_MULTI_SZ = 7
REG_QWORD = 11

BASE_BLOCK_SIZE = 0x1000
NO_CELL = 0xFFFFFFFF
KEY_COMP_NAME = 0x0020  # nk flag: the name is Latin-1, not UTF-16LE
VALUE_COMP_NAME = 0x0001  # the same for vk
INLINE_DATA = 0x80000000
BIG_DATA_SEGMENT = 16344  # larger values are split into segments of this size (hive 1.4+)
MAX_INDEX_DEPTH = 8


class RegfError(ValueError):
    """The file is not a registry hive, or it is damaged or cut off."""


class RegistryValue:
    """One value: its name, REG_* type and raw bytes."""

    __slots__ = ("name", "type", "data")

    def __init__(self, name: str, type_: int, data: bytes) -> None:
        self.name = name
        self.type = type_
        self.data = data

    def as_int(self) -> int:
        """Value of a REG_DWORD, REG_DWORD_BIG_ENDIAN or REG_QWORD."""
        size = {REG_DWORD: 4, REG_DWORD_BIG_ENDIAN: 4, REG_QWORD: 8}.get(self.type)
        if size is None or len(self.data) != size:
            raise RegfError(f"Registry value {self.name!r} is not a number")
        return int.from_bytes(self.data, "big" if self.type == REG_DWORD_BIG_ENDIAN else "little")

    def __repr__(self) -> str:
        # The data may be a secret key, so it must not end up in a traceback or log.
        return f"<RegistryValue {self.name!r} type={self.type} size={len(self.data)}>"


class RegistryKey:
    """One key (nk cell). Subkeys and values are read when asked for."""

    def __init__(self, hive: "RegistryHive", offset: int) -> None:
        cell = hive._cell(offset, "key")
        if len(cell) < 76 or cell[:2] != b"nk":
            raise RegfError(f"Damaged registry key at offset {offset:#x}")
        self._hive = hive
        self._flags = struct.unpack_from("<H", cell, 2)[0]
        self._subkey_count = struct.unpack_from("<I", cell, 20)[0]
        self._subkey_list = struct.unpack_from("<I", cell, 28)[0]
        self._value_count, self._value_list = struct.unpack_from("<II", cell, 36)
        name_len = struct.unpack_from("<H", cell, 72)[0]
        self.name = _decode_name(cell, 76, name_len, bool(self._flags & KEY_COMP_NAME))

    def subkeys(self) -> Iterator["RegistryKey"]:
        if not self._subkey_count:
            return
        offsets = self._hive._subkey_offsets(self._subkey_list)
        if len(offsets) != self._subkey_count:
            raise RegfError(
                f"Damaged subkey list of {self.name!r}: {len(offsets)} entries, expected {self._subkey_count}"
            )
        for offset in offsets:
            yield RegistryKey(self._hive, offset)

    def values(self) -> Iterator[RegistryValue]:
        if not self._value_count:
            return
        cell = self._hive._cell(self._value_list, "value list")
        if self._value_count * 4 > len(cell):
            raise RegfError(f"Damaged value list of {self.name!r}")
        for offset in struct.unpack_from(f"<{self._value_count}I", cell):
            yield self._hive._value(offset)

    def subkey(self, name: str) -> Optional["RegistryKey"]:
        """Direct subkey by name, ignoring case; None if there is none."""
        wanted = name.upper()
        return next((k for k in self.subkeys() if k.name.upper() == wanted), None)

    def value(self, name: str) -> Optional[RegistryValue]:
        """Value by name, ignoring case; None if there is none. "" is the default value."""
        wanted = name.upper()
        return next((v for v in self.values() if v.name.upper() == wanted), None)

    def __repr__(self) -> str:
        return f"<RegistryKey {self.name!r}>"


class RegistryHive:
    """An offline registry hive, for example Windows/System32/config/SYSTEM."""

    def __init__(self, path: Union[str, Path]) -> None:
        with open(path, "rb") as fh:
            raw = fh.read()
        self.path = Path(path)

        if len(raw) < BASE_BLOCK_SIZE or raw[:4] != b"regf":
            raise RegfError(f"{path} is not a Windows registry hive")
        checksum = 0
        for word in struct.unpack_from("<127I", raw):
            checksum ^= word
        checksum = {0: 1, 0xFFFFFFFF: 0xFFFFFFFE}.get(checksum, checksum)
        if checksum != struct.unpack_from("<I", raw, 508)[0]:
            raise RegfError(f"{path}: the hive header is damaged (wrong checksum)")

        sequence1, sequence2 = struct.unpack_from("<II", raw, 4)
        major, minor, _file_type, _file_format, root, bins_size = struct.unpack_from("<6I", raw, 20)
        if major != 1 or not 3 <= minor <= 6:
            raise RegfError(f"{path}: unsupported hive version {major}.{minor}")
        self._minor = minor
        #: True if Windows still had changes in its transaction logs when the file was last written.
        self.dirty = sequence1 != sequence2

        if not bins_size or bins_size % 0x1000:
            raise RegfError(f"{path}: the hive header is damaged (data size {bins_size:#x})")
        if BASE_BLOCK_SIZE + bins_size > len(raw):
            raise RegfError(
                f"{path}: the hive is cut off ({len(raw)} bytes, expected {BASE_BLOCK_SIZE + bins_size})"
            )
        # Cell offsets are relative to the end of the base block.
        self._data = raw[BASE_BLOCK_SIZE : BASE_BLOCK_SIZE + bins_size]
        self._bin_starts, self._bin_ends = self._read_bins()
        self.root = RegistryKey(self, root)

    def _read_bins(self) -> Tuple[List[int], List[int]]:
        starts: List[int] = []
        ends: List[int] = []
        pos = 0
        while pos < len(self._data):
            magic, own_offset, size = struct.unpack_from("<4sII", self._data, pos)
            if (
                magic != b"hbin"
                or own_offset != pos
                or not size
                or size % 0x1000
                or pos + size > len(self._data)
            ):
                raise RegfError(f"{self.path}: damaged hive block at offset {pos:#x}")
            starts.append(pos)
            ends.append(pos + size)
            pos += size
        return starts, ends

    def _cell(self, offset: int, what: str) -> bytes:
        """Contents of an allocated cell, without its 4-byte size field."""
        if offset % 8 or offset >= len(self._data):
            raise RegfError(f"Damaged hive: {what} at impossible offset {offset:#x}")
        index = bisect_right(self._bin_starts, offset) - 1
        if offset < self._bin_starts[index] + 32:
            raise RegfError(f"Damaged hive: {what} at impossible offset {offset:#x}")
        # Bins are 4 KiB aligned and offsets 8-byte aligned, so the size field itself is in range.
        size = -struct.unpack_from("<i", self._data, offset)[0]  # allocated cells have a negative size
        if size < 8 or size % 8 or offset + size > self._bin_ends[index]:
            raise RegfError(f"Damaged hive: {what} at offset {offset:#x} is not a valid cell")
        return self._data[offset + 4 : offset + size]

    def _subkey_offsets(self, list_offset: int) -> List[int]:
        """Key offsets from an lf/lh/li list, or from an ri index of such lists."""
        found: List[int] = []
        seen: Set[int] = set()

        def walk(offset: int, depth: int) -> None:
            if offset in seen or depth > MAX_INDEX_DEPTH:
                raise RegfError(f"Damaged hive: subkey index loops at offset {offset:#x}")
            seen.add(offset)
            cell = self._cell(offset, "subkey list")
            kind, count = struct.unpack_from("<2sH", cell)
            step = {b"lf": 8, b"lh": 8, b"li": 4, b"ri": 4}.get(kind)
            if step is None or 4 + count * step > len(cell):
                raise RegfError(f"Damaged hive: bad subkey list at offset {offset:#x}")
            # lf and lh entries are (offset, name hash). The hash only speeds lookups up.
            entries = [struct.unpack_from("<I", cell, 4 + i * step)[0] for i in range(count)]
            if kind == b"ri":
                for entry in entries:
                    walk(entry, depth + 1)
            else:
                found.extend(entries)

        walk(list_offset, 0)
        return found

    def _value(self, offset: int) -> RegistryValue:
        cell = self._cell(offset, "value")
        if len(cell) < 20 or cell[:2] != b"vk":
            raise RegfError(f"Damaged registry value at offset {offset:#x}")
        name_len, size, data_offset, type_, flags = struct.unpack_from("<HIIIH", cell, 2)
        name = _decode_name(cell, 20, name_len, bool(flags & VALUE_COMP_NAME))
        if size & INLINE_DATA:
            size &= ~INLINE_DATA
            if size > 4:
                raise RegfError(f"Damaged registry value {name!r}: {size} bytes stored inline")
            data = cell[8 : 8 + size]
        elif size == 0:
            data = b""
        elif size > BIG_DATA_SEGMENT and self._minor > 3:
            data = self._big_data(data_offset, size, name)
        else:
            stored = self._cell(data_offset, "value data")
            if size > len(stored):
                raise RegfError(f"Damaged registry value {name!r}: data is cut off")
            data = stored[:size]
        return RegistryValue(name, type_, data)

    def _big_data(self, offset: int, size: int, name: str) -> bytes:
        cell = self._cell(offset, "big value")
        if len(cell) < 8 or cell[:2] != b"db":
            raise RegfError(f"Damaged registry value {name!r}: bad big data header")
        count, list_offset = struct.unpack_from("<HI", cell, 2)
        segments = self._cell(list_offset, "big value list")
        if count != -(-size // BIG_DATA_SEGMENT) or count * 4 > len(segments):
            raise RegfError(f"Damaged registry value {name!r}: bad big data list")
        data = bytearray()
        for segment in struct.unpack_from(f"<{count}I", segments):
            want = min(BIG_DATA_SEGMENT, size - len(data))
            stored = self._cell(segment, "big value segment")
            if want > len(stored):
                raise RegfError(f"Damaged registry value {name!r}: data is cut off")
            data += stored[:want]
        return bytes(data)

    def key(self, path: str) -> Optional[RegistryKey]:
        """Key by backslash-separated path from the root, ignoring case; None if it is missing."""
        key: Optional[RegistryKey] = self.root
        for part in filter(None, path.split("\\")):
            key = key.subkey(part)
            if key is None:
                return None
        return key

    def control_sets(self) -> List[str]:
        """Control set to use in a SYSTEM hive, as key names, best first.

        CurrentControlSet only exists while Windows runs. On disk, Select\\Current holds its
        number. If that is missing or points nowhere, every ControlSetNNN is returned in order.
        """
        select = self.key("Select")
        current = select.value("Current") if select else None
        if current is not None and current.type == REG_DWORD and len(current.data) == 4:
            chosen = self.root.subkey(f"ControlSet{current.as_int():03d}")
            if chosen is not None:
                return [chosen.name]
        names = [k.name for k in self.root.subkeys()]
        return sorted(n for n in names if re.fullmatch(r"ControlSet\d{3}", n, re.IGNORECASE))


def _decode_name(cell: bytes, start: int, length: int, compressed: bool) -> str:
    if start + length > len(cell):
        raise RegfError("Damaged hive: a name is longer than its cell")
    raw = cell[start : start + length]
    return raw.decode("latin-1") if compressed else raw.decode("utf-16-le", errors="replace")
