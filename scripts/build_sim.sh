#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT_DIR/scripts/env.sh"

BUILD_DIR="$ROOT_DIR/simulator/build"
cmake -S "$ROOT_DIR/simulator" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DLVGL_SRC_DIR="$LVGL_SRC_DIR" \
    -DNEXA_HEADLESS="${NEXA_HEADLESS:-OFF}" \
    -DSDL2_PREFIX="${SDL2_PREFIX:-/usr}"
cmake --build "$BUILD_DIR" --target nexa_sim --parallel "$(getconf _NPROCESSORS_ONLN)"

echo "[sim] Built $BUILD_DIR/nexa_sim"
