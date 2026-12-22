"""Tests for scripts/dual-boot/conj_dualboot.py (firmware boot order + RTC mode)."""

from __future__ import annotations

import pathlib
import sys

import pytest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "scripts" / "dual-boot"))

import conj_dualboot as db  # noqa: E402

WIN_ESP = "11111111-2222-3333-4444-555555555555"
HDD_ESP = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"

# efibootmgr >= 18 style (device path then the loader without File()).
EFI_NEW = (
    "BootCurrent: 0003\n"
    "Timeout: 1 seconds\n"
    "BootOrder: 0003,0000,0004,0001\n"
    f"Boot0000* Windows Boot Manager\tHD(1,GPT,{WIN_ESP},0x800,0x32000)/\\EFI\\Microsoft\\Boot\\bootmgfw.efi"
    "57494e444f5753000100000088000000\n"
    "Boot0001* UEFI: SanDisk USB\tPciRoot(0x0)/Pci(0x14,0x0)/USB(3,0)/HD(1,MBR,0x1234,0x800,0x1000)..BO\n"
    f"Boot0003* Fedora\tHD(2,GPT,{HDD_ESP},0x1000,0x200000)/\\EFI\\fedora\\shimx64.efi\n"
    f"Boot0004* Linux Boot Manager\tHD(2,GPT,{HDD_ESP},0x1000,0x200000)/\\EFI\\systemd\\systemd-bootx64.efi\n"
)

# efibootmgr 17 style with File(...).
EFI_OLD = (
    "BootCurrent: 0001\n"
    "BootOrder: 0002,0000,0001\n"
    f"Boot0000* Windows Boot Manager\tHD(1,GPT,{WIN_ESP},0x800,0x32000)/File(\\EFI\\Microsoft\\Boot\\bootmgfw.efi)WINDOWS.........\n"
    "Boot0001* UEFI USB\tPciRoot(0x0)/Pci(0x14,0x0)/USB(3,0)\n"
    f"Boot0002* Conjunction\tHD(2,GPT,{HDD_ESP},0x1000,0x200000)/File(\\EFI\\fedora\\shimx64.efi)\n"
)


def test_parse_new_format():
    st = db.parse_efibootmgr(EFI_NEW)
    assert st.boot_current == "0003"
    assert st.order == ["0003", "0000", "0004", "0001"]
    assert st.entries["0000"].loader.lower() == "\\efi\\microsoft\\boot\\bootmgfw.efi"
    assert st.entries["0003"].partuuid == HDD_ESP
    assert db.find_windows_entry(st) == "0000"
    assert db.find_conjunction_entry(st) == "0003"
    # The stale Arch systemd-boot entry must never be mistaken for Conjunction.
    assert db.find_conjunction_entry(st, HDD_ESP) == "0003"


def test_parse_old_format():
    st = db.parse_efibootmgr(EFI_OLD)
    assert db.find_windows_entry(st) == "0000"
    # BootCurrent is the USB stick (installer case): fall back to the loader match.
    assert db.find_conjunction_entry(st) == "0002"
    assert db.find_conjunction_entry(st, HDD_ESP.upper()) == "0002"
    assert db.find_conjunction_entry(st, WIN_ESP) is None


def test_label_alone_is_not_enough_when_loader_is_known():
    text = EFI_OLD.replace("bootmgfw.efi", "grubx64.efi")  # mislabeled entry
    st = db.parse_efibootmgr(text)
    assert db.find_windows_entry(st) is None


def test_plain_efibootmgr_without_paths_uses_label():
    st = db.parse_efibootmgr("BootOrder: 0001,0000\nBoot0000* Windows Boot Manager\nBoot0001* Fedora\n")
    assert db.find_windows_entry(st) == "0000"


def test_plan_windows_default_reorders_without_dropping():
    st = db.parse_efibootmgr(EFI_NEW)
    new = db.plan_boot_order(st, "windows", "0000", "0003")
    assert new == ["0000", "0003", "0004", "0001"]
    assert set(new) == set(st.order)


def test_plan_conjunction_default_and_noop():
    st = db.parse_efibootmgr(EFI_NEW)
    st.order = ["0004", "0000", "0001", "0003"]
    assert db.plan_boot_order(st, "conjunction", "0000", "0003") == ["0003", "0000", "0004", "0001"]
    st.order = ["0003", "0000", "0004", "0001"]
    assert db.plan_boot_order(st, "conjunction", "0000", "0003") is None


def test_plan_adds_entry_missing_from_bootorder_but_never_removes():
    st = db.parse_efibootmgr(EFI_NEW)
    st.order = ["0003", "0001"]  # firmware dropped Windows from BootOrder (entry still exists)
    assert db.plan_boot_order(st, "windows", "0000", "0003") == ["0000", "0003", "0001"]


def test_superset_guard():
    with pytest.raises(db.DualBootError):
        db.assert_order_superset(["0000", "0003"], ["0003"])
    with pytest.raises(db.DualBootError):
        db.assert_order_superset(["0000"], ["0000", "0000"])
    with pytest.raises(db.DualBootError):
        db.plan_boot_order(db.EfiState(), "macos", "0000", None)


def _lsblk(nvme_fstype="ntfs", with_esp=True):
    nvme_parts = [
        {"name": "nvme0n1p2", "path": "/dev/nvme0n1p2", "parttype": db.GPT_MS_BASIC_DATA.upper(), "fstype": nvme_fstype}
    ]
    if with_esp:
        nvme_parts.insert(0, {"name": "nvme0n1p1", "path": "/dev/nvme0n1p1", "parttype": db.GPT_EFI_SYSTEM, "fstype": "vfat"})
    return {
        "blockdevices": [
            {"name": "nvme0n1", "type": "disk", "children": nvme_parts},
            {"name": "sdb", "type": "disk", "children": [
                {"name": "sdb1", "path": "/dev/sdb1", "parttype": db.GPT_MS_BASIC_DATA, "fstype": "ntfs"}
            ]},
        ]
    }


def test_detect_windows_from_disks_and_firmware():
    assert db.detect_windows(_lsblk(), None)
    assert db.detect_windows(_lsblk("BitLocker"), None)
    # NTFS USB stick without an ESP is not a Windows install.
    assert db.detect_windows(_lsblk(with_esp=False), None) == []
    st = db.parse_efibootmgr(EFI_NEW)
    assert db.detect_windows(None, st) == ["firmware entry Boot0000 (Windows Boot Manager)"]


def test_rtc_decision_and_adjtime_rendering():
    assert db.decide_rtc_mode("auto", ["x"]) == "local"
    assert db.decide_rtc_mode("auto", []) == "utc"
    assert db.decide_rtc_mode("UTC", ["x"]) == "utc"
    with pytest.raises(db.DualBootError):
        db.decide_rtc_mode("gmt", [])
    assert db.render_adjtime(None, "local") == "0.0 0 0.0\n0\nLOCAL\n"
    kept = db.render_adjtime("0.013 1700000000 0.0\n1700000000\nUTC\n", "local")
    assert kept == "0.013 1700000000 0.0\n1700000000\nLOCAL\n"
    assert db.read_adjtime_mode(kept) == "local"
    assert db.read_adjtime_mode("") is None


def test_rtc_cli_writes_target_root(tmp_path, monkeypatch):
    lsblk = tmp_path / "lsblk.json"
    import json

    lsblk.write_text(json.dumps(_lsblk()), encoding="utf-8")
    monkeypatch.setattr(db, "read_efi_state", lambda: (_ for _ in ()).throw(db.DualBootError("no efi")))
    root = tmp_path / "deploy"
    assert db.main(["rtc", "--apply", "--root", str(root), "--lsblk-json", str(lsblk)]) == 0
    assert (root / "etc/adjtime").read_text(encoding="utf-8").splitlines()[2] == "LOCAL"
    # Explicit utc override wins over detection.
    (root / "etc/conjunction").mkdir(parents=True)
    (root / "etc/conjunction/dual-boot.conf").write_text("RTC_MODE=utc\n", encoding="utf-8")
    assert db.main(["rtc", "--apply", "--root", str(root), "--lsblk-json", str(lsblk)]) == 0
    assert (root / "etc/adjtime").read_text(encoding="utf-8").splitlines()[2] == "UTC"


def test_load_config_layering(tmp_path):
    a, b = tmp_path / "a.conf", tmp_path / "b.conf"
    a.write_text("DEFAULT_OS=windows\nRTC_MODE=auto\n", encoding="utf-8")
    b.write_text("# comment\nDEFAULT_OS='conjunction'\n", encoding="utf-8")
    cfg = db.load_config([a, b, tmp_path / "missing.conf"])
    assert cfg["DEFAULT_OS"] == "conjunction"
    assert cfg["RTC_MODE"] == "auto"
    assert cfg["ENFORCE_BOOT_ORDER"] == "yes"


def test_shipped_default_config_starts_conjunction():
    conf = pathlib.Path(__file__).resolve().parents[1] / "os/files/usr/share/conjunction/dual-boot.conf"
    cfg = db.load_config([conf])
    assert cfg["DEFAULT_OS"] == "conjunction"
    assert cfg["RTC_MODE"] == "auto"


def test_other_systems_of_any_kind_are_found():
    esp2 = "99999999-2222-3333-4444-555555555555"
    st = db.parse_efibootmgr(
        "BootCurrent: 0003\nBootOrder: 0003,0005,0000,0006,0007,0008,0009,000A,000B\n"
        f"Boot0000* Windows Boot Manager\tHD(1,GPT,{WIN_ESP},0x800,0x32000)/\\EFI\\Microsoft\\Boot\\bootmgfw.efi\n"
        f"Boot0003* Fedora\tHD(2,GPT,{HDD_ESP},0x1000,0x200000)/\\EFI\\fedora\\shimx64.efi\n"
        f"Boot0004* Fedora\tHD(2,GPT,{HDD_ESP},0x1000,0x200000)/\\EFI\\fedora\\grubx64.efi\n"
        f"Boot0005* ubuntu\tHD(1,GPT,{WIN_ESP},0x800,0x32000)/\\EFI\\ubuntu\\shimx64.efi\n"
        f"Boot0006* Pop!_OS 26.04\tHD(1,GPT,{esp2},0x800,0x32000)/\\EFI\\Pop_OS-1234\\vmlinuz.efi\n"
        f"Boot0007* UEFI OS\tHD(1,GPT,{esp2},0x800,0x32000)/\\EFI\\BOOT\\BOOTX64.EFI\n"
        "Boot0008* UEFI PXEv4\tPciRoot(0x0)/Pci(0x1,0x0)/MAC(525400123456,1)\n"
        f"Boot0009* OpenCore\tHD(1,GPT,{esp2},0x800,0x32000)/\\EFI\\OC\\OpenCore.efi\n"
        "Boot000A* debian\tHD(1,GPT,00000000-dead-dead-dead-000000000000,0x800,0x32000)/\\EFI\\debian\\shimx64.efi\n"
        f"Boot000B* Fedora\tHD(1,GPT,{esp2},0x800,0x32000)/\\EFI\\fedora\\shimx64.efi\n"
    )
    found = db.find_other_systems(st, db.find_conjunction_entry(st), [WIN_ESP, HDD_ESP, esp2])
    assert [(o["entry"], o["name"]) for o in found] == [
        ("0005", "Ubuntu or Linux Mint"),
        ("0000", "Windows"),
        ("0006", "Pop!_OS 26.04"),
        ("0009", "macOS (OpenCore)"),
        ("000B", "Fedora"),  # a real Fedora on another disk, not Conjunction itself
    ]


def test_reboot_to_refuses_anything_not_listed(monkeypatch, capsys):
    monkeypatch.setattr(db, "read_efi_state", lambda: db.parse_efibootmgr(EFI_NEW))
    monkeypatch.setattr(db, "read_partuuids", lambda: [WIN_ESP, HDD_ESP])
    assert db.main(["reboot-to", "0000", "--dry-run"]) == 0
    assert "Windows" in capsys.readouterr().out
    for entry in ("0001", "0003", "FFFF"):  # USB stick, Conjunction itself, unknown
        assert db.main(["reboot-to", entry, "--dry-run"]) == 1
