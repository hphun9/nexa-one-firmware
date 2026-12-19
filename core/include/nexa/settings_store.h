#pragma once

#include "nexa/app_types.h"
#include "nexa/hal.h"
#include "nexa/power_mgr.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    nexa_theme_id_t theme;
    uint16_t screen_timeout_sec; /* 0 = never, else 15 / 30 / 60 / 120 */
    uint8_t brightness_pct;      /* 20..100 */
    uint8_t volume_pct;          /* 0..100 */
    bool audio_muted;
    bool flip_screen;            /* Reverse landscape orientation */
    nexa_op_mode_t op_mode;      /* Standalone / Full Radxa / Desktop HDMI */
    uint8_t radxa_transport;     /* 0 = USB Serial, 1 = UART0 GPIO43/44 */
    uint8_t avatar_style;        /* 0 = Auto (Orb in Full Mode), 1 = Pixel, 2 = Orb */
    nexa_aod_t aod_mode;
    bool power_saving;           /* Reduces backlight/timeout without deep sleep */
    uint32_t gps_baud;           /* 9600, 38400 (NEO-M10N default), 115200 */
    int16_t bat_cal_mv;          /* User ADC voltage trim offset (-300..+300 mV) */
} nexa_settings_t;

typedef struct {
    bool asleep;
    bool swallow_until_release;
    uint64_t last_activity_ms;
    uint64_t sleep_entered_ms;
} nexa_wake_guard_t;

void nexa_settings_defaults(nexa_settings_t *s);
void nexa_settings_sanitize(nexa_settings_t *s);
void nexa_settings_load(const nexa_hal_t *hal, nexa_settings_t *out);
nexa_err_t nexa_settings_save(const nexa_hal_t *hal, const nexa_settings_t *s);

void nexa_wake_guard_init(nexa_wake_guard_t *g, uint64_t now_ms);
void nexa_wake_guard_force_sleep(nexa_wake_guard_t *g);
void nexa_wake_guard_force_sleep_at(nexa_wake_guard_t *g, uint64_t now_ms);
/*
 * Updates sleep/wake state given touch `pressed` at `now_ms`.
 * When waking from sleep on touch press, sets `*out_pass_to_ui = false`
 * and keeps swallowing events until touch release so underlying buttons
 * are never accidentally triggered on wake.
 */
void nexa_wake_guard_process(nexa_wake_guard_t *g, uint64_t now_ms,
                             uint16_t timeout_sec, bool pressed,
                             bool *out_sleep_changed, bool *out_pass_to_ui);

#ifdef __cplusplus
}
#endif
