#!/usr/bin/env bash
# Keep vendor PDFs out of Git and never overwrite an earlier reference set.
set -eu
root="${1:-$HOME/.local/share/nexa-one/hardware}"
mkdir -p "$root"
out="$(mktemp -d "$root/es3c35p.XXXXXX")"
echo "Reference directory $out"
base=https://www.lcdwiki.com/res/ES3C35P
failed=0
fetch_pdf() {
    if curl --fail --silent --show-error --location --connect-timeout 10 --max-time 90 \
        --proto '=https' "$base/$1" --output "$out/$2.part" &&
        [ "$(head -c 5 "$out/$2.part")" = '%PDF-' ]; then
        mv "$out/$2.part" "$out/$2"
        (cd "$out" && shasum -a 256 "$2" >> SHA256SUMS)
    else
        echo "Unable to verify $2. Check the current product page." >&2
        failed=1
    fi
}
fetch_pdf '3.5inch_IPS_ESP32-S3_Specification_V1.0.pdf' specification.pdf
fetch_pdf '3.5inch_ESP32-S3_Quick_Start_Manual.pdf' quick-start.pdf
fetch_pdf 'ESP32-S3%E5%8E%9F%E7%90%86%E5%9B%BE.pdf' schematic.pdf
exit "$failed"
