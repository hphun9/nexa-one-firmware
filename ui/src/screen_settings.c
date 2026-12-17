#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    lv_obj_t *lbl_theme;
    lv_obj_t *lbl_timeout;
    lv_obj_t *lbl_bright;
    lv_obj_t *lbl_vol;
    lv_obj_t *lbl_mute;
    lv_obj_t *lbl_rotation;
} settings_ctx_t;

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
    nexa_ui_rotate(app, 0);
    nexa_err_t result = nexa_settings_save(app->hal, &app->settings);
    lv_label_set_text(ctx->lbl_rotation, result == NEXA_OK
        ? rotation_label(app->settings.flip_screen) : "Rotate (not saved)");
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
        case 30:  app->settings.screen_timeout_sec = 60; break;
        case 60:  app->settings.screen_timeout_sec = 120; break;
        case 120: app->settings.screen_timeout_sec = 0; break;
        default:  app->settings.screen_timeout_sec = 30; break;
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
    if (app->hal && app->hal->set_backlight) {
        app->hal->set_backlight(app->hal->ctx, app->settings.brightness_pct);
    }
    save_now(app);
    char b[16];
    snprintf(b, sizeof(b), "%u%%", (unsigned)app->settings.brightness_pct);
    lv_label_set_text(ctx->lbl_bright, b);
}

static void on_vol_changed(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    settings_ctx_t *ctx = (settings_ctx_t *)app->screen_ctx;
    lv_obj_t *slider = (lv_obj_t *)lv_event_get_target(e);
    if (!app || !ctx || !slider) return;
    app->settings.volume_pct = (uint8_t)lv_slider_get_value(slider);
    if (app->hal && app->hal->audio_set_volume) {
        app->hal->audio_set_volume(app->hal->ctx, app->settings.volume_pct, app->settings.audio_muted);
    }
    save_now(app);
    char b[16];
    snprintf(b, sizeof(b), "%u%%", (unsigned)app->settings.volume_pct);
    lv_label_set_text(ctx->lbl_vol, b);
}

static void on_toggle_mute(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    settings_ctx_t *ctx = (settings_ctx_t *)app->screen_ctx;
    if (!app || !ctx) return;
    app->settings.audio_muted = !app->settings.audio_muted;
    if (app->hal && app->hal->audio_set_volume) {
        app->hal->audio_set_volume(app->hal->ctx, app->settings.volume_pct, app->settings.audio_muted);
    }
    save_now(app);
    lv_label_set_text(ctx->lbl_mute, app->settings.audio_muted ? "Muted" : "Active");
}

static void on_sleep_now(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    nexa_wake_guard_force_sleep(&app->wake_guard);
    lv_obj_clear_flag(app->sleep_overlay, LV_OBJ_FLAG_HIDDEN);
    if (app->hal && app->hal->set_backlight) {
        app->hal->set_backlight(app->hal->ctx, 0);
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

static void on_open_radxa_settings(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate(app, NEXA_SCREEN_RADXA);
}

void nexa_screen_settings_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    settings_ctx_t *ctx = (settings_ctx_t *)calloc(1, sizeof(settings_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Preferences Column */
    lv_obj_t *left = lv_obj_create(root);
    lv_obj_set_pos(left, 8, 8);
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

    /* Audio volume + mute */
    lv_obj_t *lv = lv_label_create(left);
    lv_label_set_text(lv, "Volume");
    lv_obj_set_pos(lv, 2, 144);
    lv_obj_set_style_text_font(lv, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lv, pal->text_muted, 0);

    ctx->lbl_vol = lv_label_create(left);
    char vb[16];
    snprintf(vb, sizeof(vb), "%u%%", (unsigned)app->settings.volume_pct);
    lv_label_set_text(ctx->lbl_vol, vb);
    lv_obj_align(ctx->lbl_vol, LV_ALIGN_TOP_RIGHT, -4, 144);
    lv_obj_set_style_text_font(ctx->lbl_vol, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_vol, pal->text, 0);

    lv_obj_t *sl_v = lv_slider_create(left);
    lv_obj_set_pos(sl_v, 4, 166);
    lv_obj_set_size(sl_v, 246, 12);
    lv_slider_set_range(sl_v, 0, 100);
    lv_slider_set_value(sl_v, app->settings.volume_pct, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl_v, pal->surface_alt, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl_v, pal->accent, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl_v, pal->text, LV_PART_KNOB);
    lv_obj_add_event_cb(sl_v, on_vol_changed, LV_EVENT_VALUE_CHANGED, app);

    lv_obj_t *btn_mute = lv_button_create(left);
    lv_obj_set_pos(btn_mute, 2, 200);
    lv_obj_set_size(btn_mute, 120, 40);
    nexa_theme_apply_btn(btn_mute, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_mute, on_toggle_mute, LV_EVENT_CLICKED, app);
    ctx->lbl_mute = lv_label_create(btn_mute);
    lv_label_set_text(ctx->lbl_mute, app->settings.audio_muted ? "Muted" : "Active");
    lv_obj_set_style_text_font(ctx->lbl_mute, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_mute);

    lv_obj_t *btn_sleep = lv_button_create(left);
    lv_obj_set_pos(btn_sleep, 132, 200);
    lv_obj_set_size(btn_sleep, 120, 40);
    nexa_theme_apply_btn(btn_sleep, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_sleep, on_sleep_now, LV_EVENT_CLICKED, app);
    lv_obj_t *ls = lv_label_create(btn_sleep);
    lv_label_set_text(ls, "Sleep Screen");
    lv_obj_set_style_text_font(ls, &lv_font_montserrat_12, 0);
    lv_obj_center(ls);

    /* Right Status & Full Mode Stub Card */
    lv_obj_t *right = lv_obj_create(root);
    lv_obj_set_pos(right, 288, 8);
    lv_obj_set_size(right, 184, 268);
    nexa_theme_apply_card(right, pal, true);
    lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lfm = lv_label_create(right);
    lv_label_set_text(lfm, "OPERATING MODE");
    lv_obj_set_style_text_font(lfm, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lfm, pal->accent, 0);
    lv_obj_set_pos(lfm, 2, 0);

    lv_obj_t *lstd = lv_label_create(right);
    lv_label_set_text(lstd, "Standard (Standalone)\nRuns offline on ESP32-S3");
    lv_obj_set_width(lstd, 164);
    lv_label_set_long_mode(lstd, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(lstd, 2, 28);
    lv_obj_set_style_text_font(lstd, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lstd, pal->text, 0);

    const char *be_lbl = (app->hal && app->hal->backend.get_status_label)
                             ? app->hal->backend.get_status_label(app->hal->ctx)
                             : "Full Mode - Disconnected";
    lv_obj_t *be_box = lv_obj_create(right);
    lv_obj_set_pos(be_box, 2, 72);
    lv_obj_set_size(be_box, 164, 58);
    nexa_theme_apply_card(be_box, pal, false);
    lv_obj_remove_flag(be_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_color(be_box, pal->warn, 0);
    lv_obj_t *lbe = lv_label_create(be_box);
    lv_label_set_text(lbe, be_lbl);
    lv_obj_set_width(lbe, 148);
    lv_label_set_long_mode(lbe, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(lbe, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbe, pal->warn, 0);
    lv_obj_center(lbe);

    lv_obj_t *rotate = lv_button_create(right);
    lv_obj_set_pos(rotate, 2, 137);
    lv_obj_set_size(rotate, 164, 40);
    nexa_theme_apply_btn(rotate, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(rotate, on_rotate, LV_EVENT_CLICKED, app);
    ctx->lbl_rotation = lv_label_create(rotate);
    lv_label_set_text(ctx->lbl_rotation, rotation_label(app->settings.flip_screen));
    lv_obj_set_style_text_font(ctx->lbl_rotation, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_rotation);

    lv_obj_t *btn_radxa = lv_button_create(right);
    lv_obj_set_pos(btn_radxa, 2, 184);
    lv_obj_set_size(btn_radxa, 80, 32);
    nexa_theme_apply_btn(btn_radxa, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_radxa, on_open_radxa_settings, LV_EVENT_CLICKED, app);
    lv_obj_t *lrx = lv_label_create(btn_radxa);
    lv_label_set_text(lrx, "Radxa");
    lv_obj_set_style_text_font(lrx, &lv_font_montserrat_12, 0);
    lv_obj_center(lrx);

    lv_obj_t *btn_wifi = lv_button_create(right);
    lv_obj_set_pos(btn_wifi, 86, 184);
    lv_obj_set_size(btn_wifi, 80, 32);
    nexa_theme_apply_btn(btn_wifi, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_wifi, on_open_wifi_settings, LV_EVENT_CLICKED, app);
    lv_obj_t *lw = lv_label_create(btn_wifi);
    lv_label_set_text(lw, "Wi-Fi");
    lv_obj_set_style_text_font(lw, &lv_font_montserrat_12, 0);
    lv_obj_center(lw);

    lv_obj_t *btn_about = lv_button_create(right);
    lv_obj_set_pos(btn_about, 2, 220);
    lv_obj_set_size(btn_about, 164, 28);
    nexa_theme_apply_btn(btn_about, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_about, on_about, LV_EVENT_CLICKED, app);
    lv_obj_t *la = lv_label_create(btn_about);
    lv_label_set_text(la, "About NEXA ONE");
    lv_obj_set_style_text_font(la, &lv_font_montserrat_12, 0);
    lv_obj_center(la);
}

void nexa_screen_about_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    lv_obj_t *card = lv_obj_create(app->content_area);
    lv_obj_set_pos(card, 16, 12);
    lv_obj_set_size(card, 448, 266);
    nexa_theme_apply_card(card, pal, true);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(card);
    lv_label_set_text(title, "NEXA ONE - Standard v" NEXA_FW_VERSION);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, pal->accent, 0);
    lv_obj_set_pos(title, 6, 6);

    lv_obj_t *body = lv_label_create(card);
    lv_label_set_text(body,
        "Target: LCDWiki ES3C35P (ESP32-S3R8, 16MB Flash, 8MB OPI PSRAM)\n"
        "Display: 3.5\" IPS ST77922 QSPI (320x480 native -> 480x320 landscape)\n"
        "Touch: Integrated Sitronix capacitive @ I2C 0x55\n"
        "Audio: ES8311 + SC8002B (local WAV capture & playback)\n"
        "Companion: Alpha pixel-art UI\n\n"
        "Offline standalone firmware. No network or Radxa dependency.");
    lv_obj_set_pos(body, 6, 46);
    lv_obj_set_width(body, 420);
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(body, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(body, pal->text, 0);
}
