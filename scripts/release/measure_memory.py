#!/usr/bin/env python3
"""How much memory and processor the idle desktop needs, and who uses it.

usage: measure_memory.py IMAGE WORKDIR [RAM_MB ...]
Installs IMAGE on a virtual disk, starts one PC per memory size side by side and writes WORKDIR/report-<size>.txt.
"""
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

CONTAINERFILE = """FROM {image}
COPY key.pub /usr/lib/measure.pub
RUN useradd -m -G wheel sam && mkdir -p /etc/sddm.conf.d /etc/ssh/sshd_config.d && \\
    echo 'sam ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/measure && \\
    printf '[Autologin]\\nUser=sam\\nSession=conjunction\\n' > /etc/sddm.conf.d/zz-measure.conf && \\
    printf 'AuthorizedKeysFile /usr/lib/measure.pub\\n' > /etc/ssh/sshd_config.d/01-measure.conf && \\
    printf 'd /var/home/sam 0700 sam sam -\\nd /var/home/sam/.config 0700 sam sam -\\nd /var/home/sam/.config/conjunction 0700 sam sam -\\nf /var/home/sam/.config/conjunction/setup-complete 0600 sam sam -\\n' > /usr/lib/tmpfiles.d/zz-measure.conf && \\
    systemctl enable sshd.service
"""

# Runs as root inside the measured system. PSS splits shared memory fairly between programs.
REPORT = r"""
import os, subprocess, time
def sh(c): return subprocess.run(c, shell=True, text=True, capture_output=True).stdout
def mem():
    m = {l.split(':')[0]: int(l.split()[1]) // 1024 for l in open('/proc/meminfo')}
    return m
def procs():
    r = {}
    for p in filter(str.isdigit, os.listdir('/proc')):
        try:
            v = {l.split(':')[0]: int(l.split()[1]) for l in open(f'/proc/{p}/smaps_rollup').readlines()[1:]}
            cmd = open(f'/proc/{p}/cmdline').read().replace('\0', ' ').strip()[:110]
            f = open(f'/proc/{p}/stat').read().rsplit(')', 1)[1].split()
            r[p] = (v['Pss'] / 1024, v['Pss_Anon'] / 1024, v.get('SwapPss', 0) / 1024, int(f[11]) + int(f[12]), cmd)
        except (OSError, IndexError, KeyError):
            pass
    return r
a = procs(); t = time.time(); time.sleep(20); b = procs(); dt = time.time() - t
m = mem()
print(f"TOTAL {m['MemTotal']}  USED {m['MemTotal'] - m['MemAvailable']}  FREE-CMD-USED {sh('free -m').split()[8]}  SWAP-USED {m['SwapTotal'] - m['SwapFree']}  of {m['SwapTotal']}  ANON {m['AnonPages']}  SLAB {m['Slab']}  SHMEM {m['Shmem']}")
print(f"PROGRAMS {len(b)}  PSS SUM {sum(x[0] for x in b.values()):.0f} MB")
print("   PSS   own  swapped  cpu%  program")
for p, (pss, anon, swap, ticks, cmd) in sorted(b.items(), key=lambda x: -x[1][0] - x[1][2])[:70]:
    cpu = (ticks - a[p][3]) / dt if p in a else 0
    print(f"{pss:6.1f} {anon:6.1f} {swap:6.1f} {cpu:5.1f}  {cmd}")
"""

# Each background part is switched off and the memory that frees is noted.
TRIALS = r"""
import subprocess, time
def sh(c): return subprocess.run(c, shell=True, text=True, capture_output=True)
def avail():
    sh('sync; echo 3 > /proc/sys/vm/drop_caches'); time.sleep(2)
    m = {l.split(':')[0]: int(l.split()[1]) for l in open('/proc/meminfo')}
    return (m['MemAvailable'] + m['SwapFree']) / 1024
user = 'systemctl --user -M sam@ '
units = sh("systemctl list-units --type=service --state=running --no-legend --plain | awk '{print $1}'").stdout.split()
uunits = sh(user + "list-units --type=service --state=running --no-legend --plain | awk '{print $1}'").stdout.split()
print('SYSTEM:', *units); print('USER:', *uunits)
keep = ('sshd', 'user@', 'sddm', 'systemd-', 'dbus', 'polkit', 'NetworkManager', 'conj-', 'pipewire', 'wireplumber')
res = []
for scope, us in (('systemctl ', units), (user, uunits)):
    for u in us:
        if u.startswith(keep): continue
        x = avail(); sh(scope + 'stop ' + u); time.sleep(1); res.append((avail() - x, u))
for d, u in sorted(res, reverse=True): print(f'{d:7.1f} MB  {u}')
"""


def run(*cmd, **kw):
    print("+", *map(str, cmd), flush=True)
    return subprocess.run(list(map(str, cmd)), check=True, **kw)


def measure(w, ram, port):
    run("qemu-img", "create", "-q", "-f", "qcow2", "-b", w / "disk.raw", "-F", "raw", w / f"{ram}.qcow2")
    vars_ = w / f"{ram}.vars"
    vars_.write_bytes(Path("/usr/share/OVMF/OVMF_VARS_4M.fd").read_bytes())
    vm = subprocess.Popen(list(map(str, [
        "qemu-system-x86_64", "-machine", "q35,accel=kvm", "-cpu", "host", "-smp", "2", "-m", ram,
        "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
        "-drive", f"if=pflash,format=raw,file={vars_}",
        "-drive", f"if=virtio,format=qcow2,file={w}/{ram}.qcow2,cache=unsafe",
        "-nic", f"user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:{port}-:22",
        "-device", "virtio-vga,xres=1920,yres=1080", "-display", "none", "-serial", f"file:{w}/{ram}.serial.log",
        "-qmp", f"unix:{w}/{ram}.qmp,server,nowait"])))

    def ssh(cmd, limit=60, **kw):
        try:
            return subprocess.run(["ssh", "-i", w / "key", "-p", str(port), "-o", "StrictHostKeyChecking=no", "-o",
                                   "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR", "-o", "ConnectTimeout=5",
                                   "sam@127.0.0.1", cmd], text=True, capture_output=True, timeout=limit, **kw)
        except subprocess.TimeoutExpired:
            return subprocess.CompletedProcess(cmd, 124, "", "timed out")

    report = w / f"report-{ram}.txt"
    try:
        end = time.time() + 400
        while ssh("pgrep -x conj-shelld").returncode:
            if time.time() > end:
                raise SystemExit(f"FAIL  no desktop with {ram} MB: {ssh('journalctl -b -p 4 --no-pager | tail -40').stdout}")
            time.sleep(4)
        time.sleep(120)  # let the sign-in work finish
        text = ssh("sudo python3 -", 120, input=REPORT).stdout
        text += ssh("zramctl; systemd-analyze; systemd-analyze blame | head -25; systemctl --failed --no-pager; "
                    "cat /proc/pressure/memory; systemd-cgls --no-pager | grep -v '─sleep' | head -150").stdout
        subprocess.run([sys.executable, Path(__file__).with_name("vm.py"), f"{w}/{ram}.qmp", "shot", w / f"desktop-{ram}.png"])
        report.write_text(text)
        text += "\n" + ssh("sudo python3 -", 500, input=TRIALS).stdout
        report.write_text(text)
        print(f"===== {ram} MB\n{text}", flush=True)
    finally:
        vm.kill()


def main():
    image, w = sys.argv[1], Path(sys.argv[2]).resolve()
    sizes = [int(x) for x in sys.argv[3:]] or [2048, 4096, 8192]
    w.mkdir(parents=True, exist_ok=True)
    run("ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", w / "key")
    (w / "Containerfile").write_text(CONTAINERFILE.format(image=image))
    run("podman", "build", "-q", "-t", "localhost/measure", w)
    run("truncate", "-s", "40G", w / "disk.raw")
    run("podman", "run", "--rm", "--privileged", "--pid=host", "--security-opt", "label=type:unconfined_t",
        "-v", "/dev:/dev", "-v", "/var/lib/containers:/var/lib/containers", "-v", f"{w}:/work", "localhost/measure",
        "bootc", "install", "to-disk", "--generic-image", "--via-loopback", "--filesystem", "btrfs", "--wipe",
        "--skip-fetch-check", "/work/disk.raw")
    with ThreadPoolExecutor() as pool:
        for r in [pool.submit(measure, w, ram, 2230 + i) for i, ram in enumerate(sizes)]:
            r.result()


if __name__ == "__main__":
    main()
