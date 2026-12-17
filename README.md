# NEXA ONE firmware · ES3C35P

Standalone ESP32-S3 touchscreen firmware, a portable C core and an LVGL simulator. The [Radxa companion](https://github.com/hphun9/nexa-one-radxa) provides the optional Linux backend over USB Serial/JTAG.

## Vietnam map and rotation

Open **Map → Places** to browse 75 locations. Tap a label to center the map, drag to explore, zoom from 1× to 16× and tap **Fit** to return to the overview. Data lives in the firmware. No Wi-Fi, SD card, GPS or Radxa is needed. This is a regional overview without street routing or live location.

![Offline map](docs/screenshots/map.png)

**Settings → Rotate 180 deg** saves a reversed landscape orientation for the whole UI. The circular arrow inside Map cycles through all four directions. Home restores your saved landscape setting. See the [map controls, portrait preview and sources](docs/offline-map.md) and [data license](docs/map-license.txt).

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
