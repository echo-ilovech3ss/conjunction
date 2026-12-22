#!/usr/bin/bash
# Usage: detect-source.sh OUTPUT.ks
# Writes the kickstart payload lines for this PC: bundled image if the media has
# one, otherwise the right image from the registry. Never touches disks.
set -u
out="${1:?output file}"
SYSFS="${CONJ_SYSFS:-/sys}"
CMDLINE="${CONJ_CMDLINE:-/proc/cmdline}"
BUNDLE="${CONJ_BUNDLE:-/run/install/repo/conjunction-image}"
ENV_FILE="${CONJ_ENV:-/usr/share/anaconda/conjunction.env}"

IMAGE_STANDARD=ghcr.io/echo-ilovech3ss/conjunction:stable
IMAGE_NVIDIA=ghcr.io/echo-ilovech3ss/conjunction:stable-nvidia
# shellcheck disable=SC1090
[ -r "$ENV_FILE" ] && . "$ENV_FILE"

# Display controllers (PCI class 0x03) from NVIDIA with a Turing or newer device ID.
has_supported_nvidia() {
    local dev class vendor id
    for dev in "$SYSFS"/bus/pci/devices/*; do
        [ -r "$dev/class" ] || continue
        read -r class < "$dev/class"; read -r vendor < "$dev/vendor"; read -r id < "$dev/device"
        [[ "$class" == 0x03* && "$vendor" == 0x10de ]] || continue
        (( id >= 0x1e00 )) && return 0
    done
    return 1
}

# The last byte of the SecureBoot EFI variable is 1 when it is on.
secure_boot_on() {
    local var
    for var in "$SYSFS"/firmware/efi/efivars/SecureBoot-*; do
        [ -r "$var" ] || return 1
        [ "$(tail -c1 "$var" | od -An -tu1 | tr -d ' ')" = 1 ] && return 0
    done
    return 1
}

target="$IMAGE_STANDARD"
if [ "$(uname -m)" = x86_64 ] && has_supported_nvidia; then
    if secure_boot_on; then
        echo "NVIDIA card found, but Secure Boot is on: using the standard image"
    else
        echo "NVIDIA card found: using the NVIDIA image"
        target="$IMAGE_NVIDIA"
    fi
fi
for arg in $(cat "$CMDLINE"); do
    case "$arg" in conj.image=*) target="${arg#conj.image=}" ;; esac
done

if [ -e "$BUNDLE/index.json" ]; then
    # The media carries the standard image. Install that, then point updates at the registry.
    # First-run setup offers the NVIDIA driver once the PC is online.
    cat > "$out" <<KS
ostreecontainer --url=$BUNDLE --transport=oci --no-signature-verification
%post --erroronfail
bootc switch --mutate-in-place --transport registry $IMAGE_STANDARD
%end
KS
else
    echo "ostreecontainer --url=$target --transport=registry --no-signature-verification" > "$out"
fi
# Always start the desktop. Anaconda picks a text login after a text-mode install.
sed -i '1i xconfig --startxonboot' "$out"
echo "Selected:"; cat "$out"
