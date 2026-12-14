#!/bin/bash
# Gets a build image for CI. The script downloads the image from the GitHub container registry.
# When the registry does not have the image, the script builds it. When PUSH_IMAGE is "true", the
# script also puts the new image in the registry for the next runs.
#
# The tag of the image is a hash of the Dockerfile. A change to the Dockerfile makes a new image.
#
# Usage: scripts/ci-image.sh NAME FOLDER
#   NAME: the local name of the image, for example twinlead-switch.
#   FOLDER: the folder with the Dockerfile.
# Environment: GITHUB_REPOSITORY, GITHUB_ACTOR, GITHUB_TOKEN, PUSH_IMAGE.

set -euo pipefail

name=$1
folder=$2
tag=$(sha256sum "$folder/Dockerfile" | cut -c1-16)
image="ghcr.io/${GITHUB_REPOSITORY,,}/$name:$tag"

# A pull request from a fork cannot always sign in. Then the script builds the image.
if ! echo "$GITHUB_TOKEN" | docker login ghcr.io -u "$GITHUB_ACTOR" --password-stdin; then
    echo "::warning::Cannot sign in to ghcr.io."
fi

if docker pull -q "$image" 2> /dev/null; then
    echo "The image $image is in the registry."
else
    echo "The image $image is not in the registry. Build it."
    docker build -t "$image" "$folder"
    if [ "${PUSH_IMAGE:-}" = "true" ]; then
        docker push "$image" || echo "::warning::Cannot put the image $image in the registry."
    fi
fi
docker tag "$image" "$name"
