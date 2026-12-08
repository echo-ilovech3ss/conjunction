#!/usr/bin/env bash
# Hard-guarded Conjunction OS partition-only bare-metal installer.
# Installs ONLY into a pre-existing Linux root partition + pre-existing Linux EFI partition
# without modifying GPT partition tables, Windows Dynamic Disk (LDM) volumes, or other drives.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GUARD_PY="${SCRIPT_DIR}/conj_partition_guard.py"

IMAGE="ghcr.io/echo-ilovech3ss/conjunction:nvidia"
TARGET_IMG=""
ROOT_PART=""
EFI_PART=""
AUTO_DETECT=0
DRY_RUN=0
ASSUME_YES=0
ALLOW_NO_LDM=0
ALLOW_LOOP=0
DISABLE_SELINUX=0
USERNAME="shreyas"
USER_PASS=""
ROOT_PASS=""
SSH_KEY_FILE=""
ROOT_MIN_BYTES=""
ROOT_MAX_BYTES=""
EFI_MIN_BYTES=""
EFI_MAX_BYTES=""
EXTRA_KARGS=()

usage() {
    cat <<'EOF'
Usage: install-conjunction-partition.sh [OPTIONS]

Safely replaces ONLY a pre-existing Linux partition with Conjunction OS using
`bootc install to-filesystem`, leaving GPT partition tables, Windows Dynamic
Disk (LDM) partitions (e.g. B:/E:), and separate NVMe Windows drives untouched.

Options:
  --auto                     Auto-detect the unique 512 GiB root + 1 GiB EFI pair
  --root <part>              Target Linux root partition (e.g. /dev/sda2)
  --efi <part>               Target Linux EFI partition (e.g. /dev/sda1)
  --image <ref>              OCI image to install (default: ghcr.io/echo-ilovech3ss/conjunction:nvidia)
  --target-imgref <ref>      Update tracking image for future `bootc upgrade` (default: same as --image)
  --user <name>              Admin user to create in group wheel (default: shreyas)
  --password <pass>          Password for created user (if omitted, prompts interactively)
  --root-password <pass>     Password for root (if omitted, prompts interactively)
  --ssh-key <pubkey_file>    Authorize SSH public key for root and created user
  --karg <arg>               Extra kernel argument passed to bootc install (repeatable)
  --root-min-bytes <bytes>   Override minimum root size guard (default: 500 GiB)
  --root-max-bytes <bytes>   Override maximum root size guard (default: 525 GiB)
  --efi-min-bytes <bytes>    Override minimum EFI size guard (default: 900 MiB)
  --efi-max-bytes <bytes>    Override maximum EFI size guard (default: 1.3 GiB)
  --allow-no-ldm             Do not require sibling LDM Metadata+Data partitions on disk
  --disable-selinux          Pass --disable-selinux (only if needed on non-SELinux installer hosts)
  --dry-run                  Validate all partition guards & print plan without modifying disks
  --yes                      Skip interactive "FORMAT <part>" typing prompt
  -h, --help                 Show this help
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --auto) AUTO_DETECT=1; shift ;;
        --root) ROOT_PART="${2:?}"; shift 2 ;;
        --efi) EFI_PART="${2:?}"; shift 2 ;;
        --image) IMAGE="${2:?}"; shift 2 ;;
        --target-imgref) TARGET_IMG="${2:?}"; shift 2 ;;
        --user) USERNAME="${2:?}"; shift 2 ;;
        --password) USER_PASS="${2:?}"; shift 2 ;;
        --root-password) ROOT_PASS="${2:?}"; shift 2 ;;
        --ssh-key) SSH_KEY_FILE="${2:?}"; shift 2 ;;
        --karg) EXTRA_KARGS+=("${2:?}"); shift 2 ;;
        --root-min-bytes) ROOT_MIN_BYTES="${2:?}"; shift 2 ;;
        --root-max-bytes) ROOT_MAX_BYTES="${2:?}"; shift 2 ;;
        --efi-min-bytes) EFI_MIN_BYTES="${2:?}"; shift 2 ;;
        --efi-max-bytes) EFI_MAX_BYTES="${2:?}"; shift 2 ;;
        --allow-no-ldm) ALLOW_NO_LDM=1; shift ;;
        --allow-loop) ALLOW_LOOP=1; shift ;;
        --disable-selinux) DISABLE_SELINUX=1; shift ;;
        --dry-run) DRY_RUN=1; shift ;;
        --yes) ASSUME_YES=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
done

[ -f "${GUARD_PY}" ] || { echo "Missing companion guard script: ${GUARD_PY}" >&2; exit 1; }

if [ -n "${SSH_KEY_FILE}" ] && [ ! -r "${SSH_KEY_FILE}" ]; then
    echo "SSH public key file not readable: ${SSH_KEY_FILE}" >&2
    exit 1
fi

for tool in python3 lsblk sfdisk blkid; do
    command -v "${tool}" >/dev/null 2>&1 || { echo "Missing required tool: ${tool}" >&2; exit 1; }
done

if [ "${DRY_RUN}" -eq 0 ]; then
    [ "$(id -u)" -eq 0 ] || { echo "Must run as root (use sudo)." >&2; exit 1; }
    for tool in mkfs.btrfs podman mount umount chroot sha256sum; do
        command -v "${tool}" >/dev/null 2>&1 || { echo "Missing required install tool: ${tool}" >&2; exit 1; }
    done
    if [ ! -d /sys/firmware/efi/efivars ]; then
        echo "SAFETY/BOOT ABORT: System is not booted in UEFI mode (/sys/firmware/efi/efivars missing)." >&2
        echo "Reboot your USB stick using the UEFI firmware entry so Conjunction can register its UEFI boot entry cleanly." >&2
        exit 1
    fi
fi

TMPDIR="$(mktemp -d)"
MOUNT_ROOT="/mnt/conjunction-install"
cleanup() {
    set +e
    if mountpoint -q "${MOUNT_ROOT}/boot/efi" 2>/dev/null; then
        umount "${MOUNT_ROOT}/boot/efi"
    fi
    if mountpoint -q "${MOUNT_ROOT}" 2>/dev/null; then
        umount -R "${MOUNT_ROOT}"
    fi
    rm -rf "${TMPDIR}"
}
trap cleanup EXIT

LSBLK_JSON="${TMPDIR}/lsblk.json"
lsblk -J -b -o NAME,PATH,TYPE,SIZE,PTTYPE,PARTTYPE,FSTYPE,PKNAME,MOUNTPOINTS,PARTUUID,LABEL,MODEL,TRAN > "${LSBLK_JSON}"

GUARD_ARGS=(--lsblk-json "${LSBLK_JSON}" --format shell)
if [ "${AUTO_DETECT}" -eq 1 ]; then
    GUARD_ARGS+=(--auto)
else
    [ -n "${ROOT_PART}" ] && [ -n "${EFI_PART}" ] || {
        echo "Specify --auto or both --root <part> and --efi <part>." >&2
        exit 2
    }
    GUARD_ARGS+=(--root "${ROOT_PART}" --efi "${EFI_PART}")
fi
[ -n "${ROOT_MIN_BYTES}" ] && GUARD_ARGS+=(--root-min-bytes "${ROOT_MIN_BYTES}")
[ -n "${ROOT_MAX_BYTES}" ] && GUARD_ARGS+=(--root-max-bytes "${ROOT_MAX_BYTES}")
[ -n "${EFI_MIN_BYTES}" ] && GUARD_ARGS+=(--efi-min-bytes "${EFI_MIN_BYTES}")
[ -n "${EFI_MAX_BYTES}" ] && GUARD_ARGS+=(--efi-max-bytes "${EFI_MAX_BYTES}")
[ "${ALLOW_NO_LDM}" -eq 1 ] && GUARD_ARGS+=(--allow-no-ldm)
[ "${ALLOW_LOOP}" -eq 1 ] && GUARD_ARGS+=(--allow-loop)

GUARD_ENV="${TMPDIR}/guard.env"
python3 "${GUARD_PY}" "${GUARD_ARGS[@]}" > "${GUARD_ENV}"
# shellcheck source=/dev/null
source "${GUARD_ENV}"

TARGET_IMG="${TARGET_IMG:-${IMAGE}}"
TARGET_IMG="${TARGET_IMG#docker://}"

echo "=== Conjunction Partition Guard Passed ==="
echo "Parent disk : ${GUARD_DISK} (${GUARD_DISK_MODEL:-unknown})"
echo "Target ROOT : ${GUARD_ROOT_PART} (PARTUUID=${GUARD_ROOT_PARTUUID}, size=${GUARD_ROOT_SIZE_BYTES} bytes, fs=${GUARD_ROOT_FSTYPE:-none}) -> WILL BE FORMATTED BTRFS"
echo "Target EFI  : ${GUARD_EFI_PART} (PARTUUID=${GUARD_EFI_PARTUUID}, size=${GUARD_EFI_SIZE_BYTES} bytes) -> MOUNT ONLY (NOT reformatted)"
echo "Admin user  : ${USERNAME} (wheel)"
echo "Image       : ${IMAGE} (tracking docker://${TARGET_IMG})"
echo ""
sfdisk -d "${GUARD_DISK}"

if [ "${DRY_RUN}" -eq 1 ]; then
    echo ""
    echo "[DRY-RUN] No disk bytes written."
    exit 0
fi

# Save exact pre-install GPT partition table so we prove ZERO partitions moved/changed.
PRE_SFDISK="${TMPDIR}/pre.sfdisk"
PRE_GPT_SHA="$(sfdisk -d "${GUARD_DISK}" | tee "${PRE_SFDISK}" | sha256sum | awk '{print $1}')"

if [ "${ASSUME_YES}" -ne 1 ]; then
    echo ""
    echo "Type exactly 'FORMAT ${GUARD_ROOT_PART}' to continue (Ctrl+C to abort):"
    read -r CONFIRM
    if [ "${CONFIRM}" != "FORMAT ${GUARD_ROOT_PART}" ]; then
        echo "Aborted by user." >&2
        exit 1
    fi
fi

# Prompt passwords upfront if interactive & omitted, so install doesn't stall after formatting.
if [ -z "${USER_PASS}" ]; then
    read -r -s -p "Enter password for user '${USERNAME}': " USER_PASS; echo
    read -r -s -p "Confirm password for '${USERNAME}': " USER_PASS2; echo
    [ "${USER_PASS}" = "${USER_PASS2}" ] && [ -n "${USER_PASS}" ] || { echo "Passwords do not match or empty." >&2; exit 1; }
fi
if [ -z "${ROOT_PASS}" ]; then
    read -r -s -p "Enter password for 'root' (leave empty to match '${USERNAME}'): " ROOT_PASS; echo
    ROOT_PASS="${ROOT_PASS:-${USER_PASS}}"
fi

echo "Formatting ONLY ${GUARD_ROOT_PART} as btrfs..."
ROOT_UUID="$(cat /proc/sys/kernel/random/uuid)"
mkfs.btrfs -f -U "${ROOT_UUID}" -L conjunction "${GUARD_ROOT_PART}"
udevadm settle 2>/dev/null || sleep 1

echo "Mounting ${GUARD_ROOT_PART} (UUID=${ROOT_UUID}) -> ${MOUNT_ROOT} and ${GUARD_EFI_PART} -> ${MOUNT_ROOT}/boot/efi..."
mkdir -p "${MOUNT_ROOT}"
mount "${GUARD_ROOT_PART}" "${MOUNT_ROOT}"
mkdir -p "${MOUNT_ROOT}/boot/efi"
mount "${GUARD_EFI_PART}" "${MOUNT_ROOT}/boot/efi"

if ! podman image exists "${IMAGE}"; then
    echo "Pulling ${IMAGE}..."
    podman pull "${IMAGE}"
fi

BOOTC_ARGS=(
    bootc install to-filesystem
    --skip-finalize
    --root-mount-spec "UUID=${ROOT_UUID}"
    --target-imgref "${TARGET_IMG}"
)
[ "${DISABLE_SELINUX}" -eq 1 ] && BOOTC_ARGS+=(--disable-selinux)

CONTAINER_EXTRA_MOUNTS=()
if [ -d /sys/firmware/efi ]; then
    CONTAINER_EXTRA_MOUNTS+=(-v /sys/firmware/efi:/sys/firmware/efi)
fi
if [ -n "${SSH_KEY_FILE}" ]; then
    cp "${SSH_KEY_FILE}" "${TMPDIR}/root_authorized_keys"
    chmod 0600 "${TMPDIR}/root_authorized_keys"
    CONTAINER_EXTRA_MOUNTS+=(-v "${TMPDIR}/root_authorized_keys:/tmp/root_authorized_keys:ro")
    BOOTC_ARGS+=(--root-ssh-authorized-keys /tmp/root_authorized_keys)
fi
for karg in "${EXTRA_KARGS[@]}"; do
    BOOTC_ARGS+=(--karg "${karg}")
done
BOOTC_ARGS+=("${MOUNT_ROOT}")

echo "Installing Conjunction OS onto ${GUARD_ROOT_PART} (bootc install to-filesystem)..."
podman run --rm --privileged --pid=host \
    --security-opt label=disable \
    -v /dev:/dev \
    -v "${MOUNT_ROOT}:${MOUNT_ROOT}" \
    -v /var/lib/containers:/var/lib/containers \
    "${CONTAINER_EXTRA_MOUNTS[@]+"${CONTAINER_EXTRA_MOUNTS[@]}"}" \
    "${IMAGE}" \
    "${BOOTC_ARGS[@]}"

DEPLOY_DIR="$(find "${MOUNT_ROOT}/ostree/deploy/default/deploy" -maxdepth 1 -mindepth 1 -type d ! -name '*.origin' | head -n 1)"
[ -n "${DEPLOY_DIR}" ] || { echo "Failed to locate ostree deployment directory under ${MOUNT_ROOT}." >&2; exit 1; }

# Bind stateroot /var so /home -> var/home and /root -> var/roothome write into persistent deployment state,
# and /dev, /proc, /sys so chpasswd (PAM) and restorecon (selinuxfs) operate cleanly inside chroot.
mount --bind "${MOUNT_ROOT}/ostree/deploy/default/var" "${DEPLOY_DIR}/var"
for sysdir in dev proc sys; do
    mount --rbind "/${sysdir}" "${DEPLOY_DIR}/${sysdir}"
    mount --make-rslave "${DEPLOY_DIR}/${sysdir}"
done

chroot "${DEPLOY_DIR}" /usr/sbin/useradd -m -G wheel -s /bin/bash "${USERNAME}"
printf '%s:%s\n' "${USERNAME}" "${USER_PASS}" | chroot "${DEPLOY_DIR}" /usr/sbin/chpasswd
printf 'root:%s\n' "${ROOT_PASS}" | chroot "${DEPLOY_DIR}" /usr/sbin/chpasswd

if [ -n "${SSH_KEY_FILE}" ]; then
    USER_HOME_REL="$(chroot "${DEPLOY_DIR}" getent passwd "${USERNAME}" | cut -d: -f6)"
    mkdir -p "${DEPLOY_DIR}${USER_HOME_REL}/.ssh"
    cp "${SSH_KEY_FILE}" "${DEPLOY_DIR}${USER_HOME_REL}/.ssh/authorized_keys"
    chmod 0700 "${DEPLOY_DIR}${USER_HOME_REL}/.ssh"
    chmod 0600 "${DEPLOY_DIR}${USER_HOME_REL}/.ssh/authorized_keys"
    USER_UID="$(chroot "${DEPLOY_DIR}" id -u "${USERNAME}")"
    USER_GID="$(chroot "${DEPLOY_DIR}" id -g "${USERNAME}")"
    chown -R "${USER_UID}:${USER_GID}" "${DEPLOY_DIR}${USER_HOME_REL}/.ssh"
fi

if chroot "${DEPLOY_DIR}" command -v restorecon >/dev/null 2>&1; then
    chroot "${DEPLOY_DIR}" restorecon -RF /var/home /var/roothome /etc/passwd /etc/shadow /etc/group /etc/gshadow 2>/dev/null || true
fi

for sysdir in sys proc dev var; do
    umount -R "${DEPLOY_DIR}/${sysdir}" 2>/dev/null || umount -l "${DEPLOY_DIR}/${sysdir}"
done
sync

# Verify GPT partition table remained byte-for-byte identical.
POST_GPT_SHA="$(sfdisk -d "${GUARD_DISK}" | sha256sum | awk '{print $1}')"
if [ "${PRE_GPT_SHA}" != "${POST_GPT_SHA}" ]; then
    echo "CRITICAL: GPT partition table digest changed (${PRE_GPT_SHA} != ${POST_GPT_SHA})!" >&2
    exit 1
fi

umount "${MOUNT_ROOT}/boot/efi"
umount -R "${MOUNT_ROOT}"

echo ""
echo "=== Install Complete (GPT Partition Table Verified Unchanged: ${POST_GPT_SHA}) ==="
echo "User '${USERNAME}' (wheel/sudo) and 'root' are ready. Reboot to start Conjunction OS."
