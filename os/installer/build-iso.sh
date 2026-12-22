#!/usr/bin/bash
# Build the Conjunction installer ISOs. Run as root inside a privileged Fedora 45
# container with: lorax xorriso isomd5sum skopeo.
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
trap 'rm -rf "$work"' EXIT
mkdir "$work/src"
for f in "$here"/*; do sed 's/\r$//' "$f" > "$work/src/$(basename "$f")"; done
printf 'IMAGE_STANDARD=%s\nIMAGE_NVIDIA=%s\n' "$IMAGE_STANDARD" "$IMAGE_NVIDIA" > "$work/src/conjunction.env"
# Used only if hardware detection cannot run.
echo "ostreecontainer --url=$IMAGE_STANDARD --transport=registry --no-signature-verification" > "$work/src/conjunction-source.ks"

# Nearby mirrors are far faster than dl.fedoraproject.org. The HTTPS metalink pins the repository
# checksums and gpgcheck verifies packages, so an untrusted mirror can't slip anything in.
for repo in "fedora-$rel" "updates-released-f$rel"; do
    printf '[%s]\nname=%s\nmetalink=https://mirrors.fedoraproject.org/metalink?repo=%s&arch=%s\nenabled=1\ngpgcheck=1\ngpgkey=file:///usr/share/pki/rpm-gpg/RPM-GPG-KEY-fedora-%s-%s\n\n' \
        "$repo" "$repo" "$repo" "$arch" "$rel" "$arch" > "$work/$repo.repo"
done
lorax --product "Conjunction OS" --version "$rel" --release "$rel" --volid CONJUNCTION --isfinal \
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
