"""The installer must pick a bootable OS image for the PC and never touch disks."""
import shutil
import subprocess
from pathlib import Path

import pytest

INSTALLER = Path(__file__).resolve().parent.parent / "os" / "installer"
pytestmark = pytest.mark.skipif(
    shutil.which("bash") is None or not Path("/proc/cmdline").exists(), reason="needs Linux"
)


def detect(tmp_path, vendor, device, secure_boot=None, cmdline="quiet", bundled=False):
    dev = tmp_path / "sys/bus/pci/devices/0000:01:00.0"
    dev.mkdir(parents=True)
    (dev / "class").write_text("0x030000\n")
    (dev / "vendor").write_text(vendor + "\n")
    (dev / "device").write_text(device + "\n")
    if secure_boot is not None:
        efi = tmp_path / "sys/firmware/efi/efivars"
        efi.mkdir(parents=True)
        (efi / "SecureBoot-8be4df61").write_bytes(bytes([6, 0, 0, 0, int(secure_boot)]))
    (tmp_path / "cmdline").write_text(cmdline + "\n")
    bundle = tmp_path / "bundle"
    if bundled:
        bundle.mkdir()
        (bundle / "index.json").write_text("{}")
    out = tmp_path / "out.ks"
    subprocess.run(
        ["bash", str(INSTALLER / "detect-source.sh"), str(out)],
        check=True,
        env={
            "PATH": "/usr/bin:/bin",
            "CONJ_SYSFS": str(tmp_path / "sys"),
            "CONJ_CMDLINE": str(tmp_path / "cmdline"),
            "CONJ_BUNDLE": str(bundle),
            "CONJ_ENV": "/nonexistent",
        },
    )
    return out.read_text()


@pytest.mark.parametrize(
    "vendor,device,secure_boot,tag",
    [
        ("0x10de", "0x2d04", None, "stable-nvidia"),  # RTX 50 series, legacy BIOS
        ("0x10de", "0x2d04", False, "stable-nvidia"),
        ("0x10de", "0x2d04", True, "stable"),  # unsigned module cannot load
        ("0x10de", "0x1c03", None, "stable"),  # GTX 1060: no open module
        ("0x1002", "0x73bf", None, "stable"),  # AMD
        ("0x8086", "0x46a6", None, "stable"),  # Intel
    ],
)
def test_image_matches_hardware(tmp_path, vendor, device, secure_boot, tag):
    ks = detect(tmp_path, vendor, device, secure_boot)
    assert f"conjunction:{tag} --transport=registry" in ks
    assert "xconfig --startxonboot\n" in ks


def test_boot_option_overrides_image(tmp_path):
    assert "--url=example.org/x:y " in detect(tmp_path, "0x10de", "0x2d04", cmdline="a conj.image=example.org/x:y")


def test_bundled_image_follows_registry_for_updates(tmp_path):
    ks = detect(tmp_path, "0x8086", "0x46a6", bundled=True)
    assert "--transport=oci" in ks
    assert "xconfig --startxonboot\n" in ks
    assert "bootc switch --mutate-in-place --transport registry ghcr.io/echo-ilovech3ss/conjunction:stable\n" in ks


def test_presets_never_choose_a_disk():
    lines = (INSTALLER / "interactive-defaults.ks").read_text().splitlines()
    commands = {line.split()[0] for line in lines if line.strip() and not line.startswith("#")}
    assert not commands & {"clearpart", "autopart", "part", "zerombr", "ignoredisk", "bootloader", "reqpart"}
