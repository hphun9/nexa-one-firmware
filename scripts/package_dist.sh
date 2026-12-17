#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT_DIR/scripts/env.sh"

BUILD_DIR="$ROOT_DIR/firmware/build"
DIST_DIR="$ROOT_DIR/dist/standard"

if [ ! -f "$BUILD_DIR/flasher_args.json" ]; then
    echo "[pkg] ERROR: $BUILD_DIR/flasher_args.json not found. Run scripts/build_firmware.sh first." >&2
    exit 1
fi

rm -rf "$DIST_DIR"
mkdir -p "$DIST_DIR"

python3 - "$BUILD_DIR" "$DIST_DIR" << 'PYEOF'
import json, os, shutil, sys

build_dir = sys.argv[1]
dist_dir = sys.argv[2]

with open(os.path.join(build_dir, "flasher_args.json"), "r") as f:
    args = json.load(f)

flash_files = args.get("flash_files", {})
offsets_lines = [
    "# NEXA ONE Standard v0.6.0 — Exact Generated Flash Offsets (ES3C35P / esp32s3)",
    f"# flash_mode={args.get('flash_settings', {}).get('flash_mode')} "
    f"flash_freq={args.get('flash_settings', {}).get('flash_freq')} "
    f"flash_size={args.get('flash_settings', {}).get('flash_size')}",
    "",
]

merge_inputs = []
for offset in sorted(flash_files.keys(), key=lambda x: int(x, 16)):
    rel_src = flash_files[offset]
    src_path = os.path.join(build_dir, rel_src)
    if not os.path.isfile(src_path):
        raise SystemExit(f"Missing required flash file: {src_path}")
    base_name = os.path.basename(rel_src)
    if base_name == "nexa-one-standard.bin":
        dst_name = "nexa-one-standard-app-only.bin"
    else:
        dst_name = base_name
    dst_path = os.path.join(dist_dir, dst_name)
    shutil.copy2(src_path, dst_path)
    sz = os.path.getsize(dst_path)
    offsets_lines.append(f"{offset}\t{dst_name}\t({sz} bytes)\t[src: {rel_src}]")
    merge_inputs.extend([offset, dst_path])

with open(os.path.join(dist_dir, "flash_offsets.txt"), "w") as f:
    f.write("\n".join(offsets_lines) + "\n")

shutil.copy2(os.path.join(build_dir, "flasher_args.json"),
             os.path.join(dist_dir, "flasher_args.json"))

# Also record partition table CSV & dependencies lock for reproducibility
for extra in ["partitions.csv", "dependencies.lock"]:
    src_extra = os.path.join(os.path.dirname(build_dir), extra)
    if os.path.isfile(src_extra):
        shutil.copy2(src_extra, os.path.join(dist_dir, extra))

with open(os.path.join(dist_dir, ".merge_cmd.json"), "w") as f:
    json.dump({
        "flash_settings": args.get("flash_settings", {}),
        "extra_esptool_args": args.get("extra_esptool_args", {}),
        "merge_inputs": merge_inputs,
    }, f, indent=2)
PYEOF

# Build validated merged flash image using exact offsets and flash settings from build metadata
FW_VER=$(grep -E '#define NEXA_FW_VERSION' "$ROOT_DIR/core/include/nexa/app_types.h" | sed -E 's/.*"([^"]+)".*/\1/')
FW_VER="${FW_VER:-0.6.0}"
MERGED_BIN="$DIST_DIR/nexa-one-standard-v${FW_VER}-es3c35p-merged.bin"
MERGE_ARGS=$(python3 - "$DIST_DIR/.merge_cmd.json" << 'PYEOF'
import json, shlex, sys
with open(sys.argv[1]) as f:
    d = json.load(f)
fs = d["flash_settings"]
cmd = [
    "--flash_mode", fs["flash_mode"],
    "--flash_freq", fs["flash_freq"],
    "--flash_size", fs["flash_size"],
]
cmd.extend(d["merge_inputs"])
print(" ".join(shlex.quote(str(x)) for x in cmd))
PYEOF
)

eval "esptool.py --chip esp32s3 merge_bin -o \"$MERGED_BIN\" $MERGE_ARGS"
rm -f "$DIST_DIR/.merge_cmd.json"

# Validate merged image header (ESP32-S3 bootloader magic 0xE9 at offset 0x0, partition magic 0xAA50 at 0x8000, app magic 0xE9 at 0x10000)
python3 - "$MERGED_BIN" << 'PYEOF'
import os, sys
p = sys.argv[1]
sz = os.path.getsize(p)
with open(p, "rb") as f:
    b0 = f.read(1)
    f.seek(0x8000)
    b_part = f.read(2)
    f.seek(0x10000)
    b_app = f.read(1)
assert b0 == b"\xe9", f"Unexpected bootloader magic at 0x0: {b0!r}"
assert b_part == b"\xaa\x50", f"Unexpected partition magic at 0x8000: {b_part!r}"
assert b_app == b"\xe9", f"Unexpected app magic at 0x10000: {b_app!r}"
print(f"[pkg] Validated merged image: {p} ({sz} bytes, bootloader+partition+app magics OK)")
PYEOF

# Generate SHA-256 checksums and release ZIP
cd "$DIST_DIR"
shasum -a 256 *.bin *.csv *.lock *.json *.txt > SHA256SUMS.txt
ZIP_NAME="nexa-one-standard-v${FW_VER}-es3c35p.zip"
rm -f "$ZIP_NAME"
zip -q "$ZIP_NAME" *.bin *.csv *.lock *.json *.txt SHA256SUMS.txt
shasum -a 256 "$ZIP_NAME" >> SHA256SUMS.txt

echo "[pkg] Packaged release in $DIST_DIR:"
ls -lh "$DIST_DIR"
