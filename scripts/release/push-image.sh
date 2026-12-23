#!/usr/bin/env bash
# push-image.sh LOCAL REMOTE VERSION : pack a built image as small as possible and upload it (run as root,
# signed in with podman login --authfile /root/ghcr-auth.json).
# Files removed in our build steps still sit in Fedora's layers underneath. Repacking leaves them out,
# and groups files by package so an update only downloads the groups that changed.
set -euo pipefail
local=$1 remote=$2 version=$3
work=$(mktemp -d /var/tmp/pack.XXXXXX)
trap 'rm -rf "$work"; podman rmi -f localhost/packed >/dev/null 2>&1 || true' EXIT

# The image brings its own, current tools; Ubuntu's are older.
tool() {
    podman run --rm --privileged --net=host -v /var/lib/containers:/var/lib/containers -v "$work:/var/tmp" \
        -v "/root/ghcr-auth.json:/auth.json:ro" --entrypoint "$1" "$local" "${@:2}"
}

tool /usr/bin/rpm-ostree compose build-chunked-oci --bootc --format-version 2 --max-layers 96 --from "$local" \
    --label "org.opencontainers.image.version=$version" --output containers-storage:localhost/packed
podman inspect localhost/packed | grep "\"org.opencontainers.image.version\": \"$version\""
tool /usr/bin/skopeo copy --retry-times 5 --authfile /auth.json --dest-compress-format zstd --dest-compress-level 19 \
    --dest-force-compress-format containers-storage:localhost/packed "docker://$remote"
tool /usr/bin/skopeo inspect --raw --authfile /auth.json "docker://$remote" \
    | python3 -c 'import json, sys
layers = json.load(sys.stdin)["layers"]
print("Download size: %.2f GB in %d parts, %s" % (sum(x["size"] for x in layers) / 1e9, len(layers), layers[0]["mediaType"]))'
