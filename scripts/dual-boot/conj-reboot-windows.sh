#!/usr/bin/env bash
# "Restart into Windows" for Conjunction OS (installed as /usr/bin/conj-reboot-windows).
#
# Sets a one-shot UEFI BootNext to the Windows Boot Manager entry and reboots, so the
# firmware starts Windows directly: no BIOS menu, no GRUB menu, no keyboard needed
# (the owner's Bluetooth keyboard does not work before an OS is running). Firmware
# BootNext also keeps BitLocker's TPM measurements identical to a normal Windows boot,
# which chainloading bootmgfw.efi from GRUB/shim would not.
#
# The entry lookup (label AND \EFI\Microsoft\Boot\bootmgfw.efi loader path) lives in
# conj-dualboot (scripts/dual-boot/conj_dualboot.py). Nothing is ever deleted.
set -euo pipefail

DUALBOOT="${CONJ_DUALBOOT:-/usr/bin/conj-dualboot}"
CONFIRM=0
ARGS=()

for arg in "$@"; do
    case "${arg}" in
        --check|--dry-run|--no-reboot) ARGS+=("${arg}") ;;
        --confirm) CONFIRM=1 ;;
        --help|-h)
            echo "Usage: conj-reboot-windows [--confirm] [--check | --dry-run | --no-reboot]"
            exit 0
            ;;
        *) echo "Unknown option: ${arg}" >&2; exit 2 ;;
    esac
done

# Read-only modes need no privileges.
for arg in "${ARGS[@]+"${ARGS[@]}"}"; do
    case "${arg}" in
        --check|--dry-run) exec "${DUALBOOT}" reboot-windows "${ARGS[@]}" ;;
    esac
done

if [ "${CONFIRM}" -eq 1 ] && [ -n "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ] && command -v kdialog >/dev/null 2>&1; then
    # Fail early (before asking) if there is no Windows entry to switch to.
    if ! WIN="$("${DUALBOOT}" reboot-windows --check 2>&1)"; then
        kdialog --title "Restart into Windows" --error "Windows Boot Manager was not found in the firmware boot entries.\n\n${WIN}"
        exit 1
    fi
    kdialog --title "Restart into Windows" \
        --warningcontinuecancel "Save your work. The computer will restart straight into Windows." \
        --continue-label "Restart" || exit 0
fi

if [ "$(id -u)" -ne 0 ]; then
    # Polkit action org.conjunction.dualboot.reboot-windows (allow_active=yes).
    exec pkexec /usr/bin/conj-reboot-windows "${ARGS[@]+"${ARGS[@]}"}"
fi

exec "${DUALBOOT}" reboot-windows "${ARGS[@]+"${ARGS[@]}"}"
