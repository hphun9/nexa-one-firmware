# NEXA ONE Standard - ES3C35P 0.9.10-city

### TP.HCM offline streets

Open **Map > OSM SD** without selecting a destination to start near Bến Thành. Tap **Tìm**, enter an unaccented name such as `cho ben thanh`, press the keyboard check mark, then select a result to pin it. The list shows up to 12 matches. Drag to look around. Tap the map to replace a pin, or use Fit to return to the country view. No GPS, live traffic, automatic routing or network requests. Blue arrows show mapped one-way directions, not vehicle permissions. Check posted signs.

The optional `/maps/HCM099.BIN` on microSD contains vector geometry at z15-z18, with a street and landmark index. Missing or invalid index data leaves the original tile viewer available. Detail and coverage depend on the source; not every alley, building or restriction is mapped. To rebuild on a computer with Python 3.12, osmium and shapely, run `python scripts/build_city.py vietnam.osm.pbf HCM099.BIN` using a Vietnam extract containing relation 1973756. Do not overwrite an existing pack. For USB maintenance on a trusted cable, CITY_BEGIN exclusively creates this path. For a new pack send the 128-byte header in one base64 SD_PUT_CHUNK and close with SD_PUT_END. Always check the byte count and SHA-256 using SD_STAT and CITY_HASH after closing the file. An existing file must never be truncated to retry. On 0.9.10, use `scripts/city_transfer.py` with an already verified exclusive link. It validates the entire partial file against the expected package before sending `CITY_NEXT offset crc32 base64` (decimal byte position, eight lowercase hexadecimal checksum digits, up to 2700 raw bytes). The device only writes at the exact end of the fixed file and replies `CITY AT next_offset` after close, or `CITY AT 0` on rejection. If an acknowledgement is missing, recheck the persisted prefix before continuing. Verify the full SHA-256 on the card before use. USB is not authenticated; only connect a trusted host.

Map data: [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), ODbL. City data is not bundled with the firmware or source.

Rotate on Home to change the layout of every Standard app and set the next Pocket orientation. Map keeps its own rotate button. Tap a map point to center the pin; the tip marks the coordinate. On OSM SD the zoom buttons skip missing center tiles and MAX means no finer local image. Edge gaps may use a smoothed parent or a grid; no network fetch.

Use the rotate button next to Standard 2s for independent Pocket rotation. Requires the matching touch driver: session bit 30 selects 320x480 RGB565 and touch bounds instead of 480x320. Rotation starts a new session without closing Linux applications.

1. **Standard:** tap the lock or press BOOT to lock. After the lock transition, tap twice to wake. Use two quick taps, lifting your finger between them (55-440 ms gap, first hold at most 320 ms). A single tap, timer or BOOT cannot unlock. If the touch sensor fails, use hardware reset.
2. **Radxa USB:** install the matching [display driver](https://github.com/hphun9/nexa-one-radxa/tree/feat/usb-mirror-double-tap). Connect the panel to USB-C 2 HOST on the Zero 3W. Select Radxa USB below Alpha. Touch controls the dedicated Pocket desktop. Tap to click, double tap to double click, hold for 550 ms to right click, swipe vertically to scroll, drag horizontally or hold then move to drag. Gestures are delivered on release. Hold the top-right **Standard 2s** button for two seconds and release to return to Standard, even without a frame or USB link. This 120x28 area is local, not sent to Linux. BOOT held for three seconds remains an alternative. A short press does nothing in this view. No HDMI input, external UART or GPS. Only connect trusted hosts: anyone holding the enabled panel can use the Linux user session.
3. **Alpha:** local mode matches three learned patterns, not arbitrary speech. HTTPS audio is opt-in. Prefer temporary configuration: explicit Save writes the key to plaintext NVS. Never publish private dumps.

**Alpha face and USB setup:** Alpha uses the same avatar as the launcher. Bot mode enlarges the original 16x16 sprite with sharp square pixels. It blinks, listens, thinks, smiles, signals errors and moves its mouth briefly during text replies. Orb mode follows the launcher too. For direct OpenAI audio, use the paired Radxa helper with a new restricted project key. On the panel choose Alpha > API > Nhận USB. The 90-second window closes on cancel, lock or navigation. Accept only a trusted local USB connection: the USB hop is not encrypted or authenticated. A single import stages a masked draft for the fixed OpenAI Chat Completions URL and gpt-audio-1.5. Editing the destination clears the imported key. Choose Dùng tạm for RAM or Lưu for unencrypted NVS. Xóa API removes the active saved setting, not old flash snapshots. Use Local to switch to Wi-Fi, then Nói, Xong and Gửi; recording alone never uploads audio. A working network, clock, model access and billing are required.

Standard retains Wi-Fi, Clock, I2C scan, Map, Files, Recorder, Music, Settings and Diag. Older UI modules in source are not launcher features. The native USB link is for trusted hosts only. A connected USB host prevents the idle Light Sleep path. On battery, the external touch IRQ on GPIO47 resumes polling, not the display. The firmware uses explicit **Light Sleep**, not Deep Sleep. No power draw is inferred from display state. Clock/AOD settings still govern whether the clock is shown before darkness.

## Development

Use the ESP-IDF setup and [backup safeguards](docs/backup-and-flash.md). Build the Standard project from `firmware/`. Never overwrite the partition table, NVS or bootloader for an app update. Run host regression with `python3 -B -m unittest discover -s tests`, the C suite and the headless simulator. For the USB wire test use `python3 tests/test_view_wire.py /path/to/nexa-view-driver` with a C compiler, zlib, Pillow and pyserial. The ESP32 uses ROM inflate; the host test uses zlib. Device verification is separate from the simulator.

## Earlier project notes (historical UI and backend)


Standalone ESP32-S3 touchscreen firmware, a portable C core and an LVGL simulator. The [Radxa companion](https://github.com/hphun9/nexa-one-radxa) provides the optional Linux backend over USB Serial/JTAG.

## Vietnam map and rotation

Open **Map → Places** to browse 75 locations. Tap a label to center the map, drag to explore, zoom from 1× to 16× and tap **Fit** to return to the overview. Data lives in the firmware. No Wi-Fi, SD card, GPS or Radxa is needed. This is a regional overview without street routing or live location.

![Offline map](docs/screenshots/map.png)

**Settings → Rotate 180 deg** saves a 180-degree flip for the whole UI. The circular arrow inside Map cycles through all four directions. Home restores the chosen Home orientation. See the [map controls, portrait preview and sources](docs/offline-map.md) and [data license](docs/map-license.txt).

## Development

Keep the two repositories side by side. The [Phase 0 and Phase 1 guide](docs/bring-up.md) covers compatibility, wiring, toolchains, headless tests, deployment and acceptance checks. Run the following from this checkout with LVGL installed at `.toolchain/src/lvgl` or `LVGL_SRC_DIR`.

```bash
./scripts/run_tests.sh
NEXA_HEADLESS=ON ./scripts/build_sim.sh
OUT="$(mktemp -d)"
./simulator/build/nexa_sim --test-map "$OUT"
python3 tests/test_link.py
```

For desktop development with SDL2 use `./scripts/build_sim.sh` and `./simulator/build/nexa_sim`. For the ESP32-S3 build use ESP-IDF v5.4.5, LVGL v9.3.0 and `./scripts/build_firmware.sh`. Review the [board pinout](docs/board.md) and [mandatory backup and recovery procedure](docs/backup-and-flash.md) before flashing. Historical [v0.7.0 test results](docs/test-report.md) describe an earlier revision.

## Existing applications

- Standalone tools include clock, alarm, focus timer, calculator, file browser, recorder, WAV player, torch, GPIO, serial tools, BLE and games. Weather and cloud functions require a network.
- **Radxa → Mon** shows live CPU, RAM, temperature, disk and link status. The [v1 protocol](docs/protocol.md) describes reconnects, error handling and local power confirmation.
- The companion also supports AI, network management, task and file views. Production firmware omits the shell controls. The historical terminal demo is confined to the simulator's mock HAL.