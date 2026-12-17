#pragma once

/*
 * Verified Pinout for LCDWiki ES3C35P (ESP32-S3R8, 16MB Flash, 8MB OPI PSRAM)
 * Sources:
 *  - Official Schematic: 3.5inch_ESP32-S3_board.SchDoc (2026-01-30)
 *  - Specification V1.0 (2025-06-14)
 *  - Cross-checked probed ES3C35P hardware reference (see docs/board.md)
 */

/* LCD (ST77922 QSPI, native 320x480 portrait -> 480x320 landscape @ 270 deg) */
#define ES3C35P_LCD_HOST          SPI2_HOST
#define ES3C35P_LCD_PIN_CS        10
#define ES3C35P_LCD_PIN_CLK       12
#define ES3C35P_LCD_PIN_D0        11
#define ES3C35P_LCD_PIN_D1        13
#define ES3C35P_LCD_PIN_D2        14
#define ES3C35P_LCD_PIN_D3        9
#define ES3C35P_LCD_PIN_TE        42   /* Schematic QD1.8 = LCD_TE */
#define ES3C35P_LCD_PIN_RST       (-1) /* Tied to CHIP_PU / RESET button */
#define ES3C35P_LCD_PIN_BL        41   /* Active HIGH via Q4 BSS138 */

#define ES3C35P_LCD_NATIVE_W      320
#define ES3C35P_LCD_NATIVE_H      480
#define ES3C35P_LCD_H_RES         480
#define ES3C35P_LCD_V_RES         320
#define ES3C35P_LCD_PCLK_HZ       (40 * 1000 * 1000)

/* Shared I2C Bus (Touch 0x55 + ES8311 0x18 + Expansion P4) */
#define ES3C35P_I2C_PORT          0
#define ES3C35P_I2C_PIN_SDA       38
#define ES3C35P_I2C_PIN_SCL       39
#define ES3C35P_I2C_FREQ_HZ       400000

/* Capacitive Touch (Integrated Sitronix ST7123-compatible controller) */
#define ES3C35P_TOUCH_I2C_ADDR    0x55
#define ES3C35P_TOUCH_PIN_RST     48   /* Active LOW (U7 pin 36) */
#define ES3C35P_TOUCH_PIN_INT     47   /* Active LOW (U7 pin 37) */

/* Audio Subsystem (ES8311 @ 0x18 + LMA2718B381 Mic + SC8002B Speaker Amp) */
#define ES3C35P_AUDIO_I2C_ADDR    0x18 /* CE pin tied to AU_GND */
#define ES3C35P_AUDIO_I2S_PORT    0
#define ES3C35P_AUDIO_PIN_MCLK    17
#define ES3C35P_AUDIO_PIN_BCLK    18
#define ES3C35P_AUDIO_PIN_WS      21
#define ES3C35P_AUDIO_PIN_DOUT    15   /* ESP32 TX -> ES8311 DSDIN */
#define ES3C35P_AUDIO_PIN_DIN     16   /* ESP32 RX <- ES8311 ASDOUT */
#define ES3C35P_AUDIO_PIN_PA_EN   1    /* SC8002B SHUTDOWN, active LOW */

/* MicroSD Card (4-bit SDMMC Slot 1, no Card Detect pin) */
#define ES3C35P_SD_PIN_CLK        5
#define ES3C35P_SD_PIN_CMD        4
#define ES3C35P_SD_PIN_D0         6
#define ES3C35P_SD_PIN_D1         7
#define ES3C35P_SD_PIN_D2         2
#define ES3C35P_SD_PIN_D3         3
#define ES3C35P_SD_MOUNT_POINT    "/sdcard"

/* Addressable RGB LED (XL-5050RGBC-WS2812B, GRB) */
#define ES3C35P_RGB_PIN_DATA      40

/* Buttons & Misc */
#define ES3C35P_BOOT_BTN_PIN      0
#define ES3C35P_BAT_ADC_PIN       8
