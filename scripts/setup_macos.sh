#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TOOLCHAIN_DIR="$ROOT_DIR/.toolchain"
IDF_DIR="$TOOLCHAIN_DIR/esp-idf"
SRC_DIR="$TOOLCHAIN_DIR/src"
SDL_PREFIX="$TOOLCHAIN_DIR/sdl2"

export IDF_TOOLS_PATH="$TOOLCHAIN_DIR/idf-tools"
export IDF_PYTHON_ENV_PATH="$TOOLCHAIN_DIR/idf-python"

# Pin exact versions
IDF_TAG="v5.4.5"
LVGL_TAG="v9.3.0"
SDL2_TAG="release-2.32.10"

mkdir -p "$TOOLCHAIN_DIR" "$SRC_DIR" "$IDF_TOOLS_PATH"

# Prefer uv-installed Python 3.12 for ESP-IDF compatibility
PY312_BIN="/Users/phungnh/.local/share/uv/python/cpython-3.12.13-macos-aarch64-none/bin"
if [ -d "$PY312_BIN" ]; then
    export PATH="$PY312_BIN:$PATH"
elif command -v uv >/dev/null 2>&1; then
    PY312_EXE="$(uv python find 3.12 || true)"
    if [ -n "$PY312_EXE" ]; then
        export PATH="$(dirname "$PY312_EXE"):$PATH"
    fi
fi

echo "[setup] Using python3: $(which python3) ($(python3 --version))"

# 1. ESP-IDF v5.4.5 (shallow clone + esp32s3 tools only)
if [ ! -d "$IDF_DIR/.git" ]; then
    echo "[setup] Cloning ESP-IDF $IDF_TAG into $IDF_DIR ..."
    git clone --depth 1 --branch "$IDF_TAG" --recursive --shallow-submodules \
        https://github.com/espressif/esp-idf.git "$IDF_DIR"
else
    echo "[setup] ESP-IDF already present at $IDF_DIR"
fi

if [ ! -x "$IDF_PYTHON_ENV_PATH/bin/python" ]; then
    echo "[setup] Installing ESP-IDF esp32s3 toolchain into $IDF_TOOLS_PATH ..."
    (cd "$IDF_DIR" && ./install.sh esp32s3)
else
    echo "[setup] ESP-IDF Python env already present at $IDF_PYTHON_ENV_PATH"
fi

# Install optional cmake and ninja into local IDF_TOOLS_PATH if missing
if [ ! -d "$IDF_TOOLS_PATH/tools/cmake" ] || [ ! -d "$IDF_TOOLS_PATH/tools/ninja" ]; then
    echo "[setup] Installing cmake and ninja into $IDF_TOOLS_PATH ..."
    "$IDF_PYTHON_ENV_PATH/bin/python" "$IDF_DIR/tools/idf_tools.py" install cmake ninja
fi

# Activate ESP-IDF tools (provides cmake, ninja, xtensa-esp-elf, esptool)
set +u
source "$IDF_DIR/export.sh" >/dev/null
set -u

echo "[setup] cmake: $(which cmake) ($(cmake --version | head -n1))"
echo "[setup] ninja: $(which ninja) ($(ninja --version))"
echo "[setup] idf.py: $(idf.py --version)"

# 2. LVGL v9.3.0 source tarball for host simulator
LVGL_DIR="$SRC_DIR/lvgl"
if [ ! -f "$LVGL_DIR/lvgl.h" ]; then
    echo "[setup] Downloading LVGL $LVGL_TAG ..."
    rm -rf "$LVGL_DIR"
    mkdir -p "$LVGL_DIR"
    curl -sL "https://github.com/lvgl/lvgl/archive/refs/tags/${LVGL_TAG}.tar.gz" | \
        tar -xz --strip-components=1 -C "$LVGL_DIR"
else
    echo "[setup] LVGL already present at $LVGL_DIR"
fi

# 3. SDL2 release-2.32.10 built locally for macOS arm64 simulator
if [ ! -f "$SDL_PREFIX/lib/libSDL2.a" ] && [ ! -f "$SDL_PREFIX/lib/libSDL2.dylib" ]; then
    echo "[setup] Downloading & building SDL2 $SDL2_TAG ..."
    SDL_SRC="$SRC_DIR/sdl2-src"
    SDL_BLD="$SRC_DIR/sdl2-build"
    rm -rf "$SDL_SRC" "$SDL_BLD"
    mkdir -p "$SDL_SRC"
    curl -sL "https://github.com/libsdl-org/SDL/archive/refs/tags/${SDL2_TAG}.tar.gz" | \
        tar -xz --strip-components=1 -C "$SDL_SRC"
    cmake -S "$SDL_SRC" -B "$SDL_BLD" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$SDL_PREFIX" \
        -DSDL_SHARED=ON \
        -DSDL_STATIC=ON \
        -DSDL_TEST=OFF
    cmake --build "$SDL_BLD" -j"$(sysctl -n hw.ncpu)"
    cmake --install "$SDL_BLD"
    rm -rf "$SDL_BLD"
else
    echo "[setup] SDL2 already installed at $SDL_PREFIX"
fi

echo "[setup] Done! Run 'source scripts/env.sh' before building."
