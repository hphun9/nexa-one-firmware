"""Build output checks and application-only flashing for update_es3c35p.sh."""

import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile


FLASH_SIZE = 16 * 1024 * 1024
TABLE = 0x8000
APP = 0x10000
APP_SIZE = 0x300000
PROJECT = "nexa-one-standard"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def board_serial(port):
    require(port.is_char_device() and os.access(port, os.R_OK | os.W_OK),
            f"Serial port unavailable: {port}")
    usb = Path("/sys/class/tty") / port.name / "device" / ".."
    require((usb / "idVendor").read_text().strip() == "303a" and
            (usb / "idProduct").read_text().strip() == "1001",
            "Expected an ESP USB Serial/JTAG device")
    serial = (usb / "serial").read_text().strip()
    require(serial, "Missing USB serial number")
    return serial


def check_header(data):
    # ESP image header + first segment header + esp_app_desc_t.
    require(data[:1] == b"\xe9" and data[12:14] == b"\x09\x00" and
            data[32:36] == struct.pack("<I", 0xABCD5432) and
            data[80:112].split(b"\0", 1)[0] == PROJECT.encode(),
            "Expected a NEXA ONE Standard application for ESP32-S3")


def build_images(build):
    args = json.loads((build / "flasher_args.json").read_text())
    files = {int(k, 0): v for k, v in args["flash_files"].items()}
    require(files.get(APP) == PROJECT + ".bin" and
            files.get(TABLE) == "partition_table/partition-table.bin",
            "Unexpected application or partition table offset")
    table = (build / files[TABLE]).read_bytes()
    require(96 <= len(table) <= 4096 and
            struct.unpack_from("<HBBII", table, 64) == (0x50AA, 0, 0, APP, APP_SIZE),
            "Expected the third partition to be the 3 MiB factory application")
    image = (build / files[APP]).read_bytes()
    check_header(image)
    require(288 <= len(image) <= APP_SIZE and image[23] == 1 and
            hashlib.sha256(image[:-32]).digest() == image[-32:],
            "Application exceeds its partition or has an invalid SHA-256 digest")
    return table, image


def update(tool, directory, table, image):
    info = tool("get_security_info", probe=True)
    require({"Secure Boot: Disabled", "Flash Encryption: Disabled", "Chip ID: 9"}
            <= set(info.splitlines()) and "Secure Download Mode" not in info,
            "Cannot confirm an unlocked ESP32-S3")
    require("Detected flash size: 16MB" in tool("flash_id", probe=True).splitlines(),
            "Expected 16 MiB of flash")
    copies = [directory / name for name in ("current.bin", "check.bin")]
    for path in copies:
        tool("read_flash", "0x0", hex(FLASH_SIZE), str(path))
        require(path.stat().st_size == FLASH_SIZE, "Short flash backup")
    current = copies[0].read_bytes()
    require(current == copies[1].read_bytes(), "Backup copies differ")
    digest = hashlib.sha256(current).hexdigest()
    (directory / "SHA256SUMS").write_text(
        "".join(f"{digest}  {path.name}\n" for path in copies))
    print(f"Verified both backups. SHA-256 {digest}", flush=True)

    require(current[TABLE:TABLE + len(table)] == table,
            "Device partition table differs from build. No write attempted")
    check_header(current[APP:APP + 112])
    # Use a private snapshot so a concurrent rebuild cannot replace the checked file.
    app = directory / (PROJECT + ".bin")
    app.write_bytes(image)
    if current[APP:APP + len(image)] != image:
        tool("write_flash", hex(APP), str(app))
    tool("verify_flash", hex(APP), str(app), reset=True)
    print("Application verified. Check the touchscreen after reset.")


def main(port):
    serial = board_serial(port)
    table, image = build_images(Path(__file__).resolve().parents[1] / "firmware/build")
    os.umask(0o077)
    root = Path.home() / ".nexa-backups"
    root.mkdir(exist_ok=True)
    directory = Path(tempfile.mkdtemp(prefix="es3c35p.", dir=root))
    (directory / "usb-serial.txt").write_text(serial + "\n")
    print(f"Private backup directory {directory}", flush=True)

    def tool(*args, probe=False, reset=False):
        require(board_serial(port) == serial, "USB device identity changed")
        command = ["esptool.py", "--chip", "esp32s3", "-p", str(port), "-b", "460800",
                   "--after", "hard_reset" if reset else "no_reset"]
        if args[0] == "get_security_info":
            command.append("--no-stub")
        return subprocess.run(command + list(args), text=True, check=True,
                              stdout=subprocess.PIPE if probe else None).stdout

    systemctl = ["systemctl", "--user"]
    active = shutil.which("systemctl") and subprocess.run(
        systemctl + ["is-active", "--quiet", "nexa.service"]).returncode == 0
    if active:
        subprocess.run(systemctl + ["stop", "nexa.service"], check=True)
    try:
        if shutil.which("fuser"):
            owners = subprocess.run(["fuser", str(port)], capture_output=True)
            require(owners.returncode == 1, "Close other serial monitors before updating")
        update(tool, directory, table, image)
    finally:
        if active:
            subprocess.run(systemctl + ["start", "nexa.service"], check=True)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Use ./scripts/update_es3c35p.sh /dev/ttyACM0")
    try:
        main(Path(sys.argv[1]).resolve(strict=True))
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        if getattr(error, "stdout", None):
            print(error.stdout, file=sys.stderr)
        sys.exit(f"Update stopped. {error}")
