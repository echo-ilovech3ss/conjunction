"""Reading Bluetooth keys from an offline Windows SYSTEM hive (win_regf.py, --hive, --auto-find)."""

from pathlib import Path
import importlib.util
import os
import stat
import struct
import subprocess
import sys

import pytest

SCRIPT_DIR = Path(__file__).resolve().parents[1] / "scripts" / "dual-boot"
SYNC_SCRIPT = SCRIPT_DIR / "sync-bt-keys-from-windows.py"


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


MOD = _load("sync_bt_keys_hive", SYNC_SCRIPT)
REGF = MOD.load_win_regf()

NO_CELL = 0xFFFFFFFF
SZ, BINARY, DWORD, QWORD = 1, 3, 4, 11


class HiveBuilder:
    """Writes a real binary hive: base block, hbin blocks, and nk/vk/lf/lh/li/ri/db cells.

    A tree is {"values": [(name, type, bytes)], "keys": {name: tree}}. Values of up to four
    bytes are stored inside the vk cell, as Windows does.
    """

    def __init__(self, index: str = "lh", leaf_size: int = 500, minor: int = 5) -> None:
        self.index = index  # lf, lh or li
        self.leaf_size = leaf_size  # more subkeys than this get an ri index of several leaves
        self.minor = minor
        self.bins = bytearray()
        self.free = 0  # next free offset in the current bin
        self.vk_offsets: dict[str, int] = {}
        self.list_offsets: list[int] = []
        self.ri_offsets: list[int] = []

    def cell(self, payload: bytes) -> int:
        size = (4 + len(payload) + 7) & ~7
        if self.free + size > len(self.bins):
            self._close_bin()
            start = len(self.bins)
            bin_size = (32 + size + 0xFFF) & ~0xFFF
            self.bins += struct.pack("<4sII", b"hbin", start, bin_size).ljust(bin_size, b"\0")
            self.free = start + 32
        offset = self.free
        struct.pack_into("<i", self.bins, offset, -size)
        self.bins[offset + 4 : offset + 4 + len(payload)] = payload
        self.free += size
        return offset

    def _close_bin(self) -> None:
        if self.free < len(self.bins):
            struct.pack_into("<i", self.bins, self.free, len(self.bins) - self.free)  # one free cell
            self.free = len(self.bins)

    @staticmethod
    def _name(name: str) -> tuple[bytes, bool]:
        try:
            return name.encode("latin-1"), True
        except UnicodeEncodeError:
            return name.encode("utf-16-le"), False

    def _data(self, data: bytes) -> int:
        if len(data) <= 16344 or self.minor < 4:
            return self.cell(data)
        segments = [self.cell(data[i : i + 16344]) for i in range(0, len(data), 16344)]
        listing = self.cell(struct.pack(f"<{len(segments)}I", *segments))
        return self.cell(struct.pack("<2sHI", b"db", len(segments), listing))

    def _vk(self, name: str, type_: int, data: bytes) -> int:
        raw, compressed = self._name(name)
        if len(data) <= 4:
            size, where = len(data) | 0x80000000, data.ljust(4, b"\0")
        else:
            size, where = len(data), struct.pack("<I", self._data(data))
        offset = self.cell(
            struct.pack("<2sHI4sIHH", b"vk", len(raw), size, where, type_, int(compressed), 0) + raw
        )
        self.vk_offsets[name] = offset
        return offset

    def _leaf(self, items: list[tuple[str, int]]) -> int:
        out = struct.pack("<2sH", self.index.encode(), len(items))
        for name, offset in items:
            out += struct.pack("<I", offset)
            if self.index == "lf":
                out += name.encode("latin-1", "replace")[:4].ljust(4, b"\0")
            elif self.index == "lh":
                hashed = 0
                for char in name.upper():
                    hashed = (hashed * 37 + ord(char)) & 0xFFFFFFFF
                out += struct.pack("<I", hashed)
        self.list_offsets.append(self.cell(out))
        return self.list_offsets[-1]

    def _nk(self, name: str, tree: dict, root: bool = False) -> int:
        values = [self._vk(*value) for value in tree.get("values", [])]
        value_list = self.cell(struct.pack(f"<{len(values)}I", *values)) if values else NO_CELL
        subkeys = sorted(tree.get("keys", {}).items(), key=lambda item: item[0].upper())
        items = [(key, self._nk(key, sub)) for key, sub in subkeys]
        if not items:
            key_list = NO_CELL
        elif len(items) <= self.leaf_size:
            key_list = self._leaf(items)
        else:
            leaves = [
                self._leaf(items[i : i + self.leaf_size]) for i in range(0, len(items), self.leaf_size)
            ]
            key_list = self.cell(struct.pack(f"<2sH{len(leaves)}I", b"ri", len(leaves), *leaves))
            self.ri_offsets.append(key_list)
        raw, compressed = self._name(name)
        flags = (0x20 if compressed else 0) | (0x0C if root else 0)
        head = struct.pack(
            "<2sHQ11I",
            *(b"nk", flags, 0, 0, NO_CELL),  # flags, last written, access bits, parent
            *(len(items), 0, key_list, NO_CELL),  # stable and volatile subkeys
            *(len(values), value_list, NO_CELL, NO_CELL),  # values, security, class
            0,
        )
        head = head.ljust(72, b"\0") + struct.pack("<HH", len(raw), 0)
        return self.cell(head + raw)

    def build(self, tree: dict, dirty: bool = False) -> bytearray:
        root = self._nk("ROOT", tree, root=True)
        self._close_bin()
        base = bytearray(0x1000)
        struct.pack_into(
            "<4sIIQ7I", base, 0, b"regf", 7, 6 if dirty else 7, 0, 1, self.minor, 0, 1, root, len(self.bins), 1
        )
        fix_checksum(base)
        return base + self.bins


def fix_checksum(raw: bytearray) -> None:
    checksum = 0
    for word in struct.unpack_from("<127I", raw):
        checksum ^= word
    struct.pack_into("<I", raw, 508, {0: 1, 0xFFFFFFFF: 0xFFFFFFFE}.get(checksum, checksum))


def dword(value: int) -> bytes:
    return struct.pack("<I", value)


def nested(path: str, tree: dict) -> dict:
    for part in reversed(path.split("\\")):
        tree = {"keys": {part: tree}}
    return tree


ADAPTER, CLASSIC, BLE = "aabbccddeeff", "112233445566", "cb0caaad56d6"
ADAPTER_MAC, CLASSIC_MAC, BLE_MAC = (MOD.normalize_mac(m) for m in (ADAPTER, CLASSIC, BLE))
LINK_KEY = bytes(range(0x01, 0x11))
LTK = bytes(range(0xA0, 0xB0))
IRK = bytes(range(0x30, 0x40))
CSRK = bytes(range(0x50, 0x60))
CENTRAL_IRK = bytes(range(0xC0, 0xD0))
ERAND = bytes.fromhex("630284B85D4044DF")  # ArchWiki's example: Rand=16088054540146049635
RAND = 16088054540146049635
EDIV = 37520

BLE_VALUES = [
    ("LTK", BINARY, LTK),
    ("KeyLength", DWORD, dword(16)),
    ("ERand", QWORD, ERAND),
    ("EDIV", DWORD, dword(EDIV)),
    ("IRK", BINARY, IRK),
    ("Address", QWORD, bytes.fromhex("d656adaa0ccb0000")),
    ("AddressType", DWORD, dword(1)),
    ("CSRK", BINARY, CSRK),
    ("OutboundSignCounter", DWORD, dword(9)),
    ("AuthReq", DWORD, dword(0x2D)),
]


def bt_keys(link_key: bytes = LINK_KEY, ble_values=BLE_VALUES) -> dict:
    """The BTHPORT\\Parameters\\Keys tree of a PC with one classic and one BLE device."""
    return {
        "keys": {
            ADAPTER: {
                "values": [(CLASSIC, BINARY, link_key), ("CentralIRK", BINARY, CENTRAL_IRK)],
                "keys": {BLE: {"values": ble_values}},
            }
        }
    }


def system_tree(control_sets: dict, current: int | None = 1) -> dict:
    tree: dict = {"keys": {}}
    for name, keys in control_sets.items():
        tree["keys"][name] = nested("Services\\BTHPORT\\Parameters\\Keys", keys)
    if current is not None:
        tree["keys"]["Select"] = {
            "values": [("Current", DWORD, dword(current)), ("Default", DWORD, dword(1))]
        }
    return tree


def write_hive(path: Path, tree: dict | None = None, **options) -> Path:
    if tree is None:
        tree = system_tree({"ControlSet001": bt_keys()})
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(HiveBuilder(**options).build(tree))
    return path


def reg_export(tree: dict) -> str:
    """The same Keys tree as Windows' `reg export` writes it."""
    lines = ["Windows Registry Editor Version 5.00", ""]

    def walk(path: str, node: dict) -> None:
        lines.append(f"[{path}]")
        for name, type_, data in node.get("values", []):
            if type_ == DWORD:
                lines.append(f'"{name}"=dword:{int.from_bytes(data, "little"):08x}')
            else:
                prefix = "hex" if type_ == BINARY else f"hex({type_:x})"
                lines.append(f'"{name}"={prefix}:{data.hex(",")}')
        lines.append("")
        for name, sub in node.get("keys", {}).items():
            walk(f"{path}\\{name}", sub)

    walk("HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\BTHPORT\\Parameters\\Keys", tree)
    return "\r\n".join(lines)


CLASSIC_INFO = "[General]\nName=Old Keyboard\nTrusted=true\n\n[LinkKey]\nKey=00\nType=4\nPINLength=0\n\n"
BLE_INFO = "[General]\nName=Lenovo WL310\nAddressType=static\nTrusted=true\n\n"


def bluez_state(root: Path) -> tuple[Path, Path]:
    """BlueZ state after pairing both devices once in Conjunction."""
    infos = []
    for device, text in ((CLASSIC_MAC, CLASSIC_INFO), (BLE_MAC, BLE_INFO)):
        info = root / ADAPTER_MAC / device / "info"
        # A colon in a file name means an alternate stream on Windows, where these tests also run.
        info.parent.mkdir(parents=True)
        info.write_text(text, encoding="utf-8", newline="\n")
        infos.append(info)
    return infos[0], infos[1]


@pytest.fixture(autouse=True)
def folder_names_without_colons(monkeypatch):
    """Windows cannot create "AA:BB:..." folders. Swap the colon there, for both input formats."""
    if sys.platform != "win32":
        return
    original = Path.__truediv__

    def join(self, other):
        return original(self, str(other).replace(":", "_") if str(other).count(":") == 5 else other)

    monkeypatch.setattr(Path, "__truediv__", join)


# --- win_regf.py ----------------------------------------------------------------------------------


@pytest.mark.parametrize("index", ["lf", "lh", "li"])
@pytest.mark.parametrize("leaf_size", [500, 3])  # 3 forces an ri index
def test_every_subkey_index_type(tmp_path: Path, index: str, leaf_size: int) -> None:
    names = [f"Key{i:02d}" for i in range(10)]
    tree = {"keys": {name: {"values": [("n", DWORD, dword(i))]} for i, name in enumerate(names)}}
    builder = HiveBuilder(index=index, leaf_size=leaf_size)
    path = tmp_path / "hive"
    path.write_bytes(builder.build(tree))
    assert bool(builder.ri_offsets) == (leaf_size == 3)

    hive = REGF.RegistryHive(path)
    assert [k.name for k in hive.root.subkeys()] == names
    assert hive.key("KEY07").value("N").as_int() == 7
    assert hive.key("Key10") is None


def test_nested_ri_index(tmp_path: Path) -> None:
    builder = HiveBuilder(leaf_size=2)
    raw = builder.build({"keys": {f"Key{i}": {} for i in range(4)}})
    outer = builder.ri_offsets[0]
    # Turn the first leaf of the index into an index itself, holding a copy of that leaf.
    leaves = list(struct.unpack_from("<2I", raw, 0x1000 + outer + 8))
    inner = HiveBuilder.cell(builder, struct.pack("<2sHI", b"ri", 1, leaves[0]))
    builder._close_bin()
    struct.pack_into("<I", builder.bins, outer + 8, inner)
    struct.pack_into("<I", raw, 40, len(builder.bins))
    fix_checksum(raw)
    path = tmp_path / "hive"
    path.write_bytes(raw[:0x1000] + builder.bins)
    assert [k.name for k in REGF.RegistryHive(path).root.subkeys()] == ["Key0", "Key1", "Key2", "Key3"]


def test_inline_and_out_of_line_values(tmp_path: Path) -> None:
    builder = HiveBuilder()
    values = [
        ("Number", DWORD, dword(0x12345678)),
        ("Short", BINARY, b"\x01\x02"),
        ("Empty", BINARY, b""),
        ("Five", BINARY, b"\x01\x02\x03\x04\x05"),
        ("Big", BINARY, bytes(i % 251 for i in range(40000))),
        ("Größe", SZ, "x\0".encode("utf-16-le")),
        ("Ключ", DWORD, dword(5)),
    ]
    path = tmp_path / "hive"
    path.write_bytes(builder.build({"values": values}))
    inline = {
        name: bool(struct.unpack_from("<I", builder.bins, offset + 8)[0] & 0x80000000)
        for name, offset in builder.vk_offsets.items()
    }
    assert inline["Number"] and inline["Short"] and not inline["Five"] and not inline["Big"]

    root = REGF.RegistryHive(path).root
    assert [(v.name, v.type, v.data) for v in root.values()] == values
    assert root.value("nUMBER").as_int() == 0x12345678
    assert root.value("КЛЮЧ").as_int() == 5
    assert root.value("Missing") is None
    with pytest.raises(ValueError, match="not a number"):
        root.value("Short").as_int()


def test_large_value_in_one_cell_before_version_1_4(tmp_path: Path) -> None:
    data = bytes(20000)
    path = write_hive(tmp_path / "hive", {"values": [("Big", BINARY, data)]}, minor=3)
    assert REGF.RegistryHive(path).root.value("Big").data == data


def test_values_do_not_show_their_data_in_logs(tmp_path: Path) -> None:
    path = write_hive(tmp_path / "hive", {"values": [("LTK", BINARY, LTK)]})
    shown = repr(REGF.RegistryHive(path).root.value("LTK"))
    assert "LTK" in shown and LTK.hex() not in shown and repr(LTK) not in shown


@pytest.mark.parametrize(
    "current, sets, expected",
    [
        (1, ["ControlSet001", "ControlSet002"], ["ControlSet001"]),
        (2, ["ControlSet001", "ControlSet002"], ["ControlSet002"]),
        (None, ["ControlSet002", "ControlSet001"], ["ControlSet001", "ControlSet002"]),
        (7, ["ControlSet001"], ["ControlSet001"]),
    ],
)
def test_control_set_choice(tmp_path: Path, current, sets, expected) -> None:
    path = write_hive(tmp_path / "SYSTEM", system_tree({name: {} for name in sets}, current))
    assert REGF.RegistryHive(path).control_sets() == expected


# --- damaged hives --------------------------------------------------------------------------------


def _patched(edit) -> bytes:
    builder = HiveBuilder()
    raw = builder.build(system_tree({"ControlSet001": bt_keys()}))
    result = edit(raw, builder)
    return bytes(raw if result is None else result)


def _header(offset: int, value: int):
    def edit(raw: bytearray, _builder: HiveBuilder) -> None:
        struct.pack_into("<I", raw, offset, value)
        fix_checksum(raw)

    return edit


def _loop_index(raw: bytearray, _builder: HiveBuilder) -> bytes:
    builder = HiveBuilder(leaf_size=1)
    raw = builder.build({"keys": {"a": {}, "b": {}}})
    struct.pack_into("<I", raw, 0x1000 + builder.ri_offsets[0] + 8, builder.ri_offsets[0])
    return bytes(raw)


DAMAGE = {
    "empty": lambda raw, b: b"",
    "header only": lambda raw, b: raw[:0x1000],
    "half a header": lambda raw, b: raw[:100],
    "not a hive": lambda raw, b: b"MZ" + raw[2:],
    "cut off": lambda raw, b: raw[:-1],
    "bad checksum": lambda raw, b: raw.__setitem__(48, 0x41),
    "wrong version": _header(20, 2),
    "root outside the file": _header(36, 0x7FFFFFF8),
    "no root": _header(36, NO_CELL),
    "unaligned root": _header(36, 0x21),
    "root inside a block header": _header(36, 0x8),
    "no data": _header(40, 0),
    "bad block magic": lambda raw, b: raw.__setitem__(0x1000, 0),
    "bad block size": lambda raw, b: struct.pack_into("<I", raw, 0x1008, 0x7FFFF000),
    "zero block size": lambda raw, b: struct.pack_into("<I", raw, 0x1008, 0),
    "freed value cell": lambda raw, b: struct.pack_into("<i", raw, 0x1000 + b.vk_offsets["LTK"], 40),
    "oversized cell": lambda raw, b: struct.pack_into("<i", raw, 0x1000 + b.vk_offsets["LTK"], -0x10000),
    "smallest int cell": lambda raw, b: struct.pack_into("<i", raw, 0x1000 + b.vk_offsets["LTK"], -(2**31)),
    "bad value magic": lambda raw, b: raw.__setitem__(0x1000 + b.vk_offsets["LTK"] + 4, 0),
    "long value name": lambda raw, b: struct.pack_into("<H", raw, 0x1000 + b.vk_offsets["LTK"] + 6, 0xFFFF),
    "long value data": lambda raw, b: struct.pack_into("<I", raw, 0x1000 + b.vk_offsets["LTK"] + 8, 4000),
    "big value without db": lambda raw, b: struct.pack_into(
        "<I", raw, 0x1000 + b.vk_offsets["LTK"] + 8, 0x7FFFFFFF
    ),
    "long inline data": lambda raw, b: struct.pack_into(
        "<I", raw, 0x1000 + b.vk_offsets["EDIV"] + 8, 0x80000005
    ),
    "long subkey list": lambda raw, b: struct.pack_into("<H", raw, 0x1000 + b.list_offsets[-1] + 6, 0xFFFF),
    "short subkey list": lambda raw, b: struct.pack_into("<H", raw, 0x1000 + b.list_offsets[-1] + 6, 1),
    "looping index": _loop_index,
}


@pytest.mark.parametrize("damage", DAMAGE)
def test_damaged_hive_is_rejected(tmp_path: Path, capsys, damage: str) -> None:
    path = tmp_path / "SYSTEM"
    path.write_bytes(_patched(DAMAGE[damage]))
    with pytest.raises(ValueError):
        MOD.read_windows_hive(path)

    assert MOD.main(["--hive", str(path), "--bluez-root", str(tmp_path)]) == 1
    assert "Cannot read the Windows registry" in capsys.readouterr().err


def test_no_single_damaged_byte_causes_anything_but_valueerror(tmp_path: Path) -> None:
    """Flip each byte of the used part of a small hive: it parses, or it raises ValueError."""
    raw = HiveBuilder().build(system_tree({"ControlSet001": bt_keys()}))
    path = tmp_path / "SYSTEM"
    rejected = 0
    for position in range(0x1000, 0x1000 + len(raw.rstrip(b"\0")) - 0x1000):
        damaged = bytearray(raw)
        damaged[position] ^= 0xFF
        path.write_bytes(damaged)
        try:
            MOD.read_windows_hive(path)
        except ValueError:
            rejected += 1
    assert rejected > 100


# --- keys from a hive -----------------------------------------------------------------------------


def test_classic_and_ble_keys(tmp_path: Path) -> None:
    result = MOD.read_windows_hive(write_hive(tmp_path / "SYSTEM"))
    assert result.control_set == "ControlSet001"
    assert not result.dirty and not result.notes
    assert result.adapter_irks == {ADAPTER_MAC: CENTRAL_IRK}
    assert result.entries == {
        (ADAPTER_MAC, CLASSIC_MAC): {"LinkKey": LINK_KEY},
        (ADAPTER_MAC, BLE_MAC): {
            "LTK": LTK,
            "KeyLength": 16,
            "ERand": ERAND,
            "EDIV": EDIV,
            "IRK": IRK,
            "AddressType": 1,
            "CSRK": CSRK,
            "OutboundSignCounter": 9,
        },
    }
    assert MOD.build_bluez_updates(result.entries[ADAPTER_MAC, CLASSIC_MAC]) == {
        "LinkKey": {"Key": "0102030405060708090A0B0C0D0E0F10"}
    }
    assert MOD.build_bluez_updates(result.entries[ADAPTER_MAC, BLE_MAC]) == {
        "LongTermKey": {
            "Key": "A0A1A2A3A4A5A6A7A8A9AAABACADAEAF",
            "Authenticated": "0",
            "EncSize": "16",
            "EDiv": "37520",
            "Rand": str(RAND),
        },
        "IdentityResolvingKey": {"Key": "303132333435363738393A3B3C3D3E3F"},
    }


def test_dual_mode_device_gets_both_keys(tmp_path: Path) -> None:
    keys = bt_keys()
    keys["keys"][ADAPTER]["values"].append((BLE, BINARY, LINK_KEY))
    path = write_hive(tmp_path / "SYSTEM", system_tree({"ControlSet001": keys}))
    device = MOD.read_windows_hive(path).entries[ADAPTER_MAC, BLE_MAC]
    assert list(MOD.build_bluez_updates(device)) == ["LinkKey", "LongTermKey", "IdentityResolvingKey"]


def test_names_match_in_any_case_and_other_entries_are_ignored(tmp_path: Path) -> None:
    keys = {
        "keys": {
            ADAPTER.upper(): {
                "values": [
                    ("MASTERIRK", BINARY, CENTRAL_IRK),
                    ("NotAMac", BINARY, LINK_KEY),
                    (CLASSIC, SZ, b"n\0o\0t\0"),
                ],
                "keys": {BLE.upper(): {"values": [("ltk", BINARY, LTK), ("ediv", DWORD, dword(5))]}, "x": {}},
            },
            "..\\..\\etc": {"keys": {BLE: {"values": BLE_VALUES}}},
        }
    }
    tree = {"keys": {"controlset001": nested("SERVICES\\bthport\\parameters\\KEYS", keys)}}
    result = MOD.read_windows_hive(write_hive(tmp_path / "SYSTEM", tree))
    assert result.entries == {(ADAPTER_MAC, BLE_MAC): {"LTK": LTK, "EDIV": 5}}
    assert result.adapter_irks == {ADAPTER_MAC: CENTRAL_IRK}


def test_select_current_2_uses_controlset002(tmp_path: Path) -> None:
    old, new = b"\x11" * 16, b"\x22" * 16
    sets = {"ControlSet001": bt_keys(old), "ControlSet002": bt_keys(new)}
    result = MOD.read_windows_hive(write_hive(tmp_path / "SYSTEM", system_tree(sets, current=2)))
    assert result.control_set == "ControlSet002"
    assert result.entries[ADAPTER_MAC, CLASSIC_MAC]["LinkKey"] == new


def test_without_select_the_first_control_set_with_keys_is_used(tmp_path: Path) -> None:
    tree = system_tree({"ControlSet002": bt_keys()}, current=None)
    tree["keys"]["ControlSet001"] = {}
    assert MOD.read_windows_hive(write_hive(tmp_path / "SYSTEM", tree)).control_set == "ControlSet002"


@pytest.mark.parametrize("length, expected", [(0, "16"), (255, "16"), (7, "7"), (16, "16")])
def test_impossible_key_length_does_not_blank_the_key(tmp_path: Path, length: int, expected: str) -> None:
    values = [("LTK", BINARY, LTK), ("KeyLength", DWORD, dword(length))]
    path = write_hive(tmp_path / "SYSTEM", system_tree({"ControlSet001": bt_keys(ble_values=values)}))
    result = MOD.read_windows_hive(path)
    updates = MOD.build_bluez_updates(result.entries[ADAPTER_MAC, BLE_MAC])
    assert updates["LongTermKey"]["EncSize"] == expected
    assert bool(result.notes) == (length in (0, 255))


# --- command line ---------------------------------------------------------------------------------


def test_info_files_are_identical_to_the_reg_route(tmp_path: Path) -> None:
    hive = write_hive(tmp_path / "SYSTEM")
    reg = tmp_path / "keys.reg"
    reg.write_bytes(b"\xff\xfe" + reg_export(bt_keys()).encode("utf-16-le"))

    from_hive = bluez_state(tmp_path / "bluez-hive")
    from_reg = bluez_state(tmp_path / "bluez-reg")
    assert MOD.main(["--hive", str(hive), "--bluez-root", str(tmp_path / "bluez-hive"), "--apply"]) == 0
    assert MOD.main(["--reg", str(reg), "--bluez-root", str(tmp_path / "bluez-reg"), "--apply"]) == 0

    assert [p.read_bytes() for p in from_hive] == [p.read_bytes() for p in from_reg]
    # Spelled out, so a change to the shared code cannot go unnoticed.
    assert from_hive[0].read_bytes() == (
        b"[General]\nName=Old Keyboard\nTrusted=true\n\n"
        b"[LinkKey]\nKey=0102030405060708090A0B0C0D0E0F10\nType=4\nPINLength=0\n\n"
    )
    assert from_hive[1].read_bytes() == (
        b"[General]\nName=Lenovo WL310\nAddressType=static\nTrusted=true\n\n"
        b"[LongTermKey]\nKey=A0A1A2A3A4A5A6A7A8A9AAABACADAEAF\nAuthenticated=0\nEncSize=16\n"
        b"EDiv=37520\nRand=16088054540146049635\n\n"
        b"[IdentityResolvingKey]\nKey=303132333435363738393A3B3C3D3E3F\n\n"
    )


def test_extended_adds_signing_key_and_address_type(tmp_path: Path) -> None:
    hive = write_hive(tmp_path / "SYSTEM")
    _, info = bluez_state(tmp_path / "bluez")
    command = ["--hive", str(hive), "--bluez-root", str(tmp_path / "bluez"), "--apply", "--extended"]
    signing = "[LocalSignatureKey]\nKey=505152535455565758595A5B5C5D5E5F\nCounter={}\nAuthenticated=false\n"

    info.write_text(info.read_text().replace("=static", "=public"), encoding="utf-8")
    assert MOD.main(command) == 0
    assert "AddressType=static\n" in info.read_text()
    assert signing.format(9) in info.read_text()

    # Linux has used the key since: its higher counter must survive another sync.
    info.write_text(info.read_text().replace("Counter=9", "Counter=20"), encoding="utf-8")
    assert MOD.main(command) == 0
    assert signing.format(20) in info.read_text()


@pytest.mark.parametrize("flags", [[], ["--dry-run"]])
def test_dry_run_writes_nothing(tmp_path: Path, capsys, flags: list[str]) -> None:
    hive = write_hive(tmp_path / "SYSTEM")
    infos = bluez_state(tmp_path / "bluez")
    assert MOD.main(["--hive", str(hive), "--bluez-root", str(tmp_path / "bluez"), *flags]) == 0
    assert [p.read_text() for p in infos] == [CLASSIC_INFO, BLE_INFO]
    out = capsys.readouterr().out
    assert "ControlSet001" in out and BLE_MAC in out and "LongTermKey" in out


def test_dry_run_and_apply_exclude_each_other(tmp_path: Path) -> None:
    with pytest.raises(SystemExit):
        MOD.main(["--hive", str(tmp_path), "--apply", "--dry-run"])


def test_keys_are_printed_only_on_request(tmp_path: Path, capsys) -> None:
    command = ["--hive", str(write_hive(tmp_path / "SYSTEM")), "--bluez-root", str(tmp_path)]
    secrets = [key.hex().upper() for key in (LINK_KEY, LTK, IRK, CSRK, CENTRAL_IRK)]

    assert MOD.main(command) == 0
    quiet = "".join(capsys.readouterr())
    assert not any(secret in quiet.upper() for secret in secrets)

    assert MOD.main([*command, "--show-keys"]) == 0
    loud = capsys.readouterr().out
    assert all(secret in loud for secret in secrets)


def test_unpaired_device_is_skipped(tmp_path: Path, capsys) -> None:
    hive = write_hive(tmp_path / "SYSTEM")
    root = tmp_path / "bluez"
    root.mkdir()
    assert MOD.main(["--hive", str(hive), "--bluez-root", str(root), "--apply"]) == 0
    assert "SKIP: Pair" in capsys.readouterr().err
    assert not list(root.iterdir())


def test_hive_is_never_modified(tmp_path: Path, monkeypatch) -> None:
    hive = write_hive(tmp_path / "SYSTEM")
    os.utime(hive, ns=(10**18, 10**18))
    before = hive.read_bytes()
    bluez_state(tmp_path / "bluez")

    modes = []
    real_open = open

    def watched_open(file, mode="r", *args, **kwargs):
        if Path(file) == hive:
            modes.append(mode)
        return real_open(file, mode, *args, **kwargs)

    monkeypatch.setattr(REGF, "open", watched_open, raising=False)
    hive.chmod(0o400)
    try:
        assert MOD.main(["--hive", str(hive), "--bluez-root", str(tmp_path / "bluez"), "--apply"]) == 0
    finally:
        hive.chmod(0o600)
    assert modes == ["rb"]
    assert hive.stat().st_mtime_ns == 10**18
    assert hive.read_bytes() == before


def test_failed_write_keeps_the_old_info_file(tmp_path: Path, monkeypatch) -> None:
    _, info = bluez_state(tmp_path / "bluez")

    def fail(*_args):
        raise OSError("disk full")

    monkeypatch.setattr(MOD.os, "replace", fail)
    with pytest.raises(OSError, match="disk full"):
        MOD.merge_bluez_info_file(info, {"LinkKey": {"Key": "00"}})
    assert info.read_text() == BLE_INFO
    assert [p.name for p in info.parent.iterdir()] == ["info"]


@pytest.mark.skipif(sys.platform == "win32", reason="POSIX file modes")
def test_info_file_is_private(tmp_path: Path) -> None:
    _, info = bluez_state(tmp_path / "bluez")
    info.chmod(0o644)
    MOD.merge_bluez_info_file(info, {"LinkKey": {"Key": "00"}})
    assert stat.S_IMODE(info.stat().st_mode) == 0o600


def test_warns_when_windows_left_changes_in_its_log(tmp_path: Path, capsys) -> None:
    path = tmp_path / "SYSTEM"
    path.write_bytes(HiveBuilder().build(system_tree({"ControlSet001": bt_keys()}), dirty=True))
    assert MOD.main(["--hive", str(path), "--bluez-root", str(tmp_path)]) == 0
    assert "recent pairings may be missing" in capsys.readouterr().err


def test_hive_without_bluetooth_keys(tmp_path: Path, capsys) -> None:
    path = write_hive(tmp_path / "SYSTEM", {"keys": {"ControlSet001": {}}})
    assert MOD.main(["--hive", str(path), "--bluez-root", str(tmp_path)]) == 1
    assert "No Bluetooth keys found" in capsys.readouterr().err


def test_missing_hive_file(tmp_path: Path, capsys) -> None:
    assert MOD.main(["--hive", str(tmp_path / "nope")]) == 1
    assert "Cannot read the Windows registry" in capsys.readouterr().err


@pytest.mark.parametrize("mount", [".", "windows", "user/OS"])
@pytest.mark.parametrize("inside", ["Windows/System32/config/SYSTEM", "WINDOWS/system32/Config/system"])
def test_auto_find(tmp_path: Path, monkeypatch, capsys, mount: str, inside: str) -> None:
    root = tmp_path / "media"
    hive = write_hive(root / mount / inside)
    write_hive(root / mount / "Windows.old" / "Windows/System32/config/SYSTEM")
    (root / "usb-stick" / "photos").mkdir(parents=True)
    # The same root twice, as when /media is a link to /run/media.
    monkeypatch.setattr(MOD, "AUTO_FIND_ROOTS", (tmp_path / "missing", root, root))
    assert [p.resolve() for p in MOD.find_system_hives()] == [hive.resolve()]
    assert MOD.main(["--auto-find", "--bluez-root", str(tmp_path)]) == 0
    assert BLE_MAC in capsys.readouterr().out


def test_auto_find_without_windows(tmp_path: Path, monkeypatch, capsys) -> None:
    monkeypatch.setattr(MOD, "AUTO_FIND_ROOTS", (tmp_path,))
    assert MOD.main(["--auto-find"]) == 1
    assert "No Windows drive found" in capsys.readouterr().err


def test_auto_find_does_not_guess_between_two_installations(tmp_path: Path, monkeypatch, capsys) -> None:
    hives = [write_hive(tmp_path / drive / "Windows/System32/config/SYSTEM") for drive in ("a", "b")]
    monkeypatch.setattr(MOD, "AUTO_FIND_ROOTS", (tmp_path,))
    assert MOD.main(["--auto-find"]) == 1
    err = capsys.readouterr().err
    assert all(str(hive) in err for hive in hives)


def test_runs_as_a_script(tmp_path: Path) -> None:
    hive = write_hive(tmp_path / "SYSTEM")
    done = subprocess.run(
        [sys.executable, str(SYNC_SCRIPT), "--hive", str(hive)], capture_output=True, text=True, cwd=tmp_path
    )
    assert done.returncode == 0, done.stderr
    assert BLE_MAC in done.stdout


def test_reg_mode_works_without_win_regf(tmp_path: Path) -> None:
    """The .reg route must not depend on the hive reader being installed."""
    script = tmp_path / "conj-sync-bt-keys"
    script.write_bytes(SYNC_SCRIPT.read_bytes())
    reg = tmp_path / "keys.reg"
    reg.write_text(reg_export(bt_keys()), encoding="utf-8")
    done = subprocess.run([sys.executable, str(script), "--reg", str(reg)], capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    lines = done.stdout.splitlines()
    assert [line.split(" (")[0] for line in lines] == [
        f"{ADAPTER_MAC} / {CLASSIC_MAC} -> ['LinkKey']",
        f"{ADAPTER_MAC} / {BLE_MAC} -> ['LongTermKey', 'IdentityResolvingKey']",
    ]
