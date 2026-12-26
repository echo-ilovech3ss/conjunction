#!/usr/bin/env bash
# Open drives on Windows dynamic disks, read-only by default (installed as
# /usr/bin/conj-ldm-mount). All logic lives in conj_ldm_mount.py, which needs
# conj_ntfs_check.py next to it. Reading a disk needs root, so ask for it here.
set -euo pipefail

SELF="$(readlink -f "${BASH_SOURCE[0]}")"
SCRIPT="$(dirname "${SELF}")/conj_ldm_mount.py" # source checkout
[ -f "${SCRIPT}" ] || SCRIPT=/usr/lib/conjunction/conj_ldm_mount.py

for arg in "$@"; do
    case "${arg}" in
        -h|--help) exec python3 -I "${SCRIPT}" --help ;;
    esac
done

if [ "$(id -u)" -ne 0 ]; then
    exec pkexec "${SELF}" "$@"
fi
exec python3 -I "${SCRIPT}" "$@"
