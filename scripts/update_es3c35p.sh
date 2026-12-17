#!/usr/bin/env bash
# Explicit Linux application update for a previously flashed NEXA ES3C35P.
set -eo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
if [[ $# != 1 ]]; then
    echo "Usage: $0 /dev/ttyACM0" >&2
    exit 2
fi
if [[ ! -c "$1" || ! -r "$1" || ! -w "$1" ]]; then
    echo "Cannot access serial device $1 for reading and writing. No update started." >&2
    exit 1
fi

source scripts/env.sh
if ! command -v idf.py >/dev/null; then
    idf_dir="${IDF_PATH:-$HOME/esp-idf-v5.4.5}"
    if [[ -z "${IDF_PATH:-}" && -f "$HOME/esp-idf-nexa/export.sh" && ! -e "$idf_dir" ]]; then
        idf_dir="$HOME/esp-idf-nexa"
    fi
    if [[ -z "${IDF_PATH:-}" && ! -e "$idf_dir" ]]; then
        git clone --branch v5.4.5 --recursive --depth 1 --shallow-submodules \
            https://github.com/espressif/esp-idf.git "$idf_dir"
        "$idf_dir/install.sh" esp32s3
    fi
    source "$idf_dir/export.sh"
fi
if [[ "$(idf.py --version)" != "ESP-IDF v5.4.5" ]]; then
    echo "Activate the ESP-IDF v5.4.5 release before updating." >&2
    exit 1
fi

# The project discovers UI and core source files at CMake configure time.
if [[ -f firmware/sdkconfig ]]; then
    (cd firmware && idf.py reconfigure)
fi
./scripts/build_firmware.sh
for option in 'IDF_TARGET="esp32s3"' ESPTOOLPY_FLASHSIZE_16MB=y ESPTOOLPY_FLASHMODE_DIO=y \
              ESPTOOLPY_FLASHFREQ_80M=y SPIRAM_MODE_OCT=y; do
    if ! grep -Fxq "CONFIG_$option" firmware/sdkconfig; then
        echo "Expected CONFIG_$option in firmware/sdkconfig. Check docs/bring-up.md." >&2
        exit 1
    fi
done
exec python3 scripts/update_app.py "$1"
