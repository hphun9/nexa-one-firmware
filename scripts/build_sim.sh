#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT_DIR/scripts/env.sh"

BUILD_DIR="$ROOT_DIR/simulator/build"
cmake -S "$ROOT_DIR/simulator" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DLVGL_SRC_DIR="$LVGL_SRC_DIR" \
    -DSDL2_PREFIX="$SDL2_PREFIX"
cmake --build "$BUILD_DIR" -j"$(sysctl -n hw.ncpu)"

echo "[sim] Built $BUILD_DIR/nexa_sim"
