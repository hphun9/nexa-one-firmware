#!/usr/bin/env bash
# Source this file to activate the local isolated NEXA ONE toolchain.
# Usage: source scripts/env.sh

if [ -n "${BASH_SOURCE[0]:-}" ]; then
    _NEXA_SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
elif [ -n "${ZSH_VERSION:-}" ]; then
    _NEXA_SCRIPT_DIR="$(cd "$(dirname "${(%):-%x}")" && pwd)"
else
    _NEXA_SCRIPT_DIR="$(pwd)/scripts"
fi

export NEXA_ROOT="$(cd "$_NEXA_SCRIPT_DIR/.." && pwd)"
export NEXA_TOOLCHAIN="$NEXA_ROOT/.toolchain"
if [ -z "${IDF_PATH:-}" ] && [ -f "$NEXA_TOOLCHAIN/esp-idf/export.sh" ]; then
    export IDF_PATH="$NEXA_TOOLCHAIN/esp-idf"
    export IDF_TOOLS_PATH="$NEXA_TOOLCHAIN/idf-tools"
    export IDF_PYTHON_ENV_PATH="$NEXA_TOOLCHAIN/idf-python"
fi

# Ensure Python 3.12 (uv-managed) is available before system python3
if [ -d "/Users/phungnh/.local/share/uv/python/cpython-3.12.13-macos-aarch64-none/bin" ]; then
    export PATH="/Users/phungnh/.local/share/uv/python/cpython-3.12.13-macos-aarch64-none/bin:$PATH"
fi

if [ -n "${IDF_PATH:-}" ] && [ -f "$IDF_PATH/export.sh" ] && ! command -v idf.py >/dev/null; then
    # export.sh prints status lines; silence only if requested
    source "$IDF_PATH/export.sh" >/dev/null
fi

if [ -d "$NEXA_TOOLCHAIN/sdl2/bin" ]; then
    export PATH="$NEXA_TOOLCHAIN/sdl2/bin:$PATH"
    export PKG_CONFIG_PATH="$NEXA_TOOLCHAIN/sdl2/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
    export SDL2_PREFIX="$NEXA_TOOLCHAIN/sdl2"
fi

export LVGL_SRC_DIR="${LVGL_SRC_DIR:-$NEXA_TOOLCHAIN/src/lvgl}"
