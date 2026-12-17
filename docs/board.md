# LCDWiki ES3C35P Hardware Reference (NEXA ONE Standard)

> **Verification scope** — The [official specification](https://www.lcdwiki.com/res/ES3C35P/3.5inch_IPS_ESP32-S3_Specification_V1.0.pdf) and [product I/O table](https://www.lcdwiki.com/3.5inch_ESP32-S3_Display) agree with the display, capacitive touch, USB, UART, audio, SD and LED GPIO assignments used below. The schematic pin references and bench observations are inherited from the v0.7.0 project notes. The schematic and quick-start downloads could not be independently retrieved during the map update. Confirm the PCB revision and the specific nets on the matching schematic before changing wiring. USB identification alone cannot establish these details.

## 1. Board Identification

- **Model**: LCDWiki `ES3C35P` (also sold as `ES3C35P-NS` without speaker, and rebadged on retail listings)
- **MCU**: Espressif **ESP32-S3R8** (QFN56, Xtensa LX7 dual-core @ 240 MHz, 40 MHz crystal)
- **Memory**:
  - **Flash**: 16 MB external QSPI flash. The project now defaults to DIO boot at 80 MHz
  - **PSRAM**: 8 MB internal Octal (OPI) PSRAM @ 80 MHz (`CONFIG_SPIRAM_MODE_OCT=y`)
- **Display**: 3.5-inch IPS TFT (`HMX035CTFT-001`), Sitronix **ST77922** controller, Quad-SPI (QSPI), native `320x480` portrait (`RGB565`), `480x320` landscape UI
- **Touch**: Integrated Sitronix capacitive touch controller on ST77922 die, I2C address `0x55` (ST7123-compatible 16-bit big-endian register map)
- **Audio Codec**: **ES8311** (`0x18` on shared I2C) + analog MEMS microphone (`LMA2718B381-OA7`) + **SC8002B** speaker amplifier
- **Storage**: MicroSD card slot wired in 4-bit SDIO/SDMMC mode (no Card Detect pin)
- **Indicator**: Single addressable WS2812B RGB LED (`XL-5050RGBC-WS2812B`) on GPIO40
- **USB**: Native ESP32-S3 USB-Serial/JTAG (`GPIO19` D-, `GPIO20` D+, VID `0x303A`, PID `0x1001`, macOS port `/dev/cu.usbmodem1101`)

## 2. Official & Reference Sources

1. Official Product Page: <https://www.lcdwiki.com/3.5inch_ESP32-S3_Display>
2. Official Hardware Specification V1.0 (2025-06-14): <https://www.lcdwiki.com/res/ES3C35P/3.5inch_IPS_ESP32-S3_Specification_V1.0.pdf>
3. Official Schematic (`3.5inch_ESP32-S3_board.SchDoc`, dated `1/30/2026`): <https://www.lcdwiki.com/res/ES3C35P/ESP32-S3%E5%8E%9F%E7%90%86%E5%9B%BE.pdf>
4. Official IO Allocation Table: <https://www.lcdwiki.com/res/ES3C35P/ESP32-S3_IO%E8%B5%84%E6%BA%90%E5%88%86%E9%85%8D%E8%A1%A8.xlsx>
5. Quick Start Manual: <https://www.lcdwiki.com/res/ES3C35P/3.5inch_ESP32-S3_Quick_Start_Manual.pdf>
6. ESP-IDF ESP32-S3 Documentation: <https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/>
7. LVGL v9 Documentation: <https://docs.lvgl.io/>
8. Cross-checked probed ES3C35P hardware reference: <https://github.com/jlmeredith/ES3C35P/blob/main/docs/HARDWARE.md>

## 3. ES3C35P reference pin mapping (`ESP32-S3R8`)

| Subsystem | Signal | GPIO | Direction / Notes | Verification Source |
|---|---|---:|---|---|
| **LCD (QSPI)** | `LCD_CS` | `GPIO10` | Output, active LOW | Schematic `QD1` pin 9, Spec §4.2, Probed ref |
| | `LCD_SCK` | `GPIO12` | Output, QSPI clock (40 MHz) | Schematic `QD1` pin 12, Spec §4.2, Probed ref |
| | `LCD_SDA0` (D0) | `GPIO11` | I/O, QSPI data 0 | Schematic `QD1` pin 13, Spec §4.2, Probed ref |
| | `LCD_SDA1` (D1) | `GPIO13` | I/O, QSPI data 1 | Schematic `QD1` pin 10, Spec §4.2, Probed ref |
| | `LCD_SDA2` (D2) | `GPIO14` | I/O, QSPI data 2 | Schematic `QD1` pin 17, Spec §4.2, Probed ref |
| | `LCD_SDA3` (D3) | `GPIO9` | I/O, QSPI data 3 | Schematic `QD1` pin 18, Spec §4.2, Probed ref |
| | `LCD_TE` | `GPIO42` | Input, tearing effect | Schematic `QD1` pin 8, `U7` pin 48 (IO table mislabels as DC) |
| | `LCD_RST` | `CHIP_PU` | Shared with MCU RESET button (`reset_gpio_num = -1`) | Schematic `QD1` pin 15, `U7` pin 4 |
| | `LCD_BL` | `GPIO41` | Output, active HIGH via `Q4` (BSS138) + 10K pulldown `R32` | Schematic `Q4`, Spec §4.2, Probed ref |
| **Touch (I2C)** | `CTP_SDA` | `GPIO38` | Shared I2C SDA (10K pull-up `R29`), addr `0x55` | Schematic `U7` pin 43, Probed ref |
| | `CTP_SCL` | `GPIO39` | Shared I2C SCL (10K pull-up `R30`) | Schematic `U7` pin 44, Probed ref |
| | `CTP_RST` | `GPIO48` | Output, active LOW reset | Schematic `U7` pin 36 (`CTP_RST`), `QD1` pin 4 |
| | `CTP_INT` | `GPIO47` | Input, active LOW interrupt | Schematic `U7` pin 37 (`CTP_INT`), `QD1` pin 3 |
| **Audio (I2S + I2C)** | `AU_SDA` / `AU_SCL` | `GPIO38` / `GPIO39` | Shared I2C bus, ES8311 addr `0x18` (`CE` tied to `AU_GND`) | Schematic `U5` pins 1, 19, 20 |
| | `I2S_MCK` | `GPIO17` | Output, Master Clock | Schematic `U5` pin 2, `U7` pin 23 |
| | `I2S_SCK` (BCLK) | `GPIO18` | Output, Bit Clock | Schematic `U5` pin 6, `U7` pin 24 |
| | `I2S_LRC` (WS) | `GPIO21` | Output, Word Select | Schematic `U5` pin 8, `U7` pin 27 |
| | `I2S_DO` (ESP32 TX) | `GPIO15` | Output, ESP32 -> ES8311 `DSDIN` | Schematic `U7` pin 22 (`I2S_DO`) -> `U5` pin 9 (`DSDIN`) |
| | `I2S_DI` (ESP32 RX) | `GPIO16` | Input, ES8311 `ASDOUT` -> ESP32 | Schematic `U5` pin 7 (`ASDOUT`) -> `U7` pin 21 (`I2S_DI`) |
| | `AUDIO_EN` | `GPIO1` | Output, **active LOW** (`SHUTDOWN` on SC8002B, 10K pull-up `R26`) | Schematic `U6` pin 1, Spec §4.2 |
| **MicroSD (4-bit SDIO)** | `SD_CLK` | `GPIO5` | SDMMC Slot 1 CLK (10K pull-up) | Schematic `SD_CARD1` pin 5 |
| | `SD_CMD` | `GPIO4` | SDMMC Slot 1 CMD (10K pull-up `R37`) | Schematic `SD_CARD1` pin 3 |
| | `SD_D0` | `GPIO6` | SDMMC Slot 1 D0 (10K pull-up `R35`) | Schematic `SD_CARD1` pin 7 |
| | `SD_D1` | `GPIO7` | SDMMC Slot 1 D1 (10K pull-up `R34`) | Schematic `SD_CARD1` pin 8 |
| | `SD_D2` | `GPIO2` | SDMMC Slot 1 D2 (10K pull-up `R17`) | Schematic `SD_CARD1` pin 1 |
| | `SD_D3` | `GPIO3` | SDMMC Slot 1 D3 (10K pull-up `R18`) | Schematic `SD_CARD1` pin 2 |
| **RGB LED** | `RGB_LED` | `GPIO40` | Output, WS2812B data (5V VDD, GRB order) | Schematic `LED2`, Spec §4.2 |
| **Buttons & Misc** | `BOOT` (`KEY2`) | `GPIO0` | Input, active LOW (10K pull-up `R10`) | Schematic `KEY2` |
| | `BAT_ADC` | `GPIO8` | Analog input (`ADC1_CH7`), 100K/100K divider (`R14/R15`) | Schematic `BAT+` divider |
| | `USB_D-` / `USB_D+` | `GPIO19` / `GPIO20` | Native USB-Serial/JTAG | Schematic `USB2`, `U7` pins 25/26 |
| | `UART0 TX / RX` | `GPIO43` / `GPIO44` | `P2` 1.25mm 4P header (100R series `R38/R39`) | Schematic `U7` pins 49/50 |
| | `Expansion` | `GPIO45` / `GPIO46` | `P3` 1.25mm 4P header (strapping pins — unused) | Schematic `P3`, `U7` pins 51/52 |

## 4. Documented Vendor Errata & Critical Driver Quirks

1. **Touch I2C Address (`0x55` vs `0x38`)**: The linked LCDWiki specification, page 5, lists **`0x55`**, which matches the existing driver. Verify the address on the actual unit after reset.
2. **Touch Reset vs Interrupt in IO Table**: `ESP32-S3_IO资源分配表.xlsx` swaps the descriptions of `IO47` and `IO48`. The schematic (`U7` pins 36/37) unambiguously wires **`IO48` = `CTP_RST`** and **`IO47` = `CTP_INT`**.
3. **Cold-Boot Touch Reset Ordering**: Because `GPIO48` holds the touch controller in reset until driven HIGH, probing the I2C bus before pulsing `CTP_RST` LOW -> HIGH will not detect `0x55`. Firmware pulses `GPIO48` LOW (20 ms) -> HIGH (120 ms) and triggers `i2c_master_bus_reset()` if needed before probing `0x55`.
4. **IO42 Signal Name**: The IO table erroneously lists `IO42` as LCD command/data (`DC`). In QSPI mode there is no `DC` pin; the schematic wires `IO42` to `QD1` pin 8 (`LCD_TE`).
5. **UART0 TX/RX Swapped in IO Table**: The IO table swaps TX/RX labels on `IO43`/`IO44`. ESP32-S3 hardware maps `U0TXD` = `GPIO43`, `U0RXD` = `GPIO44`.
6. **ST77922 Init Table & Panel Reset**:
   - The upstream `espressif/esp_lcd_st77922` built-in init array targets a `532x300` panel and fails on this `320x480` panel. Firmware provides the 56-entry vendor ES3C35P init sequence + `SLPOUT`, `INVON`, `DISPON`, `TEON` via `st77922_vendor_config_t.init_cmds`.
   - `LCD_RST` is tied to `CHIP_PU`. A software reboot over USB does **not** reset the display silicon; after flashing from factory firmware, a physical power-cycle or pressing the board `RESET` button is required.
7. **ST77922 MADCTL Rotation & 4-Pixel QSPI Rounding**:
   - Probed on this physical ES3C35P unit: the ST77922 silicon ignores `MADCTL.MV` (hardware X/Y swap) while honoring `MADCTL.MY`, which caused hardware `swap_xy=true, mirror_y=true` to render upside-down in portrait.
   - Therefore firmware keeps the panel in native `320x480` portrait (`MADCTL=0x00`, `supports_madctl_mv=0`, `esp_lcd_panel_mirror(false, false)`) and enables `esp_lvgl_port` software rotation (`sw_rotate=true`) with `lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_270)` for crisp `480x320` landscape.
   - LVGL v9 `indev_pointer_proc()` automatically transforms raw native `320x480` portrait touch coordinates for the active orientation, so `es3c35p_touch.c` reports raw `0..319` / `0..479` coordinates directly.
   - The saved landscape flip uses rotation 90. Map can also use native 0 and 180 portrait modes. The rounder clips to the current logical width and height. Physical checks in all directions are pending.
   - QSPI pixel writes require `x1, x2, y1, y2` aligned to multiples of 4 (`x1 & ~3`, `((x2 + 4) & ~3) - 1`), enforced via `disp_cfg.rounder_cb`.
8. **Shared I2C Bus (`GPIO38/39`)**: Touch (`0x55`), ES8311 (`0x18`), and `P4` expansion share `I2C_NUM_0`. Firmware creates exactly one `i2c_master_bus_handle_t` in `es3c35p_board.c` and passes it to touch and audio drivers.
9. **Audio Amplifier Polarity**: SC8002B pin 1 is active-LOW `SHUTDOWN` (pulled high by `R26` 10K). Enable speaker output by driving `GPIO1` LOW (`pa_reverted = true`).
10. **Internal PSRAM / Flash Pins**: `GPIO26–GPIO37` are reserved for Octal PSRAM and QSPI Flash and must never be configured as application GPIO.

## 5. Remaining Unknowns (Pending Physical Hardware Testing)

- Exact runtime touch interrupt (`GPIO47`) pulse polarity/stability vs polling (firmware uses 20 ms polling on `0x0010` + full report read at `0x0014`, which clears the ready flag reliably).
- Actual ES8311 microphone gain (`LMA2718B381-OA7` analog input sensitivity) and speaker output gain headroom on physical hardware.
- Physical `HMX035CTFT-001` panel lot variation (two parameter bytes `0x71=0xD0`, `0xBE=0x26,0x00,0x9D` match the ES3C35P factory firmware variant; physical visual verification is required after flashing).
- Battery ADC (`GPIO8`) voltage divider calibration curve (intentionally omitted from Standard UI so no uncalibrated battery percentage is shown).
