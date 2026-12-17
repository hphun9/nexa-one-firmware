# Phase 0 and 1 bring-up

## Compatibility and wiring

The [Radxa ZERO 3W](https://docs.radxa.com/en/zero/zero3) is suitable for a headless Linux sampler. The [LCDWiki ES3C35P](https://www.lcdwiki.com/3.5inch_ESP32-S3_Display) has its own display, input and memory. The [V1.0 specification](https://www.lcdwiki.com/res/ES3C35P/3.5inch_IPS_ESP32-S3_Specification_V1.0.pdf) lists 320×480 ST77922 QSPI, I²C touch at 0x55, 16 MB external flash and 8 MB octal PSRAM. Verify the physical variant before writing. See the [pin table and outstanding checks](board.md).

```text
5 V supply ── USB-C 1 power input ── Radxa ZERO 3W, Debian headless
                                          │
                                 USB 3.0 Type-C HOST
                                          │
                               USB data cable / CDC ACM
                                          │
                                   ES3C35P USB-C
                                          │
                             ESP32-S3 USB Serial/JTAG
                                    D− 19   D+ 20
                             ┌────────────┴─────────────┐
                         ST77922 QSPI            I²C touch + audio codec
                         native 320×480             SDA 38 / SCL 39
```

Checklist

- [ ] Use the existing 4 GB board, its boot media and a suitable supply. Radxa lists 5 V / 2 A for the SBC. Verify the complete peripheral load separately.
- [ ] Use a data-capable USB-C cable, or a host adapter and a USB-A to C data cable. Keep the Radxa power and host ports distinct. For standalone operation the display needs its own supported supply.
- [ ] The map needs no additional MCU, antenna, GPS receiver, card or Wi-Fi. Use a spare FAT32 card only for storage tests. Audio output requires a suitable speaker if absent from the kit.
- [ ] Do not connect parallel power sources or backfeed VBUS. No battery-to-Radxa supply or independent rails have been validated. Removing a sole USB supply resets the display. Test link loss by stopping the daemon while leaving USB power connected.
- [ ] UART0 on P2 is a future alternative. The ES3C35P reference gives TX 43 and RX 44. Check actual header orientation, both sides' voltage levels, Radxa pinmux and console ownership before wiring. The firmware link task currently uses USB. Leave P2 disconnected.

## Architecture and decisions

Use the two existing repositories side by side. The firmware repository owns `core/` (portable C), `ui/` (LVGL), `firmware/components/board_es3c35p/` (BSP), `firmware/main/` (HAL and FreeRTOS link task), `simulator/` and `tests/`. The [companion repository](https://github.com/hphun9/nexa-one-radxa) owns Linux device matching, transport, session state, sampling and the user service.

The [Flipper One architecture](https://docs.flipper.net/one/mcu-firmware/architecture) informs the split between an independent interface and Linux. Here the ESP32-S3 also owns touch and audio. The [Xiaozhi project](https://github.com/78/xiaozhi-esp32) is a reference for board-specific integration and voice features. Neither project is required at runtime. The installed factory application remains unidentified.

- Keep the [ST77922 component](https://components.espressif.com/components/espressif/esp_lcd_st77922/versions/2.1.1/readme), panel initialization table and ESP LVGL port. Shared I²C uses one bus. The display task performs local drawing with partial DMA buffers. The [offline map](offline-map.md) needs no streamed pixels or backend requests.
- The [ESP-IDF FreeRTOS](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/freertos_idf.html) link task handles host I/O separately, with short mutex-protected telemetry snapshots for the UI. The status dashboard is **Radxa → Mon**. Missing data clears to dashes. A valid status sample restores the dashboard.
- [USB Serial/JTAG](https://docs.espressif.com/projects/esp-idf/en/v5.4.5/esp32s3/api-guides/usb-serial-jtag-console.html) supplies CDC ACM without a USB bridge. No TinyUSB descriptors are needed. Reassess the [TinyUSB device stack](https://docs.espressif.com/projects/esp-idf/en/v5.4.5/esp32s3/api-reference/peripherals/usb_device.html) only if a dedicated binary interface is needed. No extra transport or GPIO has been enabled.
- Linux uses the existing Python `select` and `termios` transport, psutil and a user systemd unit. The [v1 protocol](protocol.md) separates request handling from transport. A desktop environment, web server and database are unnecessary for this milestone.

## 1. Inspect the hardware without writing

Run on the Radxa with an existing supported Debian image. If preparing new boot media, use the [official board documentation](https://docs.radxa.com/en/zero/zero3) to select the exact board image. Only use blank or explicitly approved media. Never reimage a working system for this feature.

```bash
cat /proc/device-tree/model
tr '\0' '\n' </proc/device-tree/compatible
grep MemTotal /proc/meminfo
lsblk -o NAME,SIZE,TYPE,MOUNTPOINT
ls -l /dev/serial/by-id /dev/ttyACM*
```

This development host reported Debian 12 aarch64, RK3566, a Zero 3W compatible string, 4,017,244 KiB usable RAM and a 59.5 GiB SD block device mounted as root. Sysfs showed Espressif `303a:1001` bound to `cdc_acm` at `ttyACM0`. The isolated development environment lacked the corresponding device node. This confirms host enumeration only.

Use `./scripts/fetch_board_docs.sh` on a networked development host for a new local reference directory and SHA-256 inventory. Compare the downloaded documents with the board marking, including the reset net and shared pins. Use [LCDWiki's examples and schematic index](https://www.lcdwiki.com/3.5inch_ESP32-S3_Display) if links change. The vendor quick-start and schematic downloads and example package could not be verified in this environment. No vendor firmware has been redistributed.

## 2. Host build and tests

Use a C11 compiler, CMake 3.16+, Ninja, Git, Python 3.11, zlib development headers and optionally SDL2 development files. On a fresh Debian development machine these correspond to `build-essential cmake ninja-build git python3 python3-venv python3-psutil zlib1g-dev libsdl2-dev`. Keep both repos on `develop`. Run from the firmware root.

```bash
./scripts/run_tests.sh
(cd ../nexa-one-radxa && python3 -m unittest radxa_daemon.test_daemon -v)
python3 tests/test_link.py
```

The last command opens two temporary pseudo-terminals and runs the actual daemon against a compiled C protocol peer. It does not touch the device. A different companion checkout can be passed as the first argument.

For the simulator, point `LVGL_SRC_DIR` at LVGL 9.3.0. A fresh networked setup can populate the default path once. Skip the clone when using a local checkout.

```bash
mkdir -p .toolchain/src
git clone --branch v9.3.0 --depth 1 https://github.com/lvgl/lvgl.git .toolchain/src/lvgl
NEXA_HEADLESS=ON ./scripts/build_sim.sh
OUT="$(mktemp -d)"
./simulator/build/nexa_sim --test-map "$OUT"
printf 'Screenshots in %s\n' "$OUT"
```

With SDL2 development headers and a desktop on the development computer, run `./scripts/build_sim.sh` and `./simulator/build/nexa_sim --no-sd`. A desktop is optional on the Radxa. On macOS the project also includes `scripts/setup_macos.sh`.

## 3. Target build

Use ESP-IDF v5.4.5 and the pinned component lock in `firmware/`. Supply a working ESP-IDF environment or install it in a new directory. The first install and component resolution need network access or a prepopulated cache. Device operation does not.

```bash
git clone --branch v5.4.5 --recursive --depth 1 --shallow-submodules \
    https://github.com/espressif/esp-idf.git "$HOME/esp-idf-v5.4.5"
"$HOME/esp-idf-v5.4.5/install.sh" esp32s3
source "$HOME/esp-idf-v5.4.5/export.sh"
idf.py --version
./scripts/build_firmware.sh
grep -E 'CONFIG_(ESPTOOLPY_FLASHMODE|ESPTOOLPY_FLASHSIZE|SPIRAM_MODE|IDF_TARGET)=' firmware/sdkconfig
```

For an existing ESP-IDF install start at the export command. Check the generated configuration for ESP32-S3, 16 MB, DIO, 80 MHz and octal PSRAM. Existing sdkconfig files retain their old selections. Use `idf.py menuconfig` from `firmware/` to correct them after checking the revision. Run `idf.py reconfigure` there if an older build tree missed newly added source files. Require a successful build and partition size check. The previous release's size report is historical.

## 4. Deploy and validate

1. Follow [backup and recovery](backup-and-flash.md) before changing flash. The application updater is intended for an existing NEXA installation with a matching partition table.
2. Power the display without a Linux service, Wi-Fi or card. Open Map, select Ha Noi, zoom, drag, tap Fit and rotate through all four orientations. Verify Home restores the chosen landscape direction. Check **Device → Touch Alignment** and the saved flip after a cold boot.
3. Connect the host as shown above and start the [Radxa companion](https://github.com/hphun9/nexa-one-radxa/blob/develop/README.md) using the verified serial. Check CPU, RAM, temperature if available, disk and network under **Radxa → Mon**. Compare with a fresh `python3 -c 'from radxa_daemon.system_ops import sample_status; print(sample_status())'` in the companion environment. Ignore the first CPU sample until sampling is primed.
4. Stop just the daemon. After more than 3.5 seconds verify **RADXA OFFLINE**, touch response, Home and the local map. Restart the daemon and confirm the numbers return without resetting the display. Repeat at least twice. Check the serial reconnect separately only if the display remains safely powered.
5. Complete the [peripheral checklist](backup-and-flash.md#5-physical-hardware-checklist) separately. No microphone, speaker, LED, card, battery or board-level display test is implied by the simulator results.

## Verification record for the map update

The host passed all 12 C suites, 10 daemon tests, 6 simulated updater tests, the two-session pseudo-terminal test, the headless map interaction test and the simulator screenshot sweep. The headless build used LVGL 9.2.2.

On 2026-12-17 the Radxa built and deployed firmware commit `54932ad` with ESP-IDF v5.4.5, Xtensa GCC 14.2.0 and LVGL 9.3.0. The companion ran commit `8b335be`.

- USB Serial/JTAG reported an ESP32-S3 revision v0.2 with 8 MB embedded PSRAM and 16 MiB flash. The chip revision does not identify the PCB revision.
- Two full readbacks of the existing NEXA installation matched byte for byte. Both private copies passed SHA-256 verification. The installed partition table matched the build.
- The updater wrote 2,131,008 bytes at `0x10000` and left the bootloader and partition table in place. Both the write check and a separate `verify_flash` passed. The application SHA-256 was `b19d66084925355d4176d397a9071381e1ce13d5a518e24a5da71b97ddf0f5c7`.
- After reset the daemon logged a v1 handshake and telemetry for CPU, RAM, temperature, disk and network. Two six-second daemon outages left USB enumerated. Telemetry resumed within two seconds of each service restart without a manual board reset.

The USB results do not verify pixels or touch. Physical map navigation, rotation, touch alignment and the visible offline state still need on-device checks.
