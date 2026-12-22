#!/usr/bin/env bash
# Build the installers inside a Fedora container. Meant for CI.
#   build-installers.sh            -> out/Conjunction-Installer.iso
#   build-installers.sh IMAGE_REF  -> also out/Conjunction-Offline.iso, with that OS image included
# Downloads sometimes hang on a bad mirror. Each step has a time limit and starts again when it runs out.
set -euo pipefail
image="${1:-}"
mkdir -p out tmp
sudo podman run -d --name build --privileged -v "$PWD:/src:ro" -v "$PWD/out:/out" -v "$PWD/tmp:/var/tmp" \
    registry.fedoraproject.org/fedora:45 sleep infinity

step() { # LIMIT COMMAND
    local try
    for try in 1 2 3; do
        echo "::group::$2 (try $try)"
        if timeout -k 30 "$1" sudo podman exec build bash -euo pipefail -c "$2"; then echo "::endgroup::"; return 0; fi
        echo "::endgroup::"
        echo "::warning::Try $try failed or took longer than $1: $2"
        sudo podman exec build ps -eo etime,pcpu,args --sort=-etime 2>/dev/null | tail -25 || true
        # Also ends anything the timeout left running inside.
        sudo podman restart -t 5 build
    done
    return 1
}
step 5m "dnf5 -y --setopt=minrate=200k --setopt=timeout=15 install lorax xorriso isomd5sum skopeo procps-ng"
bundle=""
if [ -n "$image" ]; then
    bundle=/var/tmp/oci
    step 15m "rm -rf $bundle; skopeo copy --retry-times 5 docker://$image oci:$bundle"
fi
step 25m "rm -rf /var/tmp/conj-iso.* /out/*; bash /src/os/installer/build-iso.sh /out $bundle"
sudo podman rm -f -t 0 build >/dev/null
sudo chown -R "$(id -u):$(id -g)" out
ls -l out
