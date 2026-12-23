#!/usr/bin/env bash
# Conjunction OS — Live Fedora 45 VirGL GPU VM & Fast C++/KWin/QML/Rust Hot-Build Loop
# Usage: scripts/dev-vm-loop.sh <subcommand> [args...]
set -euo pipefail

REPO="/mnt/c/Users/Way4U/Coding-projects/conjunction"
VM_DIR="${HOME}/cj-vm"
DISK="${VM_DIR}/disk.raw"
SHOTS="/mnt/c/Users/Way4U/AppData/Local/Temp/claude/aec48f8822d70f69/b8de5d79-e622-4cb8-8c67-83ea784f4483/scratchpad/shots"
mkdir -p "${SHOTS}"

qmp() {
    python3 - "${VM_DIR}/qmp.sock" "$@" <<'PY'
import json, socket, sys
sock, cmd = sys.argv[1], sys.argv[2]
args = json.loads(sys.argv[3]) if len(sys.argv) > 3 else {}
s = socket.socket(socket.AF_UNIX)
s.settimeout(15)
s.connect(sock)
f = s.makefile("rw")
f.readline()
def send(c, a=None):
    payload = {"execute": c}
    if a:
        payload["arguments"] = a
    f.write(json.dumps(payload) + "\n")
    f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r:
            return r
send("qmp_capabilities")
print(json.dumps(send(cmd, args)))
PY
}

vm_ssh() {
    ssh -n -i "${VM_DIR}/id_ed25519" -p 2222 \
        -o StrictHostKeyChecking=no \
        -o UserKnownHostsFile=/dev/null \
        -o LogLevel=ERROR \
        -o ConnectTimeout=5 \
        root@127.0.0.1 "$@"
}

vm_user_env='setpriv --reuid=1000 --regid=1000 --clear-groups env -i PATH=/usr/local/bin:/usr/bin:/bin HOME=/home/tester USER=tester XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus WAYLAND_DISPLAY=wayland-0 DISPLAY=:0 QT_QPA_PLATFORMTHEME=kde XDG_CURRENT_DESKTOP=Conjunction'

case "${1:-help}" in
    setup-qemubox)
        podman rm -f cjqemu >/dev/null 2>&1 || true
        podman run -d --name cjqemu --privileged --net=host \
            -v /usr/lib/wsl:/usr/lib/wsl:ro \
            -v /mnt/wslg:/mnt/wslg \
            -v /tmp/.X11-unix:/tmp/.X11-unix \
            -v "${VM_DIR}:${VM_DIR}" \
            -v /usr/share/OVMF:/host-ovmf:ro \
            -e LD_LIBRARY_PATH=/usr/lib/wsl/lib \
            -e GALLIUM_DRIVER=d3d12 \
            -e MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA \
            -e DISPLAY=:0 \
            -e WAYLAND_DISPLAY=wayland-0 \
            -e XDG_RUNTIME_DIR=/mnt/wslg/runtime-dir \
            -e PULSE_SERVER=unix:/mnt/wslg/PulseServer \
            registry.fedoraproject.org/fedora:45 sleep infinity
        podman exec cjqemu dnf5 --setopt=fastestmirror=True --setopt=max_parallel_downloads=10 --setopt=install_weak_deps=False install -y \
            qemu-system-x86-core qemu-device-display-virtio-vga qemu-device-display-virtio-vga-gl \
            qemu-device-display-virtio-gpu qemu-device-display-virtio-gpu-gl qemu-device-display-virtio-gpu-pci \
            qemu-device-usb-redirect qemu-ui-sdl qemu-ui-egl-headless \
            qemu-audio-pa virglrenderer mesa-dri-drivers mesa-libEGL mesa-libGL mesa-vulkan-drivers \
            edk2-ovmf procps-ng 2>&1 | tail -n 15
        podman exec cjqemu qemu-system-x86_64 --version
        ;;

    start-gpu)
        [ -f "${VM_DIR}/OVMF_VARS.fd" ] || cp /usr/share/OVMF/OVMF_VARS_4M.fd "${VM_DIR}/OVMF_VARS.fd"
        systemctl stop conjunction-gpu-vm.service 2>/dev/null || true
        systemctl reset-failed conjunction-gpu-vm.service 2>/dev/null || true
        podman exec cjqemu pkill -9 qemu-system-x86_64 2>/dev/null || true
        rm -f "${VM_DIR}/qmp.sock" "${VM_DIR}/serial.log" "${VM_DIR}/qemu.log" "${VM_DIR}/vm.pid"
        podman start cjqemu >/dev/null 2>&1 || true
        podman exec -d cjqemu bash -c "
            export LD_LIBRARY_PATH=/usr/lib/wsl/lib
            export GALLIUM_DRIVER=d3d12
            export MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA
            export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-x11}
            export DISPLAY=:0
            export WAYLAND_DISPLAY=wayland-0
            export XDG_RUNTIME_DIR=/mnt/wslg/runtime-dir
            export PULSE_SERVER=unix:/mnt/wslg/PulseServer
            exec qemu-system-x86_64 \\
                -enable-kvm -cpu host -smp 4 -m 6144 -machine q35 \\
                -drive if=pflash,format=raw,readonly=on,file=/host-ovmf/OVMF_CODE_4M.fd \\
                -drive if=pflash,format=raw,file=${VM_DIR}/OVMF_VARS.fd \\
                -drive file=${DISK},if=virtio,format=raw,cache=unsafe \\
                -device virtio-vga-gl,xres=1440,yres=900 \\
                -display sdl,gl=on \\
                -device qemu-xhci -device usb-tablet \\
                -audiodev pa,id=snd0,server=unix:/mnt/wslg/PulseServer -device intel-hda -device hda-duplex,audiodev=snd0 \\
                -nic user,model=virtio-net-pci,hostfwd=tcp:127.0.0.1:2222-:22 \\
                -qmp unix:${VM_DIR}/qmp.sock,server,nowait \\
                -serial file:${VM_DIR}/serial.log \\
                -pidfile ${VM_DIR}/vm.pid \\
                >${VM_DIR}/qemu.log 2>&1
        "
        sleep 3
        if podman exec cjqemu pgrep -f qemu-system-x86_64 >/dev/null 2>&1; then
            echo "started Fedora-45 QEMU 11.1 + virglrenderer 1.3 GPU VM"
        else
            echo "GPU VM failed to start:"
            cat "${VM_DIR}/qemu.log" || true
            exit 1
        fi
        ;;

    stop)
        qmp system_powerdown >/dev/null 2>&1 || true
        for _ in $(seq 1 20); do
            if ! podman exec cjqemu pgrep -f qemu-system-x86_64 >/dev/null 2>&1; then
                break
            fi
            sleep 1
        done
        podman exec cjqemu pkill -9 -f qemu-system-x86_64 2>/dev/null || true
        systemctl stop conjunction-gpu-vm.service 2>/dev/null || true
        if [ -f "${VM_DIR}/vm.pid" ]; then
            kill "$(cat "${VM_DIR}/vm.pid")" 2>/dev/null || true
        fi
        echo "stopped"
        ;;

    wait-ssh)
        for _ in $(seq 1 60); do
            if vm_ssh true 2>/dev/null; then
                echo "ssh-ready"
                exit 0
            fi
            sleep 2
        done
        echo "ssh-timeout" >&2
        exit 1
        ;;

    ssh)
        shift
        vm_ssh "$@"
        ;;

    shot)
        name="${2:-shot}"
        out="${SHOTS}/${name}.png"
        # Prefer guest spectacle on Wayland when running VirGL GL scanout (QMP screendump can be blank under SDL+GL)
        if vm_ssh "${vm_user_env} /usr/bin/spectacle -b -n -f -o /tmp/conj-shot.png >/dev/null 2>&1 && test -s /tmp/conj-shot.png" 2>/dev/null; then
            vm_ssh "cat /tmp/conj-shot.png" > "${out}"
            echo "${out} (spectacle)"
        else
            qmp screendump "{\"filename\": \"${VM_DIR}/shot.ppm\"}" >/dev/null
            convert "${VM_DIR}/shot.ppm" "${out}"
            echo "${out} (qmp)"
        fi
        ;;

    click)
        W="${W:-1440}"; H="${H:-900}"
        ax=$(( $2 * 32767 / W )); ay=$(( $3 * 32767 / H ))
        qmp input-send-event "{\"events\":[{\"type\":\"abs\",\"data\":{\"axis\":\"x\",\"value\":${ax}}},{\"type\":\"abs\",\"data\":{\"axis\":\"y\",\"value\":${ay}}}]}" >/dev/null
        sleep 0.2
        qmp input-send-event '{"events":[{"type":"btn","data":{"down":true,"button":"left"}}]}' >/dev/null
        sleep 0.1
        qmp input-send-event '{"events":[{"type":"btn","data":{"down":false,"button":"left"}}]}' >/dev/null
        ;;

    rclick)
        W="${W:-1440}"; H="${H:-900}"
        ax=$(( $2 * 32767 / W )); ay=$(( $3 * 32767 / H ))
        qmp input-send-event "{\"events\":[{\"type\":\"abs\",\"data\":{\"axis\":\"x\",\"value\":${ax}}},{\"type\":\"abs\",\"data\":{\"axis\":\"y\",\"value\":${ay}}}]}" >/dev/null
        sleep 0.2
        qmp input-send-event '{"events":[{"type":"btn","data":{"down":true,"button":"right"}}]}' >/dev/null
        sleep 0.1
        qmp input-send-event '{"events":[{"type":"btn","data":{"down":false,"button":"right"}}]}' >/dev/null
        ;;

    move)
        W="${W:-1440}"; H="${H:-900}"
        ax=$(( $2 * 32767 / W )); ay=$(( $3 * 32767 / H ))
        qmp input-send-event "{\"events\":[{\"type\":\"abs\",\"data\":{\"axis\":\"x\",\"value\":${ax}}},{\"type\":\"abs\",\"data\":{\"axis\":\"y\",\"value\":${ay}}}]}" >/dev/null
        ;;

    drag)
        W="${W:-1440}"; H="${H:-900}"
        abs() {
            qmp input-send-event "{\"events\":[{\"type\":\"abs\",\"data\":{\"axis\":\"x\",\"value\":$(( $1 * 32767 / W ))}},{\"type\":\"abs\",\"data\":{\"axis\":\"y\",\"value\":$(( $2 * 32767 / H ))}}]}" >/dev/null
        }
        abs "$2" "$3"; sleep 0.3
        qmp input-send-event '{"events":[{"type":"btn","data":{"down":true,"button":"left"}}]}' >/dev/null
        for i in $(seq 1 12); do
            abs $(( $2 + ($4 - $2) * i / 12 )) $(( $3 + ($5 - $3) * i / 12 ))
            sleep 0.05
        done
        sleep 0.3
        qmp input-send-event '{"events":[{"type":"btn","data":{"down":false,"button":"left"}}]}' >/dev/null
        ;;

    key)
        keys=$(python3 -c "import json,sys; print(json.dumps([{'type':'qcode','data':k} for k in sys.argv[1].split('-')]))" "$2")
        qmp send-key "{\"keys\": ${keys}}" >/dev/null
        ;;

    setup-buildbox)
        if ! podman ps -a --format '{{.Names}}' | grep -qx cjbuild; then
            podman run -d --name cjbuild -v "${REPO}:/src:ro" registry.fedoraproject.org/fedora:45 sleep infinity
        else
            podman start cjbuild >/dev/null 2>&1 || true
        fi
        podman exec cjbuild dnf5 --setopt=fastestmirror=True --setopt=max_parallel_downloads=10 --setopt=install_weak_deps=False install -y \
            cmake ninja-build gcc-c++ extra-cmake-modules cargo rust \
            qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtsvg-devel qt6-qtshadertools-devel \
            kf6-kio-devel kf6-kconfig-devel kf6-solid-devel kf6-networkmanager-qt-devel libkscreen-devel \
            kf6-kparts-devel kf6-kxmlgui-devel kf6-kcoreaddons-devel kf6-ki18n-devel kf6-kwindowsystem-devel \
            kdecoration-devel kwin-devel libdrm-devel layer-shell-qt-devel kwayland-devel wayland-devel libepoxy-devel 2>&1 | tail -n 15
        podman exec cjbuild rpm -q kwin-devel kdecoration-devel qt6-qtshadertools-devel kf6-kwindowsystem-devel cargo
        ;;

    sync-src)
        podman exec cjbuild bash -c '
            mkdir -p /tmp/cj-src
            rm -rf /tmp/cj-src/*
            cp -a /src/Cargo.toml /src/Cargo.lock /src/engine.py /src/cli.py /src/docs /src/assets /src/scripts /src/conjunction-core /src/conj-open /src/conj-bundle /src/conj-appd /src/conj-appctl /src/conj-sysd /src/application /src/cj /src/app_sync /src/conjunction-design /src/conj-shelld /src/conjunction-files /src/conjunction-settings /src/conjunction-terminal /src/conjunction-setup /src/conj-notificationd /src/kwin /src/data /src/plasma /src/os /tmp/cj-src/
            find /tmp/cj-src -type f \( -name "*.cpp" -o -name "*.h" -o -name "*.qml" -o -name "*.frag" -o -name "*.vert" -o -name "*.js" -o -name "*.json" -o -name "*.rs" -o -name "*.toml" -o -name "*.sh" -o -name "*.css" -o -name "*.ini" -o -name "*.colors" -o -name "*.conf" -o -name "*.rules" -o -name "*.desktop" -o -name "*.plymouth" -o -name "*.script" -o -name "qmldir" -o -name "CMakeLists.txt" -o -name "kwinrc" -o -name "kdeglobals" \) -exec sed -i "s/\r$//" {} +
        '
        ;;

    build-component)
        comp="$2"
        podman exec cjbuild bash -c "
            set -euo pipefail
            mkdir -p /tmp/stage-out
            BDIR=/tmp/build-${comp}
            cmake -S /tmp/cj-src/${comp} -B \${BDIR} -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr >/dev/null
            cmake --build \${BDIR}
            DESTDIR=/tmp/stage-out cmake --install \${BDIR} >/dev/null
            echo built:${comp}
        "
        ;;

    build-rust)
        podman exec cjbuild bash -c '
            set -euo pipefail
            export CARGO_HOME=/tmp/cargo-home
            export CARGO_TARGET_DIR=/tmp/rust-target
            cd /tmp/cj-src
            cargo build --release --locked
            mkdir -p /tmp/stage-out/usr/bin
            for bin in cj application app_sync conj-bundle conj-appd conj-appctl conj-open conj-sysd; do
                install -Dm755 "/tmp/rust-target/release/${bin}" "/tmp/stage-out/usr/bin/${bin}"
            done
            echo built:rust
        '
        ;;

    stage-configs)
        podman exec cjbuild bash -c '
            set -euo pipefail
            R=/tmp/cj-src
            mkdir -p /tmp/stage-out/usr/share/conjunction/qml /tmp/stage-out/usr/lib64/qt6/qml/QtQuick/Controls
            cp -a "${R}/conjunction-design/qml/QtQuick" /tmp/stage-out/usr/share/conjunction/qml/
            install -Dm755 "${R}/data/conjunction-session" /tmp/stage-out/usr/bin/conjunction-session
            install -Dm755 "${R}/data/conjunction-session-init" /tmp/stage-out/usr/bin/conjunction-session-init
            install -Dm755 "${R}/scripts/dual-boot/conj-reboot-windows.sh" /tmp/stage-out/usr/bin/conj-reboot-windows
            install -Dm755 "${R}/scripts/dual-boot/sync-bt-keys-from-windows.py" /tmp/stage-out/usr/bin/conj-sync-bt-keys
            install -Dm644 "${R}/data/conjunction-kwin-bridge.js" /tmp/stage-out/usr/share/kwin/scripts/conjunction-kwin-bridge/contents/code/main.js
            mkdir -p /tmp/stage-out/usr/share/kwin/effects/conjunction-overview /tmp/stage-out/usr/lib/systemd/user \
                /tmp/stage-out/usr/share/wallpapers/Conjunction /tmp/stage-out/usr/share/conjunction/assets \
                /tmp/stage-out/usr/share/plymouth/themes/conjunction /tmp/stage-out/usr/share/sddm/themes/conjunction \
                /tmp/stage-out/usr/share/polkit-1/actions
            cp -a "${R}/data/conjunction-overview/." /tmp/stage-out/usr/share/kwin/effects/conjunction-overview/
            cp -a "${R}/data/systemd/user/." /tmp/stage-out/usr/lib/systemd/user/
            cp -a "${R}/data/wallpapers/." /tmp/stage-out/usr/share/wallpapers/Conjunction/
            cp -a "${R}/assets/." /tmp/stage-out/usr/share/conjunction/assets/
            cp -a "${R}/data/plymouth-theme/conjunction/." /tmp/stage-out/usr/share/plymouth/themes/conjunction/
            cp -a "${R}/data/sddm-theme/conjunction/." /tmp/stage-out/usr/share/sddm/themes/conjunction/
            install -Dm644 "${R}/data/org.conjunction.packages.policy" /tmp/stage-out/usr/share/polkit-1/actions/org.conjunction.packages.policy
            install -Dm644 "${R}/data/applications/conjunction-setup.desktop" /tmp/stage-out/usr/share/applications/conjunction-setup.desktop
            install -Dm644 "${R}/data/applications/conjunction-windows.desktop" /tmp/stage-out/usr/share/applications/conjunction-windows.desktop
            install -Dm644 "${R}/data/conjunction-files.desktop" /tmp/stage-out/usr/share/applications/conjunction-files.desktop
            install -Dm644 "${R}/data/conjunction-settings.desktop" /tmp/stage-out/usr/share/applications/conjunction-settings.desktop
            install -Dm644 "${R}/data/conjunction-terminal.desktop" /tmp/stage-out/usr/share/applications/conjunction-terminal.desktop
            ln -sfn conjunction-files.desktop /tmp/stage-out/usr/share/applications/org.conjunction.files.desktop
            ln -sfn conjunction-settings.desktop /tmp/stage-out/usr/share/applications/org.conjunction.settings.desktop
            ln -sfn conjunction-terminal.desktop /tmp/stage-out/usr/share/applications/org.conjunction.terminal.desktop
            install -Dm644 "${R}/data/mimeapps.list" /tmp/stage-out/etc/xdg/conjunction-mimeapps.list
            cp -a "${R}/os/files/." /tmp/stage-out/
            install -Dm644 "${R}/plasma/kdeglobals" /tmp/stage-out/etc/xdg/kdeglobals
            install -Dm644 "${R}/plasma/kwinrc" /tmp/stage-out/etc/xdg/kwinrc
            echo staged:configs
        '
        ;;

    deploy-stage)
        vm_ssh 'bootc usr-overlay >/dev/null 2>&1 || true'
        podman exec cjbuild tar -C /tmp/stage-out -cf /tmp/cj-stage.tar usr etc
        podman cp cjbuild:/tmp/cj-stage.tar /tmp/cj-stage.tar
        scp -i "${VM_DIR}/id_ed25519" -P 2222 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR /tmp/cj-stage.tar root@127.0.0.1:/tmp/cj-stage.tar
        vm_ssh 'tar --no-overwrite-dir -C / -xf /tmp/cj-stage.tar && rm -f /tmp/cj-stage.tar'
        rm -f /tmp/cj-stage.tar
        echo "deployed /tmp/stage-out to VM"
        ;;

    restart-session)
        vm_ssh '
            modprobe ntsync 2>/dev/null || true
            udevadm control --reload-rules 2>/dev/null || true
            udevadm trigger /dev/ntsync 2>/dev/null || true
            chmod 0666 /dev/ntsync 2>/dev/null || true
            sysctl --system >/dev/null 2>&1 || true
            dconf update 2>/dev/null || true
            rm -f /home/tester/.config/kdeglobals /home/tester/.config/conjunction/settings.ini /home/tester/.config/kwinrc /home/tester/.config/gtk-3.0/settings.ini /home/tester/.config/gtk-4.0/settings.ini
            cat >/etc/plasmalogin.conf.d/50-vm-test-autologin.conf <<EOF
[Autologin]
User=tester
Session=conjunction.desktop
Relogin=true
EOF
            systemctl daemon-reload
            systemctl restart plasmalogin
        '
        echo "restarted plasmalogin session"
        ;;

    bootc-upgrade)
        vm_ssh 'bootc switch ghcr.io/echo-ilovech3ss/conjunction:latest'
        ;;

    install-vm-extras)
        # Install Bibata-Modern-Classic cursors, VKD3D-Proton 2.14.1, and Windows compat RPMs into the live VM usr-overlay
        vm_ssh '
            set -euo pipefail
            bootc usr-overlay >/dev/null 2>&1 || true
            if [ ! -d /usr/share/icons/Bibata-Modern-Classic ]; then
                curl -fsSL -o /tmp/Bibata-Modern-Classic.tar.xz https://github.com/ful1e5/Bibata_Cursor/releases/download/v2.0.7/Bibata-Modern-Classic.tar.xz
                tar -xJf /tmp/Bibata-Modern-Classic.tar.xz -C /usr/share/icons
                rm -f /tmp/Bibata-Modern-Classic.tar.xz
            fi
            if [ ! -f /usr/share/conjunction/vkd3d-proton/x64/d3d12.dll ]; then
                mkdir -p /usr/share/conjunction/vkd3d-proton/x64 /usr/share/conjunction/vkd3d-proton/x86 /tmp/vkd3d-u
                curl -fsSL -o /tmp/vkd3d.tar.zst https://github.com/HansKristian-Work/vkd3d-proton/releases/download/v2.14.1/vkd3d-proton-2.14.1.tar.zst
                tar --zstd -xf /tmp/vkd3d.tar.zst -C /tmp/vkd3d-u
                cp -a /tmp/vkd3d-u/vkd3d-proton-2.14.1/x64/*.dll /usr/share/conjunction/vkd3d-proton/x64/
                cp -a /tmp/vkd3d-u/vkd3d-proton-2.14.1/x86/*.dll /usr/share/conjunction/vkd3d-proton/x86/
                rm -rf /tmp/vkd3d.tar.zst /tmp/vkd3d-u
            fi
            dnf5 --setopt=fastestmirror=True --setopt=max_parallel_downloads=10 --setopt=install_weak_deps=False install -y --skip-unavailable \
                icoutils 7zip liberation-fonts google-carlito-fonts google-caladea-fonts \
                wine-tahoma-fonts-system wine-times-new-roman-fonts-system mangohud gamescope 2>&1 | tail -n 10
            update-desktop-database /usr/share/applications 2>/dev/null || true
            fc-cache -f 2>/dev/null || true
            echo "vm-extras-installed"
        '
        ;;

    qa-windows)
        vm_ssh "
            set -euo pipefail
            echo '=== WIN STATUS JSON ==='
            ${vm_user_env} /usr/bin/conj-open --win-status
            echo '=== PROVISION DEFAULT PREFIX ==='
            ${vm_user_env} /usr/bin/conj-open --provision-prefix
            ls -la /home/tester/.local/share/conjunction/wine/default/.conjunction-provisioned-v2
            echo '=== VERIFY REGISTRY PATCH ==='
            grep -iE 'AppsUseLightTheme|Segoe UI|Consolas|FontSmoothingType|Managed|Decorated' /home/tester/.local/share/conjunction/wine/default/user.reg /home/tester/.local/share/conjunction/wine/default/system.reg 2>/dev/null | head -n 25 || true
            echo '=== TEST REAL WINDOWS GUI (notepad.exe & winecfg.exe via conj-open) ==='
            killall plasma-systemmonitor conjunction-files conjunction-settings conjunction-terminal 2>/dev/null || true
            # Copy real 64-bit Windows PE executables from Wine system32 to ~/Desktop/WinTest
            mkdir -p /home/tester/Desktop/WinTest
            cp /home/tester/.local/share/conjunction/wine/default/drive_c/windows/system32/notepad.exe /home/tester/Desktop/WinTest/Notepad.exe
            cp /home/tester/.local/share/conjunction/wine/default/drive_c/windows/system32/winecfg.exe /home/tester/Desktop/WinTest/WineConfig.exe
            chown -R tester:tester /home/tester/Desktop/WinTest
            echo '=== TEST conj-bundle pack-windows ==='
            ${vm_user_env} /usr/bin/conj-bundle pack-windows /home/tester/Desktop/WinTest/Notepad.exe --name 'Windows Notepad'
            ls -la '/home/tester/Applications/Windows Notepad.app/Contents/'
            echo '=== TEST REAL WINDOWS .BAT VIA conj-open --wait ==='
            printf '@echo off\r\necho CONJUNCTION_WIN_BAT_OK\r\n' > /home/tester/Desktop/WinTest/hello.bat
            chown tester:tester /home/tester/Desktop/WinTest/hello.bat
            ${vm_user_env} /usr/bin/conj-open --wait /home/tester/Desktop/WinTest/hello.bat
            echo '=== TEST 32-BIT WOW64 + QUARANTINE GUARD ==='
            if [ -f /home/tester/.local/share/conjunction/wine/default/drive_c/windows/syswow64/cmd.exe ]; then
                ${vm_user_env} /usr/bin/conj-open --wait /home/tester/.local/share/conjunction/wine/default/drive_c/windows/syswow64/cmd.exe /c echo CONJUNCTION_WOW64_OK
            fi
            cp /home/tester/Desktop/WinTest/Notepad.exe /home/tester/Desktop/WinTest/Quarantined.exe
            chown tester:tester /home/tester/Desktop/WinTest/Quarantined.exe
            setfattr -n user.conjunction.quarantine -v 1 /home/tester/Desktop/WinTest/Quarantined.exe 2>/dev/null || true
            if setpriv --reuid=1000 --regid=1000 --clear-groups env -i PATH=/usr/local/bin:/usr/bin:/bin HOME=/home/tester USER=tester /usr/bin/conj-open --wait /home/tester/Desktop/WinTest/Quarantined.exe >/tmp/qtest.out 2>&1; then
                echo 'WARN: quarantined exe was not blocked'
            else
                echo "QUARANTINE_BLOCKED_OK: $(head -n 2 /tmp/qtest.out | tr '\n' ' ')"
            fi
            rm -f /home/tester/Desktop/WinTest/Quarantined.exe /tmp/qtest.out
            echo '=== LAUNCH REAL WINDOWS GUI (XWayland + KWin Liquid Glass) ==='
            nohup ${vm_user_env} /usr/bin/conj-open /home/tester/Desktop/WinTest/Notepad.exe </dev/null >/dev/null 2>&1 &
            nohup ${vm_user_env} /usr/bin/conj-open /home/tester/Desktop/WinTest/WineConfig.exe </dev/null >/dev/null 2>&1 &
            sleep 5
        "
        "$0" shot qa-windows-live
        vm_ssh "
            killall notepad.exe winecfg.exe wineserver 2>/dev/null || true
            sleep 0.5
            nohup ${vm_user_env} /usr/bin/conjunction-files --path /home/tester/Desktop/WinTest --quicklook /home/tester/Desktop/WinTest/Notepad.exe </dev/null >/dev/null 2>&1 &
            sleep 3
        "
        "$0" shot qa-files-quicklook-pe
        vm_ssh "
            killall conjunction-files 2>/dev/null || true
            sleep 0.5
            nohup ${vm_user_env} /usr/bin/plasma-systemmonitor </dev/null >/dev/null 2>&1 &
            nohup ${vm_user_env} /usr/bin/conjunction-settings --page windows </dev/null >/dev/null 2>&1 &
            sleep 4
        "
        "$0" shot qa-sysmon-settings-dark
        vm_ssh "
            killall plasma-systemmonitor conjunction-settings 2>/dev/null || true
            sleep 1
            nohup ${vm_user_env} /usr/bin/firefox about:newtab </dev/null >/dev/null 2>&1 &
            sleep 7
        "
        "$0" shot qa-firefox-clean
        vm_ssh "killall firefox firefox-bin 2>/dev/null || true"
        echo "qa-windows complete"
        ;;

    qa-desktop)
        vm_ssh "
            pkill -x plasma-welcome 2>/dev/null || true
            sleep 1
            ${vm_user_env} /usr/bin/qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.conjunction.Settings.toggleControlCenter
            sleep 1
        "
        "$0" shot qa-cc-dark
        vm_ssh "
            ${vm_user_env} /usr/bin/qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.conjunction.Settings.toggleControlCenter
            sleep 0.5
            ${vm_user_env} /usr/bin/qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.conjunction.Settings.toggleSpotlight
            sleep 0.6
            ${vm_user_env} /usr/bin/qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.freedesktop.DBus.Properties.Set org.conjunction.Settings searchQuery '128 * 4 + 12'
            sleep 1
        "
        "$0" shot qa-spotlight-dark
        vm_ssh "
            ${vm_user_env} /usr/bin/qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.conjunction.Settings.toggleSpotlight
            sleep 0.5
            nohup ${vm_user_env} /usr/bin/conjunction-files >/dev/null 2>&1 &
            nohup ${vm_user_env} /usr/bin/conjunction-settings --page windows >/dev/null 2>&1 &
            nohup ${vm_user_env} /usr/bin/conjunction-terminal >/dev/null 2>&1 &
            nohup ${vm_user_env} /usr/bin/plasma-systemmonitor >/dev/null 2>&1 &
            sleep 4
        "
        "$0" shot qa-apps-dark
        vm_ssh "
            ${vm_user_env} /usr/bin/qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.conjunction.Settings.toggleOverview
            sleep 1.2
        "
        "$0" shot qa-mission-control
        vm_ssh "
            ${vm_user_env} /usr/bin/qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.conjunction.Settings.toggleOverview
            sleep 0.8
            ${vm_user_env} /usr/bin/qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.conjunction.Settings.SetSetting appearance.mode light
            sleep 2.5
        "
        "$0" shot qa-apps-light
        vm_ssh "
            ${vm_user_env} /usr/bin/qdbus-qt6 org.conjunction.Settings /org/conjunction/Settings org.conjunction.Settings.SetSetting appearance.mode dark
            sleep 1.5
            pkill -x conjunction-files 2>/dev/null || true
            pkill -x conjunction-settings 2>/dev/null || true
            pkill -x conjunction-terminal 2>/dev/null || true
            pkill -x plasma-systemmonitor 2>/dev/null || true
            nohup ${vm_user_env} /usr/bin/firefox about:blank >/dev/null 2>&1 &
            sleep 5
        "
        "$0" shot qa-firefox-dark
        vm_ssh "pkill -x firefox 2>/dev/null || true"
        echo "qa-desktop complete"
        ;;

    diag)
        vm_ssh "
echo '=== BOOTC ==='
bootc status | grep -E 'image:|version:|Digest|booted' | head -n 12 || true
echo '=== GPU RENDERER ==='
${vm_user_env} /usr/bin/qdbus-qt6 org.kde.KWin /KWin supportInformation 2>&1 | grep -iE 'OpenGL vendor|OpenGL renderer|OpenGL version|Compositing is|Driver:' | head -n 15 || true
echo '=== PIPEWIRE AUDIO ==='
${vm_user_env} /usr/bin/wpctl status 2>&1 | head -n 20 || true
echo '=== SESSION UNITS ==='
systemctl --user -M tester@ list-units 'conj*' --no-pager --no-legend 2>&1 || true
echo '=== NTSYNC ==='
ls -la /dev/ntsync 2>&1 || true
"
        ;;

    *)
        echo "Usage: $0 {start-gpu|stop|wait-ssh|ssh|shot|click|rclick|move|drag|key|setup-buildbox|sync-src|build-component <name>|build-rust|deploy-stage|bootc-upgrade}"
        exit 1
        ;;
esac
