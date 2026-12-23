#!/usr/bin/env python3
"""Rehearse "Replace Linux, keep Windows" on a copy of a real PC's disk layout.

    test_replace.py ISO WORKDIR [IMAGE]    install (IMAGE: as if this PC needed that one), use it, update it, go back
    test_replace.py --menu ISO WORKDIR     only choose it in the USB stick's own menu, look at the disks, and stop

Disk 1 copies a 4 TB drive byte for byte in layout: Windows dynamic-disk database, a 1 GB startup
partition, a 512 GB Arch Linux, and 3.2 TB of Windows dynamic volumes. Disk 2 stands in for the Windows
drive. Both are thin layers over untouched originals, so afterwards the layers list every byte that was
written. Anything outside the Linux and startup partitions fails the test. Needs root (loop devices) and KVM.
"""
import json
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

import vm

OLDER = "ghcr.io/echo-ilovech3ss/conjunction:v45.1-beta.8"

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
S = 512
# start, size in sectors: copied from the PC this was written for
HDD_SIZE = 4000787030016
LDM_META, ESP, LINUX, LDM_DATA = (34, 2048), (8390656, 2097152), (10487808, 1073741824), (1084229632, 6729807503)
WIN_SIZE = 1000204886016
WIN_ESP, WIN_C = (2048, 204800), (239616, 1951225856)
PASSWORD = "tester123"


def run(*cmd, **kw):
    return subprocess.run([str(c) for c in cmd], check=True, text=True, **kw)


def out(*cmd):
    return subprocess.run([str(c) for c in cmd], check=True, text=True, capture_output=True).stdout


def make_disks(w):
    hdd, win = w / "hdd.raw", w / "win.raw"
    for path, size in ((hdd, HDD_SIZE), (win, WIN_SIZE)):
        with open(path, "wb") as f:
            f.truncate(size)
    run("sfdisk", "-q", hdd, input="label: gpt\nfirst-lba: 34\n" + "".join(
        f"start={a}, size={n}, type={t}\n" for (a, n), t in (
            (LDM_META, "5808C8AA-7E8F-42E0-85D2-E1E90434CFB3"), (ESP, "C12A7328-F81F-11D2-BA4B-00A0C93EC93B"),
            (LINUX, "0FC63DAF-8483-4772-8E79-3D69D8477DE4"), (LDM_DATA, "AF9B60A0-1431-4F62-BC68-3311714A69AD"))))
    run("sfdisk", "-q", win, input="label: gpt\n"
        f"start={WIN_ESP[0]}, size={WIN_ESP[1]}, type=C12A7328-F81F-11D2-BA4B-00A0C93EC93B\n"
        f"start={WIN_C[0]}, size={WIN_C[1]}, type=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7\n")
    # Recognisable content in the Windows dynamic volumes
    with open(hdd, "r+b") as f:
        for off in (LDM_META[0] * S, LDM_DATA[0] * S, (LDM_DATA[0] + LDM_DATA[1]) * S - 2**20):
            f.seek(off)
            f.write(b"PRIVHEAD do not touch me " * 41000 if off != LDM_META[0] * S else b"PRIVHEAD" * 100)

    mnt = w / "mnt"
    mnt.mkdir(exist_ok=True)
    loop = out("losetup", "-fP", "--show", hdd).strip()
    try:
        run("mkfs.vfat", "-F32", f"{loop}p2", stdout=subprocess.DEVNULL)
        run("mount", f"{loop}p2", mnt)
        for path in ("EFI/BOOT/BOOTX64.EFI", "EFI/systemd/systemd-bootx64.efi", "vmlinuz-linux", "initramfs-linux.img"):
            (mnt / path).parent.mkdir(parents=True, exist_ok=True)
            (mnt / path).write_bytes(b"old Arch loader" * 1000)
        (mnt / "loader/entries").mkdir(parents=True)
        (mnt / "loader/entries/arch.conf").write_text("title Arch Linux\nlinux /vmlinuz-linux\n")
        run("umount", mnt)
        run("mkfs.btrfs", "-q", "-f", f"{loop}p3")
        run("mount", f"{loop}p3", mnt)
        run("btrfs", "-q", "subvolume", "create", mnt / "@")
        (mnt / "@/etc").mkdir()
        (mnt / "@/etc/os-release").write_text('NAME="Arch Linux"\nPRETTY_NAME="Arch Linux"\nID=arch\n')
        run("umount", mnt)
    finally:
        run("losetup", "-d", loop)
    loop = out("losetup", "-fP", "--show", win).strip()
    try:
        run("mkfs.vfat", "-F32", f"{loop}p1", stdout=subprocess.DEVNULL)
        run("mount", f"{loop}p1", mnt)
        (mnt / "EFI/Microsoft/Boot").mkdir(parents=True)
        # A stand-in for Windows: says it started, waits, then opens Conjunction's loader if there is one.
        shutil.copy("/usr/share/efi-shell-x64/shellx64.efi", mnt / "EFI/Microsoft/Boot/bootmgfw.efi")
        script = ["@echo -off", "echo WINDOWS-STAND-IN-STARTED", "stall 8000000", "connect -r", "map -r"]
        for i in range(8):
            script += [f"if exist fs{i}:\\EFI\\fedora\\shimx64.efi then", f"  fs{i}:\\EFI\\fedora\\shimx64.efi", "endif"]
        text = "\r\n".join(script) + "\r\n"
        (mnt / "startup.nsh").write_bytes(text.encode())
        (mnt / "EFI/Microsoft/Boot/startup.nsh").write_bytes(text.encode())
        run("umount", mnt)
        run("mkfs.ntfs", "-q", "-Q", "-L", "Windows", f"{loop}p2")
    finally:
        run("losetup", "-d", loop)
    for name in ("hdd", "win"):
        run("qemu-img", "create", "-q", "-f", "qcow2", "-b", f"{name}.raw", "-F", "raw", w / f"{name}.qcow2")


def live_files(w, iso):
    """The installer's kernel and start files, with this checkout's version of the tool added on top."""
    run("xorriso", "-osirrox", "on", "-indev", iso, "-extract", "/images/pxeboot", w / "pxeboot", stderr=subprocess.DEVNULL)
    run("chmod", "-R", "u+w", w / "pxeboot")
    o = w / "overlay"
    lib, units = o / "conj/usr/share/anaconda/conjunction-replace", o / "conj/usr/lib/systemd/system"
    drop, hook = units / "conjunction-replace.service.d", o / "var/lib/dracut/hooks/pre-pivot/60-conj.sh"
    for d in (lib, drop, hook.parent):
        d.mkdir(parents=True)
    for f in ("scripts/dual-boot/install-conjunction-partition.sh", "scripts/dual-boot/conj_partition_guard.py",
              "scripts/dual-boot/conj_dualboot.py", "os/installer/replace/conjunction-replace", "os/installer/detect-source.sh"):
        shutil.copy(REPO / f, lib)
        (lib / Path(f).name).chmod(0o755)
    for f in ("conjunction-replace.target", "conjunction-replace.service"):
        shutil.copy(REPO / "os/installer/replace" / f, units)
    shutil.copy(w / "key.pub", lib)
    # The firmware menu of a PC with Windows and Arch
    (lib / "test-firmware.sh").write_text(
        "efibootmgr -q --create --disk /dev/sda --part 2 --loader '\\EFI\\systemd\\systemd-bootx64.efi' --label 'Linux Boot Manager'\n"
        "efibootmgr -q --create --disk /dev/nvme0n1 --part 1 --loader '\\EFI\\Microsoft\\Boot\\bootmgfw.efi' --label 'Windows Boot Manager'\n"
        "efibootmgr -v > /dev/ttyS0; lsblk -o NAME,SIZE,PARTTYPENAME,FSTYPE,MODEL > /dev/ttyS0\n")
    (drop / "test.conf").write_text(
        "[Service]\nExecStartPre=/usr/bin/bash /usr/share/anaconda/conjunction-replace/test-firmware.sh\n"
        "Environment=\"CONJ_REPLACE_ARGS=--ssh-key /usr/share/anaconda/conjunction-replace/key.pub "
        "--karg systemd.wants=sshd.service --karg console=tty0 --karg console=ttyS0\"\n")
    hook.write_text("#!/bin/sh\ncp -a /conj/. /sysroot/\n")
    hook.chmod(0o755)
    extra = subprocess.run("find . | cpio -o -H newc --quiet", shell=True, cwd=o, check=True, capture_output=True).stdout
    initrd = (w / "pxeboot/initrd.img").read_bytes()
    (w / "initrd").write_bytes(initrd + b"\0" * (-len(initrd) % 4) + extra)


class Machine:
    def __init__(self, w, name, *extra):
        self.w, self.name, self.qmp = w, name, str(w / f"{name}.qmp")
        self.serial = w / f"{name}.serial.log"
        self.shots = 0
        self.p = subprocess.Popen([
            "qemu-system-x86_64", "-name", name, "-machine", "q35,accel=kvm", "-cpu", "host", "-smp", "4", "-m", "8G",
            "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
            "-drive", f"if=pflash,format=raw,file={w}/vars.fd",
            "-drive", f"id=hdd,if=none,format=qcow2,file={w}/hdd.qcow2,cache=unsafe",
            "-device", "ide-hd,drive=hdd,bus=ide.0,model=ST4000DM004-2U9104",
            "-drive", f"id=win,if=none,format=qcow2,file={w}/win.qcow2,cache=unsafe",
            "-device", "nvme,drive=win,serial=win1",
            "-nic", "user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:2222-:22",
            "-device", "virtio-vga,xres=1280,yres=800", "-display", "none", "-device", "virtio-rng-pci",
            "-serial", f"file:{self.serial}", "-qmp", f"unix:{self.qmp},server,nowait", *map(str, extra)])
        time.sleep(3)

    def log(self):
        return self.serial.read_text(errors="replace") if self.serial.exists() else ""

    def wait(self, text, limit, count=1):
        end = time.time() + limit
        while time.time() < end:
            log = self.log()
            if log.count(text) >= count:
                return True
            if self.p.poll() is not None or "conjunction-replace: failed" in log or "conjunction-replace: stopped" in log:
                break
            time.sleep(2)
        self.shot("stuck")
        print(self.log()[-9000:])
        raise SystemExit(f"FAIL  waited for: {text}")

    def shot(self, label):
        self.shots += 1
        try:
            vm.qmp(self.qmp, {"execute": "screendump", "arguments": {
                "filename": f"{self.w}/shots/{self.name}-{self.shots:02d}-{label}.png", "format": "png"}})
        except (OSError, ValueError) as e:
            print("no screenshot:", e)

    def answer(self, text, label):
        vm.type_text(self.qmp, text)
        self.shot(label)
        vm.qmp(self.qmp, vm.send_keys(["ret"]))
        time.sleep(2)

    def ssh(self, cmd, limit=60):
        try:
            return subprocess.run(["ssh", "-i", self.w / "key", "-p", "2222", "-o", "StrictHostKeyChecking=no", "-o",
                                   "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR", "-o", "ConnectTimeout=5",
                                   "sam@127.0.0.1", cmd], text=True, capture_output=True, timeout=limit)
        except subprocess.TimeoutExpired:
            return subprocess.CompletedProcess(cmd, 124, "", "timed out")

    def wait_up(self, limit=300):
        end = time.time() + limit
        while time.time() < end:
            if self.ssh("true").returncode == 0:
                return
            time.sleep(4)
        self.shot("never-up")
        print(self.log()[-6000:])
        raise SystemExit("FAIL  the installed system starts")

    def stop(self):
        try:
            self.p.wait(90)
        except subprocess.TimeoutExpired:
            self.p.kill()


def written(path):
    """Byte ranges of the thin layer that hold new data."""
    return [(e["start"], e["start"] + e["length"]) for e in json.loads(out("qemu-img", "map", "--output=json", path))
            if e["depth"] == 0]


def read_screen(m, label):
    m.shot(label)
    png = f"{m.w}/shots/{m.name}-{m.shots:02d}-{label}.png"
    return subprocess.run(["tesseract", png, "-", "--psm", "6"], capture_output=True, text=True).stdout


def wait_screen(m, text, label, limit):
    end, seen = time.time() + limit, ""
    while time.time() < end:
        seen = read_screen(m, label)
        if text.lower() in seen.lower():
            return seen
        time.sleep(5)
    raise SystemExit(f"FAIL  never saw '{text}' on the screen. Last:\n{seen}")


def menu(iso, w):
    """Start the finished USB image the way a person does."""
    (w / "shots").mkdir(parents=True, exist_ok=True)
    shutil.copy("/usr/share/OVMF/OVMF_VARS_4M.fd", w / "vars.fd")
    make_disks(w)
    m = Machine(w, "menu", "-boot", "d", "-cdrom", iso, "-no-reboot")
    # The menu starts by itself after 10 s and reading the screen can take longer. Any key stops that.
    for _ in range(40):
        vm.qmp(m.qmp, vm.send_keys(["end"]))
        time.sleep(1)
    wait_screen(m, "Replace Linux", "usb-menu", 90)
    # Now on the last entry, "Having trouble?". Ours is the one above it.
    vm.qmp(m.qmp, vm.send_keys(["up"]))
    time.sleep(1)
    m.shot("usb-menu-chosen")
    vm.qmp(m.qmp, vm.send_keys(["ret"]))
    seen = wait_screen(m, "will be erased", "disks", 240)
    assert "Arch Linux" in seen and "Continue" in seen, seen
    m.answer("no", "answer-no")
    wait_screen(m, "Nothing was changed", "stopped", 30)
    vm.qmp(m.qmp, vm.send_keys(["ret"]))
    m.stop()
    changed = written(w / "hdd.qcow2") + written(w / "win.qcow2")
    if changed:
        raise SystemExit(f"FAIL  looking at the disks wrote to them: {changed[:20]}")
    print("PASS  the USB menu opens it, and stopping leaves both disks untouched")


def main():
    if sys.argv[1] == "--menu":
        return menu(Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve())
    iso, w = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    image = sys.argv[3] if len(sys.argv) > 3 else ""
    (w / "shots").mkdir(parents=True, exist_ok=True)
    shutil.copy("/usr/share/OVMF/OVMF_VARS_4M.fd", w / "vars.fd")
    run("ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", w / "key")
    make_disks(w)
    live_files(w, iso)
    results = []

    def check(label, ok, detail=""):
        results.append(bool(ok))
        line = ("PASS  " if ok else "FAIL  ") + label + ("" if ok else f"\n      {str(detail).strip()[-1500:]}")
        print(line, flush=True)
        with open(w / "checks.txt", "a") as f:
            f.write(line + "\n")

    def only_allowed(when):
        allowed = [(a * S, (a + n) * S) for a, n in (ESP, LINUX)]
        bad = [r for r in written(w / "hdd.qcow2") if not any(a <= r[0] and r[1] <= b for a, b in allowed)]
        check(f"{when}: nothing outside the Linux and startup partitions was written", not bad, bad[:20])
        win = written(w / "win.qcow2")
        check(f"{when}: nothing at all was written to the Windows drive", not win, win[:20])

    m = Machine(w, "install", "-cdrom", iso, "-no-reboot", "-kernel", w / "pxeboot/vmlinuz", "-initrd", w / "initrd", "-append",
                "inst.stage2=hd:LABEL=CONJUNCTION systemd.unit=conjunction-replace.target console=tty0 console=ttyS0"
                + (f" conj.image={image}" if image else ""))
    m.wait("conjunction-replace: disks shown", 240)
    time.sleep(2)
    m.answer("yes", "what-is-erased")
    time.sleep(8)
    m.answer("sam", "name")
    m.answer(PASSWORD, "password")
    m.answer(PASSWORD, "password-again")
    m.answer("Asia/Kolkata", "time-zone")
    m.wait("conjunction-replace: ready to erase", 60)
    time.sleep(1)
    m.answer("ERASE", "last-check")
    m.wait("conjunction-replace: installing", 30)
    time.sleep(60)
    m.shot("installing")
    m.wait("conjunction-replace: finished", 2700)
    time.sleep(2)
    m.shot("finished")
    vm.qmp(m.qmp, vm.send_keys(["ret"]))
    m.stop()
    only_allowed("after installing")

    m = Machine(w, "boot")
    m.wait("WINDOWS-STAND-IN-STARTED", 90)
    m.shot("windows-first")
    check("the PC still starts Windows by default", True)
    m.wait_up()
    time.sleep(25)
    m.shot("login")
    sudo = f"echo {PASSWORD} | sudo -S -p '' "
    info = m.ssh("cat /proc/cmdline; getenforce; id; timedatectl; findmnt -l; " + sudo +
                 "bash -c 'bootc status; efibootmgr -v; systemctl --failed --no-pager; ls /boot /boot/loader /boot/grub2; "
                 "grub2-editenv - list; journalctl -b -p warning --no-pager | tail -80; conj-dualboot status'")
    (w / "status.txt").write_text(info.stdout + info.stderr)
    check("SELinux protects the new system", "Enforcing" in info.stdout.splitlines(), info.stdout[:300])
    check("the account can manage the PC", "(wheel)" in info.stdout and m.ssh(sudo + "true").returncode == 0, info.stdout[:600])
    check("the time zone was kept", "Asia/Kolkata" in info.stdout)
    check("updates come from the Conjunction channel", "ghcr.io/echo-ilovech3ss/conjunction:stable" in info.stdout)
    vm.type_text(m.qmp, PASSWORD)
    vm.qmp(m.qmp, vm.send_keys(["ret"]))
    ok = False
    for _ in range(20):
        time.sleep(3)
        ok = m.ssh("pgrep -x conj-shelld").returncode == 0
        if ok:
            break
    time.sleep(20)
    m.shot("desktop")
    check("signing in opens the desktop", ok)
    r = m.ssh(sudo + "conj-dualboot reboot-windows")
    m.wait("WINDOWS-STAND-IN-STARTED", 120, 2)
    check("'Restart into Windows' works", True, r.stderr)
    m.wait_up()
    entry = json.loads(m.ssh("conj-dualboot status").stdout or "{}").get("conjunction_entry")
    check("the PC's startup menu has a Conjunction entry", entry)
    if not entry:
        return 1
    if entry:
        before = m.ssh("cat /proc/sys/kernel/random/boot_id").stdout
        m.ssh(sudo + f"bash -c 'efibootmgr -q --bootnext {entry}; systemctl reboot'")
        time.sleep(20)
        m.wait_up()
        time.sleep(5)
        check("choosing Conjunction in the startup menu opens it",
              m.ssh("cat /proc/sys/kernel/random/boot_id").stdout != before
              and m.log().count("WINDOWS-STAND-IN-STARTED") == 2)

    def restart_to_conjunction():
        boot = m.ssh("cat /proc/sys/kernel/random/boot_id").stdout
        m.ssh(sudo + f"bash -c 'efibootmgr -q --bootnext {entry}; systemctl reboot'")
        time.sleep(15)
        for _ in range(60):
            now = m.ssh("cat /proc/sys/kernel/random/boot_id")
            if now.returncode == 0 and now.stdout != boot:
                break
            time.sleep(4)
        time.sleep(10)

    def booted():
        r = m.ssh(sudo + "bootc status --json")
        try:
            return json.loads(r.stdout)["status"]["booted"]["image"]["imageDigest"]
        except (ValueError, KeyError, TypeError):
            return r.stdout + r.stderr

    mounts = m.ssh("ls -la /boot /boot/loader/entries; findmnt -l | grep boot; systemctl status boot.automount boot.mount --no-pager").stdout
    first = booted()
    r = m.ssh(sudo + f"bootc switch {OLDER}", 1500)
    check("another version downloads and installs", r.returncode == 0, r.stdout + r.stderr)
    restart_to_conjunction()
    second = booted()
    check("the other version starts", second.startswith("sha256:") and second != first, second)
    check("the desktop's update tool still understands the system", m.ssh("conj-update status --json | python3 -m json.tool").returncode == 0)
    r = m.ssh(sudo + "bootc rollback", 120)
    restart_to_conjunction()
    check("going back to the previous version works", booted() == first, r.stdout + r.stderr + booted())
    more = m.ssh(sudo + "bash -c 'ls -la /boot /boot/loader/entries; findmnt -l; df -h; journalctl -b -p err --no-pager'")
    (w / "after-update.txt").write_text(mounts + "\n=====\n" + more.stdout + more.stderr)
    m.ssh(sudo + "systemctl poweroff")
    m.stop()
    only_allowed("after using it")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
