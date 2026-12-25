"""Tests for Windows drive safety: conj_ntfs_check, conj_ldm_mount, udisks2 defaults
and the bootc guard around snapper in engine.py.

The NTFS tests run the real parser on small NTFS images built below. Commands (blkid,
mount, ldmtool...) go through a fake System, so nothing here touches a real disk.
"""

from __future__ import annotations

import configparser
import json
import os
import pathlib
import shutil
import struct
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "dual-boot"))

import conj_ldm_mount as ldm  # noqa: E402
import conj_ntfs_check as nc  # noqa: E402

import engine  # noqa: E402

# --------------------------------------------------------------------------- NTFS images

CLUSTER, RECORD, MFT_LCN = 4096, 1024, 4
LOG_LCN, INDEX_LCN, HIBER_LCN = 32, 48, 50
LOG_SIZE = 16 * CLUSTER
HIBER_RECORD, EXTRA_RECORD = 40, 41


def protect(block: bytearray, usa_ofs: int) -> bytes:
    count = len(block) // 512 + 1
    struct.pack_into("<HH", block, 4, usa_ofs, count)
    block[usa_ofs : usa_ofs + 2] = b"\x07\x00"
    for i in range(1, count):
        block[usa_ofs + 2 * i : usa_ofs + 2 * i + 2] = block[i * 512 - 2 : i * 512]
        block[i * 512 - 2 : i * 512] = b"\x07\x00"
    return bytes(block)


def attribute(kind: int, name: str = "", value: bytes | None = None, lcn: int = 0, size: int = 0) -> bytes:
    raw_name = name.encode("utf-16-le")
    if value is not None:
        offset = (24 + len(raw_name) + 7) & ~7
        body = struct.pack("<IHH", len(value), offset, 0) + raw_name
        body = body.ljust(offset - 16, b"\0") + value
    else:
        clusters = (size + CLUSTER - 1) // CLUSTER
        offset = (64 + len(raw_name) + 7) & ~7
        body = struct.pack("<QQHHIQQQ", 0, clusters - 1, offset, 0, 0, clusters * CLUSTER, size, size) + raw_name
        body = body.ljust(offset - 16, b"\0") + struct.pack("<BHH", 0x22, clusters, lcn) + b"\0"
    length = (16 + len(body) + 7) & ~7
    head = struct.pack("<IIBBHHH", kind, length, value is None, len(name), 24 if value is not None else 64, 0, 0)
    return (head + body).ljust(length, b"\0")


def mft_record(*attrs: bytes) -> bytes:
    rec = bytearray(RECORD)
    rec[:4] = b"FILE"
    struct.pack_into("<HH", rec, 20, 56, 1)
    data = b"".join(attrs) + b"\xff\xff\xff\xff"
    rec[56 : 56 + len(data)] = data
    return protect(rec, 48)


def index_entry(name: str = "", ref: int = 0, child: int | None = None) -> bytes:
    key = b""
    if name:
        key = bytes(64) + struct.pack("<BB", len(name), 3) + name.encode("utf-16-le")
    length = (16 + len(key) + 7) & ~7
    if child is not None:
        length += 8
    flags = (child is not None) | (0 if name else 2)
    entry = struct.pack("<QHHHH", ref, length, len(key), flags, 0) + key
    return entry.ljust(length, b"\0") if child is None else entry.ljust(length - 8, b"\0") + struct.pack("<Q", child)


def restart_page(version=(1, 1), in_use=0, flags=nc.RESTART_VOLUME_IS_CLEAN, lsn=1) -> bytes:
    page = bytearray(CLUSTER)
    page[:4] = b"RSTR"
    struct.pack_into("<IIHhh", page, 16, CLUSTER, CLUSTER, 64, version[1], version[0])
    struct.pack_into("<QHHHH", page, 64, lsn, 1, nc.LOGFILE_NO_CLIENT, in_use, flags)
    return protect(page, 30)


def make_ntfs(path, *, hiber=None, hiber_name="hiberfil.sys", dirty=False, journal=(), big_root=False, attr_list=False):
    """Write a tiny NTFS volume. `hiber` is the start of hiberfil.sys, None for no such file."""
    image = bytearray(64 * CLUSTER)
    image[3:11] = b"NTFS    "
    struct.pack_into("<HB", image, 11, 512, CLUSTER // 512)
    struct.pack_into("<QQQ", image, 0x28, len(image) // 512, MFT_LCN, 2)
    struct.pack_into("<bxxxb", image, 0x40, -10, 1)

    def put(number: int, record: bytes) -> None:
        start = MFT_LCN * CLUSTER + number * RECORD
        image[start : start + RECORD] = record

    put(0, mft_record(attribute(0x80, lcn=MFT_LCN, size=48 * RECORD)))
    log = (b"".join(journal)).ljust(LOG_SIZE, b"\xff")
    image[LOG_LCN * CLUSTER : LOG_LCN * CLUSTER + LOG_SIZE] = log
    put(2, mft_record(attribute(0x80, lcn=LOG_LCN, size=LOG_SIZE)))
    put(3, mft_record(attribute(0x70, value=struct.pack("<QBBH", 0, 3, 1, int(dirty)))))

    names = index_entry("Users", 38) + (index_entry(hiber_name, HIBER_RECORD) if hiber is not None else b"")
    root_entries = index_entry(child=0) if big_root else names + index_entry()
    used = 16 + len(root_entries)
    header = struct.pack("<IIII", 0x30, 1, CLUSTER, 1) + struct.pack("<IIII", 16, used, used, int(big_root))
    root = [attribute(0x90, "$I30", value=header + root_entries)]
    if big_root:
        node = bytearray(CLUSTER)
        node[:4] = b"INDX"
        entries = names + index_entry()
        struct.pack_into("<IIII", node, 24, 40, 40 + len(entries), CLUSTER - 24, 0)
        node[64 : 64 + len(entries)] = entries
        image[INDEX_LCN * CLUSTER : (INDEX_LCN + 1) * CLUSTER] = protect(node, 40)
        root.append(attribute(0xA0, "$I30", lcn=INDEX_LCN, size=CLUSTER))
    put(5, mft_record(*root))

    if hiber is not None:
        size = len(hiber) if len(hiber) < 4096 and not hiber[:4].isalpha() else 2 * CLUSTER
        image[HIBER_LCN * CLUSTER : HIBER_LCN * CLUSTER + len(hiber)] = hiber
        data = attribute(0x80, lcn=HIBER_LCN, size=size)
        if attr_list:
            entry = struct.pack("<IHBBQQH", 0x80, 32, 0, 26, 0, EXTRA_RECORD, 0).ljust(32, b"\0")
            put(HIBER_RECORD, mft_record(attribute(0x20, value=entry)))
            put(EXTRA_RECORD, mft_record(data))
        else:
            put(HIBER_RECORD, mft_record(data))
    pathlib.Path(path).write_bytes(image)
    return str(path)


# --------------------------------------------------------------------------- fake machine


class FakeSystem(ldm.LdmSystem):
    """Records commands; `mount`/`umount` update a mount table like the kernel would."""

    def __init__(self, blkid=None, ldmtool=None):
        self.blkid = blkid or {}  # device -> `blkid -o export` text
        self.images = {}  # device -> image file
        self.ldmtool = ldmtool
        self.commands = []
        self.table = []
        self.busy = set()
        self.root = True
        self.force_ro = False

    def is_root(self):
        return self.root

    def owner(self):
        return 1000, 1000

    def open_device(self, device):
        return open(self.images.get(device, device), "rb")

    def mounts(self):
        return list(self.table)

    def ldm_nodes(self):
        return self.ldmtool.nodes() if self.ldmtool else []

    def ran(self, name):
        return [c for c in self.commands if c[0] == name]

    def run(self, cmd):
        self.commands.append(cmd)

        def done(code=0, out="", err=""):
            return subprocess.CompletedProcess(cmd, code, out, err)

        if cmd[0] == "blkid":
            text = self.blkid.get(cmd[-1], "TYPE=ntfs\n")
            return done(0, text) if text is not None else done(127)
        if cmd[0] == "mount":
            options = cmd[4].split(",")
            if self.force_ro:
                options = ["ro"] + options[1:]
            self.table.append((cmd[-2], cmd[-1], options))
            return done()
        if cmd[0] == "umount":
            if cmd[1] in self.busy:
                return done(32, err="target is busy.")
            self.table = [row for row in self.table if row[1] != cmd[1]]
            return done()
        if cmd[0] == "ldmtool" and self.ldmtool:
            return done(*self.ldmtool(cmd[1:]))
        return done(127, err="not found")


def check(argv, system, capsys):
    code = nc.main([*argv, "--json"], system)
    return code, json.loads(capsys.readouterr().out)


# --------------------------------------------------------------------------- S5: NTFS check


def test_clean_volume_allows_both_modes_but_mounts_read_only_by_default(tmp_path, capsys):
    device = make_ntfs(tmp_path / "c.img")
    before = pathlib.Path(device).read_bytes()
    system = FakeSystem()
    code, out = check([device, "--mount", str(tmp_path / "win")], system, capsys)
    assert code == 0 and out["read_write_ok"] is True and out["mode"] == "ro"
    (mount,) = system.ran("mount")
    assert mount[:3] == ["mount", "-t", "ntfs-3g"]
    options = mount[4].split(",")
    assert options[0] == "ro" and "rw" not in options
    assert {"nosuid", "nodev", "windows_names", "uid=1000", "gid=1000"} <= set(options)
    assert pathlib.Path(device).read_bytes() == before


def test_clean_volume_mounts_rw_only_when_asked(tmp_path, capsys):
    system = FakeSystem()
    device = make_ntfs(tmp_path / "c.img", journal=[restart_page()])
    code, out = check([device, "--mount", str(tmp_path / "win"), "--rw"], system, capsys)
    assert code == 0 and out["mode"] == "rw"
    options = system.ran("mount")[0][4].split(",")
    assert options[:2] == ["rw", "norecover"]


@pytest.mark.parametrize("magic", [b"hibr", b"HIBR"])
@pytest.mark.parametrize("layout", [{}, {"big_root": True}, {"attr_list": True}, {"hiber_name": "HiberFil.SYS"}])
def test_hibernated_volume_refuses_rw_and_suggests_ro(tmp_path, capsys, magic, layout):
    device = make_ntfs(tmp_path / "c.img", hiber=magic + bytes(4092), **layout)
    system = FakeSystem()
    target = tmp_path / "win"
    assert nc.main([device, "--mount", str(target), "--rw"], system) == nc.EXIT_REFUSED
    text = capsys.readouterr().err
    assert "REFUSED" in text and "Fast Startup" in text and "hibernated" in text and "--ro" in text
    assert not system.ran("mount") and not target.exists()
    # Reading is still offered, and really is read-only.
    code, out = check([device, "--mount", str(target), "--ro"], system, capsys)
    assert code == 0 and out["hibernated"] is True and out["mode"] == "ro"


@pytest.mark.parametrize("magic", [b"wake", b"\0\0\0\0"])
def test_finished_hibernation_file_is_fine(tmp_path, capsys, magic):
    device = make_ntfs(tmp_path / "c.img", hiber=magic + bytes(4092))
    code, out = check([device, "--rw"], FakeSystem(), capsys)
    assert code == 0 and out["hibernated"] is False


def test_truncated_hibernation_file_counts_as_hibernated(tmp_path, capsys):
    device = make_ntfs(tmp_path / "c.img", hiber=bytes(100))
    assert check([device, "--rw"], FakeSystem(), capsys)[0] == nc.EXIT_REFUSED


def test_dirty_volume_refuses_rw(tmp_path, capsys):
    device = make_ntfs(tmp_path / "c.img", dirty=True)
    code, out = check([device, "--rw", "--mount", str(tmp_path / "win")], FakeSystem(), capsys)
    assert code == nc.EXIT_REFUSED and out["dirty"] is True and "chkdsk" in out["message"]


@pytest.mark.parametrize(
    "pages, state",
    [
        ([], "clean"),  # never used, filled with 0xff
        ([restart_page()], "clean"),
        ([restart_page(flags=0)], "unclean"),
        ([restart_page(in_use=nc.LOGFILE_NO_CLIENT, flags=0)], "clean"),
        # Fast Startup on a data drive such as B:/E:, which has no hiberfil.sys at all.
        ([restart_page(version=(2, 0))], "cached"),
        ([restart_page(version=(9, 9))], "unclean"),
        # The newer of the two restart pages decides.
        ([restart_page(lsn=5), restart_page(lsn=9, flags=0)], "unclean"),
        ([restart_page(lsn=9), restart_page(lsn=5, flags=0)], "clean"),
        ([bytes(CLUSTER)], "unclean"),  # not empty, but no restart page either
    ],
)
def test_journal_state(tmp_path, capsys, pages, state):
    device = make_ntfs(tmp_path / "e.img", journal=pages)
    code, out = check([device, "--rw"], FakeSystem(), capsys)
    assert out["journal"] == state
    assert code == (0 if state == "clean" else nc.EXIT_REFUSED)


def test_unreadable_structures_fail_closed(tmp_path, capsys):
    path = tmp_path / "c.img"
    make_ntfs(path, hiber=b"hibr" + bytes(4092))
    image = bytearray(path.read_bytes())
    image[MFT_LCN * CLUSTER + HIBER_RECORD * RECORD + 510] ^= 0xFF  # torn MFT record
    path.write_bytes(image)
    code, out = check([str(path), "--rw"], FakeSystem(), capsys)
    assert code == nc.EXIT_REFUSED and out["hibernated"] is None and out["read_only_ok"] is True
    for size in (512, 5 * CLUSTER, 20 * CLUSTER):  # truncated volumes must not crash or pass
        path.write_bytes(image[:size])
        assert check([str(path), "--rw"], FakeSystem(), capsys)[0] == nc.EXIT_REFUSED


@pytest.mark.parametrize("seed", range(40))
def test_corrupt_metadata_never_crashes(tmp_path, seed):
    import random

    path = tmp_path / "c.img"
    make_ntfs(path, hiber=b"hibr" + bytes(4092), big_root=True, journal=[restart_page()])
    image, rng = bytearray(path.read_bytes()), random.Random(seed)
    for _ in range(30):
        image[rng.randrange(11, 52 * CLUSTER)] = rng.randrange(256)
    path.write_bytes(image)
    nc.inspect(str(path), FakeSystem())


def test_bitlocker_gives_unlock_instructions(tmp_path, capsys):
    path = tmp_path / "sda3"
    path.write_bytes(b"\xeb\x58\x90-FVE-FS-" + bytes(600))
    for blkid in ("TYPE=BitLocker\n", None):  # also recognised when blkid is missing
        system = FakeSystem({str(path): blkid})
        code, out = check([str(path), "--mount", str(tmp_path / "win"), "--rw"], system, capsys)
        assert code == nc.EXIT_BITLOCKER and out["bitlocker"] is True
        assert "cryptsetup open --type bitlk --readonly" in out["message"]
        assert "udisksctl unlock" in out["message"] and "recovery key" in out["message"]
        assert not system.ran("mount")


def test_other_filesystems_and_raw_ldm_partitions_are_never_mounted(tmp_path, capsys):
    ext4 = tmp_path / "ext4"
    ext4.write_bytes(bytes(4096))
    raw = make_ntfs(tmp_path / "sda4")
    system = FakeSystem({
        str(ext4): "TYPE=ext4\n",
        raw: "TYPE=ntfs\nPART_ENTRY_TYPE=af9b60a0-1431-4f62-bc68-3311714a69ad\n",
    })
    target = ["--mount", str(tmp_path / "win")]
    assert check([str(ext4), *target], system, capsys)[0] == nc.EXIT_NOT_NTFS
    code, out = check([raw, *target], system, capsys)
    assert code == nc.EXIT_NOT_NTFS and "conj-ldm-mount" in out["message"]
    assert not system.ran("mount")


def test_dry_run_and_mount_point_rules(tmp_path, capsys):
    device = make_ntfs(tmp_path / "c.img")
    system = FakeSystem()
    target = tmp_path / "win"
    code, out = check([device, "--mount", str(target), "--dry-run"], system, capsys)
    assert code == 0 and out["command"][0] == "mount"
    assert not system.ran("mount") and not target.exists()

    (tmp_path / "full").mkdir()
    (tmp_path / "full" / "file").touch()
    for bad in ("relative/path", str(tmp_path / "x" / ".." / "win"), str(tmp_path / "full"), device):
        assert check([device, "--mount", bad], system, capsys)[0] == nc.EXIT_ERROR
    system.root = False
    assert check([device, "--mount", str(target)], system, capsys)[0] == nc.EXIT_ERROR
    assert not system.ran("mount")


def test_already_mounted_and_silent_read_only_fallback(tmp_path, capsys):
    device = make_ntfs(tmp_path / "c.img")
    system = FakeSystem()
    system.force_ro = True  # ntfs-3g decided on its own that writing is unsafe
    code, out = check([device, "--mount", str(tmp_path / "a"), "--rw"], system, capsys)
    assert code == nc.EXIT_REFUSED and out["mode"] == "ro"
    assert check([device, "--mount", str(tmp_path / "b")], system, capsys)[0] == nc.EXIT_ERROR
    assert len(system.ran("mount")) == 1


def test_missing_device_is_a_plain_error(tmp_path, capsys):
    assert nc.main([str(tmp_path / "nope")], FakeSystem()) == nc.EXIT_ERROR
    assert "Can not open" in capsys.readouterr().err


def test_output_parsers():
    assert nc.parse_blkid_export("DEVNAME=/dev/sda3\nLABEL=My\\ Games\nTYPE=ntfs\n")["LABEL"] == "My Games"
    rows = nc.parse_mounts("/dev/mapper/ldm_vol_a /run/My\\040Games fuseblk ro,nosuid 0 0\nbroken\n")
    assert rows == [("/dev/mapper/ldm_vol_a", "/run/My Games", ["ro", "nosuid"])]


@pytest.mark.skipif(not (shutil.which("mkfs.ntfs") and shutil.which("ntfscp")), reason="ntfsprogs not installed")
def test_against_a_real_ntfs_volume(tmp_path, capsys):
    image, header = tmp_path / "real.img", tmp_path / "header"
    with open(image, "wb") as handle:
        handle.truncate(32 * 1024 * 1024)
    subprocess.run(["mkfs.ntfs", "-q", "-F", "-f", str(image)], check=True, capture_output=True)
    assert check([str(image), "--rw"], FakeSystem(), capsys)[0] == 0
    header.write_bytes(b"hibr" + bytes(8188))
    subprocess.run(["ntfscp", "-q", "-f", str(image), str(header), "hiberfil.sys"], check=True, capture_output=True)
    assert check([str(image), "--rw"], FakeSystem(), capsys)[0] == nc.EXIT_REFUSED


# --------------------------------------------------------------------------- S6: LDM

GROUP = "06495a84-fbfd-11e1-8cf9-52540061f5db"


class FakeLdmtool:
    """Answers like ldmtool 0.2.5, including the log line it can print before the JSON."""

    def __init__(self, volumes):
        self.volumes = volumes  # name -> (type, hint)
        self.created = set()
        self.broken = set()

    @staticmethod
    def node(name):
        return f"ldm_vol_PC-Dg0_{name}"

    def nodes(self):
        return [f"/dev/mapper/{self.node(n)}" for n in sorted(self.created)]

    def __call__(self, args):
        if args == ["scan"]:
            return 0, json.dumps([GROUP] if self.volumes else [])
        if args == ["show", "diskgroup", GROUP]:
            data = {"name": "PC-Dg0", "guid": GROUP, "volumes": list(self.volumes), "disks": ["Disk1"]}
            return 0, "a log message\n" + json.dumps(data, indent=2) + "\n"
        if args[:3] == ["show", "volume", GROUP]:
            kind, hint = self.volumes[args[3]]
            data = {"name": args[3], "guid": "g", "type": kind, "size": 2048, "chunk-size": 0, "partitions": []}
            if hint:
                data["hint"] = hint
            if args[3] in self.created:
                data["device"] = "/dev/mapper/" + self.node(args[3])
            return 0, json.dumps(data)
        if args[0] == "create":
            names = list(self.volumes) if args[1:] == ["all"] else [args[3]]
            new = [n for n in names if n not in self.broken]
            self.created |= set(new)
            return 0, json.dumps([self.node(n) for n in new])
        if args == ["remove", "all"]:
            gone, self.created = self.created, set()
            return 0, json.dumps([self.node(n) for n in gone])
        return 1, "", "unexpected"


@pytest.fixture
def dynamic_disk(tmp_path):
    """B: (clean, labelled) and E: (state chosen by the test) on one dynamic disk."""

    def build(labels=("Games", "Films"), kinds=("simple", "simple"), **second):
        tool = FakeLdmtool({"Volume1": (kinds[0], "B:"), "Volume2": (kinds[1], "E:")})
        system = FakeSystem(ldmtool=tool)
        for i, options in enumerate(({}, second)):
            device = f"/dev/mapper/{tool.node(f'Volume{i + 1}')}"
            system.images[device] = make_ntfs(tmp_path / f"v{i}.img", **options)
            system.blkid[device] = f"LABEL={labels[i]}\nTYPE=ntfs\n"
        return system, tmp_path / "ldm"

    return build


def ldm_run(system, root, capsys, *argv):
    code = ldm.main([*argv, "--mount-root", str(root), "--json"], system)
    return code, json.loads(capsys.readouterr().out)


def test_ldm_list_creates_nothing(dynamic_disk, capsys):
    system, root = dynamic_disk()
    code, out = ldm_run(system, root, capsys, "list")
    assert code == 0
    assert [(v["name"], v["drive_letter"], v["size_bytes"]) for v in out["volumes"]] == [
        ("Volume1", "B", 2048 * 512), ("Volume2", "E", 2048 * 512)]
    assert {c[1] for c in system.ran("ldmtool")} == {"scan", "show"} and not root.exists()


def test_ldm_mount_is_read_only_by_default_even_when_hibernated(dynamic_disk, capsys):
    system, root = dynamic_disk(journal=[restart_page(version=(2, 0))])
    code, out = ldm_run(system, root, capsys, "mount")
    assert code == 0
    assert [(v["status"], v["mode"], v["mountpoint"]) for v in out["volumes"]] == [
        ("mounted", "ro", str(root / "Games")), ("mounted", "ro", str(root / "Films"))]
    assert ["ldmtool", "create", "all"] in system.commands
    assert all(c[4].startswith("ro,") for c in system.ran("mount"))
    # Running it again mounts nothing twice.
    assert ldm_run(system, root, capsys, "mount")[0] == 0
    assert len(system.ran("mount")) == 2


@pytest.mark.parametrize(
    "unsafe", [{"dirty": True}, {"hiber": b"hibr" + bytes(4092)}, {"journal": [restart_page(version=(2, 0))]}])
def test_ldm_rw_checks_every_volume_and_refuses_unsafe_ones(dynamic_disk, capsys, unsafe):
    system, root = dynamic_disk(**unsafe)
    code, out = ldm_run(system, root, capsys, "mount", "--rw")
    assert code == nc.EXIT_REFUSED
    good, bad = out["volumes"]
    assert (good["status"], good["mode"]) == ("mounted", "rw")
    assert bad["status"] == "refused" and bad["reasons"] and not bad["mountpoint"]
    assert [c[-1] for c in system.ran("mount")] == [str(root / "Games")]
    # Both checks ran before the first mount.
    names = [c[0] for c in system.commands]
    assert names.index("mount") > max(i for i, n in enumerate(names) if n == "blkid")


def test_ldm_skips_redundant_volumes_without_creating_them(dynamic_disk, capsys):
    system, root = dynamic_disk(kinds=("simple", "mirrored"))
    code, out = ldm_run(system, root, capsys, "mount")
    assert code == 0 and [v["status"] for v in out["volumes"]] == ["mounted", "skipped"]
    assert [c for c in system.ran("ldmtool") if c[1] == "create"] == [["ldmtool", "create", "volume", GROUP, "Volume1"]]
    assert system.ldmtool.created == {"Volume1"}


def test_ldm_dry_run_and_missing_device(dynamic_disk, capsys):
    system, root = dynamic_disk()
    code, out = ldm_run(system, root, capsys, "mount", "--dry-run")
    assert code == 0 and out["commands"] == [["ldmtool", "create", "all"]]
    assert not system.ldmtool.created and not system.ran("mount") and not root.exists()
    system.ldmtool.broken = {"Volume2"}
    code, out = ldm_run(system, root, capsys, "mount")
    assert code == nc.EXIT_ERROR and [v["status"] for v in out["volumes"]] == ["mounted", "error"]


def test_ldm_unmount(dynamic_disk, capsys):
    system, root = dynamic_disk()
    ldm_run(system, root, capsys, "mount")
    system.table.insert(0, ("/dev/sda2", "/home", ["rw"]))
    code, out = ldm_run(system, root, capsys, "unmount", "--dry-run")
    assert code == 0 and not system.ran("umount") and out["commands"][-1] == ["ldmtool", "remove", "all"]

    system.busy = {str(root / "Games")}
    code, _ = ldm_run(system, root, capsys, "unmount")
    assert code == nc.EXIT_ERROR and ["ldmtool", "remove", "all"] not in system.commands

    system.busy = set()
    code, _ = ldm_run(system, root, capsys, "unmount")
    assert code == 0 and system.commands[-1] == ["ldmtool", "remove", "all"]
    assert not system.ldmtool.created and list(root.iterdir()) == []
    assert [row[1] for row in system.table] == ["/home"]
    assert all(len(c) == 2 for c in system.ran("umount"))  # never lazy or forced


def test_ldm_hostile_labels_stay_inside_the_mount_root(dynamic_disk, capsys):
    system, root = dynamic_disk(labels=("../../../etc", "../../../etc"))
    code, out = ldm_run(system, root, capsys, "mount")
    points = [pathlib.Path(v["mountpoint"]) for v in out["volumes"]]
    assert code == 0 and len(set(points)) == 2 and all(p.parent == root for p in points)


@pytest.mark.parametrize(
    "label, expected",
    [
        ("My Games", "My Games"), ("Büro 映画", "Büro 映画"), ("a/b\\c\nd", "a_b_c_d"), ("..", ""), (" . ", ""),
        ("/", ""), ("", ""), (".hidden", "hidden"), ("x\0y", "x_y"), ("é" * 200, "é" * 50),
    ],
)
def test_safe_name(label, expected):
    assert ldm.safe_name(label) == expected


def test_folder_name_fallbacks_and_collisions():
    used = set()
    make = lambda label, letter: ldm.folder_name(ldm.Volume("Volume1", GROUP, letter=letter, label=label), used)  # noqa: E731
    assert [make("Data", "B"), make("data", "E"), make("Data", "E"), make("Data", "")] == [
        "Data", "data (E)", "Data 2", "Data 3"]
    assert [make("", "B"), make("", "")] == ["Drive B", "Volume1"]


def test_ldmtool_output_is_validated(dynamic_disk, capsys):
    assert ldm.parse_ldmtool_json('Unable to scan\n[\n  "x"\n]\n') == ["x"]
    with pytest.raises(ldm.LdmError):
        ldm.parse_ldmtool_json("no json here")
    assert ldm.device_path("ldm_vol_PC_Volume1") == "/dev/mapper/ldm_vol_PC_Volume1"
    for bad in ("/dev/sda", "../sda", "/dev/mapper/ldm_vol_x/../../sda"):
        with pytest.raises(ldm.LdmError):
            ldm.device_path(bad)
    system, root = dynamic_disk()
    system.root = False
    assert ldm_run(system, root, capsys, "list")[0] == nc.EXIT_ERROR
    assert not system.commands
    system = FakeSystem()  # no ldmtool installed
    code, out = ldm_run(system, root, capsys, "list")
    assert code == nc.EXIT_ERROR and "libldm" in out["warnings"][0]


# --------------------------------------------------------------------------- shipped files


def test_udisks_opens_ntfs_read_only_by_default():
    conf = configparser.ConfigParser(delimiters=("=",), interpolation=None)
    conf.read(ROOT / "os/files/etc/udisks2/mount_options.conf", encoding="utf-8")
    defaults = conf["defaults"]
    drivers = defaults["ntfs_drivers"].split(",")
    assert drivers[0] == "ntfs"  # ntfs-3g, which does its own hibernation check
    for driver in drivers:  # the fallback driver must be just as careful
        options = defaults[f"ntfs:{driver}_defaults"].split(",")
        assert options[0] == "ro" and "rw" not in options
        assert "uid=$UID" in options and "gid=$GID" in options
    # Setting an _allow list would replace udisks' built-in one and break mounting.
    assert not [key for key in defaults if key.endswith("_allow")]


def test_scripts_are_lf_and_never_repair_volumes():
    names = ["conj_ntfs_check.py", "conj_ldm_mount.py", "conj-ntfs-check.sh", "conj-ldm-mount.sh"]
    for name in names:
        assert b"\r" not in (ROOT / "scripts/dual-boot" / name).read_bytes(), name
    for rw in (False, True):
        options = nc.mount_command("/dev/x", "/mnt", rw, (0, 0))[4].split(",")
        assert not {"remove_hiberfile", "recover", "force"} & set(options)


# --------------------------------------------------------------------------- S7: bootc guard

BOOTC = {"status": {
    "booted": {"image": {"version": "45.2", "imageDigest": "sha256:b"}},
    "rollback": {"image": {"version": "45.1", "imageDigest": "sha256:a"}},
    "staged": None, "rollbackQueued": False}}
RPM_OSTREE = {"deployments": [
    {"version": "45.2", "booted": True, "staged": False}, {"version": "45.1", "booted": False, "staged": False}]}


@pytest.fixture
def bootc(tmp_path, monkeypatch):
    """A bootc system without snapper. Returns (api, commands, answers)."""
    marker = tmp_path / "ostree-booted"
    marker.touch()
    commands, answers = [], {"bootc status": json.dumps(BOOTC)}

    def run(args, **_):
        commands.append(list(args))
        if args[0] in ("snapper", "pacman"):
            raise FileNotFoundError(args[0])
        key = " ".join(args[:2])
        failed = key in ("bootc status", "rpm-ostree status") and key not in answers
        out = answers.get(key, "btrfs" if args[0] == "stat" else "")
        return subprocess.CompletedProcess(args, int(failed), out, "")

    monkeypatch.setattr(engine, "OSTREE_BOOTED", marker)
    monkeypatch.setattr(engine, "_run_cmd", run)
    yield engine.ConjunctionAPI(), commands, answers
    assert not [c for c in commands if c[0] == "snapper"]


def test_bootc_marker(tmp_path, monkeypatch):
    monkeypatch.setattr(engine, "OSTREE_BOOTED", tmp_path / "missing")
    assert engine.is_bootc_system() is False
    (tmp_path / "missing").touch()
    assert engine.is_bootc_system() is True


@pytest.mark.parametrize("source", ["bootc status", "rpm-ostree status"])
def test_bootc_status_reports_deployments(bootc, source):
    api, _, answers = bootc
    answers.clear()
    answers[source] = json.dumps(BOOTC if source.startswith("bootc") else RPM_OSTREE)
    assert api.get_status()["snapshot_count"] == 2
    preview = api.get_rollback_preview("system", "42")
    assert (preview["Current version"], preview["Previous version"]) == ("45.2", "45.1")
    assert "bootc rollback" in preview["Target"]


def test_bootc_update_explains_instead_of_calling_snapper(bootc):
    api, _, _ = bootc
    lines = []
    report = api.update(log_cb=lambda message, step: lines.append(message))
    assert "45.2" in report["steps"]["snapshot"] and "bootc rollback" in report["steps"]["snapshot"]
    assert "Warning" not in lines[0]


def test_bootc_doctor_reports_rollback(bootc):
    api, _, _ = bootc
    (result,) = [c for c in api.doctor()["Btrfs"] if c["name"] == "System Rollback"]
    assert result["status"] == "OK" and "45.1" in result["message"]


def test_bootc_rollback_runs_once(bootc):
    api, commands, answers = bootc
    assert api.rollback("system", "42", dry_run=True) is True
    assert ["bootc", "rollback"] not in commands
    assert api.rollback("system", "42") is True
    assert commands.count(["bootc", "rollback"]) == 1
    # Already queued: running it again would undo it.
    queued = {"status": {**BOOTC["status"], "rollbackQueued": True}}
    answers["bootc status"] = json.dumps(queued)
    assert api.rollback("system", "42") is True
    assert commands.count(["bootc", "rollback"]) == 1


def test_bootc_queued_rollback_seen_through_rpm_ostree(bootc):
    _, _, answers = bootc
    answers.clear()
    answers["rpm-ostree status"] = json.dumps({"deployments": RPM_OSTREE["deployments"][::-1]})
    found = engine._bootc_deployments()
    assert found["rollback_queued"] is True and found["rollback"] == "45.1" and found["booted"] == "45.2"


def test_bootc_without_readable_status_stays_calm(bootc):
    api, commands, answers = bootc
    answers.clear()
    assert api.get_status()["snapshot_count"] == 0
    assert api.get_rollback_preview("system", "1") is None
    assert api.rollback("system", "1") is False
    assert ["bootc", "rollback"] not in commands


def test_snapper_still_used_without_bootc(tmp_path, monkeypatch):
    monkeypatch.setattr(engine, "OSTREE_BOOTED", tmp_path / "missing")
    api = engine.ConjunctionAPI()  # conftest answers for snapper
    assert api.get_status()["snapshot_count"] == 3
    assert api.update()["steps"]["snapshot"] == "Created snapshot 42"
    assert api.get_rollback_preview("system", "1")["Target"] == "System Snapper Snapshot"
    assert api.rollback("system", "1") is True
