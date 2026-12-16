#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE="${IDF_DOCKER_IMAGE:-espressif/idf:v5.4}"

echo "Building ESP32 firmware with ${IMAGE}..."
docker run --rm \
    -v "${ROOT_DIR}:/project" \
    -w /project \
    -u "$(id -u):$(id -g)" \
    -e HOME=/tmp/idf_home \
    "${IMAGE}" \
    bash -lc 'mkdir -p /tmp/idf_home && idf.py set-target esp32 && idf.py build && idf.py merge-bin -o noise_indicator_merged.bin'

mkdir -p "${ROOT_DIR}/docs/firmware"
cp "${ROOT_DIR}/build/bootloader/bootloader.bin" "${ROOT_DIR}/docs/firmware/bootloader.bin"
cp "${ROOT_DIR}/build/partition_table/partition-table.bin" "${ROOT_DIR}/docs/firmware/partition-table.bin"
cp "${ROOT_DIR}/build/noise_indicator.bin" "${ROOT_DIR}/docs/firmware/noise_indicator.bin"
cp "${ROOT_DIR}/build/noise_indicator_merged.bin" "${ROOT_DIR}/docs/firmware/noise_indicator_merged.bin"

echo "Updated web flasher binaries in docs/firmware/:"
ls -lh "${ROOT_DIR}/docs/firmware/"
