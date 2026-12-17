#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT_DIR/scripts/env.sh"

BUILD_DIR="$ROOT_DIR/tests/build"
cmake -S "$ROOT_DIR/tests" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build "$BUILD_DIR"
"$BUILD_DIR/nexa_core_tests"
