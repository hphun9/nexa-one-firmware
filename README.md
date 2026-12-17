# NEXA ONE Firmware (`v0.7.0`) — ES3C35P (ESP32-S3)

Standalone + Radxa Companion firmware, LVGL v9.3.0 UI, Core C modules, Host unit tests, and SDL2 Desktop Simulator for the **LCDWiki 3.5" ESP32-S3 Display (`ES3C35P`)** (`480x320` ST77922 QSPI + FT6336U touch + ES8311/SC8002B audio + microSD + Wi-Fi + BLE 5.0).

Companion Radxa daemon repository: **https://github.com/hphun9/nexa-one-radxa**

## Highlights
- **Standalone Offline Suite**: Clock/Alarm/Stopwatch, Focus Pomodoro, Calculator, microSD File Manager (with delete & clean-SD), ES8311 Audio Recorder & WAV Player, Wi-Fi Tools (`STA`/`SoftAP`/Channel Analyzer/Ping), BLE 5.0 Scanner & Beacon (`NimBLE`, lazy-OFF at boot), Torch & RGB LED, Serial UART0, GPIO/ADC, Mini Games (`Snake`, `2048`), Weather, IoT Hub (`MQTT`/`HA`), and Cloud Voice AI.
- **Full Mode (USB-Serial/JTAG -> Radxa Zero 3W)**:
  - **Live Telemetry & Power Control** (`Mon` tab)
  - **Onboard Mic Voice STT + Codex AI** (`AI` tab & `Voice AI` screen): records 16 kHz PCM into OPI PSRAM (no microSD needed), streams to Radxa `faster-whisper` (VI/EN), supports Read-Only (`RO`) and `Agent` (`workspace-write`) modes, streaming progress, `Stop` cancel, and multi-turn history
  - **Termius-Style Bash PTY Terminal** (`Term` tab) with split-screen keyboard & extra-key toolbar
  - **Radxa Wi-Fi (`nmcli`) & Bluetooth (`bluetoothctl`) Manager** (`Net` tab)
  - **Tasks/Services/Projects & File Browser** (`Task` & `File` tabs)

## Build & Verify
```bash
# 1. Host Core C unit tests (11 suites)
./scripts/run_tests.sh

# 2. Desktop LVGL Simulator + Headless Screenshots
./scripts/build_sim.sh
./simulator/build/nexa_sim --smoke-gui

# 3. ESP32-S3 Firmware (ESP-IDF v5.4.x)
./scripts/build_firmware.sh
./scripts/package_dist.sh

# 4. Flash ES3C35P (MUST use DIO flash mode on ES3C35P, never QIO)
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 \
  --before default_reset --after hard_reset write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 16MB \
  0x0 dist/standard/nexa-one-standard-v0.7.0-es3c35p-merged.bin
```
