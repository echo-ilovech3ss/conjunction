"""`conj-dualboot boot-order --save` and the guarded partition installer (S9).

The installer tests run the real script, start to finish, in a throwaway user + mount
namespace (through WSL on Windows) where every command that could touch a disk or the
firmware is a stub that records how it was called.
"""

from __future__ import annotations

import json
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys

import pytest

from test_partition_guard import make_shreyas_lsblk

ROOT = pathlib.Path(__file__).resolve().parents[1]
DUAL_BOOT = ROOT / "scripts/dual-boot"
INSTALLER = DUAL_BOOT / "install-conjunction-partition.sh"
sys.path.insert(0, str(DUAL_BOOT))

import conj_dualboot as db  # noqa: E402

EFI = (
    "BootCurrent: 0003\n"
    "BootOrder: 0003,0000,0001\n"
    "Boot0000* Windows Boot Manager\tHD(1,GPT,11111111-1111-1111-1111-111111111111,0x800,0x32000)"
    "/\\EFI\\Microsoft\\Boot\\bootmgfw.efi\n"
    "Boot0001* UEFI USB\tPciRoot(0x0)/Pci(0x14,0x0)/USB(3,0)\n"
    "Boot0003* Fedora\tHD(2,GPT,aaaaaaaa-0000-0000-0000-000000000002,0x1000,0x200000)/\\EFI\\fedora\\shimx64.efi\n"
)

# --------------------------------------------------------------------------- boot-order --save


class Firmware:
    """Fake NVRAM behind the real CLI. `broken`: efibootmgr fails; `deaf`: it lies."""

    def __init__(self):
        self.text, self.writes, self.broken, self.deaf, self.on_write = EFI, [], False, False, None

    def run(self, cmd, check=True):
        assert cmd[:3] == ["efibootmgr", "-q", "-o"], cmd
        self.writes.append(cmd[3])
        if self.on_write:
            self.on_write()
        if self.broken:
            raise db.DualBootError("efibootmgr failed (5): Input/output error")
        if not self.deaf:
            self.text = re.sub(r"BootOrder: .*", f"BootOrder: {cmd[3]}", self.text)
        return ""


@pytest.fixture
def firmware(monkeypatch):
    fw = Firmware()
    monkeypatch.setattr(db, "read_efi_state", lambda: db.parse_efibootmgr(fw.text))
    monkeypatch.setattr(db, "_require_root", lambda: None)
    monkeypatch.setattr(db, "_run", fw.run)
    return fw


@pytest.fixture
def folder(tmp_path):
    """conftest.py keeps a .conjunction in tmp_path; the tests below list a clean folder."""
    path = tmp_path / "work"
    path.mkdir()
    return path


def save(config, os_name="windows"):
    return db.main(["boot-order", "--default", os_name, "--apply", "--save", "--config", str(config)])


CONFIG = "# my notes: DEFAULT_OS=nothing\n\nRTC_MODE=utc\nDEFAULT_OS=conjunction\n; caf\u00e9\nENFORCE_BOOT_ORDER=no\n"


def test_save_updates_firmware_and_config_in_one_command(firmware, folder):
    config = folder / "dual-boot.conf"
    config.write_bytes(CONFIG.encode() + b"X=\xff\n")  # not even valid UTF-8
    assert save(config) == 0
    assert firmware.writes == ["0000,0003,0001"]
    expected = CONFIG.replace("DEFAULT_OS=conjunction", "DEFAULT_OS=windows").encode() + b"X=\xff\n"
    assert config.read_bytes() == expected
    assert os.listdir(folder) == ["dual-boot.conf"]


def test_save_creates_a_readable_file_and_folder(firmware, folder):
    config = folder / "etc/conjunction/dual-boot.conf"
    old_umask = os.umask(0o077)
    try:
        assert save(config) == 0
    finally:
        os.umask(old_umask)
    assert db.load_config([config])["DEFAULT_OS"] == "windows"
    if os.name == "posix":
        assert config.stat().st_mode & 0o777 == 0o644
        assert config.parent.stat().st_mode & 0o777 == config.parent.parent.stat().st_mode & 0o777 == 0o755


def test_save_still_writes_when_the_firmware_already_matches(firmware, folder):
    config = folder / "c.conf"
    assert save(config, "conjunction") == 0
    assert firmware.writes == []
    assert db.load_config([config])["DEFAULT_OS"] == "conjunction"


@pytest.mark.parametrize(
    "existing,expected",
    [
        ("RTC_MODE=utc", "RTC_MODE=utc\nDEFAULT_OS=windows\n"),  # no final newline
        (" DEFAULT_OS = 'x'\nA=1\nDEFAULT_OS=y\n", "DEFAULT_OS=windows\nA=1\n"),  # the last one used to win
        ("#DEFAULT_OS=conjunction\n", "#DEFAULT_OS=conjunction\nDEFAULT_OS=windows\n"),
    ],
)
def test_render_default_os(existing, expected):
    assert db.render_default_os(existing, "windows") == expected


@pytest.mark.parametrize("failure", ["broken", "deaf"])
def test_failed_firmware_write_leaves_the_config_alone(firmware, folder, capsys, failure):
    setattr(firmware, failure, True)
    config = folder / "dual-boot.conf"
    config.write_text(CONFIG, encoding="utf-8")
    before = config.read_bytes()
    assert save(config) == 1
    assert config.read_bytes() == before
    assert os.listdir(folder) == ["dual-boot.conf"]
    assert "conj-dualboot:" in capsys.readouterr().err


def test_unwritable_config_fails_before_the_firmware_is_touched(firmware, folder):
    (folder / "file").write_text("")
    assert save(folder / "file" / "dual-boot.conf") == 1
    assert firmware.writes == []


def test_config_is_replaced_in_one_step_after_the_firmware(firmware, folder, monkeypatch, capsys):
    config = folder / "dual-boot.conf"
    config.write_text(CONFIG, encoding="utf-8")
    seen = []
    firmware.on_write = lambda: seen.append(config.read_text(encoding="utf-8"))
    monkeypatch.setattr(db.os, "replace", lambda *a: (_ for _ in ()).throw(OSError("disk went away")))
    assert save(config) == 1
    assert seen == [CONFIG] and config.read_text(encoding="utf-8") == CONFIG
    assert os.listdir(folder) == ["dual-boot.conf"]
    assert "the saved default is unchanged" in capsys.readouterr().err


def test_save_refuses_a_default_that_cannot_start(firmware, folder):
    firmware.text = "\n".join(line for line in EFI.splitlines() if "fedora" not in line)
    assert save(folder / "c.conf", "conjunction") == 1
    assert firmware.writes == [] and os.listdir(folder) == []


@pytest.mark.parametrize(
    "args",
    [
        ["--default", "macos", "--apply", "--save"],
        ["--default", "windows", "--save"],
        ["--apply", "--save"],
        ["--default", "windows", "--apply", "--save", "--from-config"],
    ],
)
def test_save_needs_an_explicit_valid_choice(firmware, folder, args):
    with pytest.raises(SystemExit) as exc:
        db.main(["boot-order", *args, "--config", str(folder / "c.conf")])
    assert exc.value.code == 2
    assert firmware.writes == [] and os.listdir(folder) == []


def test_without_save_nothing_is_stored(firmware, folder):
    assert db.main(["boot-order", "--default", "windows", "--apply", "--config", str(folder / "c.conf")]) == 0
    assert os.listdir(folder) == []


# --------------------------------------------------------------------------- installer: source


def test_installer_source_keeps_its_invariants():
    raw = INSTALLER.read_bytes()
    assert b"\r" not in raw
    text = raw.decode()
    code = "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))
    assert "\nset -euo pipefail\n" in text
    assert re.findall(r"\bmkfs\.\w+|\bwipefs\b|\bsgdisk\b|\bparted\b|\bldmtool\b|\bdd (?=if=|of=)", text[text.index("\nEOF\n") :]) == [
        "mkfs.ext4", "mkfs.ext4"]  # the tool check and the one format
    assert 'mkfs.ext4 -q -F -U "${ROOT_UUID}" -L conjunction "${GUARD_ROOT_PART}"' in code
    assert not re.search(r"sfdisk (?!-d\b)\S+ \"|efibootmgr[^\n]*(?:\s-B\b|--delete-bootnum|\s-b\b)", code)
    # The guard always decides before anything is written.
    assert code.index('python3 "${GUARD_PY}"') < code.index("mkfs.ext4 -q")


def test_personal_defaults_live_only_in_the_profile():
    text = INSTALLER.read_text(encoding="utf-8")
    profile = text[text.index("apply_profile() {") : text.index("\n}\n", text.index("apply_profile() {"))]
    usage = text[text.index("usage() {") : text.index("\nEOF\n")]
    rest = text.replace(profile, "").replace(usage, "")
    assert "USERNAME:-shreyas" in profile and "Asia/Kolkata" in profile
    assert "shreyas" not in rest.replace("shreyas-pc", "") and "Asia/Kolkata" not in rest


# --------------------------------------------------------------------------- installer: rehearsal

STUB = r"""#!/bin/bash
name="${0##*/}"
{ printf 'CALL %s' "$name"; printf ' %q' "$@"; echo; tr '\0' ' ' <"/proc/$PPID/cmdline" | sed 's/^/PARENT /'; echo; } >>"$W/log"
root=/mnt/conjunction-install
case "$name" in
    lsblk) if [ "$1" = -J ]; then cat "$W/lsblk.json"; else printf '/dev/nvme0n1 disk\n/dev/sda disk\n'; fi ;;
    sfdisk) echo "table of $2" ;;
    efibootmgr) case "$*" in
        -v) cat "$W/efi" ;;
        "-q -o "*) sed -i "s/^BootOrder: .*/BootOrder: $3/" "$W/efi" ;;
        *) exit 9 ;; esac ;;
    bootc) mkdir -p $root/ostree/deploy/default/{var,deploy/abc.0/etc} ;;
    chroot) if [ "${2##*/}" = chpasswd ]; then sed 's/^/CHPASSWD /' >>"$W/log"; fi ;;
    mountpoint) exit 1 ;;
esac
"""
STUBBED = ("lsblk sfdisk efibootmgr bootc skopeo podman chroot mkfs.ext4 mount umount mountpoint "
           "udevadm blkid sync timedatectl systemctl reboot").split()
WRITERS = {"bootc", "skopeo", "podman", "chroot", "mkfs.ext4", "mount", "umount", "systemctl", "reboot"}


def linux_bash():
    if sys.platform.startswith("linux"):
        return ["bash", "-s"]
    return ["wsl", "-e", "bash", "-s"] if shutil.which("wsl") else None


def run_linux(script: str) -> subprocess.CompletedProcess:
    command = linux_bash()
    if command is None:
        pytest.skip("needs Linux or WSL")
    return subprocess.run(command, input=script.encode(), capture_output=True, timeout=120)


def linux_path(path: pathlib.Path) -> str:
    if sys.platform.startswith("linux"):
        return str(path)
    return f"/mnt/{path.drive[0].lower()}{path.as_posix()[2:]}"


@pytest.fixture(scope="session")
def namespaces():
    probe = "unshare -rm bash -c 'mount -t tmpfs t /mnt && mount -t tmpfs t /sys/firmware' && echo ok"
    if b"ok" not in run_linux(probe).stdout:
        pytest.skip("needs unprivileged user namespaces")


class Rehearsal:
    def __init__(self, res):
        self.code = res.returncode
        self.output, _, rest = res.stdout.decode().partition("\n=LOG=\n")
        self.log, _, rest = rest.partition("\n=EFI=\n")
        self.efi, _, self.config = rest.partition("\n=CONFIG=\n")
        self.output += res.stderr.decode()
        self.calls = [shlex.split(line[5:]) for line in self.log.splitlines() if line.startswith("CALL ")]
        self.passwords = re.findall(r"^CHPASSWD (.*)$", self.log, re.M)

    def wrote_nothing(self):
        for name, *args in self.calls:
            assert name not in WRITERS, (name, args)
            assert name != "sfdisk" or args[0] == "-d"
            assert name != "efibootmgr" or args == ["-v"]
        return True


@pytest.fixture
def rehearse(namespaces):
    def run(*args, stdin="", lsblk=None):
        q = shlex.quote
        stubs = " ".join(STUBBED)
        script = f"""
W="$(mktemp -d)"; export W; trap 'rm -rf "$W"' EXIT; mkdir "$W/bin" "$W/tool"
cp {q(linux_path(DUAL_BOOT))}/{{install-conjunction-partition.sh,conj_partition_guard.py,conj_dualboot.py}} "$W/tool"
printf %s {q(STUB)} >"$W/bin/stub"; chmod +x "$W/bin/stub"
for s in {stubs}; do ln -s stub "$W/bin/$s"; done
printf %s {q(lsblk or make_shreyas_lsblk())} >"$W/lsblk.json"
printf %s {q(EFI)} >"$W/efi"; printf %s {q(stdin)} >"$W/stdin"; : >"$W/log"
cat >"$W/inner" <<'INNER'
mount -t tmpfs t /mnt && mount -t tmpfs t /sys/firmware && mkdir -p /sys/firmware/efi/efivars || exit 99
cd "$W"; export PATH="$W/bin:/usr/sbin:/usr/bin"
setsid -w bash "$W/tool/install-conjunction-partition.sh" {" ".join(map(q, args))} <"$W/stdin"
code=$?
cp /mnt/conjunction-install/ostree/deploy/default/deploy/abc.0/etc/conjunction/dual-boot.conf "$W/config" 2>/dev/null
exit $code
INNER
unshare -rm bash "$W/inner"; code=$?
echo; echo =LOG=; cat "$W/log"; echo; echo =EFI=; cat "$W/efi"; echo; echo =CONFIG=; cat "$W/config" 2>/dev/null
exit $code
"""
        result = Rehearsal(run_linux(script))
        assert result.code != 99, result.output
        return result

    return run


# Not a real password. Spaces, quotes and a colon must all survive.
SECRET, ROOT_SECRET = " S3cret:p$w'\"\\ ", "r00t-S3cret"
INSTALL = ("--profile", "shreyas-pc", "--yes", "--source-imgref", "docker://example.org/x:y")


def test_syntax_and_help():
    path = shlex.quote(linux_path(INSTALLER))
    res = run_linux(f"bash -n {path} && bash {path} --help")
    assert res.returncode == 0 and res.stderr == b""
    text = res.stdout.decode()
    for option in ("--profile", "shreyas-pc", "--user", "--target-part", "--esp-part", "--min-gib", "--max-gib",
                   "--password-stdin", "--dry-run", "--yes"):
        assert option in text
    assert not re.search(r"--(root-)?password <", text)


def test_dry_run_prints_the_plan_and_touches_nothing(rehearse):
    r = rehearse("--profile", "shreyas-pc", "--dry-run", "--image", "example.org/x:y", "--podman-root", "/mnt/store")
    assert r.code == 0, r.output
    plan = r.output[r.output.index("Planned actions") :]
    for text in ("format /dev/sda3 as ext4", "mount /dev/sda2", "install example.org/x:y", "create shreyas",
                 "windows first", "No disk bytes written"):
        assert text in plan
    assert r.wrote_nothing() and r.efi.strip() == EFI.strip()


def test_dry_run_documented_command_works_without_a_user(rehearse):
    r = rehearse("--auto", "--dry-run")
    assert r.code == 0 and "shreyas" not in r.output and "--user" in r.output
    assert rehearse("--auto", "--yes").code == 2


def test_dry_run_still_runs_the_guard(rehearse):
    nvme = rehearse("--target-part", "/dev/nvme0n1p3", "--esp-part", "/dev/nvme0n1p1", "--dry-run")
    ldm = rehearse("--target-part", "/dev/sda1", "--esp-part", "/dev/sda2", "--dry-run")
    size = rehearse("--profile", "shreyas-pc", "--min-gib", "513", "--dry-run")
    for r in (nvme, ldm, size):
        assert r.code == 2 and "SAFETY ABORT" in r.output and "Planned actions" not in r.output
        assert r.wrote_nothing()


def test_explicit_options_beat_the_profile_in_any_order(rehearse):
    r = rehearse("--user", "sam", "--min-gib", "100", "--target-part", "/dev/sda3", "--esp-part", "/dev/sda2",
                 "--profile", "shreyas-pc", "--dry-run")
    assert r.code == 0 and "create sam" in r.output


@pytest.mark.parametrize(
    "args",
    [
        ["--profile", "someone-else"],
        ["--auto", "--target-part", "/dev/sda3"],
        ["--target-part", "/dev/sda3"],
        ["--auto", "--min-gib", "five"],
        ["--auto", "--min-gib", "600", "--max-gib", "500"],
        ["--auto", "--user", "Bad:Name"],
        ["--auto", "--user", "root"],
        ["--auto", "--password=" + ROOT_SECRET],
    ],
)
def test_bad_options_are_refused_before_anything_runs(rehearse, args):
    r = rehearse(*args, "--dry-run")
    assert r.code == 2 and r.calls == []
    assert ROOT_SECRET not in r.output


def test_password_stdin_installs_without_showing_the_password(rehearse):
    r = rehearse(*INSTALL, "--password-stdin", stdin=f"{SECRET}\n{ROOT_SECRET}\n")
    assert r.code == 0, r.output
    assert r.passwords == [f"shreyas:{SECRET}", f"root:{ROOT_SECRET}"]
    seen = r.output + "\n".join(line for line in r.log.splitlines() if not line.startswith("CHPASSWD"))
    assert "S3cret" not in seen
    # Only the one partition was formatted, and Windows kept its entry and its place.
    assert [c[-1] for c in r.calls if c[0] == "mkfs.ext4"] == ["/dev/sda3"]
    assert "nvme" not in " ".join(" ".join(c) for c in r.calls if c[0] in WRITERS)
    assert "BootOrder: 0000,0003,0001" in r.efi and "Boot0000* Windows Boot Manager" in r.efi
    assert "DEFAULT_OS=windows" in r.config


def test_one_password_line_covers_root_too(rehearse):
    r = rehearse(*INSTALL, "--password-stdin", stdin="only-S3cret")  # no newline either
    assert r.code == 0 and r.passwords == ["shreyas:only-S3cret", "root:only-S3cret"]


def test_old_password_option_still_works_but_is_hidden(rehearse):
    # The USB installer (os/installer/replace/conjunction-replace) calls it this way.
    r = rehearse(*INSTALL, "--lock-root", "--password", SECRET)
    assert r.code == 0, r.output
    assert "deprecated" in r.output and r.passwords == [f"shreyas:{SECRET}"]
    assert "S3cret" not in r.output + "\n".join(x for x in r.log.splitlines() if not x.startswith("CHPASSWD"))


@pytest.mark.parametrize(
    "args,stdin,message",
    [
        (["--password-stdin"], "", "empty"),
        ([], "", "use --password-stdin"),
        (["--password-fd", "77"], "", "not open"),
    ],
)
def test_missing_password_stops_before_erasing(rehearse, args, stdin, message):
    r = rehearse(*INSTALL, *args, stdin=stdin)
    assert r.code != 0 and message in r.output and r.wrote_nothing()


def test_password_stdin_never_answers_the_format_question(rehearse):
    args = [a for a in INSTALL if a != "--yes"]
    r = rehearse(*args, "--password-stdin", stdin="S3cret\nS3cret\nFORMAT /dev/sda3\n")
    assert r.code == 1 and "--yes" in r.output and r.wrote_nothing()


@pytest.mark.parametrize("name", ["scripts/dual-boot/conj_dualboot.py", "scripts/dual-boot/install-conjunction-partition.sh",
                                  "conjunction-settings/qml/pages/StartupDiskPage.qml", "tests/test_installer_hardening.py",
                                  "tests/test_startup_disk_ui.py"])
def test_lf_line_endings(name):
    assert b"\r" not in (ROOT / name).read_bytes()
