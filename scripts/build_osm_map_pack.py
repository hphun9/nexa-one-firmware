#!/usr/bin/env python3
"""
NEXA ONE Offline OSM Map Pack Builder
Downloads OpenStreetMap-compatible 256x256 PNG tiles and converts them to raw
little-endian RGB565 (.r565, 131,072 bytes/tile) for zero-latency ESP32-S3
MicroSD rendering under /sdcard/maps/<z>/<x>/<y>.r565.
Zero external Python packages required (pure stdlib PNG decoder + zlib).
"""

import argparse
import concurrent.futures
import math
import os
import ssl
import struct
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
import zlib

try:
    import certifi
    SSL_CTX = ssl.create_default_context(cafile=certifi.where())
except Exception:
    SSL_CTX = None

USER_AGENT = "NEXA-ONE-Handheld-MapBuilder/0.9 (offline-microsd)"

TILE_SERVERS = [
    "https://server.arcgisonline.com/ArcGIS/rest/services/World_Street_Map/MapServer/tile/{z}/{y}/{x}",
    "https://a.basemaps.cartocdn.com/rastertiles/voyager/{z}/{x}/{y}.png",
    "https://tile.openstreetmap.org/{z}/{x}/{y}.png",
]


def latlon_to_tile(lat: float, lon: float, z: int) -> tuple[int, int]:
    n = 1 << z
    x = int((lon + 180.0) / 360.0 * n)
    lat_rad = math.radians(lat)
    y = int((1.0 - math.asinh(math.tan(lat_rad)) / math.pi) / 2.0 * n)
    x = max(0, min(n - 1, x))
    y = max(0, min(n - 1, y))
    return x, y


def paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def png_to_rgb565(png_bytes: bytes) -> bytes:
    if png_bytes[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Invalid PNG header")
    pos = 8
    width = height = bit_depth = color_type = interlace = 0
    palette = None
    idat_chunks = []

    while pos + 8 <= len(png_bytes):
        length, ctype = struct.unpack(">I4s", png_bytes[pos : pos + 8])
        data = png_bytes[pos + 8 : pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, bit_depth, color_type, _, _, interlace = struct.unpack(">IIBBBBB", data)
        elif ctype == b"PLTE":
            palette = data
        elif ctype == b"IDAT":
            idat_chunks.append(data)
        elif ctype == b"IEND":
            break

    if width != 256 or height != 256 or bit_depth != 8 or interlace != 0:
        raise ValueError(f"Unsupported PNG format {width}x{height} bpp={bit_depth} interlace={interlace}")

    if color_type == 3:
        bpp = 1
        if not palette:
            raise ValueError("Missing PLTE chunk")
    elif color_type == 2:
        bpp = 3
    elif color_type == 6:
        bpp = 4
    elif color_type == 0:
        bpp = 1
    elif color_type == 4:
        bpp = 2
    else:
        raise ValueError(f"Unsupported PNG color type {color_type}")

    raw = zlib.decompress(b"".join(idat_chunks))
    stride = width * bpp
    recon = bytearray(height * stride)
    in_off = 0

    for y in range(height):
        ftype = raw[in_off]
        in_off += 1
        row_off = y * stride
        prev_off = (y - 1) * stride
        for x in range(stride):
            x_val = raw[in_off + x]
            a = recon[row_off + x - bpp] if x >= bpp else 0
            b = recon[prev_off + x] if y > 0 else 0
            c = recon[prev_off + x - bpp] if (y > 0 and x >= bpp) else 0
            if ftype == 0:
                val = x_val
            elif ftype == 1:
                val = (x_val + a) & 0xFF
            elif ftype == 2:
                val = (x_val + b) & 0xFF
            elif ftype == 3:
                val = (x_val + ((a + b) >> 1)) & 0xFF
            elif ftype == 4:
                val = (x_val + paeth(a, b, c)) & 0xFF
            else:
                raise ValueError(f"Bad PNG filter {ftype}")
            recon[row_off + x] = val
        in_off += stride

    out = bytearray(width * height * 2)
    out_idx = 0
    if color_type == 3:
        for idx in recon:
            po = idx * 3
            r, g, b = palette[po], palette[po + 1], palette[po + 2]
            c565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            out[out_idx] = c565 & 0xFF
            out[out_idx + 1] = (c565 >> 8) & 0xFF
            out_idx += 2
    elif color_type in (2, 6):
        step = bpp
        for i in range(0, len(recon), step):
            r, g, b = recon[i], recon[i + 1], recon[i + 2]
            c565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            out[out_idx] = c565 & 0xFF
            out[out_idx + 1] = (c565 >> 8) & 0xFF
            out_idx += 2
    else:
        step = bpp
        for i in range(0, len(recon), step):
            v = recon[i]
            c565 = ((v & 0xF8) << 8) | ((v & 0xFC) << 3) | (v >> 3)
            out[out_idx] = c565 & 0xFF
            out[out_idx + 1] = (c565 >> 8) & 0xFF
            out_idx += 2

    return bytes(out)


def add_bbox_tiles(tiles: set[tuple[int, int, int]], z_min: int, z_max: int,
                   lat_min: float, lon_min: float, lat_max: float, lon_max: float) -> None:
    for z in range(z_min, z_max + 1):
        x0, y1 = latlon_to_tile(lat_min, lon_min, z)
        x1, y0 = latlon_to_tile(lat_max, lon_max, z)
        for x in range(min(x0, x1), max(x0, x1) + 1):
            for y in range(min(y0, y1), max(y0, y1) + 1):
                tiles.add((z, x, y))


def collect_preset_tiles(preset: str) -> list[tuple[int, int, int]]:
    tiles: set[tuple[int, int, int]] = set()
    # 1. Vietnam overview z6..z8
    add_bbox_tiles(tiles, 6, 8, 8.4, 102.1, 23.4, 109.6)
    # 2. Southern & South-Central corridor (HCM, Long An, Dong Nai, Can Gio, Vung Tau, Khanh Hoa)
    add_bbox_tiles(tiles, 9, 10, 10.1, 105.6, 12.6, 109.5)

    # 3. Urban & regional street levels
    centers_z11_13 = [
        # (lat_min, lon_min, lat_max, lon_max)
        (10.62, 106.50, 10.92, 106.85),  # TP.HCM metro + Thu Duc + Tan Son Nhat
        (10.35, 106.82, 10.56, 107.02),  # Can Gio + Can Thanh + Rung Sac
        (10.48, 106.35, 10.62, 106.50),  # Long An (Tan An / Ben Luc)
        (10.75, 106.78, 11.00, 107.02),  # Dong Nai (Bien Hoa / Long Thanh)
        (10.31, 107.04, 10.42, 107.14),  # Ba Ria - Vung Tau
        (12.18, 109.13, 12.30, 109.24),  # Khanh Hoa (Nha Trang)
        (11.88, 109.12, 11.98, 109.22),  # Cam Ranh
    ]
    for b in centers_z11_13:
        add_bbox_tiles(tiles, 11, 13, *b)

    if preset in ("south-vn", "hcm-street"):
        # High street detail z14 for central TP.HCM, Can Gio, Bien Hoa, Tan An, Nha Trang
        add_bbox_tiles(tiles, 14, 14, 10.73, 106.63, 10.85, 106.76)  # Central HCMC & Thu Duc
        add_bbox_tiles(tiles, 14, 14, 10.40, 106.93, 10.44, 106.98)  # Can Gio center
        add_bbox_tiles(tiles, 14, 14, 10.52, 106.39, 10.56, 106.43)  # Tan An (Long An)
        add_bbox_tiles(tiles, 14, 14, 10.93, 106.81, 10.98, 106.87)  # Bien Hoa (Dong Nai)
        add_bbox_tiles(tiles, 14, 14, 12.22, 109.17, 12.27, 109.21)  # Nha Trang (Khanh Hoa)

    if preset == "hcm-street":
        # Deep z15..z16 street blocks around central HCM
        add_bbox_tiles(tiles, 15, 15, 10.75, 106.65, 10.82, 106.73)
        add_bbox_tiles(tiles, 16, 16, 10.76, 106.68, 10.79, 106.71)

    return sorted(tiles)


def _to_png_bytes(raw_data: bytes) -> bytes:
    if raw_data.startswith(b"\x89PNG\r\n\x1a\n"):
        return raw_data
    with tempfile.TemporaryDirectory(prefix="nexa_tile_") as tmpdir:
        src_path = os.path.join(tmpdir, "tile.img")
        png_path = os.path.join(tmpdir, "tile.png")
        with open(src_path, "wb") as f:
            f.write(raw_data)
        subprocess.run(
            ["/usr/bin/sips", "-s", "format", "png", src_path, "--out", png_path],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        with open(png_path, "rb") as f:
            return f.read()


def download_tile(task: tuple[int, int, int, str, int, bool]) -> tuple[str, str]:
    z, x, y, out_dir, server_idx, force = task
    out_path = os.path.join(out_dir, "maps", str(z), str(x), f"{y}.r565")
    if not force and os.path.isfile(out_path) and os.path.getsize(out_path) == 131072:
        return "cached", out_path
    os.makedirs(os.path.dirname(out_path), exist_ok=True)

    url_tpl = TILE_SERVERS[server_idx % len(TILE_SERVERS)]
    url = url_tpl.format(z=z, x=x, y=y)

    last_err = ""
    for attempt in range(3):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(req, timeout=15, context=SSL_CTX) as resp:
                raw_data = resp.read()
            png_data = _to_png_bytes(raw_data)
            r565 = png_to_rgb565(png_data)
            tmp_path = out_path + ".tmp"
            with open(tmp_path, "wb") as f:
                f.write(r565)
            os.replace(tmp_path, out_path)
            return "ok", out_path
        except Exception as exc:
            last_err = str(exc)
            time.sleep(0.35 * (attempt + 1))
    return f"err:{last_err}", out_path


def main() -> int:
    ap = argparse.ArgumentParser(description="Build NEXA ONE /maps RGB565 SD pack from street map tiles.")
    ap.add_argument("--preset", choices=["south-vn", "hcm-street"], default="south-vn")
    ap.add_argument("--out", required=True, help="Output folder (creates <out>/maps/...)")
    ap.add_argument("--workers", type=int, default=6)
    ap.add_argument("--server", type=int, default=0, help="0=Esri World Street Map, 1=cartodb voyager, 2=osm")
    ap.add_argument("--force", action="store_true", help="Overwrite existing 131072-byte .r565 tiles")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    tiles = collect_preset_tiles(args.preset)
    est_mb = (len(tiles) * 131072) / (1024 * 1024)
    print(f"[OSM] Preset={args.preset}: {len(tiles)} tiles (~{est_mb:.1f} MB RGB565) -> {args.out}/maps")
    if args.dry_run:
        return 0

    tasks = [(z, x, y, args.out, args.server, args.force) for (z, x, y) in tiles]
    ok = cached = failed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.workers) as pool:
        for i, (status, path) in enumerate(pool.map(download_tile, tasks), 1):
            if status == "ok":
                ok += 1
            elif status == "cached":
                cached += 1
            else:
                failed += 1
                if failed <= 5:
                    print(f"[WARN] {path}: {status}", file=sys.stderr)
            if i % 100 == 0 or i == len(tasks):
                print(f"[OSM] Progress {i}/{len(tasks)} | ok={ok} cached={cached} failed={failed}")

    print(f"[OSM] Done: ok={ok}, cached={cached}, failed={failed}")
    return 0 if (ok + cached) > 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
