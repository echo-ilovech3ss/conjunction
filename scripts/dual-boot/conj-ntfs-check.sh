#!/usr/bin/env bash
# Check (and optionally mount) a Windows NTFS drive (installed as /usr/bin/conj-ntfs-check).
# All logic lives in conj_ntfs_check.py. Reading a disk needs root, so ask for it here.
set -euo pipefail

SELF="$(readlink -f "${BASH_SOURCE[0]}")"
SCRIPT="$(dirname "${SELF}")/conj_ntfs_check.py" # source checkout
[ -f "${SCRIPT}" ] || SCRIPT=/usr/lib/conjunction/conj_ntfs_check.py

for arg in "$@"; do
    case "${arg}" in
        -h|--help) exec python3 -I "${SCRIPT}" --help ;;
    esac
done

if [ "$(id -u)" -ne 0 ]; then
    exec pkexec "${SELF}" "$@"
fi
exec python3 -I "${SCRIPT}" "$@"
