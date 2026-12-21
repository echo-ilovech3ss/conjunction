from __future__ import annotations

import json
import pathlib
import sys

import pytest

sys.path.insert(
    0,
    str(
        pathlib.Path(__file__).resolve().parents[1]
        / "scripts"
        / "dual-boot"
    ),
)

import conj_partition_guard as guard  # noqa: E402

GIB = 1024**3
MIB = 1024**2


def make_shreyas_lsblk(
    *,
    hdd_name: str = "sda",
    nvme_name: str = "nvme0n1",
    usb_name: str = "sdb",
    mount_ldm: bool = False,
    root_fstype: str = "ext4",
    root_parttype: str = "0fc63daf-8483-4772-8e79-3d69d8477de4",
) -> str:
    """Build realistic lsblk -J -b fixture mirroring Shreyas's exact hardware."""
    ldm_children = []
    if mount_ldm:
        ldm_children.append(
            {
                "name": "ldm_vol_DESKTOP_NewVolume",
                "path": "/dev/mapper/ldm_vol_DESKTOP_NewVolume",
                "type": "dm",
                "size": 1283 * GIB,
                "fstype": "ntfs",
                "mountpoints": ["/run/media/liveuser/B"],
            }
        )

    data = {
        "blockdevices": [
            {
                "name": nvme_name,
                "path": f"/dev/{nvme_name}",
                "type": "disk",
                "size": int(931.5 * GIB),
                "pttype": "gpt",
                "model": "WD Blue SN5100 1TB",
                "tran": "nvme",
                "children": [
                    {
                        "name": f"{nvme_name}p1",
                        "path": f"/dev/{nvme_name}p1",
                        "type": "part",
                        "size": 100 * MIB,
                        "parttype": guard.GPT_EFI_SYSTEM,
                        "fstype": "vfat",
                        "pkname": nvme_name,
                        "mountpoints": [None],
                        "partuuid": "11111111-1111-1111-1111-111111111111",
                        "label": "SYSTEM",
                    },
                    {
                        "name": f"{nvme_name}p2",
                        "path": f"/dev/{nvme_name}p2",
                        "type": "part",
                        "size": 16 * MIB,
                        "parttype": guard.GPT_MS_RESERVED,
                        "fstype": None,
                        "pkname": nvme_name,
                        "mountpoints": [None],
                        "partuuid": "22222222-2222-2222-2222-222222222222",
                        "label": None,
                    },
                    {
                        "name": f"{nvme_name}p3",
                        "path": f"/dev/{nvme_name}p3",
                        "type": "part",
                        "size": int(930.5 * GIB),
                        "parttype": guard.GPT_MS_BASIC_DATA,
                        "fstype": "ntfs",
                        "pkname": nvme_name,
                        "mountpoints": [None],
                        "partuuid": "33333333-3333-3333-3333-333333333333",
                        "label": "Windows",
                    },
                    {
                        "name": f"{nvme_name}p4",
                        "path": f"/dev/{nvme_name}p4",
                        "type": "part",
                        "size": 900 * MIB,
                        "parttype": guard.GPT_WIN_RECOVERY,
                        "fstype": "ntfs",
                        "pkname": nvme_name,
                        "mountpoints": [None],
                        "partuuid": "44444444-4444-4444-4444-444444444444",
                        "label": "Recovery",
                    },
                ],
            },
            {
                "name": hdd_name,
                "path": f"/dev/{hdd_name}",
                "type": "disk",
                "size": int(3726 * GIB),
                "pttype": "gpt",
                "model": "ST4000DM004-2U9104",
                "tran": "sata",
                "children": [
                    {
                        "name": f"{hdd_name}1",
                        "path": f"/dev/{hdd_name}1",
                        "type": "part",
                        "size": 1 * MIB,
                        "parttype": guard.GPT_LDM_METADATA,
                        "fstype": None,
                        "pkname": hdd_name,
                        "mountpoints": [None],
                        "partuuid": "aaaaaaaa-0000-0000-0000-000000000001",
                        "label": None,
                    },
                    {
                        "name": f"{hdd_name}2",
                        "path": f"/dev/{hdd_name}2",
                        "type": "part",
                        "size": 1 * GIB,
                        "parttype": guard.GPT_EFI_SYSTEM,
                        "fstype": "vfat",
                        "pkname": hdd_name,
                        "mountpoints": [None],
                        "partuuid": "aaaaaaaa-0000-0000-0000-000000000002",
                        "label": "ESP",
                    },
                    {
                        "name": f"{hdd_name}3",
                        "path": f"/dev/{hdd_name}3",
                        "type": "part",
                        "size": 512 * GIB,
                        "parttype": root_parttype,
                        "fstype": root_fstype,
                        "pkname": hdd_name,
                        "mountpoints": [None],
                        "partuuid": "aaaaaaaa-0000-0000-0000-000000000003",
                        "label": "archlinux",
                    },
                    {
                        "name": f"{hdd_name}4",
                        "path": f"/dev/{hdd_name}4",
                        "type": "part",
                        "size": 3209 * GIB,
                        "parttype": guard.GPT_LDM_DATA,
                        "fstype": None,
                        "pkname": hdd_name,
                        "mountpoints": [None],
                        "partuuid": "aaaaaaaa-0000-0000-0000-000000000004",
                        "label": None,
                        "children": ldm_children,
                    },
                ],
            },
            {
                "name": usb_name,
                "path": f"/dev/{usb_name}",
                "type": "disk",
                "size": int(7.45 * GIB),
                "pttype": "gpt",
                "model": "USB 8GB Stick",
                "tran": "usb",
                "children": [
                    {
                        "name": f"{usb_name}1",
                        "path": f"/dev/{usb_name}1",
                        "type": "part",
                        "size": 6 * GIB,
                        "parttype": "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7",
                        "fstype": "iso9660",
                        "pkname": usb_name,
                        "mountpoints": ["/run/initramfs/live"],
                        "partuuid": "bbbbbbbb-0000-0000-0000-000000000001",
                        "label": "Fedora-Live",
                    }
                ],
            },
        ]
    }
    return json.dumps(data)


def test_auto_detect_picks_only_512g_and_1g_on_4tb_hdd() -> None:
    disks = guard.parse_lsblk_json(make_shreyas_lsblk(hdd_name="sdb"))
    disk, root_p, efi_p = guard.auto_detect_targets(disks)
    assert disk.path == "/dev/sdb"
    assert root_p.path == "/dev/sdb3"
    assert root_p.size_bytes == 512 * GIB
    assert efi_p.path == "/dev/sdb2"
    assert efi_p.size_bytes == 1 * GIB


@pytest.mark.parametrize(
    "root,efi",
    [
        ("/dev/sda", "/dev/sda2"),            # whole disk forbidden
        ("/dev/sda4", "/dev/sda2"),           # LDM Data B:/E: forbidden
        ("/dev/sda1", "/dev/sda2"),           # LDM Metadata forbidden
        ("/dev/sda2", "/dev/sda2"),           # root == efi forbidden
        ("/dev/nvme0n1p3", "/dev/nvme0n1p1"), # Windows 11 NVMe C: forbidden
        ("/dev/sda3", "/dev/nvme0n1p1"),      # mixed disks / 100MiB EFI forbidden
        ("/dev/sdb1", "/dev/sda2"),           # USB live stick forbidden
    ],
)
def test_refuses_wrong_disk_or_protected_partition(root: str, efi: str) -> None:
    disks = guard.parse_lsblk_json(make_shreyas_lsblk())
    with pytest.raises(guard.PartitionSafetyError):
        guard.validate_targets(disks, root, efi)


def test_refuses_if_target_root_is_ntfs_even_at_512g() -> None:
    disks = guard.parse_lsblk_json(make_shreyas_lsblk(root_fstype="ntfs"))
    with pytest.raises(guard.PartitionSafetyError, match="protected filesystem"):
        guard.validate_targets(disks, "/dev/sda3", "/dev/sda2")


def test_refuses_if_ldm_volume_is_mounted() -> None:
    disks = guard.parse_lsblk_json(make_shreyas_lsblk(mount_ldm=True))
    with pytest.raises(guard.PartitionSafetyError, match="active mount"):
        guard.auto_detect_targets(disks)


def test_refuses_if_100m_windows_efi_passed_explicitly() -> None:
    disks = guard.parse_lsblk_json(make_shreyas_lsblk())
    with pytest.raises(guard.PartitionSafetyError, match="must live on the same disk|outside allowed bounds"):
        guard.validate_targets(disks, "/dev/sda3", "/dev/nvme0n1p1")
