#!/usr/bin/env python3
"""Install Conjunction through the wizard like a person, then sign in.

    walk_wizard.py ISO WORKDIR IMAGE_REF

Reads the screen with OCR and uses only the mouse and keyboard. Needs qemu, KVM,
OVMF, xorriso and tesseract. Meant for CI, not a personal PC.
"""
import csv
import io
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

import vm

W, H = 1280, 800
OVMF = Path("/usr/share/OVMF")
TOP = 70
MAIN_COLOUR = (0xb1, 0x4e, 0x30)  # --cj-terra in the installer theme
PASSWORD = "sunny-harbor-42"


class Screen:
    def __init__(self, sock, shots):
        self.sock, self.shots, self.n, self.words = str(sock), shots, 0, []

    def look(self, name="look"):
        png = self.shots / f"{self.n:02d}-{name}.png"
        self.n += 1
        vm.qmp(self.sock, {"execute": "screendump", "arguments": {"filename": str(png), "format": "png"}})
        big = png.with_suffix(".big.png")
        # The dark bar at the top confuses the text recognition of everything below it, so leave it out.
        subprocess.run(["convert", png, "-crop", f"{W}x{H - TOP}+0+{TOP}", "+repage", "-resize", "200%", big], check=True)
        tsv = subprocess.run(["tesseract", big, "-", "--psm", "11", "tsv"],
                             capture_output=True, text=True, check=True).stdout
        big.unlink()
        self.words = []
        for r in csv.DictReader(io.StringIO(tsv), delimiter="\t", quoting=csv.QUOTE_NONE):
            if (r["text"] or "").strip():
                x, y, w, h = (int(r[k]) // 2 for k in ("left", "top", "width", "height"))
                self.words.append((r["text"].strip(), x, y + TOP, w, h))
        return self

    def text(self):
        return " ".join(w[0] for w in self.words)

    def find(self, phrase, right_of=0):
        """Centre of the last place the phrase appears, or None."""
        want = phrase.lower().split()
        hit = None
        for i in range(len(self.words) - len(want) + 1):
            part = self.words[i:i + len(want)]
            if part[0][1] < right_of or any(abs(p[2] - part[0][2]) > 12 for p in part):
                continue
            if [re.sub(r"[^\w]", "", p[0].lower()) for p in part] == want:
                x0, x1 = part[0][1], part[-1][1] + part[-1][3]
                hit = ((x0 + x1) // 2, part[0][2] + part[0][4] // 2)
        return hit

    def main_button(self):
        """Centre of the lowest button in the theme's main colour. OCR often misses
        light text inside a rounded button, so this looks for the colour."""
        png = sorted(self.shots.glob("*.png"))[-1]
        raw = subprocess.run(["convert", png, "-depth", "8", "rgb:-"], capture_output=True, check=True).stdout
        for y in range(H - 1, 0, -1):
            run = 0
            for x in range(W):
                i = (y * W + x) * 3
                near = all(abs(raw[i + c] - MAIN_COLOUR[c]) < 6 for c in range(3))
                run = run + 1 if near else 0
                if run >= 50:
                    end = x
                    while end + 1 < W and abs(raw[(y * W + end + 1) * 3] - MAIN_COLOUR[0]) < 6:
                        end += 1
                    return ((x - run + 1 + end) // 2, y - 16)
        return None

    def on_desktop(self):
        """The first-run window is open. A black screen or the login screen is not the desktop."""
        return bool(self.find("Get started") or self.find("Set up later"))

    def press_main(self):
        at = self.main_button()
        if at:
            print(f"main button at {at}", flush=True)
            vm.click(self.sock, *at, W, H)
            time.sleep(0.5)
            vm.move(self.sock, 4, H - 4, W, H)  # a button under the pointer changes colour
        return bool(at)

    def click(self, phrase, right_of=0):
        at = self.find(phrase, right_of)
        if at:
            print(f"click {phrase!r} at {at}", flush=True)
            vm.click(self.sock, *at, W, H)
        return bool(at)

    def keys(self, *chords):
        for c in chords:
            vm.qmp(self.sock, vm.send_keys(c.split("-")))
            time.sleep(0.3)

    def wait(self, phrases, timeout, name, every=5):
        end = time.time() + timeout
        while time.time() < end:
            self.look(name)
            for p in phrases:
                if self.find(p):
                    return p
            time.sleep(every)
        raise SystemExit(f"Never saw any of {phrases}. Last screen: {self.text()}")


def start(work, name, *extra, disk=None):
    sock = work / f"{name}.qmp"
    sock.unlink(missing_ok=True)
    proc = subprocess.Popen([
        "qemu-system-x86_64", "-machine", "q35,accel=kvm", "-cpu", "host", "-smp", "4", "-m", "8G",
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF}/OVMF_CODE_4M.fd",
        "-drive", f"if=pflash,format=raw,file={work}/vars.fd",
        "-drive", f"file={disk or work / 'disk.qcow2'},if=virtio,cache=unsafe",
        "-nic", "user,model=virtio-net-pci", "-device", f"virtio-vga,xres={W},yres={H}", "-display", "none",
        "-device", "virtio-rng-pci", "-device", "qemu-xhci", "-device", "usb-tablet",
        "-serial", f"file:{work}/{name}.serial.log", "-qmp", f"unix:{sock},server,nowait", *extra])
    while not sock.exists():
        time.sleep(0.5)
    return proc, sock


def fill_account(s):
    s.click("Full name", right_of=250)
    vm.type_text(s.sock, "Test Person")
    s.look("account-name")
    s.keys("tab", "tab")  # past the user name, which fills itself in
    vm.type_text(s.sock, PASSWORD)
    s.look("account-password")
    s.keys("tab", "tab")  # past the "show" button
    vm.type_text(s.sock, PASSWORD)
    time.sleep(3)


def install(s):
    s.wait(["Welcome"], 420, "starting", every=10)
    time.sleep(5)
    filled, stuck = False, 0
    for step in range(20):
        s.look(f"wizard-{step:02d}")
        if s.find("Full name", right_of=250) and not filled:
            fill_account(s)
            filled = True
            s.look("account-filled")
        if not s.find("Review and install") and not s.main_button():
            break  # the step list and the Next button are gone, so the install has started
        if not s.press_main():
            # A greyed-out button can mean the page is still loading or wants a tick.
            stuck += 1
            if stuck > 6:
                raise SystemExit(f"The main button never became available. Screen: {s.text()}")
            s.click("understand that", right_of=250)
        time.sleep(8)
    done = s.wait(["Installation completed", "Successfully installed", "Installation failed"], 2400, "installing", every=6)
    if done == "Installation failed":
        raise SystemExit(s.text())


def sign_in(s, pause):
    vm.type_text(s.sock, PASSWORD)
    if pause:
        s.look("password-typed")
    s.keys("ret")
    end = time.time() + 60
    while time.time() < end:
        time.sleep(2)
        s.look("after-login")
        if s.on_desktop():
            took = 60 - (end - time.time())
            time.sleep(8)
            s.look("desktop")
            print(f"Desktop visible after about {took:.0f} s", flush=True)
            return took < 20
    return False


def first_sign_in(work, name, pause):
    """Boot the freshly installed system and sign in for the first time. Each call starts from the same state."""
    disk = work / f"{name}.qcow2"
    subprocess.run(["qemu-img", "create", "-q", "-f", "qcow2", "-b", "disk.qcow2", "-F", "qcow2", disk], check=True)
    shots = work / f"shots-{name}"
    shots.mkdir(exist_ok=True)
    proc, sock = start(work, name, disk=disk)
    try:
        s = Screen(sock, shots)
        s.wait(["Test Person", "Test"], 300, "login")
        time.sleep(8)
        s.look("login-ready")
        ok = sign_in(s, pause)
        print(f"{name}: screen after signing in:", s.text())
    finally:
        # A clean shutdown writes the logs to disk.
        vm.qmp(str(sock), {"execute": "system_powerdown"})
        try:
            proc.wait(60)
        except subprocess.TimeoutExpired:
            vm.qmp(str(sock), {"execute": "quit"})
            proc.wait()
    print(f"{'PASS' if ok else 'FAIL'}  {name}", flush=True)
    save_journal(work, name)
    disk.unlink()
    return ok


def save_journal(work, name):
    """Copy the installed system's log out of the virtual disk, to explain a failed sign-in."""
    script = r"""
        cd "$1"; qemu-img convert -O raw "$2.qcow2" disk.raw
        loop=$(sudo losetup -rfP --show disk.raw); mkdir -p mnt
        for part in "$loop"p*; do
            sudo mount -o ro "$part" mnt 2>/dev/null || continue
            dir=$(sudo find mnt -maxdepth 8 -type d -path "*log/journal" 2>/dev/null | head -1)
            [ -z "$dir" ] || sudo journalctl -D "$dir" --no-pager -o short-precise > "$2.journal.log"
            sudo umount mnt
        done
        sudo losetup -d "$loop"; rm -f disk.raw; ls -l "$2.journal.log"
    """
    subprocess.run(["bash", "-c", script, "_", str(work), name], check=False)


def main():
    iso, work, image = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), sys.argv[3]
    shots = work / "shots"
    shots.mkdir(parents=True, exist_ok=True)
    shutil.copy(OVMF / "OVMF_VARS_4M.fd", work / "vars.fd")
    subprocess.run(["qemu-img", "create", "-q", "-f", "qcow2", work / "disk.qcow2", "60G"], check=True)
    subprocess.run(["xorriso", "-osirrox", "on", "-indev", iso, "-extract", "/images/pxeboot", work / "pxeboot"],
                   check=True, stderr=subprocess.DEVNULL)
    proc, sock = start(work, "wizard", "-no-reboot", "-cdrom", str(iso),
                       "-kernel", str(work / "pxeboot/vmlinuz"), "-initrd", str(work / "pxeboot/initrd.img"),
                       "-append", f"inst.stage2=hd:LABEL=CONJUNCTION conj.image={image} "
                                  "quiet rhgb systemd.show_status=false")
    try:
        s = Screen(sock, shots)
        install(s)
        if not os.environ.get("POWER_CUT"):
            s.press_main()  # Reboot; the virtual PC switches off instead
            time.sleep(3)
            if proc.poll() is None:
                s.look("restarting")
            proc.wait(180)
    finally:
        # Same as pulling the plug.
        if proc.poll() is None:
            vm.qmp(str(sock), {"execute": "quit"})
            proc.wait()

    if not first_sign_in(work, "first-sign-in", pause=True):
        raise SystemExit("The first sign-in did not reach the desktop")


if __name__ == "__main__":
    main()
