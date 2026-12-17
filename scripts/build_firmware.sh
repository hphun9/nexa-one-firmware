#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT_DIR/scripts/env.sh"

FW_DIR="$ROOT_DIR/firmware"
cd "$FW_DIR"

if [ ! -f sdkconfig ]; then
    echo "[fw] Configuring target esp32s3..."
    idf.py set-target esp32s3
fi

echo "[fw] Building ESP32-S3 firmware..."
idf.py build

echo "[fw] Firmware size report:"
idf.py size
