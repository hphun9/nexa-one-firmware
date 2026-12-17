# NEXA ONE Standard v0.7.0 — Test & Build Verification Report

## 1. Host Unit Tests (`scripts/run_tests.sh`)

- **Compiler**: AppleClang 21.0.0.21000401 (`-std=c11 -Wall -Wextra -Werror`)
- **Result**: **ALL 11 TEST SUITES PASSED (Exit 0)**
  - `[PASS] test_calculator`: decimal entry, arithmetic (`12.5 + 3.25 = 15.75`), backspace, sign toggle, `ERR: DIV/0`, and recovery on next digit.
  - `[PASS] test_focus_timer_and_nav_persistence`: Pomodoro 25m/5m defaults, 10s/5s test interval with fake monotonic clock, cross-screen navigation while running, pause/resume, completion counter, phase switch, and reset.
  - `[PASS] test_settings_and_wake_guard`: NVS save/reload (`avatar_style` included), default fallback, out-of-range sanitization, screen sleep timeout, and wake-tap swallow until finger release so underlying UI buttons are not clicked on wake.
  - `[PASS] test_file_browser_and_sd_errors`: missing SD (`NEXA_ERR_NO_SD`), mount failure, dirs-first listing, parent navigation, bounded text preview, invalid/unsafe path rejection, preview close on file delete, recursive folder deletion, Clean SD full wipe + `cwd` reset, and mid-browse SD removal.
  - `[PASS] test_recorder_and_backend_stub`: 44-byte RIFF/WAVE PCM header encode/decode, unique filename allocation (`REC_0002.WAV` when `REC_0001.WAV` exists), audio unavailability (`NEXA_ERR_UNAVAILABLE`), storage-full write failure (`NEXA_ERR_FULL`), missing SD, and non-blocking disconnected `Full Mode - Disconnected` backend interface.
  - `[PASS] test_wifi_ctrl`: SoftAP SSID/WPA2 validation, RSSI bar calculation, hidden SSID preservation (`<Hidden CHx>`), deduplication/sorting, CH 1–13 channel analyzer (`best_channel` calculation), and NVS-backed LRU saved Wi-Fi credentials (up to 4 slots: upsert/promotion/eviction/reload/remove).
  - `[PASS] test_radxa_proto_and_op_mode`: Radxa NDJSON v1 `hello`, `system.power.request`, `system.status`, `ai.ask`/`ai.reply`, `term.exec`/`term.input`/`term.clear`/`term.out`, `tasks.info`, `files.list`, `files.read`, `nexa_json_escape`, `nexa_json_find_string_ml`, `nexa_json_find_bool`, `full_caps` negotiation, and `3500ms` timeout clearing, plus NVS persistence/sanitization of `op_mode` and `radxa_transport`.
  - `[PASS] test_clock_alarm_and_stopwatch`: Wall clock (`UTC+7`), manual clock adjust, Alarm fire/stop/5m snooze, and Stopwatch start/pause/lap/reset.
  - `[PASS] test_games_snake_and_2048`: Snake direction guard, food growth, score tracking, and 2048 tile slide/merge/score rules.
  - `[PASS] test_iot_rules_and_json_parser`: Open-Meteo telemetry (skipping `"current_units"` string keys before `"current"` numeric keys) & AI JSON extractors (`nexa_json_find_number`, `nexa_json_find_string` skipping `null`/non-string keys) + WMO weather description mapping.
  - `[PASS] test_ble_ctrl_and_radxa_net`: `nexa_ble_rssi_bars`, `nexa_ble_format_mac`, `nexa_ble_upsert_device` deduplication/sorting/name-preservation, Radxa `term.sync`, `net.wifi.*`, `net.bt.*`, plus v0.7.0 `nexa_base64_encode`, `ai.ask` (`mode:"rw"`), `ai.cancel`, `ai.voice.begin/chunk/end`, and `ai.progress` parser/builders.

## 2. LVGL v9.3.0 Desktop Simulator (`scripts/build_sim.sh`)

- **Dependencies**: LVGL `v9.3.0`, SDL2 `release-2.32.10` (built locally in `.toolchain/sdl2`)
- **GUI Smoke Test**: `./simulator/build/nexa_sim --smoke-gui` -> `[SMOKE GUI] SDL2 window rendered cleanly` (Exit 0)
- **Headless 480x320 Screenshot Verification** (`./simulator/build/nexa_sim --screenshots docs/screenshots`):
  - `docs/screenshots/launcher.png`
  - `docs/screenshots/focus.png`
  - `docs/screenshots/device.png`
  - `docs/screenshots/calculator.png`
  - `docs/screenshots/files.png`
  - `docs/screenshots/files_confirm.png`
  - `docs/screenshots/recorder.png`
  - `docs/screenshots/settings.png`
  - `docs/screenshots/wifi.png`
  - `docs/screenshots/wifi_join.png`
  - `docs/screenshots/wifi_loading.png`
  - `docs/screenshots/clock.png`
  - `docs/screenshots/music.png`
  - `docs/screenshots/weather.png`
  - `docs/screenshots/voice.png`
  - `docs/screenshots/voice_ask.png`
  - `docs/screenshots/iot.png`
  - `docs/screenshots/serial.png`
  - `docs/screenshots/gpio.png`
  - `docs/screenshots/games.png`
  - `docs/screenshots/torch.png`
  - `docs/screenshots/launcher_orb.png`
  - `docs/screenshots/radxa.png`
  - `docs/screenshots/radxa_ai.png`
  - `docs/screenshots/radxa_term.png`
  - `docs/screenshots/radxa_term_kb.png`
  - `docs/screenshots/bt.png`
  - `docs/screenshots/radxa_net.png`
  - `docs/screenshots/radxa_net_bt.png`
  - `docs/screenshots/radxa_tasks.png`
  - `docs/screenshots/radxa_files.png`
- **Visual QA Fixes Applied**:
  - Replaced unsupported Unicode middle dot (`U+00B7`) in LVGL Montserrat labels with ASCII `-` to eliminate missing-glyph boxes (`Alpha - Ready`, `Full Mode - Disconnected`, `WORK - 25m`).
  - Fixed Settings percentage label text colors (`85%`, `75%`) and removed unintended scroll indicator on the Full Mode status card.
  - Tightened microSD telemetry string on Device screen (`3512 / 4096 MB free`) to fit cleanly on one line.
  - Displayed `<Hidden CHx>` labels cleanly for empty-SSID beacons in `screen_wifi.c` (`wifi.png`) and shifted RGB slider X offsets in `screen_torch.c` (`torch.png`) so knob circles never cover `R`/`G`/`B` labels.
  - Removed overlapping progress bar from `nexa_loading_box_t` (`ui_app.c`), replaced with flex-column centered Alpha Bot + `NEXA ONE // ALPHA BOT` + status text and 4-frame `NEXA_ALPHA_SCANNING` radar animation (`wifi_loading.png`).
  - Fixed `lv_keyboard` bottom alignment in `screen_wifi.c` (`wifi_join.png`) and all keyboard modals via `lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0)`, so all 4 keyboard rows remain visible cleanly on screen.
  - Shortened footer notice in `screen_gpio.c` (`gpio.png`) so text never clips at the right border, and moved Snake canvas framebuffer (`75 KB`) from `.bss` to PSRAM-backed heap allocation freed on `LV_EVENT_DELETE`.

## 3. ESP32-S3 Firmware Build (`scripts/build_firmware.sh`)

- **Target**: `esp32s3` (ESP-IDF `v5.4.5`, GCC `14.2.0`)
- **Pinned Components (`firmware/dependencies.lock`)**:
  - `espressif/esp_lcd_st77922 == 2.1.1`
  - `lvgl/lvgl == 9.3.0`
  - `espressif/esp_lvgl_port == 2.9.3`
  - `espressif/esp_codec_dev == 1.6.2`
  - `espressif/led_strip == 3.1.1`
- **Build Status**: **Succeeded (Exit 0, zero warnings in project components)**
- **Partition Fit & Size Summary (v0.7.0 Onboard Mic PSRAM -> Radxa Whisper STT + Streaming/Cancel/Agent Codex)**:
  - `nexa-one-standard.bin` (`Total image size: 2,122,112` B inside `0x300000` `factory` partition, `33%` free)
  - `DIRAM`: `177,427 / 341,760` bytes (`51.92%` used, `164,333` bytes free; 320 KB Voice PCM buffer allocated in OPI PSRAM, NimBLE lazy-OFF at boot)
  - `Flash Code`: `1,451,270` B | `Flash Data`: `520,804` B
  - Total merged image (`dist/standard/nexa-one-standard-v0.7.0-es3c35p-merged.bin`): `2,187,760` bytes (`0x2161f0`)

## 4. Packaging, Radxa Flash & Live End-to-End Verification

- Verified `dist/standard/nexa-one-standard-v0.7.0-es3c35p-merged.bin` (`2,187,760` bytes) and `SHA256SUMS.txt`.
- Verified `./scripts/build_sim.sh`, `./simulator/build/nexa_sim --smoke-gui`, and `./simulator/build/nexa_sim --screenshots docs/screenshots` (`exit 0`), visually inspecting `radxa_ai.png` (Mic/Type/New-Stop/RO-Agent/VI-EN + Orb + history box) and `voice.png`.
- Verified `radxa_daemon` Python unit suite (`8 tests OK` on both macOS host and Radxa Zero 3W under `/home/radxa/nexa-one-full/.venv`) covering `VoiceBuffer`, `ai.voice.begin/chunk/end`, `ai.progress`, `ai.cancel`, `mode:"rw"` (`workspace-write`), and headless `system.power.request`.
- Installed `faster-whisper 1.2.1` (`ctranslate2 4.9.3` aarch64 int8) on Radxa (`tiny` model preloaded in 19.6s on background warmup, `vad_filter=True` 2s clip inference in ~3.3s).
- Flashed `/dev/ttyACM0` directly from `radxa-zero3.local` (`esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 --before default_reset --after hard_reset write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0`, `Wrote 2187760 bytes (1292237 compressed) at 0x00000000 in 16.1 seconds`, `Hash of data verified`).
- Verified `nexa.service` active via `journalctl --user -u nexa.service`: `usb_open` (`/dev/ttyACM0`) -> `hello` (`version: 1, full: true`) -> `telemetry_started`.
- Published public repositories on GitHub (`hphun9`):
  - Firmware / LVGL UI / Core / Simulator: `https://github.com/hphun9/nexa-one-firmware`
  - Radxa Zero 3W Companion Daemon: `https://github.com/hphun9/nexa-one-radxa`
