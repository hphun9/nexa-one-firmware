#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    lv_obj_t *lbl_theme;
    lv_obj_t *lbl_timeout;
    lv_obj_t *lbl_bright;
    lv_obj_t *lbl_vol, *volume, *minus, *plus;
    lv_obj_t *lbl_mute;
    lv_obj_t *btn_pwr_save;
    lv_obj_t *lbl_pwr_save;
    lv_obj_t *lbl_rotation;
    lv_obj_t *panel, *modes[4], *hint, *live, *raw;
    lv_obj_t *meter, *steps[4], *value, *notice, *reset;
    lv_obj_t *lamp, *reading, *result, *progress;
    bool checking;
    unsigned count;
    uint64_t started, last;
    int first[5], recent[5];
    int reference, baseline;
    uint64_t captured;
} settings_ctx_t;

/* This panel is owned by Settings. Only an explicit choice or Save writes one key. */
static lv_obj_t *text_at(lv_obj_t *parent, int x, int y, const char *text, const lv_font_t *font,
                         lv_color_t color) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_pos(l, x, y);
    if (lv_display_get_horizontal_resolution(NULL)==320 && x==16) lv_obj_set_width(l, 288);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *choice(nexa_ui_app_t *app, lv_obj_t *root, int x, int y, int width,
                        const char *label, lv_event_cb_t cb) {
    const nexa_palette_t *p = nexa_theme_palette(app->settings.theme);
    lv_obj_t *button = lv_button_create(root);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, 44);
    nexa_theme_apply_btn(button, p, p->surface_alt, p->text);
    lv_obj_set_style_pad_all(button, 0, 0);
    lv_obj_add_event_cb(button, cb, LV_EVENT_CLICKED, app);
    lv_obj_t *l = lv_label_create(button);
    lv_obj_set_style_text_font(l, &nexa_vi_14, 0);
    lv_label_set_text(l, label);
    lv_obj_center(l);
    return button;
}

static lv_obj_t *page(nexa_ui_app_t *app, const char *title) {
    const nexa_palette_t *p = nexa_theme_palette(app->settings.theme);
    lv_obj_t *root = lv_obj_create(app->content_area);
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(root, p->bg, 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    text_at(root, 16, 12, title, &lv_font_montserrat_20, p->text);
    return root;
}

static bool save_one(const nexa_hal_t *hal, const char *name, int value, int previous) {
    if (!hal->nvs_set_i32 || !hal->nvs_get_i32 || !hal->nvs_commit) return false;
    if (hal->nvs_set_i32(hal->ctx, name, value) != NEXA_OK) return false;
    int32_t stored = 0;
    if (hal->nvs_commit(hal->ctx) == NEXA_OK &&
        hal->nvs_get_i32(hal->ctx, name, &stored) == NEXA_OK && stored == value) return true;
    /* A failed commit can leave a staged value visible to the next settings write.
     * Restore the prior choice best-effort, but never report success on this path. */
    if (hal->nvs_set_i32(hal->ctx, name, previous) == NEXA_OK) (void)hal->nvs_commit(hal->ctx);
    return false;
}

void nexa_settings_power_labels(nexa_ui_app_t *app) {
    settings_ctx_t *ctx = app->screen_ctx;
    if (!ctx || !ctx->panel) return;
    char b[64];
    if (app->last_power.vbat_valid)
        snprintf(b, sizeof b, "%d mV   ~%u%%", (int)app->last_power.vbat_mv, (unsigned)app->last_power.est_pct);
    else snprintf(b, sizeof b, "-- mV   --%%");
    nexa_ui_set_label_if_changed(ctx->live, b);
    if ((int)app->last_power.before_trim_mv < 0) snprintf(b, sizeof b, "ADC unavailable");
    else snprintf(b, sizeof b, "Raw %d mV   Offset %+d mV", (int)app->last_power.before_trim_mv, app->settings.bat_cal_mv);
    nexa_ui_set_label_if_changed(ctx->raw, b);
}

static void show_mode(nexa_ui_app_t *app) {
    static const char *const info[] = {
        "Tắt đèn màn hình ngay khi nghỉ.",
        "Khóa hoặc tự nghỉ: hiện 15 giây rồi tắt.",
        "Hiện 15 giây rồi tắt đèn màn hình.",
        "Luôn hiện khi nghỉ. Tốn pin hơn Eco."
    };
    const nexa_palette_t *p = nexa_theme_palette(app->settings.theme);
    settings_ctx_t *ctx = app->screen_ctx;
    for (unsigned i = 0; i < 4; ++i) {
        bool active = i == (unsigned)app->settings.aod_mode;
        nexa_theme_apply_btn(ctx->modes[i], p, active ? p->accent_dim : p->surface_alt,
                             active ? p->accent : p->text);
        lv_obj_set_style_border_color(ctx->modes[i], active ? p->accent : p->border, 0);
    }
    lv_label_set_text(ctx->hint, info[app->settings.aod_mode]);
}

static void set_mode(lv_event_t *event) {
    nexa_ui_app_t *app = lv_event_get_user_data(event);
    settings_ctx_t *ctx = app->screen_ctx;
    for (unsigned i = 0; i < 4; ++i) {
        if (lv_event_get_target(event) != ctx->modes[i]) continue;
        if (app->settings.aod_mode != i && !save_one(app->hal, "aod_mode", (int)i, app->settings.aod_mode)) {
            lv_label_set_text(ctx->hint, "Không lưu được chế độ");
            return;
        }
        app->settings.aod_mode = (nexa_aod_t)i;
        show_mode(app);
        return;
    }
}

static void close_page(lv_event_t *event) {
    nexa_ui_app_t *app = lv_event_get_user_data(event);
    settings_ctx_t *ctx = app->screen_ctx;
    lv_obj_t *old = ctx->meter ? ctx->meter : ctx->panel;
    if (ctx->meter) ctx->meter = NULL;
    else ctx->panel = NULL;
    lv_obj_delete(old);
}

static void meter_text(settings_ctx_t *ctx) {
    char b[48];
    snprintf(b, sizeof b, "Meter: %d mV", ctx->reference);
    lv_label_set_text(ctx->value, ctx->baseline < 0 ? "Meter: -- mV" : b);
}

static void adjust_meter(lv_event_t *event) {
    const int step[] = {-10, -1, 1, 10};
    nexa_ui_app_t *app = lv_event_get_user_data(event);
    settings_ctx_t *ctx = app->screen_ctx;
    for (unsigned i = 0; i < 4; ++i) {
        if (lv_event_get_target(event) != ctx->steps[i]) continue;
        int next = ctx->reference + step[i];
        if (nexa_meter_offset(ctx->baseline, next) != NEXA_BAD_OFFSET) {
            ctx->reference = next;
            meter_text(ctx);
            lv_label_set_text(ctx->notice, "Chỉ lưu khi đã đối chiếu với đồng hồ đo.");
        } else lv_label_set_text(ctx->notice, "Ngoài giới hạn. Kiểm tra lại số đo.");
    }
}

static void save_meter(lv_event_t *event) {
    nexa_ui_app_t *app = lv_event_get_user_data(event);
    settings_ctx_t *ctx = app->screen_ctx;
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    nexa_ui_sample_power(app, now);
    int offset = 0;
    if (lv_event_get_target(event) != ctx->reset) {
        offset = nexa_meter_offset(ctx->baseline, ctx->reference);
        if (offset == NEXA_BAD_OFFSET || now - ctx->captured > 60000 || !app->last_power.vbat_valid || !app->last_power.adc_calibrated ||
            abs((int)app->last_power.before_trim_mv - ctx->baseline) > 12) {
            lv_label_set_text(ctx->notice, "Số đo đã đổi hoặc hết hạn. Mở lại để đo.");
            return;
        }
    }
    if (!save_one(app->hal, "bat_cal_mv", offset, app->settings.bat_cal_mv)) {
        lv_label_set_text(ctx->notice, "Không lưu được hiệu chỉnh");
        return;
    }
    app->settings.bat_cal_mv = offset;
    if (app->hal->power_set_cal_mv) app->hal->power_set_cal_mv(app->hal->ctx, (int16_t)offset);
    nexa_ui_sample_power(app, now);
    nexa_settings_power_labels(app);
    close_page(event);
}

static void open_meter(lv_event_t *event) {
    nexa_ui_app_t *app = lv_event_get_user_data(event);
    settings_ctx_t *ctx = app->screen_ctx;
    const nexa_palette_t *p = nexa_theme_palette(app->settings.theme);
    ctx->captured = app->hal->monotonic_ms(app->hal->ctx);
    nexa_ui_sample_power(app, ctx->captured);
    ctx->baseline = (int)app->last_power.before_trim_mv;
    ctx->reference = (int)app->last_power.vbat_mv;
    lv_obj_t *root = ctx->meter = page(app, "Battery calibration");
    char b[60];
    snprintf(b, sizeof b, "Raw: %d mV    |    Offset: %+d mV", ctx->baseline, app->settings.bat_cal_mv);
    text_at(root, 16, 48, ctx->baseline < 0 ? "ADC unavailable" : b, &nexa_vi_14, p->text_muted);
    ctx->value = text_at(root, 16, 77, "", &lv_font_montserrat_24, p->accent);
    meter_text(ctx);
    static const char *const labels[] = {"-10", "-1", "+1", "+10"};
    for (int i = 0; i < 4; ++i)
        ctx->steps[i] = choice(app, root, 16 + (app->portrait ? 146 * (i % 2) : 114 * i), app->portrait ? 121 + 50 * (i / 2) : 121, app->portrait ? 140 : 106, labels[i], adjust_meter);
    ctx->notice = text_at(root, 16, app->portrait ? 233 : 181, "Chỉ lưu khi đã đối chiếu với đồng hồ đo.", &nexa_vi_14, p->warn);
    choice(app, root, 16, app->portrait ? 296 : 222, 116, "Cancel", close_page);
    ctx->reset = choice(app, root, 140, app->portrait ? 296 : 222, 134, "Reset offset", save_meter);
    lv_obj_t *save = choice(app, root, app->portrait ? 16 : 282, app->portrait ? 356 : 222, app->portrait ? 258 : 182, "Save", save_meter);
    nexa_theme_apply_btn(save, p, p->accent_dim, p->accent);
}

static void open_power(lv_event_t *event) {
    nexa_ui_app_t *app = lv_event_get_user_data(event);
    settings_ctx_t *ctx = app->screen_ctx;
    const nexa_palette_t *p = nexa_theme_palette(app->settings.theme);
    lv_obj_t *root = ctx->panel = page(app, "Always On Display");
    choice(app, root, app->portrait ? 224 : 354, 1, app->portrait ? 86 : 110, "Done", close_page);
    const char *names[] = {"Off", "Smart", "Eco 15s", "Always"};
    for (int j = 0; j < 4; ++j) {
        int mode = (j + 1) % 4;
        ctx->modes[mode] = choice(app, root, 16 + (app->portrait ? 146 * (j % 2) : 114 * j), app->portrait ? 51 + 50 * (j / 2) : 51, app->portrait ? 140 : 106, names[mode], set_mode);
    }
    ctx->hint = text_at(root, 16, app->portrait ? 158 : 108, "", &nexa_vi_14, p->text);
    show_mode(app);
    ctx->live = text_at(root, 16, app->portrait ? 210 : 158, "", &lv_font_montserrat_20, p->accent);
    ctx->raw = text_at(root, 16, app->portrait ? 246 : 194, "", &nexa_vi_14, p->text_muted);
    choice(app, root, app->portrait ? 16 : 314, app->portrait ? 293 : 162, 150, "Calibrate", open_meter);
    text_at(root, 16, app->portrait ? 362 : 238, "Phần trăm ước tính theo điện áp pin.", &nexa_vi_14, p->text_muted);
    nexa_ui_sample_power(app, app->hal->monotonic_ms(app->hal->ctx));
    nexa_settings_power_labels(app);
}

static const char *theme_name(nexa_theme_id_t t) {
    switch (t) {
        case NEXA_THEME_SLATE_CYAN:    return "Slate Cyan";
        case NEXA_THEME_TACTICAL_AMBER:return "Tactical Amber";
        case NEXA_THEME_HIGH_CONTRAST: return "High Contrast";
        default:                       return "Slate Cyan";
    }
}

static void save_now(nexa_ui_app_t *app) {
    (void)nexa_settings_save(app->hal, &app->settings);
}

static const char *rotation_label(bool flipped) {
    return flipped ? LV_SYMBOL_REFRESH "  Rotate to 0 deg" : LV_SYMBOL_REFRESH "  Rotate 180 deg";
}

static void on_rotate(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    settings_ctx_t *ctx = app->screen_ctx;
    app->settings.flip_screen = !app->settings.flip_screen;
    nexa_ui_rotate(app, app->portrait ? 1 : 0);
    nexa_err_t result = nexa_settings_save(app->hal, &app->settings);
    lv_label_set_text(ctx->lbl_rotation, result == NEXA_OK
        ? app->portrait ? "Flip 180" : rotation_label(app->settings.flip_screen) : "Rotate (not saved)");
}

static void on_cycle_theme(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    app->settings.theme = (nexa_theme_id_t)((app->settings.theme + 1) % NEXA_THEME_COUNT);
    save_now(app);
    nexa_ui_refresh_theme(app);
    nexa_ui_navigate(app, NEXA_SCREEN_SETTINGS);
}

static void on_cycle_timeout(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    settings_ctx_t *ctx = (settings_ctx_t *)app->screen_ctx;
    if (!app || !ctx) return;
    switch (app->settings.screen_timeout_sec) {
        case 15:  app->settings.screen_timeout_sec = 30; break;
        case 30:  app->settings.screen_timeout_sec = 60; break;
        case 60:  app->settings.screen_timeout_sec = 120; break;
        case 120: app->settings.screen_timeout_sec = 0; break;
        default:  app->settings.screen_timeout_sec = 15; break;
    }
    save_now(app);
    char b[24];
    if (app->settings.screen_timeout_sec == 0) snprintf(b, sizeof(b), "Never");
    else snprintf(b, sizeof(b), "%us", (unsigned)app->settings.screen_timeout_sec);
    lv_label_set_text(ctx->lbl_timeout, b);
}

static void on_bright_changed(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    settings_ctx_t *ctx = (settings_ctx_t *)app->screen_ctx;
    lv_obj_t *slider = (lv_obj_t *)lv_event_get_target(e);
    if (!app || !ctx || !slider) return;
    app->settings.brightness_pct = (uint8_t)lv_slider_get_value(slider);
    nexa_ui_apply_backlight_setting(app);
    save_now(app);
    char b[16];
    snprintf(b, sizeof(b), "%u%%", (unsigned)app->settings.brightness_pct);
    lv_label_set_text(ctx->lbl_bright, b);
}

static void volume_label(settings_ctx_t *ctx, int v) {
    char b[28];
    snprintf(b, sizeof b, "Loa  %d%%", v);
    lv_label_set_text(ctx->lbl_vol, b);
}

static void apply_speaker(nexa_ui_app_t *app, bool saved) {
    settings_ctx_t *ctx = app->screen_ctx;
    int v = app->settings.volume_pct;
    bool mute = app->settings.audio_muted;
    if (app->hal->audio_set_volume)
        app->hal->audio_set_volume(app->hal->ctx, (uint8_t)v, mute || !v);
    lv_slider_set_value(ctx->volume, v, LV_ANIM_OFF);
    lv_label_set_text(ctx->lbl_mute, mute ? "Bật loa" : "Tắt loa");
    if (saved) volume_label(ctx, v);
    else lv_label_set_text(ctx->lbl_vol, "Lỗi lưu");
}

static void on_volume(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    settings_ctx_t *ctx = app->screen_ctx;
    const int old = app->settings.volume_pct;
    int v = lv_slider_get_value(ctx->volume);
    if (lv_event_get_target(e) == ctx->minus) v = old < 5 ? 0 : old - 5;
    if (lv_event_get_target(e) == ctx->plus) v = old > 95 ? 100 : old + 5;
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        volume_label(ctx, v);
        return; /* Persist and apply once, on release. */
    }
    const bool ok = v == old || save_one(app->hal, "vol_pct", v, old);
    if (ok) app->settings.volume_pct = (uint8_t)v;
    apply_speaker(app, ok);
}

static void on_toggle_mute(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    bool old = app->settings.audio_muted;
    bool ok = save_one(app->hal, "muted", !old, old);
    if (ok) app->settings.audio_muted = !old;
    apply_speaker(app, ok);
}

static void test_speaker(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    settings_ctx_t *ctx = app->screen_ctx;
    const nexa_hal_t *hal = app->hal;
    char reason[64];
    if (app->settings.audio_muted || !app->settings.volume_pct) {
        lv_label_set_text(ctx->lbl_vol, app->settings.audio_muted ? "Đã tắt loa" : "Loa  0%");
    } else if (!hal->audio_preview || !hal->audio_is_available ||
               !hal->audio_is_available(hal->ctx, reason, sizeof reason)) {
        lv_label_set_text(ctx->lbl_vol, "Lỗi audio");
    } else if (hal->audio_is_playing && hal->audio_is_playing(hal->ctx)) {
        lv_label_set_text(ctx->lbl_vol, "Đang phát");
    } else {
        if (hal->audio_preview(hal->ctx)) volume_label(ctx, app->settings.volume_pct);
        else lv_label_set_text(ctx->lbl_vol, "Đang bận");
    }
}

/* This is an explicit, temporary lamp check. It does not sense VBUS or CHRG. */
static bool lamp_busy(const nexa_ui_app_t *app) {
    return app->clock.alarm_ringing || (app->auto_rules_mask & NEXA_RULE_GPIO45_LED);
}

static void finish_lamp(nexa_ui_app_t *app, const char *result) {
    settings_ctx_t *ctx = app->screen_ctx;
    if (!ctx->checking) return;
    ctx->checking = false;
    lv_label_set_text(ctx->result, result);
    lv_bar_set_value(ctx->progress, 90, LV_ANIM_OFF);
    if (!app->led_manual_override) {
        app->led_policy_state = nexa_power_compute_led(&app->last_power, &app->last_rgb_r,
                                                      &app->last_rgb_g, &app->last_rgb_b);
    }
    if (!(app->auto_rules_mask & NEXA_RULE_GPIO45_LED) &&
        !(app->clock.alarm_ringing && (app->auto_rules_mask & NEXA_RULE_ALARM_RGB)) &&
        app->hal->set_rgb)
        app->hal->set_rgb(app->hal->ctx, app->last_rgb_r, app->last_rgb_g, app->last_rgb_b);
}

void nexa_settings_stop_lamp(nexa_ui_app_t *app) {
    if (app->current_screen == NEXA_SCREEN_SETTINGS && app->screen_ctx)
        finish_lamp(app, "Đã dừng");
}

static int middle5(const int samples[5]) {
    int a[5];
    for (int i = 0; i < 5; ++i) {
        int j = i;
        while (j && a[j - 1] > samples[i]) { a[j] = a[j - 1]; --j; }
        a[j] = samples[i];
    }
    return a[2];
}

bool nexa_settings_lamp_tick(nexa_ui_app_t *app, uint64_t now) {
    if (app->current_screen != NEXA_SCREEN_SETTINGS || !app->screen_ctx) return false;
    settings_ctx_t *ctx = app->screen_ctx;
    if (!ctx->checking) return false;
    const nexa_power_status_t *p = &app->last_power;
    if (app->wake_guard.asleep || lamp_busy(app) || now < ctx->started ||
        now < app->last_power_poll_ms || now - app->last_power_poll_ms > 3000 ||
        (ctx->count && (now < ctx->last || now - ctx->last > 3500))) {
        finish_lamp(app, "Đã dừng");
        return false;
    }
    if (!p->vbat_valid || !p->adc_calibrated || p->before_trim_mv < 2500 || p->before_trim_mv > 4300) {
        finish_lamp(app, "Lỗi ADC");
        return false;
    }
    if (p->low_battery || p->before_trim_mv <= 3500) {
        finish_lamp(app, "Pin yếu");
        return false;
    }
    /* Keep only this user-initiated 90 s check awake. BOOT always cancels it. */
    app->wake_guard.last_activity_ms = now;
    if (ctx->count && ctx->last == app->last_power_poll_ms) return true;
    ctx->last = app->last_power_poll_ms;
    unsigned sec = (unsigned)((now - ctx->started) / 1000);
    int mv = (int)p->before_trim_mv;
    if (ctx->count < 5) ctx->first[ctx->count] = mv;
    ctx->recent[ctx->count++ % 5] = mv;
    int initial = ctx->count >= 5 ? middle5(ctx->first) : ctx->first[0];
    int latest = ctx->count >= 5 ? middle5(ctx->recent) : mv;
    int delta = latest - initial;
    char text[96];
    snprintf(text, sizeof text, "%d mV    /    %d mV    /    %+d mV", initial, latest, delta);
    lv_label_set_text(ctx->reading, text);
    if (sec >= 90) {
        finish_lamp(app, delta >= 10 ? "Điện áp tăng" : delta <= -10 ? "Điện áp giảm" : "Ít thay đổi");
        return false;
    }
    snprintf(text, sizeof text, "Còn %u giây", 90U - sec);
    lv_label_set_text(ctx->result, text);
    lv_bar_set_value(ctx->progress, (int)sec, LV_ANIM_OFF);
    return true;
}

static void close_lamp(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    settings_ctx_t *ctx = app->screen_ctx;
    nexa_settings_stop_lamp(app);
    lv_obj_delete(ctx->lamp);
    ctx->lamp = NULL;
}

static void open_lamp(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    settings_ctx_t *ctx = app->screen_ctx;
    const nexa_palette_t *p = nexa_theme_palette(app->settings.theme);
    lv_obj_t *root = ctx->lamp = page(app, "Check LED  /  90 s");
    choice(app, root, app->portrait ? 224 : 354, 1, app->portrait ? 86 : 110, "Đóng", close_lamp);
    ctx->result = text_at(root, 16, 54, "", &nexa_vi_16, p->accent);
    ctx->progress = lv_bar_create(root);
    lv_obj_set_pos(ctx->progress, 16, 85);
    lv_obj_set_size(ctx->progress, app->portrait ? 282 : 446, 8);
    lv_bar_set_range(ctx->progress, 0, 90);
    lv_obj_set_style_bg_color(ctx->progress, p->accent, LV_PART_INDICATOR);
    text_at(root, 16, 116, "Ban đầu   /   Gần nhất   /   Chênh lệch", &nexa_vi_14, p->text_muted);
    ctx->reading = text_at(root, 16, 143, "--", &lv_font_montserrat_20, p->text);
    text_at(root, 16, 192, "Đèn tím: đang thử LED và theo dõi điện áp pin.", &nexa_vi_14, p->text);
    text_at(root, 16, app->portrait ? 266 : 220, "Không đo dòng sạc. Giữ nguyên cáp và tải.", &nexa_vi_14, p->text_muted);
    ctx->started = app->hal->monotonic_ms(app->hal->ctx);
    ctx->count = 0;
    ctx->checking = true;
    nexa_ui_sample_power(app, ctx->started);
    if (!app->hal->set_rgb) finish_lamp(app, "Không có LED");
    else if (nexa_settings_lamp_tick(app, ctx->started))
        app->hal->set_rgb(app->hal->ctx, 24, 0, 44);
}

static void on_toggle_pwr_save(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    settings_ctx_t *ctx = (settings_ctx_t *)app->screen_ctx;
    if (!app || !ctx) return;
    app->settings.power_saving = !app->settings.power_saving;
    if (app->hal && app->hal->power_set_saving) {
        (void)app->hal->power_set_saving(app->hal->ctx, app->settings.power_saving);
    }
    app->power_saving_applied = app->settings.power_saving;
    nexa_ui_apply_backlight_setting(app);
    save_now(app);
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    nexa_theme_apply_btn(ctx->btn_pwr_save, pal,
                         app->settings.power_saving ? pal->ok : pal->surface_alt,
                         app->settings.power_saving ? lv_color_hex(0x0B1220) : pal->text);
    lv_label_set_text(ctx->lbl_pwr_save, app->settings.power_saving ? "Eco ON" : "Eco OFF");
}

static void on_sleep_now(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) {
        nexa_ui_enter_screen_off(app);
    }
}

static void on_about(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate(app, NEXA_SCREEN_ABOUT);
}

static void on_open_wifi_settings(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate(app, NEXA_SCREEN_WIFI);
}

static void on_open_bot_settings(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate(app, NEXA_SCREEN_VOICE);
}

void nexa_screen_settings_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    settings_ctx_t *ctx = (settings_ctx_t *)calloc(1, sizeof(settings_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Preferences Column */
    lv_obj_t *left = lv_obj_create(root);
    lv_obj_set_pos(left, app->portrait ? 24 : 8, 8);
    lv_obj_set_size(left, 272, 268);
    nexa_theme_apply_card(left, pal, false);
    lv_obj_remove_flag(left, LV_OBJ_FLAG_SCROLLABLE);

    /* Theme selector */
    lv_obj_t *lt = lv_label_create(left);
    lv_label_set_text(lt, "Theme");
    lv_obj_set_pos(lt, 2, 8);
    lv_obj_set_style_text_font(lt, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lt, pal->text_muted, 0);

    lv_obj_t *btn_theme = lv_button_create(left);
    lv_obj_set_pos(btn_theme, 96, 2);
    lv_obj_set_size(btn_theme, 156, 34);
    nexa_theme_apply_btn(btn_theme, pal, pal->surface_alt, pal->accent);
    lv_obj_add_event_cb(btn_theme, on_cycle_theme, LV_EVENT_CLICKED, app);
    ctx->lbl_theme = lv_label_create(btn_theme);
    lv_label_set_text(ctx->lbl_theme, theme_name(app->settings.theme));
    lv_obj_set_style_text_font(ctx->lbl_theme, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_theme);

    /* Screen Timeout */
    lv_obj_t *lto = lv_label_create(left);
    lv_label_set_text(lto, "Timeout");
    lv_obj_set_pos(lto, 2, 52);
    lv_obj_set_style_text_font(lto, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lto, pal->text_muted, 0);

    lv_obj_t *btn_to = lv_button_create(left);
    lv_obj_set_pos(btn_to, 96, 44);
    lv_obj_set_size(btn_to, 156, 34);
    nexa_theme_apply_btn(btn_to, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_to, on_cycle_timeout, LV_EVENT_CLICKED, app);
    ctx->lbl_timeout = lv_label_create(btn_to);
    char tb[24];
    if (app->settings.screen_timeout_sec == 0) snprintf(tb, sizeof(tb), "Never");
    else snprintf(tb, sizeof(tb), "%us", (unsigned)app->settings.screen_timeout_sec);
    lv_label_set_text(ctx->lbl_timeout, tb);
    lv_obj_set_style_text_font(ctx->lbl_timeout, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_timeout);

    /* Backlight slider */
    lv_obj_t *lb = lv_label_create(left);
    lv_label_set_text(lb, "Backlight");
    lv_obj_set_pos(lb, 2, 92);
    lv_obj_set_style_text_font(lb, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lb, pal->text_muted, 0);

    ctx->lbl_bright = lv_label_create(left);
    char bb[16];
    snprintf(bb, sizeof(bb), "%u%%", (unsigned)app->settings.brightness_pct);
    lv_label_set_text(ctx->lbl_bright, bb);
    lv_obj_align(ctx->lbl_bright, LV_ALIGN_TOP_RIGHT, -4, 92);
    lv_obj_set_style_text_font(ctx->lbl_bright, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_bright, pal->text, 0);

    lv_obj_t *sl_b = lv_slider_create(left);
    lv_obj_set_pos(sl_b, 4, 114);
    lv_obj_set_size(sl_b, 246, 12);
    lv_slider_set_range(sl_b, 20, 100);
    lv_slider_set_value(sl_b, app->settings.brightness_pct, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl_b, pal->surface_alt, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl_b, pal->accent, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl_b, pal->text, LV_PART_KNOB);
    lv_obj_add_event_cb(sl_b, on_bright_changed, LV_EVENT_VALUE_CHANGED, app);

    /* Speaker: large step buttons flank a fine slider. */
    ctx->minus = choice(app, left, 2, 145, 45, "-", on_volume);
    ctx->plus = choice(app, left, 207, 145, 45, "+", on_volume);
    lv_obj_set_style_text_font(lv_obj_get_child(ctx->minus, 0), &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_font(lv_obj_get_child(ctx->plus, 0), &lv_font_montserrat_20, 0);
    ctx->lbl_vol = text_at(left, 0, 0, "", &nexa_vi_14, pal->text);
    lv_obj_align(ctx->lbl_vol, LV_ALIGN_TOP_MID, 0, 139);
    volume_label(ctx, app->settings.volume_pct);
    lv_obj_t *sl_v = ctx->volume = lv_slider_create(left);
    lv_obj_set_pos(sl_v, 64, 172);
    lv_obj_set_size(sl_v, 126, 12);
    lv_slider_set_range(sl_v, 0, 100);
    lv_slider_set_value(sl_v, app->settings.volume_pct, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl_v, pal->surface_alt, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl_v, pal->accent, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl_v, pal->text, LV_PART_KNOB);
    lv_obj_add_event_cb(sl_v, on_volume, LV_EVENT_VALUE_CHANGED, app);
    lv_obj_add_event_cb(sl_v, on_volume, LV_EVENT_RELEASED, app);

    lv_obj_t *btn_mute = lv_button_create(left);
    lv_obj_set_pos(btn_mute, 2, 200);
    lv_obj_set_size(btn_mute, 76, 40);
    nexa_theme_apply_btn(btn_mute, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_mute, on_toggle_mute, LV_EVENT_CLICKED, app);
    ctx->lbl_mute = lv_label_create(btn_mute);
    lv_label_set_text(ctx->lbl_mute, app->settings.audio_muted ? "Bật loa" : "Tắt loa");
    lv_obj_set_style_text_font(ctx->lbl_mute, &nexa_vi_14, 0);
    lv_obj_center(ctx->lbl_mute);

    ctx->btn_pwr_save = lv_button_create(left);
    lv_obj_set_pos(ctx->btn_pwr_save, 84, 200);
    lv_obj_set_size(ctx->btn_pwr_save, 84, 40);
    nexa_theme_apply_btn(ctx->btn_pwr_save, pal,
                         app->settings.power_saving ? pal->ok : pal->surface_alt,
                         app->settings.power_saving ? lv_color_hex(0x0B1220) : pal->text);
    lv_obj_add_event_cb(ctx->btn_pwr_save, on_toggle_pwr_save, LV_EVENT_CLICKED, app);
    ctx->lbl_pwr_save = lv_label_create(ctx->btn_pwr_save);
    lv_label_set_text(ctx->lbl_pwr_save, app->settings.power_saving ? "Eco ON" : "Eco OFF");
    lv_obj_set_style_text_font(ctx->lbl_pwr_save, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_pwr_save);

    lv_obj_t *btn_sleep = lv_button_create(left);
    lv_obj_set_pos(btn_sleep, 174, 200);
    lv_obj_set_size(btn_sleep, 78, 40);
    nexa_theme_apply_btn(btn_sleep, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_sleep, on_sleep_now, LV_EVENT_CLICKED, app);
    lv_obj_t *ls = lv_label_create(btn_sleep);
    lv_label_set_text(ls, "Lock/Off");
    lv_obj_set_style_text_font(ls, &lv_font_montserrat_12, 0);
    lv_obj_center(ls);

    /* Right Status & Full Mode Stub Card */
    lv_obj_t *right = lv_obj_create(root);
    lv_obj_set_pos(right, app->portrait ? 8 : 288, app->portrait ? 282 : 8);
    lv_obj_set_size(right, app->portrait ? 304 : 184, app->portrait ? 158 : 268);
    nexa_theme_apply_card(right, pal, true);
    lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lfm = lv_label_create(right);
    lv_label_set_text(lfm, "OPERATING MODE");
    lv_obj_set_style_text_font(lfm, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lfm, pal->accent, 0);
    lv_obj_set_pos(lfm, 2, 0);

    lv_obj_t *lstd = lv_label_create(right);
    lv_label_set_text(lstd, "Standard (Standalone)");
    lv_obj_set_width(lstd, 164);
    lv_label_set_long_mode(lstd, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(lstd, 2, 22);
    lv_obj_set_style_text_font(lstd, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lstd, pal->text, 0);

    const char *be_lbl = (app->hal && app->hal->backend.get_status_label)
                             ? app->hal->backend.get_status_label(app->hal->ctx)
                             : "Full Mode - Disconnected";
    lv_obj_t *lbe = text_at(right, 2, 48, be_lbl, &lv_font_montserrat_12, pal->warn);
    lv_obj_set_width(lbe, 164);
    lv_label_set_long_mode(lbe, LV_LABEL_LONG_WRAP);
    if (app->portrait) {
        lv_obj_add_flag(lfm, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(lstd, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(lbe, LV_OBJ_FLAG_HIDDEN);
    }
    choice(app, right, 2, app->portrait ? 0 : 82, app->portrait ? 82 : 80, "Thử loa", test_speaker);
    choice(app, right, app->portrait ? 90 : 86, app->portrait ? 0 : 82, app->portrait ? 94 : 80, "Check LED", open_lamp);

    lv_obj_t *rotate = lv_button_create(right);
    lv_obj_set_pos(rotate, app->portrait ? 190 : 2, app->portrait ? 2 : 137);
    lv_obj_set_size(rotate, app->portrait ? 92 : 164, 40);
    nexa_theme_apply_btn(rotate, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(rotate, on_rotate, LV_EVENT_CLICKED, app);
    ctx->lbl_rotation = lv_label_create(rotate);
    lv_label_set_text(ctx->lbl_rotation, app->portrait ? "Flip 180" : rotation_label(app->settings.flip_screen));
    lv_obj_set_style_text_font(ctx->lbl_rotation, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_rotation);

    lv_obj_t *btn_bot = lv_button_create(right);
    lv_obj_set_pos(btn_bot, 2, app->portrait ? 51 : 184);
    lv_obj_set_size(btn_bot, app->portrait ? 136 : 80, app->portrait ? 38 : 32);
    nexa_theme_apply_btn(btn_bot, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_bot, on_open_bot_settings, LV_EVENT_CLICKED, app);
    lv_obj_t *lrx = lv_label_create(btn_bot);
    lv_label_set_text(lrx, "Alpha");
    lv_obj_set_style_text_font(lrx, &lv_font_montserrat_12, 0);
    lv_obj_center(lrx);

    lv_obj_t *btn_wifi = lv_button_create(right);
    lv_obj_set_pos(btn_wifi, app->portrait ? 146 : 86, app->portrait ? 51 : 184);
    lv_obj_set_size(btn_wifi, app->portrait ? 136 : 80, app->portrait ? 38 : 32);
    nexa_theme_apply_btn(btn_wifi, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_wifi, on_open_wifi_settings, LV_EVENT_CLICKED, app);
    lv_obj_t *lw = lv_label_create(btn_wifi);
    lv_label_set_text(lw, "Wi-Fi");
    lv_obj_set_style_text_font(lw, &lv_font_montserrat_12, 0);
    lv_obj_center(lw);

    lv_obj_t *aod = lv_button_create(right);
    lv_obj_set_pos(aod, 2, app->portrait ? 94 : 220);
    lv_obj_set_size(aod, app->portrait ? 136 : 80, app->portrait ? 38 : 28);
    nexa_theme_apply_btn(aod, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(aod, open_power, LV_EVENT_CLICKED, app);
    lv_obj_t *name = lv_label_create(aod);
    lv_label_set_text(name, "AOD / Bat");
    lv_obj_set_style_text_font(name, &lv_font_montserrat_12, 0);
    lv_obj_center(name);

    lv_obj_t *btn_about = lv_button_create(right);
    lv_obj_set_pos(btn_about, app->portrait ? 146 : 86, app->portrait ? 94 : 220);
    lv_obj_set_size(btn_about, app->portrait ? 136 : 80, app->portrait ? 38 : 28);
    nexa_theme_apply_btn(btn_about, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_about, on_about, LV_EVENT_CLICKED, app);
    lv_obj_t *la = lv_label_create(btn_about);
    lv_label_set_text(la, "About");
    lv_obj_set_style_text_font(la, &lv_font_montserrat_12, 0);
    lv_obj_center(la);
}

void nexa_screen_about_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    lv_obj_t *card = lv_obj_create(app->content_area);
    lv_obj_set_pos(card, 16, 12);
    lv_obj_set_size(card, app->portrait ? 288 : 448, app->portrait ? 414 : 266);
    nexa_theme_apply_card(card, pal, true);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(card);
    lv_label_set_text(title, "NEXA ONE - Standard v" NEXA_FW_VERSION);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, pal->accent, 0);
    lv_obj_set_pos(title, 6, 6);
    if (app->portrait) {
        lv_obj_set_width(title, 252);
        lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    }

    lv_obj_t *body = lv_label_create(card);
    lv_label_set_text(body,
        "Target: LCDWiki ES3C35P (ESP32-S3R8, 16MB Flash, 8MB OPI PSRAM)\n"
        "Display: 3.5\" IPS ST77922 QSPI (320x480 native -> 480x320 landscape)\n"
        "Touch: Integrated Sitronix capacitive @ I2C 0x55\n"
        "Audio: ES8311 + SC8002B (local WAV capture & playback)\n"
        "Companion: Alpha pixel-art UI\n\n"
        "Local voice commands. Optional HTTPS audio on request.");
    lv_obj_set_pos(body, 6, app->portrait ? 64 : 46);
    lv_obj_set_width(body, app->portrait ? 252 : 420);
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(body, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(body, pal->text, 0);
}