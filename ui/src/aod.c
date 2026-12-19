#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <time.h>

LV_FONT_DECLARE(nexa_clock_96)

static lv_obj_t *caption(lv_obj_t *parent, const lv_font_t *font, int y, uint32_t color) {
    lv_obj_t *obj = lv_label_create(parent);
    lv_label_set_text(obj, "");
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_obj_align(obj, LV_ALIGN_CENTER, 0, y);
    return obj;
}

static lv_obj_t *rect(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color) {
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, w, h);
    lv_obj_align(obj, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_radius(obj, 3, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    return obj;
}

void nexa_aod_build(nexa_ui_app_t *app) {
    lv_obj_t *root = app->sleep_overlay;
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    app->aod.face = caption(root, &nexa_clock_96, -9, 0xf1f5f8);
    app->aod.date = caption(root, &nexa_vi_16, -78, 0x91dcf1);
    app->aod.outline = rect(root, -73, 69, 30, 16, 0x91dcf1);
    rect(root, -73, 69, 26, 12, 0x000000);
    app->aod.cap = rect(root, -55, 69, 3, 7, 0x91dcf1);
    app->aod.fill = rect(root, -73, 69, 22, 8, 0x91dcf1);
    app->aod.pct = caption(root, &lv_font_montserrat_20, 69, 0xceeaf2);
    lv_obj_align(app->aod.pct, LV_ALIGN_CENTER, -13, 69);
    app->aod.volts = caption(root, &lv_font_montserrat_14, 69, 0xa2b3c3);
    lv_obj_align(app->aod.volts, LV_ALIGN_CENTER, 60, 69);
    app->aod.last_minute = -1;
}

/* A manually adjusted, initially offline clock has a synthetic date. Never display that date. */
static void date_text(nexa_clock_t *clock, uint64_t now, char *text, size_t size) {
    static const char *const day[] = {"Chủ Nhật", "Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy"};
    if (clock->valid_time && clock->ntp_synced) {
        uint64_t delta = now < clock->base_mono_ms ? 0 : now - clock->base_mono_ms;
        time_t local = (time_t)(clock->epoch_base_sec + (int64_t)(delta / 1000) + 3600 * clock->tz_offset_hr);
        struct tm cal;
        if (gmtime_r(&local, &cal)) {
            snprintf(text, size, "%s, %d tháng %d", day[cal.tm_wday], cal.tm_mday, cal.tm_mon + 1);
            return;
        }
    }
    snprintf(text, size, "%s", clock->valid_time ? "Giờ đặt tay" : "Đặt giờ trong Clock");
}

static bool nexa_aod_render(nexa_ui_app_t *app, uint64_t now) {
    if (!app->wake_guard.asleep || app->idle_mode == NEXA_AOD_OFF) return false;
    uint8_t h, m;
    nexa_clock_get_hm_s(&app->clock, now, &h, &m, NULL);
    int minute = app->clock.valid_time ? h * 60 + m : 1440 + (int)((now / 60000) % 1440);
    if (minute == app->aod.last_minute) return false;
    app->aod.last_minute = minute;
    char text[64];
    date_text(&app->clock, now, text, sizeof text);
    nexa_ui_set_label_if_changed(app->aod.date, text);
    if (app->clock.valid_time) snprintf(text, sizeof text, "%02u:%02u", (unsigned)h, (unsigned)m);
    nexa_ui_set_label_if_changed(app->aod.face, app->clock.valid_time ? text : "--:--");
    int pct = app->last_power.est_pct;
    snprintf(text, sizeof text, "~%d%%", pct);
    nexa_ui_set_label_if_changed(app->aod.pct, pct < 0 ? "--%" : text);
    snprintf(text, sizeof text, "%d mV", (int)app->last_power.vbat_mv);
    nexa_ui_set_label_if_changed(app->aod.volts, (int)app->last_power.vbat_mv < 0 ? "-- mV" : text);
    int width = pct > 0 ? (22 * pct + 99) / 100 : 0;
    lv_obj_set_width(app->aod.fill, width);
    lv_obj_align(app->aod.fill, LV_ALIGN_CENTER, -84 + width / 2, 69);
    return true;
}

void nexa_ui_sample_power(nexa_ui_app_t *app, uint64_t now) {
    nexa_power_status_t sample = {0};
    if (!app->hal->power_get_status || app->hal->power_get_status(app->hal->ctx, &sample) != NEXA_OK)
        sample = (nexa_power_status_t){.vbat_mv = -1, .before_trim_mv = -1};
    app->last_power = sample;
    app->last_power_poll_ms = now;
}

void nexa_aod_tick(nexa_ui_app_t *app, uint64_t now) {
    if (!app->wake_guard.asleep || app->idle_mode == NEXA_AOD_OFF) return;
    const nexa_power_status_t *p = &app->last_power;
    if (!p->vbat_valid || !p->adc_calibrated ||
        !nexa_aod_allowed(app->idle_mode, now - app->wake_guard.sleep_entered_ms,
                          p->before_trim_mv, p->vbat_mv)) {
        app->idle_mode = NEXA_AOD_OFF; /* No repetitive relighting on voltage rebound. */
        if (app->hal->set_backlight) app->hal->set_backlight(app->hal->ctx, 0);
        app->last_applied_bl = 0;
    } else if (nexa_aod_render(app, now) && app->last_applied_bl != 3) {
        if (app->hal->set_backlight) app->hal->set_backlight(app->hal->ctx, 3);
        app->last_applied_bl = 3;
    }
}

void nexa_aod_enter(nexa_ui_app_t *app, uint64_t now, bool manual) {
    if (app->current_screen == NEXA_SCREEN_MIRROR) nexa_ui_navigate(app, NEXA_SCREEN_LAUNCHER);
    nexa_bot_cancel(app,false);
    nexa_settings_stop_lamp(app);
    for (lv_indev_t *dev = lv_indev_get_next(NULL); dev; dev = lv_indev_get_next(dev)) {
        if (lv_indev_get_type(dev) == LV_INDEV_TYPE_POINTER &&
            lv_indev_get_state(dev) == LV_INDEV_STATE_PRESSED) lv_indev_wait_release(dev);
    }
    app->tap_start = app->tap_release = app->tap_until = 0;
    app->wait_touch_up = app->touch_down;
    nexa_wake_guard_force_sleep_at(&app->wake_guard, now);
    if (app->hal->standby_budget) app->hal->standby_budget(app->hal->ctx, true);
    app->idle_mode = nexa_aod_mode(app->settings.aod_mode, manual);
    app->aod.last_minute = -1;
    if (app->hal->set_backlight) app->hal->set_backlight(app->hal->ctx, 0);
    app->last_applied_bl = 0;
    lv_obj_move_foreground(app->sleep_overlay);
    lv_obj_clear_flag(app->sleep_overlay, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_sample_power(app, now);
    nexa_aod_tick(app, now);
}