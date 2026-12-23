#!/usr/bin/bash
# Build the Conjunction installer ISOs. Run as root inside a privileged Fedora 45
# container with: lorax xorriso isomd5sum skopeo procps-ng.
#   build-iso.sh OUTDIR                 -> Conjunction-Installer.iso (downloads the OS)
#   build-iso.sh OUTDIR OCI_IMAGE_DIR   -> also Conjunction-Offline.iso (OS included)
# IMAGE_STANDARD / IMAGE_NVIDIA set the registry images that installed PCs follow.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$(mkdir -p "$1" && cd "$1" && pwd)"
bundle="${2:-}"
arch="$(uname -m)"
rel=45
: "${IMAGE_STANDARD:=ghcr.io/echo-ilovech3ss/conjunction:stable}"
: "${IMAGE_NVIDIA:=ghcr.io/echo-ilovech3ss/conjunction:stable-nvidia}"

work="$(mktemp -d /var/tmp/conj-iso.XXXXXX)"
# Installing GRUB's package makes it look for the boot disk of the machine doing the build. On some machines
# that search never ends. The installer has its own boot menu, so end the search instead of waiting.
while sleep 5; do pkill -9 -O 10 -x grub2-probe || true; done & watcher=$!
trap 'kill "$watcher"; rm -rf "$work"' EXIT
mkdir "$work/src"
cp -r "$here"/. "$work/src/"
cp "$here"/../../scripts/dual-boot/{install-conjunction-partition.sh,conj_partition_guard.py,conj_dualboot.py} "$work/src/replace/"
find "$work/src" -type f -exec sed -i 's/\r$//' {} +
printf 'IMAGE_STANDARD=%s\nIMAGE_NVIDIA=%s\n' "$IMAGE_STANDARD" "$IMAGE_NVIDIA" > "$work/src/conjunction.env"
# Used only if hardware detection cannot run.
printf 'xconfig --startxonboot\n%s\n' "ostreecontainer --url=$IMAGE_STANDARD --transport=registry --no-signature-verification" > "$work/src/conjunction-source.ks"

# Nearby mirrors are far faster than dl.fedoraproject.org. The HTTPS metalink pins the repository
# checksums and gpgcheck verifies packages, so an untrusted mirror can't slip anything in.
for repo in "fedora-$rel" "updates-released-f$rel"; do
    printf '[%s]\nname=%s\nmetalink=https://mirrors.fedoraproject.org/metalink?repo=%s&arch=%s\nenabled=1\ngpgcheck=1\nminrate=100k\ntimeout=15\ngpgkey=file:///usr/share/pki/rpm-gpg/RPM-GPG-KEY-fedora-%s-%s\n\n' \
        "$repo" "$repo" "$repo" "$arch" "$rel" "$arch" > "$work/$repo.repo"
done
# Show a splash screen instead of scrolling boot messages (Esc still shows them).
cp -a /usr/share/lorax "$work/share"
menus=("$work"/share/templates.d/99-generic/config_files/x86/*.cfg)
sed -i "/^submenu 'Troubleshooting/i menuentry 'Replace Linux next to Windows (advanced)' --class fedora --class gnu-linux --class gnu --class os {\\n\\tlinux @KERNELPATH@ @ROOT@ systemd.unit=conjunction-replace.target quiet\\n\\tinitrd @INITRDPATH@\\n}" "${menus[@]}"
sed -i -e '/inst.rescue/!s/ quiet$/ quiet rhgb systemd.show_status=false/' \
    -e 's/^set timeout=60/set timeout=10/' \
    -e "s/'Install @PRODUCT@ @VERSION@'/'Install @PRODUCT@'/" \
    -e "s/'Test this media & install @PRODUCT@ @VERSION@'/'Check the USB stick, then install @PRODUCT@ (recommended)'/" \
    -e "s/'Install @PRODUCT@ @VERSION@ in basic graphics mode'/'Install in safe graphics mode (if the screen stays black)'/" \
    -e "s/'Troubleshooting -->'/'Having trouble?'/" "${menus[@]}"
grep -q 'quiet rhgb' "$work/share/templates.d/99-generic/config_files/x86/grub2-efi.cfg"

# Bigger blocks compress better: about 40 MB less to download.
printf '[compression]\ntype = xz\nargs = -b 1M -Xdict-size 1M\nbcj = on\n' > "$work/lorax.conf"
lorax --config "$work/lorax.conf" --product "Conjunction OS" --version "$rel" --release "$rel" --volid CONJUNCTION --isfinal --sharedir "$work/share" \
    --bugurl https://github.com/echo-ilovech3ss/conjunction/issues \
    --repo "$work/fedora-$rel.repo" --repo "$work/updates-released-f$rel.repo" \
    --installpkgs anaconda-webui --installpkgs firefox \
    --add-template "$work/src/conjunction.tmpl" --add-template-var "src=$work/src" \
    --logfile "$out/lorax.log" --workdir "$work/lorax" "$work/tree"

cp "$work/tree/images/boot.iso" "$out/Conjunction-Installer.iso"

if [ -n "$bundle" ]; then
    # mkksiso keeps the signed boot files and rebuilds the checksum used by "Test this media".
    cp -al "$bundle" "$work/conjunction-image" 2>/dev/null || cp -a "$bundle" "$work/conjunction-image"
    mkksiso --add "$work/conjunction-image" "$out/Conjunction-Installer.iso" "$out/Conjunction-Offline.iso"
fi
ls -lh "$out"
