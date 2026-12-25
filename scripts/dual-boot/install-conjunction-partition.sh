#!/usr/bin/env bash
# Hard-guarded Conjunction OS partition-only bare-metal installer.
# Installs ONLY into a pre-existing Linux root partition + pre-existing Linux EFI partition
# without modifying GPT partition tables, Windows Dynamic Disk (LDM) volumes, or other drives.
set -euo pipefail

# Older callers (os/installer/replace/conjunction-replace) still pass --password. Start over
# with the passwords in a pipe, so `ps` doesn't show them for the length of the install.
hide_password_args() {
    local user_pass="" root_pass="" found=0 fd kept=()
    while [ $# -gt 0 ]; do
        case "$1" in
            --password) user_pass="${2:?--password needs a value}"; found=1; shift 2 ;;
            --root-password) root_pass="${2:?--root-password needs a value}"; found=1; shift 2 ;;
            *) kept+=("$1"); shift ;;
        esac
    done
    [ "${found}" -eq 1 ] || return 0
    echo "NOTE: --password and --root-password are deprecated; use --password-stdin." >&2
    exec {fd}<<<"${user_pass}"$'\n'"${root_pass}"
    exec bash "${BASH_SOURCE[0]}" ${kept[@]+"${kept[@]}"} --password-fd "${fd}"
}
hide_password_args "$@"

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
PROFILE=""
USERNAME=""
USER_PASS=""
ROOT_PASS=""
PASSWORD_FD=""
SSH_KEY_FILE=""
ROOT_MIN_BYTES=""
ROOT_MAX_BYTES=""
EFI_MIN_BYTES=""
EFI_MAX_BYTES=""
EXTRA_KARGS=()
DEFAULT_OS="windows"
RTC_MODE="auto"
TIMEZONE=""
TIMEZONE_FALLBACK="UTC"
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

Choose the target with --profile, with --auto, or with both --target-part and --esp-part.
Try it with --dry-run first.

Options:
  --profile <name>           Defaults for one known PC; any option given explicitly wins:
                               shreyas-pc  auto-detected target, user shreyas, root 500-525 GiB,
                                           EFI 900 MiB-1.3 GiB, Asia/Kolkata
  --auto                     Auto-detect the one disk with a matching root + EFI pair
  --target-part, --root <part>  Target Linux root partition, will be erased (e.g. /dev/sda2)
  --esp-part, --efi <part>   Existing Linux EFI partition, not formatted (e.g. /dev/sda1)
  --min-gib <n>              Smallest root partition to accept, in GiB (default: 500)
  --max-gib <n>              Largest root partition to accept, in GiB (default: 525)
  --image <ref>              OCI image to install (default: ghcr.io/echo-ilovech3ss/conjunction:nvidia)
  --target-imgref <ref>      Update tracking image for future `bootc upgrade` (default: same as --image)
  --user <name>              Admin user to create in group wheel (required without --profile)
  --password-stdin           Read passwords from standard input: line 1 is the user's, optional
                             line 2 is root's (default: the same). Asks instead on a terminal.
                             Unless --yes is given, the FORMAT question then uses the terminal.
  --password-fd <n>          Same, from an already open file descriptor
                             Without either, passwords are asked for on the terminal, hidden.
  --ssh-key <pubkey_file>    Authorize SSH public key for root and created user
  --karg <arg>               Extra kernel argument passed to bootc install (repeatable)
  --root-min-bytes <bytes>   --min-gib in bytes
  --root-max-bytes <bytes>   --max-gib in bytes
  --efi-min-bytes <bytes>    Override minimum EFI size guard (default: 900 MiB)
  --efi-max-bytes <bytes>    Override maximum EFI size guard (default: 1.3 GiB)
  --allow-no-ldm             Do not require sibling LDM Metadata+Data partitions on disk
  --allow-loop               Accept loop devices (test images only)
  --disable-selinux          Pass --disable-selinux (only if needed on non-SELinux installer hosts)
  --default-os <os>          Firmware default when nobody touches the PC: windows (default) | conjunction
  --rtc <mode>               Hardware clock: auto (default; LOCAL if Windows found) | local | utc
  --timezone <tz>            e.g. Asia/Kolkata (default: the live system's timezone, else UTC)
  --podman-root <dir>        Container storage for the ~11 GB image pull (use a USB/external disk when
                             the live session's RAM overlay is too small; never a Windows volume)
  --source-imgref <ref>      Run this system's own bootc and read the image from <ref> while installing, e.g.
                             docker://ghcr.io/... or oci:/run/install/repo/conjunction-image. Needs no podman
                             and no space for a copy of the image. Use with --target-imgref.
  --lock-root                No root password; the created user has sudo
  --dry-run                  Check the options and partition guards, print the planned actions and
                             exit. Writes nothing to disks or firmware; never asks for a password.
  --yes                      Skip interactive "FORMAT <part>" typing prompt
  -h, --help                 Show this help
EOF
}

die_usage() { echo "$1" >&2; exit 2; }

whole_number() { # <option> <value>: at most 15 digits, so shell arithmetic cannot overflow
    [[ "$2" =~ ^[0-9]{1,15}$ ]] || die_usage "$1 needs a whole number, not '$2'."
    printf '%s' "$((10#$2))"
}

gib_to_bytes() {
    local n
    n="$(whole_number "$1" "$2")" || exit 2
    [ "${n}" -le 1000000 ] || die_usage "$1 is too large: $2 GiB."
    printf '%s' "$((n * 1024 * 1024 * 1024))"
}

# Everything that is only true for one PC lives here. Fills in what the command line left open.
apply_profile() {
    case "$1" in
        "") ;;
        shreyas-pc)
            # 4 TB hard disk shared with Windows dynamic (LDM) volumes: 512 GiB Linux + 1 GiB EFI.
            # No device names on purpose: sda/sdb can swap, so the guard finds the layout itself.
            if [ -z "${ROOT_PART}${EFI_PART}" ]; then AUTO_DETECT=1; fi
            USERNAME="${USERNAME:-shreyas}"
            ROOT_MIN_BYTES="${ROOT_MIN_BYTES:-$((500 * 1024 * 1024 * 1024))}"
            ROOT_MAX_BYTES="${ROOT_MAX_BYTES:-$((525 * 1024 * 1024 * 1024))}"
            EFI_MIN_BYTES="${EFI_MIN_BYTES:-$((900 * 1024 * 1024))}"
            EFI_MAX_BYTES="${EFI_MAX_BYTES:-$((1300 * 1024 * 1024 * 1024 / 1000))}"
            TIMEZONE_FALLBACK="Asia/Kolkata"
            ;;
        *) die_usage "Unknown profile: $1 (available: shreyas-pc)" ;;
    esac
}

while [ $# -gt 0 ]; do
    case "$1" in
        --profile) PROFILE="${2:?}"; shift 2 ;;
        --auto) AUTO_DETECT=1; shift ;;
        --root|--target-part) ROOT_PART="${2:?}"; shift 2 ;;
        --efi|--esp-part) EFI_PART="${2:?}"; shift 2 ;;
        --image) IMAGE="${2:?}"; shift 2 ;;
        --target-imgref) TARGET_IMG="${2:?}"; shift 2 ;;
        --user) USERNAME="${2:?}"; shift 2 ;;
        --password-stdin) PASSWORD_FD=0; shift ;;
        --password-fd) PASSWORD_FD="$(whole_number "$1" "${2:?}")"; shift 2 ;;
        --ssh-key) SSH_KEY_FILE="${2:?}"; shift 2 ;;
        --karg) EXTRA_KARGS+=("${2:?}"); shift 2 ;;
        --min-gib) ROOT_MIN_BYTES="$(gib_to_bytes "$1" "${2:?}")"; shift 2 ;;
        --max-gib) ROOT_MAX_BYTES="$(gib_to_bytes "$1" "${2:?}")"; shift 2 ;;
        --root-min-bytes) ROOT_MIN_BYTES="$(whole_number "$1" "${2:?}")"; shift 2 ;;
        --root-max-bytes) ROOT_MAX_BYTES="$(whole_number "$1" "${2:?}")"; shift 2 ;;
        --efi-min-bytes) EFI_MIN_BYTES="$(whole_number "$1" "${2:?}")"; shift 2 ;;
        --efi-max-bytes) EFI_MAX_BYTES="$(whole_number "$1" "${2:?}")"; shift 2 ;;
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
        # Only the name: a mistyped --password=... must not end up in a log.
        *) die_usage "Unknown option: ${1%%=*} (see --help)" ;;
    esac
done

apply_profile "${PROFILE}"
if [ "${AUTO_DETECT}" -eq 1 ]; then
    [ -z "${ROOT_PART}${EFI_PART}" ] || die_usage "Use either --auto or --target-part/--esp-part, not both."
elif [ -z "${ROOT_PART}" ] || [ -z "${EFI_PART}" ]; then
    die_usage "Specify --profile <name>, --auto, or both --target-part <part> and --esp-part <part>."
fi
if [ -n "${ROOT_MIN_BYTES}" ] && [ -n "${ROOT_MAX_BYTES}" ] && [ "${ROOT_MIN_BYTES}" -gt "${ROOT_MAX_BYTES}" ]; then
    die_usage "The smallest accepted root size is larger than the largest."
fi
if [ -z "${USERNAME}" ]; then
    [ "${DRY_RUN}" -eq 1 ] || die_usage "Choose the admin user with --user <name>."
elif ! [[ "${USERNAME}" =~ ^[a-z_][a-z0-9_-]{0,31}$ ]] || [ "${USERNAME}" = root ]; then
    # useradd would refuse it too, but only after the partition has been erased.
    die_usage "--user must be a new name in small letters, digits, - and _ (at most 32)."
fi

[ -f "${GUARD_PY}" ] || { echo "Missing companion guard script: ${GUARD_PY}" >&2; exit 1; }
[ -f "${DUALBOOT_PY}" ] || { echo "Missing companion script: ${DUALBOOT_PY}" >&2; exit 1; }
case "${DEFAULT_OS}" in windows|conjunction) ;; *) echo "--default-os must be windows or conjunction" >&2; exit 2 ;; esac
case "${RTC_MODE}" in auto|local|utc) ;; *) echo "--rtc must be auto, local or utc" >&2; exit 2 ;; esac
if [ -z "${TIMEZONE}" ]; then
    TIMEZONE="$(timedatectl show -p Timezone --value 2>/dev/null || true)"
    case "${TIMEZONE}" in ""|UTC|Etc/UTC) TIMEZONE="${TIMEZONE_FALLBACK}" ;; esac
fi
[ -e "/usr/share/zoneinfo/${TIMEZONE}" ] || { echo "Unknown timezone: ${TIMEZONE}" >&2; exit 2; }
PODMAN=(podman)
if [ -n "${PODMAN_ROOT}" ]; then
    [ "${DRY_RUN}" -eq 1 ] || mkdir -p "${PODMAN_ROOT}"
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

    if [ "${PASSWORD_FD}" = 0 ] && [ -t 0 ]; then PASSWORD_FD=""; fi # ask, hidden, further down
    if [ -n "${PASSWORD_FD}" ]; then
        { : <&"${PASSWORD_FD}"; } 2>/dev/null || die_usage "--password-fd ${PASSWORD_FD} is not open."
        IFS= read -r USER_PASS <&"${PASSWORD_FD}" || true # no newline after the last line is fine
        IFS= read -r ROOT_PASS <&"${PASSWORD_FD}" || true
        if [ "${PASSWORD_FD}" -gt 2 ]; then exec {PASSWORD_FD}<&-; fi # not for mkfs, bootc or podman
        [ -n "${USER_PASS}" ] || { echo "The first password line, for '${USERNAME}', is empty." >&2; exit 1; }
        ROOT_PASS="${ROOT_PASS:-${USER_PASS}}"
    elif [ ! -t 0 ]; then
        echo "No terminal to ask for a password on; use --password-stdin." >&2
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
echo "Admin user  : ${USERNAME:-(not chosen; add --user <name> to install)} (wheel)"
echo "Image       : ${SOURCE_IMGREF:-${IMAGE}} (tracking docker://${TARGET_IMG})"
echo "Default OS  : ${DEFAULT_OS} (firmware BootOrder; the other OS is reached via one-shot BootNext)"
echo "Timezone    : ${TIMEZONE}"
echo ""
sfdisk -d "${GUARD_DISK}" || {
    [ "${DRY_RUN}" -eq 1 ] || exit 1
    echo "(could not read the partition table of ${GUARD_DISK}; run as root to see it)"
}
echo ""
python3 "${DUALBOOT_PY}" rtc --mode "${RTC_MODE}" --root "${TMPDIR}/rtc-preview" --lsblk-json "${LSBLK_JSON}" || true
if command -v efibootmgr >/dev/null 2>&1 && [ -d /sys/firmware/efi ]; then
    echo ""
    echo "Current firmware boot entries (nothing is deleted; only BootOrder is rearranged):"
    efibootmgr -v || true
fi

if [ "${DRY_RUN}" -eq 1 ]; then
    if [ "${LOCK_ROOT}" -eq 1 ]; then ROOT_LOGIN="root locked"; else ROOT_LOGIN="root password set"; fi
    cat <<EOF

[DRY-RUN] Planned actions, in this order:
  1. Partition  : format ${GUARD_ROOT_PART} as ext4 (everything on it is erased)
  2. ESP        : mount ${GUARD_EFI_PART} and add shim/GRUB; existing files stay, no formatting
  3. Image      : install ${SOURCE_IMGREF:-${IMAGE}}, updates from docker://${TARGET_IMG}
  4. User       : create ${USERNAME:-<name from --user>} with sudo; ${ROOT_LOGIN}
  5. System     : timezone ${TIMEZONE}, hardware clock ${RTC_MODE}
  6. Boot order : ${DEFAULT_OS} first, the other system second; no boot entry is deleted
Not touched: every partition table, every other partition and every other disk.

[DRY-RUN] No disk bytes written.
EOF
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
    if [ "${PASSWORD_FD}" = 0 ]; then # standard input was the passwords
        read -r CONFIRM </dev/tty || { echo "No terminal to confirm on; add --yes to skip this question." >&2; exit 1; }
    else
        read -r CONFIRM
    fi
    if [ "${CONFIRM}" != "FORMAT ${GUARD_ROOT_PART}" ]; then
        echo "Aborted by user." >&2
        exit 1
    fi
fi

# Prompt passwords upfront if interactive & omitted, so install doesn't stall after formatting.
if [ -z "${USER_PASS}" ]; then
    IFS= read -rsp "Enter password for user '${USERNAME}': " USER_PASS; echo
    IFS= read -rsp "Confirm password for '${USERNAME}': " USER_PASS2; echo
    [ "${USER_PASS}" = "${USER_PASS2}" ] && [ -n "${USER_PASS}" ] || { echo "Passwords do not match or empty." >&2; exit 1; }
fi
if [ -z "${ROOT_PASS}" ] && [ "${LOCK_ROOT}" -eq 0 ]; then
    IFS= read -rsp "Enter password for 'root' (leave empty to match '${USERNAME}'): " ROOT_PASS; echo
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
unset USER_PASS USER_PASS2 ROOT_PASS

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
echo "User '${USERNAME}' (wheel/sudo) is ready."
if [ "${DEFAULT_OS}" = "windows" ]; then
    echo "The PC still starts Windows by default. To start Conjunction once, with no BIOS menu:"
    echo "  sudo python3 ${DUALBOOT_PY} status     # note conjunction_entry, e.g. 0003"
    echo "  sudo efibootmgr --bootnext 0003 && sudo systemctl reboot"
    echo "Later, switch from Windows with scripts/dual-boot/Reboot-To-Conjunction.ps1."
fi
