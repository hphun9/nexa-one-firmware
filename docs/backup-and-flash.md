# ES3C35P Manual Backup, Flashing & Hardware Verification Guide

> **Safety Notice**: Build scripts in this repository NEVER write to your device automatically. Read every command below carefully before flashing.

---

## 1. Identify Port & Board

1. Connect the **LCDWiki ES3C35P** via its USB Type-C port directly to your Mac.
2. Activate the local toolchain:
   ```bash
   cd /Users/phungnh/Downloads/nexa-one-standard
   source scripts/env.sh
   ```
3. Verify the USB-Serial/JTAG port and Espressif VID/PID (`0x303A:0x1001`):
   ```bash
   ls -la /dev/cu.usbmodem*
   ioreg -p IOUSB -l -w 0 | grep -E '"USB Product Name"|"USB Vendor Name"|idVendor|idProduct'
   ```
   Expected on this machine: `/dev/cu.usbmodem1101` (`Espressif` / `USB JTAG_serial debug unit`, `idVendor = 12346` (`0x303A`), `idProduct = 4097` (`0x1001`)).

---

## 2. Check Chip ID & Security Restrictions (Read-Only)

Run these read-only checks before any write:

```bash
PORT=/dev/cu.usbmodem1101
esptool.py --chip esp32s3 --port "$PORT" chip_id
esptool.py --chip esp32s3 --port "$PORT" flash_id
espefuse.py --port "$PORT" summary
```

Verify:
- Detected Flash size is **16MB** (e.g., `0x4018` / `16MB`).
- `SPI_BOOT_CRYPT_CNT` is `Disable` (flash encryption disabled) and `SECURE_BOOT_EN` is `False` (secure boot disabled).
  - **STOP** if flash encryption or secure boot is enabled on your unit — flashing unsigned images onto a locked device can brick it.

If the port does not respond to auto-reset, enter download mode manually:
1. Hold the **BOOT** button (`GPIO0`).
2. Press and release **RESET** (`CHIP_PU`), then release **BOOT**.

---

## 3. Optional Private Factory Flash Backup

If you change your mind and want a private full 16 MB factory dump before flashing (keep dumps outside Git and release archives):

```bash
mkdir -p "$HOME/.nexa-backups"
PORT=/dev/cu.usbmodem1101
esptool.py --chip esp32s3 --port "$PORT" --baud 460800 \
  read_flash 0x0 0x1000000 "$HOME/.nexa-backups/es3c35p_factory_16mb.bin"
shasum -a 256 "$HOME/.nexa-backups/es3c35p_factory_16mb.bin" | tee "$HOME/.nexa-backups/es3c35p_factory_16mb.sha256"
```

**Restore limitations**:
- Restoring `es3c35p_factory_16mb.bin` overwrites NVS settings (`0x9000..0xEFFF`) as well as any data written to the FAT partition (`ffat`).
- Never commit `*.bin` dumps or `.nexa-backups/` to Git.

---

## 4. Flash NEXA ONE Standard v0.1.0

Verify package checksums first:

```bash
cd /Users/phungnh/Downloads/nexa-one-standard/dist/standard
shasum -a 256 -c SHA256SUMS.txt
```

### Option A — Flash Individual Images Using Exact Offsets (Recommended)

Check exact generated offsets in `dist/standard/flash_offsets.txt`, then run:

```bash
cd /Users/phungnh/Downloads/nexa-one-standard
source scripts/env.sh
PORT=/dev/cu.usbmodem1101

esptool.py --chip esp32s3 --port "$PORT" --baud 460800 \
  --before default_reset --after hard_reset write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 16MB \
  0x0     dist/standard/bootloader.bin \
  0x8000  dist/standard/partition-table.bin \
  0x10000 dist/standard/nexa-one-standard-app-only.bin
```

> Note: `nexa-one-standard-app-only.bin` is the application binary ONLY and must NOT be flashed at `0x0` without `bootloader.bin` and `partition-table.bin`.

### Option B — Flash Validated Merged Full Image (`0x0`)

```bash
esptool.py --chip esp32s3 --port "$PORT" --baud 460800 \
  --before default_reset --after hard_reset write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 16MB \
  0x0 dist/standard/nexa-one-standard-v0.1.0-es3c35p-merged.bin
```

---

## 5. CRITICAL Post-Flash Power-Cycle Note

On the ES3C35P, the ST77922 display reset pin is wired directly to `CHIP_PU` (no independent GPIO reset line). If coming from different firmware (such as the factory Xiaozhi demo), a soft USB reset can leave the panel controller unreset with a blank screen despite clean serial logs.

**After flashing:** physically **unplug and replug the USB-C cable** (or press the physical **RESET** button on the back of the board).

---

## 6. Physical Hardware Verification Checklist (To Run on ES3C35P)

- [ ] **Offline Cold Boot**: Boot via USB power or 5V adapter with NO Radxa, NO PC host app, and NO microSD card inserted. Verify boot splash skips on tap and Launcher (`480x320` landscape) renders crisp without mirroring or clipping.
- [ ] **Touch Alignment**: Open `Device -> Touch Alignment`. Tap all 4 corner circles (`TL`, `TR`, `BL`, `BR`) and drag across the screen; verify dot tracks finger accurately.
- [ ] **Focus Timer**: Start Pomodoro work timer, switch to `Calculator` and `Files`, verify top status bar pill continues counting down, and check Alpha celebration on completion.
- [ ] **Calculator**: Verify decimal arithmetic (`12.5 * 2 = 25`), `BKSP`, `C`, and `1 / 0 =` showing `ERR: DIV/0` cleanly.
- [ ] **Sleep / Wake Guard**: Wait for configured Screen Timeout (or tap `Settings -> Sleep Screen`). Tap directly over a Launcher tile location while asleep — verify screen wakes up **without** launching the tile underneath until the next tap.
- [ ] **NVS Persistence**: Change Theme (`Tactical Amber`), Timeout (`30s`), Brightness, and Volume in `Settings`. Unplug power, wait 5 seconds, replug, and confirm all settings persisted.
- [ ] **microSD Files & Hot Removal**: Boot without card (`NO SD` badge, clear warning in `Files`). Insert FAT32 card and tap `Retry` (verify directories, sizes, parent navigation, bounded text preview). Remove card mid-browse and confirm clean error state without freezing or formatting.
- [ ] **Audio Recorder & Speaker**: With FAT32 microSD inserted, tap `Recorder -> START REC`, speak into the downward-facing MEMS mic, tap `STOP & SAVE`, verify `REC_0001.WAV` appears, and tap to play back through the connected speaker.
- [ ] **RGB LED**: In `Device`, tap `Cyan`, `Amber`, `Green`, `Red`, `Off` and verify the onboard WS2812B LED matches each color.
