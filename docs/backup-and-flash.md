# ES3C35P backup, deployment and recovery

No build or test command requires a device. Do not use a write command until the owner has approved overwriting the exact target and a verified private backup exists. A backup made after a previous flash contains the **current image**. It cannot recover the original factory image. Look for the original private dump or a vendor recovery package for the exact revision.

## 1. Identify the board

- Photograph the PCB markings and both sides, record the boot logo, version screen, flash size and existing partitions. Do not infer the factory software from the product name. Confirm that this is the LCDWiki ES3C35P variant described in [board.md](board.md).
- Use a data-capable USB cable. Stop the serial daemon or monitor if it owns the port. On Linux, identify the correct port using `ls -l /dev/serial/by-id` and `udevadm info -q property -n /dev/ttyACM0`. On macOS check `/dev/cu.usbmodem*`. The expected USB Serial/JTAG ID is `303a:1001`. Compare the serial to the intended board.
- Activate the ESP-IDF v5.4.5 environment. These examples use esptool 4.x. They can reset the board, so stop any recording and safely remove external storage first. If automatic download mode fails, hold BOOT, press and release RESET, then release BOOT.

```bash
read -r -p 'Verified serial device path: ' PORT
esptool.py --chip esp32s3 -p "$PORT" chip_id
esptool.py --chip esp32s3 -p "$PORT" flash_id
espefuse.py --chip esp32s3 --port "$PORT" summary
```

Stop on a flash-size mismatch, security restrictions, enabled secure boot, enabled flash encryption or an uncertain eFuse result. Do not change eFuses. The following instructions assume an unlocked **16 MiB** target. Verify PSRAM independently using boot diagnostics, since flash size alone does not identify PSRAM.

## 2. Make two full readbacks before any write

Run in Bash. Keep the path private. Dumps can contain network credentials, settings and user files. Never add them to a repository. [Espressif's flash command reference](https://docs.espressif.com/projects/esptool/en/release-v4/esp32s3/esptool/basic-commands.html) describes the address and size parameters.

```bash
(
    set -eu
    umask 077
    mkdir -p "$HOME/.nexa-backups"
    backup="$(mktemp -d "$HOME/.nexa-backups/es3c35p.XXXXXX")"
    cd "$backup"
    printf 'Private backup directory %s\n' "$backup"
    for file in current.bin check.bin; do
        esptool.py --chip esp32s3 -p "${PORT:?verify the port first}" -b 460800 \
            --after no_reset read_flash 0x0 0x1000000 "$file"
        test "$(wc -c < "$file")" -eq 16777216
    done
    cmp current.bin check.bin
    shasum -a 256 current.bin check.bin > SHA256SUMS
    shasum -a 256 -c SHA256SUMS
)
```

Require two identical 16,777,216-byte reads and two matching hashes. Keep a second secure copy with the hardware identity and date. Resolve read errors or differences before continuing. Press RESET to return to the existing firmware.

## 3. Deploy only after approval

Build as described in [bring-up.md](bring-up.md). Confirm the new image fits the 3 MiB factory partition. Inspect `firmware/build/flasher_args.json` and compare the layout with the device's partition table. Any partition change requires a migration decision. A full install can invalidate existing data even if only the listed images are written.

For an existing matching NEXA layout, compatible bootloader and unchanged partition table, the optional **application-only** update from the repository root is

```bash
(cd firmware && idf.py -p "${PORT:?verify the port first}" app-flash)
```

For an approved **first installation** on a matching unlocked board, use the build's individual images and generated offsets

```bash
(cd firmware && idf.py -p "${PORT:?verify the port first}" flash)
```

Choose one operation. The project expects the bootloader at `0x0`, partition table at `0x8000` and application at `0x10000`. The current defaults select DIO at 80 MHz per the previous NEXA deployment notes. Check the generated settings on existing builds. Avoid merged-image writes across the NVS gap. Never place an application-only image at zero. No erase or format is required by the map.

## 4. Recovery only

If the display stays blank, try the physical RESET button first. LCD reset is shared with the MCU. Inspect the boot output, flash mode, power stability and exact board revision. If restoration is necessary, obtain separate authorization to replace **all** flash contents, including NVS and any changes since the backup. Recheck the chip, port, security configuration and backup hashes. Enter download mode as above.

```bash
read -r -p 'Verified private backup directory: ' BACKUP
(
    set -eu
    cd "${BACKUP:?}"
    shasum -a 256 -c SHA256SUMS
    test "$(wc -c < current.bin)" -eq 16777216
    cmp current.bin check.bin
    esptool.py --chip esp32s3 -p "${PORT:?}" -b 460800 --after no_reset \
        write_flash --flash_mode keep --flash_freq keep --flash_size keep 0x0 current.bin
    esptool.py --chip esp32s3 -p "$PORT" -b 460800 verify_flash 0x0 current.bin
)
```

Press RESET and compare the boot behavior with the pre-flash record. Do not use a different device's dump.

## 5. Physical hardware checklist

- [ ] Open **Map** without Wi-Fi, Radxa or a card. Test the last page of Places in portrait, all four rotations, drag and Home. Verify there is no clipping below row 320 in portrait.
- [ ] Reverse landscape in Settings, power-cycle and verify both the boot orientation and touch positions. Change back and repeat.
- [ ] Confirm independent power before a cable-removal test. Otherwise stop and restart only the daemon. Check the disconnected monitor and automatic recovery.
- [ ] **Offline Cold Boot**: Boot via USB power or 5V adapter with NO Radxa, NO PC host app, and NO microSD card inserted. Verify boot splash skips on tap and Launcher (`480x320` landscape) renders crisp without mirroring or clipping.
- [ ] **Touch Alignment**: Open `Device -> Touch Alignment`. Tap all 4 corner circles (`TL`, `TR`, `BL`, `BR`) and drag across the screen; verify dot tracks finger accurately.
- [ ] **Focus Timer**: Start Pomodoro work timer, switch to `Calculator` and `Files`, verify top status bar pill continues counting down, and check Alpha celebration on completion.
- [ ] **Calculator**: Verify decimal arithmetic (`12.5 * 2 = 25`), `BKSP`, `C`, and `1 / 0 =` showing `ERR: DIV/0` cleanly.
- [ ] **Sleep / Wake Guard**: Wait for configured Screen Timeout (or tap `Settings -> Sleep Screen`). Tap directly over a Launcher tile location while asleep — verify screen wakes up **without** launching the tile underneath until the next tap.
- [ ] **NVS Persistence**: Change Theme (`Tactical Amber`), Timeout (`30s`), Brightness, and Volume in `Settings`. Unplug power, wait 5 seconds, replug, and confirm all settings persisted.
- [ ] **microSD Files & Hot Removal**: Boot without card (`NO SD` badge, clear warning in `Files`). Insert FAT32 card and tap `Retry` (verify directories, sizes, parent navigation, bounded text preview). Remove card mid-browse and confirm clean error state without freezing or formatting.
- [ ] **Audio Recorder & Speaker**: With FAT32 microSD inserted, tap `Recorder -> START REC`, speak into the downward-facing MEMS mic, tap `STOP & SAVE`, verify `REC_0001.WAV` appears, and tap to play back through the connected speaker.
- [ ] **RGB LED**: In `Device`, tap `Cyan`, `Amber`, `Green`, `Red`, `Off` and verify the onboard WS2812B LED matches each color.
