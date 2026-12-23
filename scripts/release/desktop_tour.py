#!/usr/bin/env python3
"""Use the installed desktop like a person and record it.

    desktop_tour.py WORKDIR

Runs against the VM test-install.sh has booted: screenshots and input go through
WORKDIR/boot.qmp, video through WORKDIR/record.qmp, commands over SSH. Writes
shots/tour-*.png, tour.mp4 and tour.txt (PASS/FAIL lines). Meant for CI.
"""
import json
import re
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path

import vm

W, H = 1280, 800
FPS = 15
NPP = ("https://github.com/notepad-plus-plus/notepad-plus-plus/releases/download/"
       "v8.8.1/npp.8.8.1.portable.x64.zip")


class Recorder(threading.Thread):
    """Real screen grabs at a steady rate, repeating the last one when a grab is late."""

    def __init__(self, sock, out):
        super().__init__(daemon=True)
        self.sock, self.out, self.done = str(sock), out, threading.Event()
        self.grabs = 0

    def run(self):
        enc = subprocess.Popen(
            ["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}",
             "-r", str(FPS), "-i", "-", "-c:v", "libx264", "-preset", "ultrafast", "-crf", "24",
             "-pix_fmt", "yuv420p", str(self.out)], stdin=subprocess.PIPE)
        ppm = Path("/dev/shm/conj-tour.ppm")
        with socket.socket(socket.AF_UNIX) as s:
            s.connect(self.sock)
            f = s.makefile("rw")
            f.readline()

            def ask(command):
                f.write(json.dumps(command) + "\n")
                f.flush()
                while "return" not in (reply := json.loads(f.readline())):
                    if "error" in reply:
                        raise RuntimeError(reply)

            ask({"execute": "qmp_capabilities"})
            start, written = time.time(), 0
            while not self.done.is_set():
                ask({"execute": "screendump", "arguments": {"filename": str(ppm)}})
                self.grabs += 1
                frame = ppm.read_bytes()[-W * H * 3:]
                due = max(1, int((time.time() - start) * FPS) - written)
                for _ in range(due):
                    enc.stdin.write(frame)
                written += due
                time.sleep(max(0, start + written / FPS - time.time()))
        enc.stdin.close()
        enc.wait()


class Tour:
    def __init__(self, work):
        self.work, self.sock, self.n = work, str(work / "boot.qmp"), 0
        self.log = (work / "tour.txt").open("w")

    def ssh(self, command, timeout=60):
        try:
            return subprocess.run(
                ["ssh", "-i", str(self.work / "key"), "-p", "2222", "-o", "StrictHostKeyChecking=no",
                 "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR", "tester@127.0.0.1", command],
                capture_output=True, text=True, timeout=timeout)
        except subprocess.TimeoutExpired:
            return subprocess.CompletedProcess(command, 124, "", "timed out")

    def launch(self, command):
        self.ssh(f"systemd-run --user --collect --quiet {command}")

    def shell(self, method):
        return self.ssh("busctl --user call org.conjunction.Settings /org/conjunction/Settings "
                        f"org.conjunction.Settings {method}")

    def shot(self, name, wait=0.0):
        time.sleep(wait)
        png = self.work / "shots" / f"tour-{self.n:02d}-{name}.png"
        self.n += 1
        vm.qmp(self.sock, {"execute": "screendump", "arguments": {"filename": str(png), "format": "png"}})

    def keys(self, chord):
        vm.qmp(self.sock, vm.send_keys(chord.split("-")))

    def glide(self, x0, y0, x1, y1, seconds):
        steps = max(2, int(seconds * 30))
        for i in range(steps + 1):
            t = i / steps
            vm.move(self.sock, int(x0 + (x1 - x0) * t), int(y0 + (y1 - y0) * t), W, H)
            time.sleep(seconds / steps)

    def check(self, label, ok, detail=""):
        line = f"{'PASS' if ok else 'FAIL'}  {label}" + (f"  ({detail.strip()[:300]})" if detail and not ok else "")
        print(line, flush=True)
        self.log.write(line + "\n")
        self.log.flush()

    @staticmethod
    def not_itself(pattern):
        """pgrep -f also sees the SSH shell that carries the pattern; [x]yz does not match itself."""
        return pattern if pattern.startswith("^") else f"[{pattern[0]}]{pattern[1:]}"

    def running(self, pattern):
        return self.ssh(f"pgrep -f '{self.not_itself(pattern)}'").returncode == 0

    def stop(self, *patterns):
        for p in patterns:
            self.ssh(f"pkill -f '{self.not_itself(p)}'")

    def wait_running(self, pattern, seconds):
        end = time.time() + seconds
        while time.time() < end:
            if self.running(pattern):
                return True
            time.sleep(2)
        return False


HELLO = r"""
set -e
app=~/Downloads/Hello.app/Contents
mkdir -p $app/MacOS ~/Applications
cat > $app/Info.toml <<'T'
bundle_format = "conjunction.app/2"
id = "org.conjunction.test.hello"
name = "Hello"
version = "1.0.0"
executable = "Contents/MacOS/hello"
architectures = ["noarch"]
icon = "face-smile"
category = "Utility"
T
printf '#!/bin/sh\nexec kdialog --title Hello --msgbox "This app is one file you can drag, copy or delete."\n' > $app/MacOS/hello
chmod +x $app/MacOS/hello
"""


def tour(t):
    t.shot("desktop", 1)

    # Dock magnification
    t.glide(640, 500, 420, 768, 0.8)
    t.glide(420, 768, 860, 768, 3)
    t.shot("dock-hover")
    t.glide(860, 768, 640, 768, 1.5)
    t.shot("dock-hover-middle")
    t.glide(640, 768, 640, 300, 0.6)

    # Windows, minimise and restore
    t.launch("/usr/bin/conjunction-files")
    t.check("Files opens", t.wait_running("^/usr/bin/conjunction-files", 15))
    t.shot("files", 6)
    t.keys("meta_l-m")
    for i in range(4):
        t.shot(f"minimise-{i}", 0.08)
    t.shot("minimised", 2)
    t.launch("/usr/bin/conjunction-settings")
    t.check("Settings opens", t.wait_running("^/usr/bin/conjunction-settings", 15))
    t.shot("settings", 6)

    # Shell panels
    for method, name in (("toggleControlCenter", "control-center"), ("toggleNotificationCenter", "notifications"),
                         ("toggleAppLauncher", "all-apps"), ("toggleOverview", "mission-control")):
        r = t.shell(method)
        t.check(f"{name} answers", r.returncode == 0, r.stderr)
        t.shot(name, 3)
        t.shell(method)
        time.sleep(1.5)

    # Search by keyboard, as a person would
    t.keys("meta_l-spc")
    time.sleep(1.5)
    vm.type_text(t.sock, "terminal")
    t.shot("search", 2)
    t.keys("ret")
    t.check("search opens an app", t.wait_running("conjunction-terminal", 15))
    t.shot("terminal", 4)
    t.stop("conjunction-terminal", "^/usr/bin/conjunction-settings", "^/usr/bin/conjunction-files")

    # .app: put it in Applications, open it, delete it
    r = t.ssh(HELLO + "mv ~/Downloads/Hello.app ~/Applications/")
    t.check(".app copied into Applications", r.returncode == 0, r.stderr)
    time.sleep(3)
    listed = "find ~/.local/share/applications ~/.local/share/conjunction -iname '*hello*' 2>/dev/null | grep -q ."
    t.check(".app shows up in the system", t.ssh(listed).returncode == 0)
    t.keys("meta_l-spc")
    time.sleep(1.5)
    vm.type_text(t.sock, "hello")
    t.shot("app-in-search", 2)
    t.keys("esc")
    t.launch("/usr/bin/conj-open /var/home/tester/Applications/Hello.app")
    t.check(".app opens", t.wait_running("kdialog --title Hello", 15))
    t.shot("app-open", 3)
    t.stop("kdialog --title Hello")
    t.ssh("rm -rf ~/Applications/Hello.app")
    time.sleep(4)
    t.check(".app is gone after deleting it", t.ssh(listed).returncode != 0)

    # A real app downloaded from its website as an AppImage
    r = t.ssh("cd ~/Downloads && url=$(curl -fsSL --retry 3 "
              "https://api.github.com/repos/obsidianmd/obsidian-releases/releases/latest | "
              "grep -oE 'https://[^\"]+/Obsidian-[0-9.]+\\.AppImage' | head -1) && "
              # Files asks KDE for the type. xdg-mime over SSH only guesses "an executable".
              "curl -fsSL --retry 3 -o Obsidian.AppImage \"$url\" && xdg-mime query default "
              "$(kmimetypefinder Obsidian.AppImage)", 180)
    t.check("double-click opens AppImages", "conjunction-open" in r.stdout, r.stdout + r.stderr)
    t.launch("/usr/bin/conj-open /var/home/tester/Downloads/Obsidian.AppImage")
    t.shot("appimage-question", 4)
    t.keys("ret")
    t.check("AppImage lands in Applications",
            t.wait_running("Obsidian.app/Contents", 60) and t.ssh("ls -d ~/Applications/Obsidian.app").returncode == 0)
    t.shot("appimage-open", 15)
    # Only the app itself. Its files live in a mount that a helper provides, so killing that first makes it crash.
    t.ssh("pkill -o -x obsidian; for i in $(seq 20); do pgrep -x obsidian >/dev/null || break; sleep 0.5; done")
    t.launch("/usr/bin/conjunction-files /var/home/tester/Applications")
    t.shot("applications-folder", 6)
    windows = t.ssh("journalctl --user -b --no-pager -t conj-shelld | grep 'Window added' | tail -2").stdout
    t.check("Files opens the folder it is given", '"Applications ' in windows, windows)
    t.stop("^/usr/bin/conjunction-files")

    # Windows programs, opened the way Files opens them
    r = t.ssh(f"mkdir -p ~/Downloads/npp && cd ~/Downloads/npp && curl -fsSL --retry 3 -o n.zip '{NPP}' && "
              "python3 -m zipfile -e n.zip . && ls notepad++.exe", 120)
    t.check("Notepad++ downloaded", r.returncode == 0, r.stderr)
    r = t.ssh("xdg-mime query filetype ~/Downloads/npp/notepad++.exe | xargs xdg-mime query default")
    t.check("double-click runs .exe files", "conjunction-windows" in r.stdout, r.stdout)
    t.launch("/usr/bin/conj-open '/var/home/tester/Downloads/npp/notepad++.exe'")
    for i in range(6):
        t.shot(f"windows-program-{i}", 15)
    # The process alone proves nothing: it also exists while Wine waits behind a question.
    windows = t.ssh("journalctl --user -b --no-pager -t conj-shelld | grep 'Window added'").stdout
    t.check("a real Windows program shows its window", re.search(r'"[^"]*Notepad\+\+[^"]*"', windows), windows[-600:])
    t.check("no Wine questions on the way", "Wine Mono" not in windows and "Wine Gecko" not in windows)
    # Many installers are 32-bit, and those need more from the system than Notepad++ does.
    r = t.ssh("DISPLAY=:0 WINEPREFIX=~/.wine-check WINEDEBUG=-all WINEDLLOVERRIDES=mscoree= timeout 100 "
              "wine 'C:\\windows\\syswow64\\cmd.exe' /c 'echo works %PROCESSOR_ARCHITECTURE%'; "
              "rm -rf ~/.wine-check; sudo ausearch --input-logs -m avc -ts boot | grep execmod", 130)
    t.check("32-bit Windows programs run", "works x86" in r.stdout, r.stdout + r.stderr)
    vm.type_text(t.sock, "Hello from Windows")
    t.shot("windows-program-typed", 2)

    r = t.ssh("free -m | awk '/Mem:/{print $3\" MB used of \"$2}'")
    t.log.write(f"Memory with a Windows program open: {r.stdout}")
    r = t.ssh("coredumpctl list --no-pager --no-legend 2>/dev/null")
    t.check("nothing crashed", not r.stdout.strip(), r.stdout)


def main():
    work = Path(sys.argv[1]).resolve()
    t = Tour(work)
    rec = Recorder(work / "record.qmp", work / "tour.mp4")
    rec.start()
    began = time.time()
    try:
        tour(t)
    finally:
        rec.done.set()
        rec.join(60)
        t.log.write(f"Screen grabs per second: {rec.grabs / (time.time() - began):.1f}\n")
        t.log.close()
    return 1 if "FAIL" in (work / "tour.txt").read_text() else 0


if __name__ == "__main__":
    sys.exit(main())
