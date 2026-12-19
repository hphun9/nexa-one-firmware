#include "nexa/settings_store.h"
#include <stddef.h>

#define KEY_THEME      "theme"
#define KEY_TIMEOUT    "timeout_s"
#define KEY_BRIGHTNESS "bright_pct"
#define KEY_VOLUME     "vol_pct"
#define KEY_FLIP       "flip_screen"
#define KEY_MUTED      "muted"
#define KEY_OP_MODE    "op_mode"
#define KEY_RX_TRANS   "rx_trans"
#define KEY_AVATAR     "avatar"
#define KEY_PWR_SAVE   "pwr_save"
#define KEY_GPS_BAUD   "gps_baud"
#define KEY_BAT_CAL    "bat_cal_mv"

void nexa_settings_defaults(nexa_settings_t *s) {
    if (!s) {
        return;
    }
    s->theme = NEXA_THEME_SLATE_CYAN;
    s->screen_timeout_sec = 60;
    s->brightness_pct = 85;
    s->volume_pct = 75;
    s->audio_muted = false;
    s->flip_screen = false;
    s->op_mode = NEXA_MODE_STANDALONE;
    s->radxa_transport = 0;
    s->avatar_style = NEXA_AVATAR_AUTO;
    s->power_saving = false;
    s->aod_mode = NEXA_AOD_SMART;
    s->gps_baud = 38400;
    s->bat_cal_mv = 0;
}

void nexa_settings_sanitize(nexa_settings_t *s) {
    if (!s) {
        return;
    }
    if ((int)s->theme < 0 || s->theme >= NEXA_THEME_COUNT) {
        s->theme = NEXA_THEME_SLATE_CYAN;
    }
    if (s->screen_timeout_sec != 0 && s->screen_timeout_sec != 15 &&
        s->screen_timeout_sec != 30 && s->screen_timeout_sec != 60 &&
        s->screen_timeout_sec != 120) {
        s->screen_timeout_sec = 60;
    }
    if (s->brightness_pct < 20) {
        s->brightness_pct = 20;
    } else if (s->brightness_pct > 100) {
        s->brightness_pct = 100;
    }
    if (s->volume_pct > 100) {
        s->volume_pct = 100;
    }
    if ((int)s->op_mode < 0 || s->op_mode >= NEXA_MODE_COUNT) {
        s->op_mode = NEXA_MODE_STANDALONE;
    }
    if (s->radxa_transport > 1) {
        s->radxa_transport = 0;
    }
    if (s->avatar_style >= NEXA_AVATAR_COUNT) {
        s->avatar_style = NEXA_AVATAR_AUTO;
    }
    if (s->gps_baud != 9600U && s->gps_baud != 38400U && s->gps_baud != 115200U) {
        s->gps_baud = 38400U;
    }
    if ((unsigned)s->aod_mode > NEXA_AOD_ALWAYS) s->aod_mode = NEXA_AOD_OFF;
    if (s->bat_cal_mv < -300) {
        s->bat_cal_mv = -300;
    } else if (s->bat_cal_mv > 300) {
        s->bat_cal_mv = 300;
    }
}

void nexa_settings_load(const nexa_hal_t *hal, nexa_settings_t *out) {
    if (!out) {
        return;
    }
    nexa_settings_defaults(out);
    if (!hal || !hal->nvs_get_i32) {
        return;
    }
    int32_t v = 0;
    if (hal->nvs_get_i32(hal->ctx, KEY_THEME, &v) == NEXA_OK) {
        out->theme = (nexa_theme_id_t)v;
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_TIMEOUT, &v) == NEXA_OK) {
        out->screen_timeout_sec = (uint16_t)v;
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_BRIGHTNESS, &v) == NEXA_OK) {
        out->brightness_pct = (uint8_t)v;
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_VOLUME, &v) == NEXA_OK) {
        out->volume_pct = (uint8_t)v;
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_MUTED, &v) == NEXA_OK) {
        out->audio_muted = (v != 0);
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_OP_MODE, &v) == NEXA_OK) {
        out->op_mode = (nexa_op_mode_t)v;
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_RX_TRANS, &v) == NEXA_OK) {
        out->radxa_transport = (uint8_t)v;
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_AVATAR, &v) == NEXA_OK) {
        out->avatar_style = (uint8_t)v;
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_FLIP, &v) == NEXA_OK) {
        out->flip_screen = (v == 1);
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_PWR_SAVE, &v) == NEXA_OK) {
        out->power_saving = (v != 0);
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_GPS_BAUD, &v) == NEXA_OK) {
        out->gps_baud = (uint32_t)v;
    }
    if (hal->nvs_get_i32(hal->ctx, KEY_BAT_CAL, &v) == NEXA_OK) {
        out->bat_cal_mv = v >= -300 && v <= 300 ? (int16_t)v : 0;
    }
    nexa_err_t status = hal->nvs_get_i32(hal->ctx, "aod_mode", &v);
    if (status == NEXA_OK) out->aod_mode = (unsigned)v <= NEXA_AOD_ALWAYS ? (nexa_aod_t)v : NEXA_AOD_OFF;
    else if (status != NEXA_ERR_NOT_FOUND) out->aod_mode = NEXA_AOD_OFF;
    nexa_settings_sanitize(out);
}

nexa_err_t nexa_settings_save(const nexa_hal_t *hal, const nexa_settings_t *s) {
    if (!hal || !s || !hal->nvs_set_i32) {
        return NEXA_ERR_INVALID_ARG;
    }
    nexa_settings_t clean = *s;
    nexa_settings_sanitize(&clean);

    nexa_err_t err = hal->nvs_set_i32(hal->ctx, KEY_THEME, (int32_t)clean.theme);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_TIMEOUT, (int32_t)clean.screen_timeout_sec);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_BRIGHTNESS, (int32_t)clean.brightness_pct);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_VOLUME, (int32_t)clean.volume_pct);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_MUTED, clean.audio_muted ? 1 : 0);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_OP_MODE, (int32_t)clean.op_mode);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_RX_TRANS, (int32_t)clean.radxa_transport);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_AVATAR, (int32_t)clean.avatar_style);
    if (err != NEXA_OK) return err;

    err = hal->nvs_set_i32(hal->ctx, KEY_FLIP, clean.flip_screen ? 1 : 0);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_PWR_SAVE, clean.power_saving ? 1 : 0);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_GPS_BAUD, (int32_t)clean.gps_baud);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, "aod_mode", (int32_t)clean.aod_mode);
    if (err != NEXA_OK) return err;
    err = hal->nvs_set_i32(hal->ctx, KEY_BAT_CAL, (int32_t)clean.bat_cal_mv);
    if (err != NEXA_OK) return err;

    if (hal->nvs_commit) {
        return hal->nvs_commit(hal->ctx);
    }
    return NEXA_OK;
}

void nexa_wake_guard_init(nexa_wake_guard_t *g, uint64_t now_ms) {
    if (!g) {
        return;
    }
    g->asleep = false;
    g->swallow_until_release = false;
    g->last_activity_ms = now_ms;
    g->sleep_entered_ms = 0;
}

void nexa_wake_guard_force_sleep(nexa_wake_guard_t *g) {
    if (!g) {
        return;
    }
    g->asleep = true;
    g->swallow_until_release = false;
    g->sleep_entered_ms = 0;
}

void nexa_wake_guard_force_sleep_at(nexa_wake_guard_t *g, uint64_t now_ms) {
    if (!g) {
        return;
    }
    g->asleep = true;
    g->swallow_until_release = false;
    g->sleep_entered_ms = now_ms;
}

void nexa_wake_guard_process(nexa_wake_guard_t *g, uint64_t now_ms,
                             uint16_t timeout_sec, bool pressed,
                             bool *out_sleep_changed, bool *out_pass_to_ui) {
    if (out_sleep_changed) *out_sleep_changed = false;
    if (out_pass_to_ui) *out_pass_to_ui = g && !g->asleep;
    if (!g) {
        return;
    }

    if (g->asleep) {
        if (pressed) {
            if (g->sleep_entered_ms > 0ULL && now_ms < g->sleep_entered_ms + 350ULL) {
                if (out_pass_to_ui) *out_pass_to_ui = false;
                return;
            }
            g->asleep = false;
            g->swallow_until_release = true;
            g->last_activity_ms = now_ms;
            g->sleep_entered_ms = 0;
            if (out_sleep_changed) *out_sleep_changed = true;
            if (out_pass_to_ui) *out_pass_to_ui = false;
        } else {
            if (out_pass_to_ui) *out_pass_to_ui = false;
        }
        return;
    }

    if (g->swallow_until_release) {
        if (!pressed) {
            g->swallow_until_release = false;
        }
        g->last_activity_ms = now_ms;
        if (out_pass_to_ui) *out_pass_to_ui = false;
        return;
    }

    if (pressed) {
        g->last_activity_ms = now_ms;
        if (out_pass_to_ui) *out_pass_to_ui = true;
        return;
    }

    if (timeout_sec > 0 && now_ms > g->last_activity_ms) {
        uint64_t elapsed_ms = now_ms - g->last_activity_ms;
        if (elapsed_ms >= (uint64_t)timeout_sec * 1000ULL) {
            g->asleep = true;
            if (out_sleep_changed) *out_sleep_changed = true;
            if (out_pass_to_ui) *out_pass_to_ui = false;
            return;
        }
    }
    if (out_pass_to_ui) *out_pass_to_ui = true;
}
