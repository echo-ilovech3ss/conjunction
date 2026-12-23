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
DEFAULT_OS="windows"
RTC_MODE="auto"
TIMEZONE=""
PODMAN_ROOT=""
SOURCE_IMGREF=""
LOCK_ROOT=0
DUALBOOT_PY="${SCRIPT_DIR}/conj_dualboot.py"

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
  --default-os <os>          Firmware default when nobody touches the PC: windows (default) | conjunction
  --rtc <mode>               Hardware clock: auto (default; LOCAL if Windows found) | local | utc
  --timezone <tz>            e.g. Asia/Kolkata (default: the live system's timezone, else Asia/Kolkata)
  --podman-root <dir>        Container storage for the ~11 GB image pull (use a USB/external disk when
                             the live session's RAM overlay is too small; never a Windows volume)
  --source-imgref <ref>      Run this system's own bootc and read the image from <ref> while installing, e.g.
                             docker://ghcr.io/... or oci:/run/install/repo/conjunction-image. Needs no podman
                             and no space for a copy of the image. Use with --target-imgref.
  --lock-root                No root password; the created user has sudo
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
        --default-os) DEFAULT_OS="${2:?}"; shift 2 ;;
        --rtc) RTC_MODE="${2:?}"; shift 2 ;;
        --timezone) TIMEZONE="${2:?}"; shift 2 ;;
        --podman-root) PODMAN_ROOT="${2:?}"; shift 2 ;;
        --source-imgref) SOURCE_IMGREF="${2:?}"; shift 2 ;;
        --lock-root) LOCK_ROOT=1; shift ;;
        --dry-run) DRY_RUN=1; shift ;;
        --yes) ASSUME_YES=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
done

[ -f "${GUARD_PY}" ] || { echo "Missing companion guard script: ${GUARD_PY}" >&2; exit 1; }
[ -f "${DUALBOOT_PY}" ] || { echo "Missing companion script: ${DUALBOOT_PY}" >&2; exit 1; }
case "${DEFAULT_OS}" in windows|conjunction) ;; *) echo "--default-os must be windows or conjunction" >&2; exit 2 ;; esac
case "${RTC_MODE}" in auto|local|utc) ;; *) echo "--rtc must be auto, local or utc" >&2; exit 2 ;; esac
if [ -z "${TIMEZONE}" ]; then
    TIMEZONE="$(timedatectl show -p Timezone --value 2>/dev/null || true)"
    case "${TIMEZONE}" in ""|UTC|Etc/UTC) TIMEZONE="Asia/Kolkata" ;; esac
fi
[ -e "/usr/share/zoneinfo/${TIMEZONE}" ] || { echo "Unknown timezone: ${TIMEZONE}" >&2; exit 2; }
PODMAN=(podman)
if [ -n "${PODMAN_ROOT}" ]; then
    mkdir -p "${PODMAN_ROOT}"
    PODMAN=(podman --root "${PODMAN_ROOT}")
fi

if [ -n "${SSH_KEY_FILE}" ] && [ ! -r "${SSH_KEY_FILE}" ]; then
    echo "SSH public key file not readable: ${SSH_KEY_FILE}" >&2
    exit 1
fi

for tool in python3 lsblk sfdisk blkid; do
    command -v "${tool}" >/dev/null 2>&1 || { echo "Missing required tool: ${tool}" >&2; exit 1; }
done

if [ "${DRY_RUN}" -eq 0 ]; then
    [ "$(id -u)" -eq 0 ] || { echo "Must run as root (use sudo)." >&2; exit 1; }
    if [ -n "${SOURCE_IMGREF}" ]; then image_tools=(bootc skopeo); else image_tools=(podman); fi
    for tool in mkfs.ext4 "${image_tools[@]}" mount umount chroot sha256sum efibootmgr; do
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
echo "Target ROOT : ${GUARD_ROOT_PART} (PARTUUID=${GUARD_ROOT_PARTUUID}, size=${GUARD_ROOT_SIZE_BYTES} bytes, fs=${GUARD_ROOT_FSTYPE:-none}) -> WILL BE FORMATTED"
echo "Target EFI  : ${GUARD_EFI_PART} (PARTUUID=${GUARD_EFI_PARTUUID}, size=${GUARD_EFI_SIZE_BYTES} bytes) -> MOUNT ONLY (NOT reformatted)"
echo "Admin user  : ${USERNAME} (wheel)"
echo "Image       : ${SOURCE_IMGREF:-${IMAGE}} (tracking docker://${TARGET_IMG})"
echo "Default OS  : ${DEFAULT_OS} (firmware BootOrder; the other OS is reached via one-shot BootNext)"
echo "Timezone    : ${TIMEZONE}"
echo ""
sfdisk -d "${GUARD_DISK}"
echo ""
python3 "${DUALBOOT_PY}" rtc --mode "${RTC_MODE}" --root "${TMPDIR}/rtc-preview" --lsblk-json "${LSBLK_JSON}" || true
if command -v efibootmgr >/dev/null 2>&1 && [ -d /sys/firmware/efi ]; then
    echo ""
    echo "Current firmware boot entries (nothing is deleted; only BootOrder is rearranged):"
    efibootmgr -v || true
fi

if [ "${DRY_RUN}" -eq 1 ]; then
    echo ""
    echo "[DRY-RUN] No disk bytes written."
    exit 0
fi

# Save exact pre-install partition tables of EVERY disk (the Windows NVMe included) so we
# prove afterwards that zero partitions moved/changed anywhere.
disk_table_digests() {
    local d
    for d in $(lsblk -dn -o PATH,TYPE | awk '$2 == "disk" {print $1}'); do
        printf '%s %s\n' "${d}" "$(sfdisk -d "${d}" 2>/dev/null | sha256sum | awk '{print $1}')"
    done
}
PRE_SFDISK="${TMPDIR}/pre.sfdisk"
PRE_GPT_SHA="$(sfdisk -d "${GUARD_DISK}" | tee "${PRE_SFDISK}" | sha256sum | awk '{print $1}')"
PRE_ALL_DISKS="$(disk_table_digests)"
EFI_PRE="${TMPDIR}/efibootmgr-pre.txt"
efibootmgr -v > "${EFI_PRE}"
WIN_ENTRY_PRE="$(python3 "${DUALBOOT_PY}" reboot-windows --check 2>/dev/null || true)"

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
if [ -z "${ROOT_PASS}" ] && [ "${LOCK_ROOT}" -eq 0 ]; then
    read -r -s -p "Enter password for 'root' (leave empty to match '${USERNAME}'): " ROOT_PASS; echo
    ROOT_PASS="${ROOT_PASS:-${USER_PASS}}"
fi

# Find out that the image can't be read while everything is still on the disk, not after erasing it.
if [ -n "${SOURCE_IMGREF}" ]; then
    echo "Checking that the system image can be read..."
    skopeo inspect --raw "${SOURCE_IMGREF}" >/dev/null
fi

# ext4, not btrfs: GRUB can only count failed starts (and go back to the previous version) on ext4.
echo "Formatting ONLY ${GUARD_ROOT_PART} as ext4..."
ROOT_UUID="$(cat /proc/sys/kernel/random/uuid)"
mkfs.ext4 -q -F -U "${ROOT_UUID}" -L conjunction "${GUARD_ROOT_PART}"
udevadm settle 2>/dev/null || sleep 1

echo "Mounting ${GUARD_ROOT_PART} (UUID=${ROOT_UUID}) -> ${MOUNT_ROOT} and ${GUARD_EFI_PART} -> ${MOUNT_ROOT}/boot/efi..."
mkdir -p "${MOUNT_ROOT}"
mount "${GUARD_ROOT_PART}" "${MOUNT_ROOT}"
mkdir -p "${MOUNT_ROOT}/boot/efi"
mount "${GUARD_EFI_PART}" "${MOUNT_ROOT}/boot/efi"

# Second, independent check that this is NOT the Windows ESP (the guard already checks
# disk + size): a Windows ESP holds the Windows Boot Manager.
if find "${MOUNT_ROOT}/boot/efi" -maxdepth 4 -ipath '*/efi/microsoft/boot/bootmgfw.efi' | grep -q .; then
    echo "SAFETY ABORT: ${GUARD_EFI_PART} contains EFI/Microsoft/Boot/bootmgfw.efi (a Windows ESP)." >&2
    echo "Conjunction must use its own ESP on the HDD; the Windows ESP is never written." >&2
    exit 1
fi
ESP_FREE_KB="$(df -Pk "${MOUNT_ROOT}/boot/efi" | awk 'NR==2 {print $4}')"
if [ "${ESP_FREE_KB:-0}" -lt 65536 ]; then
    echo "SAFETY ABORT: only ${ESP_FREE_KB} KiB free on ${GUARD_EFI_PART}; need >= 64 MiB for shim/GRUB." >&2
    exit 1
fi
echo "Existing loaders on ${GUARD_EFI_PART} (left in place; old Arch loaders become unused):"
find "${MOUNT_ROOT}/boot/efi" -maxdepth 3 -iname '*.efi' -printf '  %P\n' || true

if [ -z "${SOURCE_IMGREF}" ] && ! "${PODMAN[@]}" image exists "${IMAGE}"; then
    echo "Pulling ${IMAGE}..."
    "${PODMAN[@]}" pull "${IMAGE}"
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
    if [ -n "${SOURCE_IMGREF}" ]; then
        BOOTC_ARGS+=(--root-ssh-authorized-keys "${TMPDIR}/root_authorized_keys")
    else
        CONTAINER_EXTRA_MOUNTS+=(-v "${TMPDIR}/root_authorized_keys:/tmp/root_authorized_keys:ro")
        BOOTC_ARGS+=(--root-ssh-authorized-keys /tmp/root_authorized_keys)
    fi
fi
for karg in "${EXTRA_KARGS[@]}"; do
    BOOTC_ARGS+=(--karg "${karg}")
done
BOOTC_ARGS+=("${MOUNT_ROOT}")

echo "Installing Conjunction OS onto ${GUARD_ROOT_PART} (bootc install to-filesystem)..."
if [ -n "${SOURCE_IMGREF}" ]; then
    # The same way Fedora's installer runs bootc from its live system.
    if [ ! -e /etc/ostree/prepare-root.conf ]; then
        mkdir -p /etc/ostree
        printf '[ostree]\nsysroot=/sysroot\n' > /etc/ostree/prepare-root.conf
    fi
    bootc install to-filesystem --bootloader=grub --stateroot=default --source-imgref "${SOURCE_IMGREF}" "${BOOTC_ARGS[@]:3}"
else
    # bootc reads the image from container storage, so mount whichever store we pulled into.
    CONTAINER_STORAGE="${PODMAN_ROOT:-/var/lib/containers/storage}"
    "${PODMAN[@]}" run --rm --privileged --pid=host \
        --security-opt label=disable \
        -v /dev:/dev \
        -v "${MOUNT_ROOT}:${MOUNT_ROOT}" \
        -v "${CONTAINER_STORAGE}:/var/lib/containers/storage" \
        "${CONTAINER_EXTRA_MOUNTS[@]+"${CONTAINER_EXTRA_MOUNTS[@]}"}" \
        "${IMAGE}" \
        "${BOOTC_ARGS[@]}"
fi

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
if [ "${LOCK_ROOT}" -eq 1 ]; then
    chroot "${DEPLOY_DIR}" /usr/sbin/usermod -L root
else
    printf 'root:%s\n' "${ROOT_PASS}" | chroot "${DEPLOY_DIR}" /usr/sbin/chpasswd
fi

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

# Dual-boot policy, clock and timezone for the new system (written into the deployment's /etc).
mkdir -p "${DEPLOY_DIR}/etc/conjunction"
cat > "${DEPLOY_DIR}/etc/conjunction/dual-boot.conf" <<EOF
# Written by install-conjunction-partition.sh; defaults in /usr/share/conjunction/dual-boot.conf
DEFAULT_OS=${DEFAULT_OS}
RTC_MODE=${RTC_MODE}
EOF
# /etc/adjtime LOCAL when Windows is present (Windows keeps the RTC in local time).
python3 "${DUALBOOT_PY}" rtc --apply --mode "${RTC_MODE}" --root "${DEPLOY_DIR}" --lsblk-json "${LSBLK_JSON}"
ln -sfn "../usr/share/zoneinfo/${TIMEZONE}" "${DEPLOY_DIR}/etc/localtime"
INSTALL_RECORD="${MOUNT_ROOT}/ostree/deploy/default/var/lib/conjunction/install"
mkdir -p "${INSTALL_RECORD}"
cp "${EFI_PRE}" "${INSTALL_RECORD}/efibootmgr-before-install.txt"
cp "${PRE_SFDISK}" "${INSTALL_RECORD}/sfdisk-before-install.txt"

# `command -v` is a shell builtin (chroot cannot exec it), so test the binary path instead;
# the old check always failed and restorecon never ran.
if [ -x "${DEPLOY_DIR}/usr/sbin/restorecon" ]; then
    chroot "${DEPLOY_DIR}" /usr/sbin/restorecon -RF /var/home /var/roothome /etc/passwd /etc/shadow /etc/group /etc/gshadow \
        /etc/adjtime /etc/localtime /etc/conjunction 2>/dev/null || true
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

POST_ALL_DISKS="$(disk_table_digests)"
if [ "${PRE_ALL_DISKS}" != "${POST_ALL_DISKS}" ]; then
    echo "CRITICAL: a partition table changed on some disk:" >&2
    diff <(echo "${PRE_ALL_DISKS}") <(echo "${POST_ALL_DISKS}") >&2 || true
    exit 1
fi

# Firmware boot entries. bootc ran bootupd with --update-firmware, which (re)creates the
# shim entry, puts it FIRST and deletes only entries carrying its own label. Verify the
# Windows entry survived, create our entry if bootupd could not, then apply the policy.
EFI_POST="${TMPDIR}/efibootmgr-post.txt"
efibootmgr -v > "${EFI_POST}"
if [ -n "${WIN_ENTRY_PRE}" ] && ! python3 "${DUALBOOT_PY}" reboot-windows --check >/dev/null 2>&1; then
    echo "CRITICAL: the Windows Boot Manager NVRAM entry (${WIN_ENTRY_PRE}) is gone." >&2
    echo "Windows itself is untouched. Recreate the entry from Windows recovery: bcdboot C:\\Windows" >&2
    exit 1
fi
if ! grep -qiE '\\EFI\\fedora\\shimx64\.efi' "${EFI_POST}"; then
    EFI_PARTNUM="$(cat "/sys/class/block/$(basename "${GUARD_EFI_PART}")/partition")"
    echo "No Conjunction firmware entry found; creating one on ${GUARD_DISK} partition ${EFI_PARTNUM}."
    efibootmgr -q --create --disk "${GUARD_DISK}" --part "${EFI_PARTNUM}" \
        --loader '\EFI\fedora\shimx64.efi' --label 'Conjunction'
fi
python3 "${DUALBOOT_PY}" boot-order --apply --default "${DEFAULT_OS}" --esp-partuuid "${GUARD_EFI_PARTUUID}" || \
    echo "WARNING: could not apply the boot order; conj-boot-order.service retries at every boot." >&2
efibootmgr -v > "${INSTALL_RECORD}/efibootmgr-after-install.txt" || true

umount "${MOUNT_ROOT}/boot/efi"
umount -R "${MOUNT_ROOT}"

echo ""
echo "=== Install Complete (GPT Partition Table Verified Unchanged: ${POST_GPT_SHA}) ==="
echo "User '${USERNAME}' (wheel/sudo) and 'root' are ready."
if [ "${DEFAULT_OS}" = "windows" ]; then
    echo "The PC still starts Windows by default. To start Conjunction once, with no BIOS menu:"
    echo "  sudo python3 ${DUALBOOT_PY} status     # note conjunction_entry, e.g. 0003"
    echo "  sudo efibootmgr --bootnext 0003 && sudo systemctl reboot"
    echo "Later, switch from Windows with scripts/dual-boot/Reboot-To-Conjunction.ps1."
fi
