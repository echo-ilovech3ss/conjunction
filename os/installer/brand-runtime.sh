#!/usr/bin/bash
# Replace the visible Fedora name in the installer runtime.
set -euo pipefail
root="${1:?runtime root}"
here="$(cd "$(dirname "$0")" && pwd)"
osr="$root/usr/lib/os-release"
sed -i \
    -e 's/^NAME=.*/NAME="Conjunction"/' \
    -e 's/^PRETTY_NAME=.*/PRETTY_NAME="Conjunction OS"/' \
    -e 's|^HOME_URL=.*|HOME_URL="https://github.com/echo-ilovech3ss/conjunction"|' \
    -e 's|^BUG_REPORT_URL=.*|BUG_REPORT_URL="https://github.com/echo-ilovech3ss/conjunction/issues"|' \
    -e '/^REDHAT_/d' "$osr"
if [ ! "$root/etc/os-release" -ef "$osr" ]; then cp "$osr" "$root/etc/os-release"; fi

webui="$root/usr/share/cockpit/anaconda-webui"
[ -d "$webui" ] || { echo "Web UI is missing from the installer" >&2; exit 1; }
# Fedora's colours for the Web UI load after everything else and use !important.
if [ -f "$root/usr/share/anaconda/pixmaps/webui.css" ]; then : > "$root/usr/share/anaconda/pixmaps/webui.css"; fi
# Our own look, loaded after the stock styles.
install -m 0644 "$here"/theme/* "$webui/"
sed -i 's|</head>|    <link rel="stylesheet" href="conjunction.css">\n</head>|' "$webui/index.html"
grep -q conjunction.css "$webui/index.html"

find "$webui" -name '*.js.gz' -print0 | while IFS= read -r -d '' f; do
    if zcat "$f" | grep -q 'Fedora Linux'; then
        zcat "$f" | sed 's/Fedora Linux/Conjunction OS/g' | gzip -9n > "$f.new"
        cat "$f.new" > "$f"; rm "$f.new"
    fi
done
find "$webui" -name '*.js' -exec sed -i 's/Fedora Linux/Conjunction OS/g' {} +

# Firmware for routers, phones and data centres. None of it is in a PC, and it is in the download twice.
# Graphics firmware stays: some cards show nothing at all without it.
fw="$root/usr/lib/firmware"
rm -rf "$fw"/{qed,cxgb4,dpaa2,intel/ish,intel/vpu,dell/ish} "$fw"/mediatek/mt79{81,86,87,88,96}* \
    "$fw"/ath1{1,2}k/{IPQ*,QCN*,WCN6750} "$fw"/ath10k/WCN3990
test -d "$fw/ath12k/WCN7850" -a -d "$fw/nvidia"
