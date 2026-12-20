#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_FW_VERSION "0.9.8-portrait"
#define NEXA_PRODUCT_NAME "NEXA ONE"
#define NEXA_EDITION_NAME "Standard"

#define NEXA_SCREEN_WIDTH  480
#define NEXA_SCREEN_HEIGHT 320

typedef enum {
    NEXA_SCREEN_BOOT = 0,
    NEXA_SCREEN_LAUNCHER,
    NEXA_SCREEN_FOCUS,
    NEXA_SCREEN_CALC,
    NEXA_SCREEN_FILES,
    NEXA_SCREEN_RECORDER,
    NEXA_SCREEN_DEVICE,
    NEXA_SCREEN_TOUCH_TEST,
    NEXA_SCREEN_SETTINGS,
    NEXA_SCREEN_ABOUT,
    NEXA_SCREEN_WIFI,
    NEXA_SCREEN_TORCH,
    NEXA_SCREEN_RADXA,
    NEXA_SCREEN_CLOCK,
    NEXA_SCREEN_MUSIC,
    NEXA_SCREEN_WEATHER,
    NEXA_SCREEN_VOICE,
    NEXA_SCREEN_IOT,
    NEXA_SCREEN_SERIAL,
    NEXA_SCREEN_GPIO,
    NEXA_SCREEN_GAMES,
    NEXA_SCREEN_BT,
    NEXA_SCREEN_MAP,
    NEXA_SCREEN_GPS,
    NEXA_SCREEN_DIAG,
    NEXA_SCREEN_I2C,
    NEXA_SCREEN_MIRROR,
    NEXA_SCREEN_COUNT
} nexa_screen_id_t;

typedef enum {
    NEXA_THEME_SLATE_CYAN = 0,
    NEXA_THEME_TACTICAL_AMBER = 1,
    NEXA_THEME_HIGH_CONTRAST = 2,
    NEXA_THEME_COUNT
} nexa_theme_id_t;

typedef enum {
    NEXA_ALPHA_BOOT = 0,
    NEXA_ALPHA_IDLE,
    NEXA_ALPHA_HAPPY,
    NEXA_ALPHA_FOCUS,
    NEXA_ALPHA_DONE,
    NEXA_ALPHA_RECORDING,
    NEXA_ALPHA_SCANNING,
    NEXA_ALPHA_WARNING,
    NEXA_ALPHA_SLEEP,
    NEXA_ALPHA_SPEAKING
} nexa_alpha_state_t;

typedef enum {
    NEXA_MODE_STANDALONE = 0,
    NEXA_MODE_FULL_RADXA = 1,
    NEXA_MODE_DESKTOP_HDMI = 2,
    NEXA_MODE_COUNT
} nexa_op_mode_t;

typedef enum {
    NEXA_AVATAR_AUTO = 0,  /* ChatGPT Orb when Radxa connected, Pixel Alpha when Standalone */
    NEXA_AVATAR_PIXEL = 1,
    NEXA_AVATAR_ORB = 2,
    NEXA_AVATAR_COUNT = 3
} nexa_avatar_style_t;

typedef enum {
    NEXA_OK = 0,
    NEXA_ERR_INVALID_ARG = -1,
    NEXA_ERR_NO_SD = -2,
    NEXA_ERR_IO = -3,
    NEXA_ERR_FULL = -4,
    NEXA_ERR_NOT_FOUND = -5,
    NEXA_ERR_UNAVAILABLE = -6,
    NEXA_ERR_BUSY = -7
} nexa_err_t;

typedef struct {
    uint64_t uptime_ms;
    const char *fw_version;
    const char *board_name;
    uint32_t cpu_freq_mhz;
    uint32_t heap_free_bytes;
    uint32_t heap_total_bytes;
    uint32_t heap_largest_dma_bytes;
    uint32_t psram_free_bytes;
    uint32_t psram_total_bytes;
    uint32_t flash_size_bytes;
    bool sd_mounted;
    uint32_t sd_total_mb;
    uint32_t sd_free_mb;
    bool touch_available;
    bool usb_connected;
    const char *reset_reason;
    bool audio_available;
    bool rgb_available;
    bool is_simulator;
} nexa_device_info_t;

typedef enum {
    NEXA_BACKEND_DISCONNECTED = 0,
    NEXA_BACKEND_CONNECTING = 1,
    NEXA_BACKEND_CONNECTED = 2
} nexa_backend_state_t;

typedef struct {
    nexa_backend_state_t (*get_state)(void *ctx);
    const char *(*get_status_label)(void *ctx);
    void (*poll_nonblocking)(void *ctx);
} nexa_backend_iface_t;

#ifdef __cplusplus
}
#endif