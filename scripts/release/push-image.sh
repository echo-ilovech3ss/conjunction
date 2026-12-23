#!/usr/bin/env bash
# push-image.sh LOCAL REMOTE VERSION : pack a built image as small as possible and upload it.
# Files removed in our build steps still sit in Fedora's layers underneath. Repacking leaves them out,
# and groups files by package so an update only downloads the groups that changed.
set -euo pipefail
local=$1 remote=$2 version=$3

podman run --rm --privileged -v /var/lib/containers:/var/lib/containers -v /var/tmp:/var/tmp \
    --entrypoint /usr/bin/rpm-ostree "$local" \
    compose build-chunked-oci --bootc --format-version 2 --max-layers 96 --from "$local" \
    --label "org.opencontainers.image.version=$version" --output containers-storage:localhost/packed
podman inspect localhost/packed --format '{{json .Labels}}' | tee /dev/stderr | grep -q "$version"
for try in 1 2 3; do
    podman push --compression-format zstd --compression-level 19 --force-compression localhost/packed "$remote" && break
    [ "$try" -lt 3 ]
done
podman rmi localhost/packed
skopeo inspect --raw "docker://$remote" \
    | python3 -c 'import json,sys; l=json.load(sys.stdin)["layers"]; print(f"Download size: {sum(x["size"] for x in l)/1e9:.2f} GB in {len(l)} parts")'
