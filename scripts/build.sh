#!/usr/bin/env bash
set -euo pipefail

IMAGE_NAME="trucksim64-builder:latest"

if ! docker image inspect "$IMAGE_NAME" >/dev/null 2>&1; then
    echo "[build.sh] Building Docker image $IMAGE_NAME (first time only)..."
    docker build -t "$IMAGE_NAME" -f docker/Dockerfile .
fi

echo "[build.sh] Building trucksim64.z64 inside container..."
docker run --rm \
    -u "$(id -u):$(id -g)" \
    -v "$PWD:/workspace" \
    -w /workspace \
    "$IMAGE_NAME" \
    make "$@"
