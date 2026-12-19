#!/usr/bin/env python3
"""
Resumable USB-Serial /maps uploader for NEXA ONE Standard (ES3C35P).
Streams local 256x256 RGB565 tiles (<src>/<z>/<x>/<y>.r565) directly to
/sdcard/maps/<z>/<x>/<y>.r565 over the ESP32-S3 USB-Serial/JTAG debug port.
"""

import argparse
import base64
import os
import sys
import time
import serial

CHUNK_RAW = 2700  # Divisible by 3 -> clean 3600-char base64 lines


def read_nexa_resp(ser: serial.Serial, timeout_s: float = 5.0) -> str:
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").strip()
        if not line or line.startswith("{"):
            # Ignore periodic Radxa hello JSON probes
            continue
        if line.startswith("NEXA_RESP:"):
            return line
    raise TimeoutError("Timed out waiting for NEXA_RESP")


def collect_tiles(src_dir: str) -> list[tuple[str, str, int]]:
    items = []
    for root, _, files in os.walk(src_dir):
        for fn in sorted(files):
            if not fn.endswith(".r565"):
                continue
            local_path = os.path.join(root, fn)
            rel = os.path.relpath(local_path, src_dir).replace(os.sep, "/")
            sd_rel = f"/maps/{rel}"
            items.append((local_path, sd_rel, os.path.getsize(local_path)))
    items.sort(key=lambda x: x[1])
    return items


def upload_all(port: str, src_dir: str, force: bool = False) -> int:
    tiles = collect_tiles(src_dir)
    if not tiles:
        print(f"[ERR] No .r565 tiles found under {src_dir}", file=sys.stderr)
        return 1

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = 115200
    ser.timeout = 0.2
    ser.dtr = True
    ser.rts = False
    ser.open()
    time.sleep(0.15)
    ser.reset_input_buffer()

    # Verify SD mounted
    ser.write(b"NEXA_CMD:SD_LIST\n")
    ser.flush()
    resp = read_nexa_resp(ser, 5.0)
    if "err=0" not in resp:
        print(f"[ERR] MicroSD not ready on device: {resp}", file=sys.stderr)
        ser.close()
        return 1
    print(f"[USB] Connected {port} | {resp}")

    total_bytes = sum(t[2] for t in tiles)
    uploaded = skipped = failed = 0
    bytes_sent = 0
    t0 = time.monotonic()

    for idx, (local_path, sd_rel, fsize) in enumerate(tiles, 1):
        if not force:
            ser.write(f"NEXA_CMD:SD_STAT {sd_rel}\n".encode("ascii"))
            ser.flush()
            st_resp = read_nexa_resp(ser, 4.0)
            if st_resp == f"NEXA_RESP:STAT {fsize}":
                skipped += 1
                bytes_sent += fsize
                if idx % 50 == 0 or idx == len(tiles):
                    print(f"[USB] {idx}/{len(tiles)} | up={uploaded} skip={skipped} fail={failed}")
                continue

        ok_file = False
        for attempt in range(3):
            try:
                ser.reset_input_buffer()
                ser.write(f"NEXA_CMD:SD_PUT_BEGIN {sd_rel} {fsize}\n".encode("ascii"))
                ser.flush()
                b_resp = read_nexa_resp(ser, 8.0)
                if b_resp != "NEXA_RESP:OK":
                    print(f"[WARN] Begin failed for {sd_rel} (try {attempt + 1}): {b_resp}", file=sys.stderr)
                    time.sleep(0.2)
                    continue

                with open(local_path, "rb") as f:
                    data = f.read()

                chunks_ok = True
                for off in range(0, len(data), CHUNK_RAW):
                    b64 = base64.b64encode(data[off : off + CHUNK_RAW]).decode("ascii")
                    ser.write(f"NEXA_CMD:SD_PUT_CHUNK {b64}\n".encode("ascii"))
                    ser.flush()
                    c_resp = read_nexa_resp(ser, 8.0)
                    if c_resp != "NEXA_RESP:OK":
                        chunks_ok = False
                        print(f"[WARN] Chunk failed for {sd_rel} @ {off}: {c_resp}", file=sys.stderr)
                        break

                if chunks_ok:
                    ser.write(b"NEXA_CMD:SD_PUT_END\n")
                    ser.flush()
                    e_resp = read_nexa_resp(ser, 8.0)
                    if e_resp == f"NEXA_RESP:OK {fsize}":
                        ok_file = True
                        break
                    print(f"[WARN] End mismatch for {sd_rel}: {e_resp}", file=sys.stderr)
            except TimeoutError as exc:
                print(f"[WARN] Timeout on {sd_rel} (try {attempt + 1}): {exc}", file=sys.stderr)
                time.sleep(0.3)

        if ok_file:
            uploaded += 1
            bytes_sent += fsize
        else:
            failed += 1

        if idx % 20 == 0 or idx == len(tiles):
            dt = max(0.1, time.monotonic() - t0)
            rate_kbs = (bytes_sent / 1024.0) / dt
            pct = (bytes_sent * 100.0) / max(1, total_bytes)
            print(
                f"[USB] {idx}/{len(tiles)} ({pct:.1f}%) | up={uploaded} skip={skipped} "
                f"fail={failed} | {rate_kbs:.1f} KB/s",
                flush=True,
            )

    ser.close()
    dt = max(0.1, time.monotonic() - t0)
    print(f"[USB] Complete in {dt:.1f}s | uploaded={uploaded} skipped={skipped} failed={failed}")
    return 0 if failed == 0 else 1


def main() -> int:
    ap = argparse.ArgumentParser(description="Upload /maps RGB565 tiles over ES3C35P USB-Serial.")
    ap.add_argument("--port", default="/dev/cu.usbmodem1101")
    ap.add_argument("--src", required=True)
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()
    return upload_all(args.port, args.src, args.force)


if __name__ == "__main__":
    raise SystemExit(main())
