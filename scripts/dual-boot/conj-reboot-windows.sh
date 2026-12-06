#!/usr/bin/env bash
# Zero-BIOS one-shot UEFI BootNext switcher from Conjunction OS -> Windows Boot Manager
# Designed for Bluetooth-only keyboard/mouse setups where firmware/GRUB input is unavailable.
set -euo pipefail

MODE="reboot"
case "${1:-}" in
    --check) MODE="check" ;;
    --dry-run) MODE="dry-run" ;;
    --help|-h)
        echo "Usage: conj-reboot-windows [--check | --dry-run]"
        exit 0
        ;;
esac

if ! command -v efibootmgr >/dev/null 2>&1; then
    echo "efibootmgr is not installed" >&2
    exit 2
fi

WIN_BOOT_NUM="$(efibootmgr 2>/dev/null | sed -n 's/^Boot\([0-9A-Fa-f]\{4\}\)\*\?[[:space:]]\+Windows Boot Manager.*/\1/p' | head -n 1)"

if [ -z "${WIN_BOOT_NUM}" ]; then
    echo "Windows Boot Manager UEFI entry not found." >&2
    exit 1
fi

if [ "${MODE}" = "check" ]; then
    echo "Boot${WIN_BOOT_NUM}"
    exit 0
fi

if [ "${MODE}" = "dry-run" ]; then
    echo "efibootmgr --bootnext ${WIN_BOOT_NUM} && systemctl reboot"
    exit 0
fi

if [ "$(id -u)" -ne 0 ]; then
    exec pkexec /usr/bin/conj-reboot-windows
fi

efibootmgr --bootnext "${WIN_BOOT_NUM}" >/dev/null
exec systemctl reboot
