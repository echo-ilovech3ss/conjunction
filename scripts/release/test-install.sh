#!/usr/bin/env bash
# Install Conjunction from an ISO into a blank virtual disk, boot it, and check the desktop.
#   test-install.sh ISO WORKDIR [IMAGE_REF]
# Needs: qemu, KVM, OVMF, xorriso, sshpass-free key login. Meant for CI, not a personal PC.
set -euo pipefail
iso="$(realpath "$1")"; work="$2"; image="${3:-}"
here="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$work/shots"; cd "$work"
code=/usr/share/OVMF/OVMF_CODE_4M.fd
cp /usr/share/OVMF/OVMF_VARS_4M.fd vars.fd
qemu-img create -q -f qcow2 disk.qcow2 60G
[ -f key ] || ssh-keygen -q -t ed25519 -N '' -f key

vm() { # name, extra args...
    local name="$1"; shift
    rm -f "$name.qmp" record.qmp
    qemu-system-x86_64 -name "$name" -machine q35,accel=kvm -cpu host -smp 4 -m 8G \
        -drive if=pflash,format=raw,readonly=on,file=$code -drive if=pflash,format=raw,file=vars.fd \
        -drive file=disk.qcow2,if=virtio,cache=unsafe \
        -nic user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:2222-:22 \
        -device virtio-vga,xres=1280,yres=800 -display none -device virtio-rng-pci \
        -device qemu-xhci -device usb-tablet \
        -serial "file:$name.serial.log" -qmp "unix:$name.qmp,server,nowait" -qmp "unix:record.qmp,server,nowait" "$@" &
    vm_pid=$!
}
shot() { python3 "$here/vm.py" "$1.qmp" shot "$PWD/shots/$2.png" || true; }
stop() { python3 "$here/vm.py" "$1.qmp" quit 2>/dev/null || true; wait "$vm_pid" 2>/dev/null || true; }

if [ -z "${SIGN_IN_ONLY:-}" ]; then
echo "::group::Installer wizard as a person sees it"
vm wizard -cdrom "$iso" -boot d
for i in $(seq 1 14); do sleep 15; shot wizard "1-wizard-$(printf %02d "$i")"; done
stop wizard
echo "::endgroup::"
fi

echo "::group::Unattended install"
xorriso -osirrox on -indev "$iso" -extract /images/pxeboot pxeboot 2>/dev/null
mkdir -p http
source_ks="$(cat <<'KS'
%include /tmp/source.ks
%pre --interpreter=/usr/bin/bash
/usr/share/anaconda/conjunction-detect-source.sh /tmp/source.ks
%end
KS
)"
cat > http/test.ks <<KS
$source_ks
lang en_US.UTF-8
keyboard us
timezone UTC --utc
rootpw --lock
user --name=tester --password=tester123 --plaintext --groups=wheel --gecos="Test Person"
zerombr
clearpart --all --initlabel --drives=vda
ignoredisk --only-use=vda
autopart --type=btrfs
poweroff
%post
install -d -m700 -o tester -g tester /var/home/tester/.ssh
echo '$(cat key.pub)' > /var/home/tester/.ssh/authorized_keys
chown tester:tester /var/home/tester/.ssh/authorized_keys; chmod 600 /var/home/tester/.ssh/authorized_keys
restorecon -R /var/home/tester/.ssh || true
echo 'tester ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/90-test
mkdir -p /etc/sddm.conf.d
printf '[Autologin]\nUser=tester\nSession=conjunction\n' > /etc/sddm.conf.d/90-test.conf
systemctl enable sshd
${EXTRA_POST:-}
%end
KS
python3 -m http.server 8099 --bind 127.0.0.1 --directory http >/dev/null 2>&1 & http_pid=$!
trap 'kill $http_pid 2>/dev/null || true; kill $vm_pid 2>/dev/null || true' EXIT
vm install -cdrom "$iso" -no-reboot -kernel pxeboot/vmlinuz -initrd pxeboot/initrd.img \
    -append "inst.stage2=hd:LABEL=CONJUNCTION inst.ks=http://10.0.2.2:8099/test.ks console=ttyS0 inst.notmux ${image:+conj.image=$image}"
for i in $(seq 1 120); do
    sleep 15
    kill -0 "$vm_pid" 2>/dev/null || break
    (( i % 6 == 0 )) && shot install "2-install-$(printf %03d "$i")"
done
if kill -0 "$vm_pid" 2>/dev/null; then shot install 2-install-timeout; echo "Install did not finish in 30 minutes"; tail -60 install.serial.log; exit 1; fi
echo "::endgroup::"

echo "::group::First boot"
vm boot
s() { ssh -i key -p 2222 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=5 tester@127.0.0.1 "$@"; }
up=0; for i in $(seq 1 60); do s true 2>/dev/null && { up=1; break; }; sleep 5; done
shot boot 3-boot
[ $up = 1 ] || { echo "Installed system never came up"; tail -60 boot.serial.log; exit 1; }
sleep 45; shot boot 4-first-login
s 'sudo bootc status; systemctl --failed --no-pager; systemctl --user --failed --no-pager; efibootmgr' | tee status.txt
fail=0
check() { local label="$1"; shift; if s "$@" >/dev/null 2>&1; then echo "PASS  $label"; else echo "FAIL  $label"; fail=1; fi | tee -a checks.txt; }
: > checks.txt
if [ -z "${SIGN_IN_ONLY:-}" ]; then
check "login screen service"      systemctl is-active sddm
check "desktop shell"             pgrep -x conj-shelld
check "app service"               systemctl --user is-active conj-appd
check "notifications"             systemctl --user is-active conj-notificationd
check "first-run setup opened"    pgrep -f ^/usr/bin/conjunction-setup
check "Flathub is ready"          "flatpak remotes --system | grep -q flathub"
check "audio service"             systemctl --user is-active pipewire
check "network"                   "nmcli -t -f STATE g | grep -q '^connected'"
check "printing"                  systemctl is-active cups.socket
check "Bluetooth installed"       systemctl is-enabled bluetooth
check "update status readable"    "conj-update status --json | python3 -m json.tool"
check "hardware status readable"  "conj-hardware status --json | python3 -m json.tool"
check "Windows support installed" "command -v wine"
check "follows the update channel" "sudo bootc status | grep -q ghcr.io/"
s 'pkill -f ^/usr/bin/conjunction-setup; mkdir -p ~/.config/conjunction; touch ~/.config/conjunction/setup-complete' || true
sleep 4; shot boot 5-desktop
gui() { s "systemd-run --user --collect --quiet $1" || true; sleep "$2"; shot boot "$3"; }
gui "/usr/bin/conjunction-software" 45 6-store
s 'pkill -f ^/usr/bin/conjunction-software' || true
python3 "$here/desktop_tour.py" "$PWD" || true
sed -n '/^\(PASS\|FAIL\)/p' tour.txt >> checks.txt
check "installs an app from the store backend" "sudo flatpak install -y --noninteractive flathub org.gnome.Calculator"
s 'journalctl -b --no-pager -p warning; journalctl --user -b --no-pager | tail -400; free -m' > journal.txt || true
fi

# Everything above signed in automatically. People type a password, so restart and do that.
# Nothing connects over SSH until afterwards, because that would already start part of the session.
s 'sudo rm -f /etc/sddm.conf.d/90-test.conf; sudo systemctl reboot' || true
sleep 75; shot boot 7-login
python3 "$here/vm.py" boot.qmp type tester123; sleep 1; shot boot 7-login-typed
python3 "$here/vm.py" boot.qmp key ret
for t in 1 3 6 20; do sleep "$t"; shot boot "7-login-after-$t"; done
check "signs in with a password" pgrep -x conj-shelld

# Sign out and in again several times. The desktop must be there within seconds, every time.
sign_in_rounds() { # LABEL COUNT
    local i t0 took slow=0
    for i in $(seq 1 "$2"); do
        s 'systemctl --user stop conjunction-session.target' || true
        sleep 12
        if s 'pgrep -x conj-shelld' >/dev/null; then echo "$1 $i: did not sign out" | tee -a sign-in-times.txt; slow=$((slow + 1)); continue; fi
        [ "$i" = 1 ] && shot boot "8-$1-signed-out"
        python3 "$here/vm.py" boot.qmp type tester123; python3 "$here/vm.py" boot.qmp key ret
        t0=$(date +%s%N)
        for _ in $(seq 1 120); do s 'pgrep -x conj-shelld' >/dev/null && break; sleep 0.3; done
        took=$(( ($(date +%s%N) - t0) / 1000000 ))
        echo "$1 $i: $took ms" | tee -a sign-in-times.txt
        [ "$took" -lt 15000 ] || { slow=$((slow + 1)); shot boot "8-$1-slow-$i"; }
        sleep 4
    done
    echo "$1: $slow of $2 slow" | tee -a sign-in-times.txt
    [ "$slow" = 0 ]
}
waiter=usr/libexec/conjunction-wait-for-greeter
if [ -n "${SIGN_IN_ONLY:-}" ] && ! s "test -e /$waiter"; then
    # An image from before this fix: measure it first, then add the fix to the running system.
    # It needs unlucky timing, so keep the processor busy to make that likely.
    s 'for i in $(seq 8); do systemd-run --user --quiet --unit=busy$i sh -c "while :; do :; done"; done'
    sign_in_rounds before 20 || true
    s "sudo bootc usr-overlay && sudo tee /$waiter >/dev/null && sudo chmod 755 /$waiter && sudo restorecon /$waiter &&
       echo 'session optional pam_exec.so quiet /$waiter' | sudo tee -a /etc/pam.d/sddm" < "$here/../../os/files/$waiter"
fi
if sign_in_rounds after "$([ -n "${SIGN_IN_ONLY:-}" ] && echo 20 || echo 6)"; then echo "PASS  every sign-in is quick"; else echo "FAIL  every sign-in is quick"; fail=1; fi | tee -a checks.txt
s 'loginctl --no-pager; sudo journalctl -b --no-pager -t conjunction-login; sudo cat /etc/pam.d/sddm; sudo journalctl -b --no-pager -u sddm -u user@1000; sudo journalctl -b --no-pager -t sddm -t sddm-helper -t sddm-greeter-qt6 -t kwin_wayland -t audit -t unix_chkpwd; journalctl --user -b --no-pager | tail -300; cat /etc/sddm.conf.d/* /usr/lib/sddm/sddm.conf.d/*; sudo cat /var/lib/sddm/state.conf; ls /usr/share/wayland-sessions /usr/share/xsessions' > sign-in.txt 2>&1 || true
s 'sudo systemctl poweroff' || true
sleep 15; stop boot
echo "::endgroup::"
cat checks.txt
grep -q '^FAIL' checks.txt && exit 1 || exit 0
