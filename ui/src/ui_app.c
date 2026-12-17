#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *screen_title(nexa_screen_id_t id) {
    switch (id) {
        case NEXA_SCREEN_BOOT:       return "BOOT";
        case NEXA_SCREEN_LAUNCHER:   return "NEXA ONE";
        case NEXA_SCREEN_FOCUS:      return "FOCUS";
        case NEXA_SCREEN_CALC:       return "CALCULATOR";
        case NEXA_SCREEN_FILES:      return "FILES";
        case NEXA_SCREEN_RECORDER:   return "RECORDER";
        case NEXA_SCREEN_DEVICE:     return "DEVICE";
        case NEXA_SCREEN_TOUCH_TEST: return "TOUCH TEST";
        case NEXA_SCREEN_SETTINGS:   return "SETTINGS";
        case NEXA_SCREEN_ABOUT:      return "ABOUT";
        case NEXA_SCREEN_WIFI:       return "WI-FI TOOLS";
        case NEXA_SCREEN_TORCH:      return "TORCH & RGB";
        case NEXA_SCREEN_RADXA:      return "RADXA FULL";
        case NEXA_SCREEN_CLOCK:      return "CLOCK & ALARM";
        case NEXA_SCREEN_MUSIC:      return "MUSIC PLAYER";
        case NEXA_SCREEN_WEATHER:    return "WEATHER";
        case NEXA_SCREEN_VOICE:      return "VOICE AI";
        case NEXA_SCREEN_IOT:        return "IOT & RULES";
        case NEXA_SCREEN_SERIAL:     return "SERIAL TERM";
        case NEXA_SCREEN_GPIO:       return "GPIO / ADC";
        case NEXA_SCREEN_GAMES:      return "MINI GAMES";
        case NEXA_SCREEN_BT:         return "BLUETOOTH";
        default:                     return "NEXA ONE";
    }
}

static bool is_sub_screen(nexa_screen_id_t id) {
    return (id == NEXA_SCREEN_TOUCH_TEST || id == NEXA_SCREEN_ABOUT);
}

static void on_home_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    if (app->back_override_cb && app->back_override_cb(app)) {
        return;
    }
    if (app->current_screen == NEXA_SCREEN_TOUCH_TEST) {
        nexa_ui_navigate(app, NEXA_SCREEN_DEVICE);
    } else if (app->current_screen == NEXA_SCREEN_ABOUT) {
        nexa_ui_navigate(app, NEXA_SCREEN_SETTINGS);
    } else if (app->current_screen != NEXA_SCREEN_LAUNCHER) {
        nexa_ui_navigate(app, NEXA_SCREEN_LAUNCHER);
    }
}

static void on_focus_pill_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->current_screen != NEXA_SCREEN_BOOT) {
        nexa_ui_navigate(app, NEXA_SCREEN_FOCUS);
    }
}

static void on_rec_pill_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->current_screen != NEXA_SCREEN_BOOT) {
        nexa_ui_navigate(app, NEXA_SCREEN_RECORDER);
    }
}

static void on_wifi_pill_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->current_screen != NEXA_SCREEN_BOOT) {
        nexa_ui_navigate(app, NEXA_SCREEN_WIFI);
    }
}

static void on_sd_pill_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->current_screen != NEXA_SCREEN_BOOT) {
        nexa_ui_navigate(app, NEXA_SCREEN_FILES);
    }
}

static void on_rx_pill_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->current_screen != NEXA_SCREEN_BOOT) {
        nexa_ui_navigate(app, NEXA_SCREEN_RADXA);
    }
}

static void ui_tick_timer_cb(lv_timer_t *timer) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(timer);
    if (app) {
        nexa_ui_tick(app);
    }
}

void nexa_ui_set_label_if_changed(lv_obj_t *lbl, const char *txt) {
    if (!lbl || !txt) return;
    const char *cur = lv_label_get_text(lbl);
    if (!cur || strcmp(cur, txt) != 0) {
        lv_label_set_text(lbl, txt);
    }
}

static void update_status_bar(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    bool force = (!app->sb_inited || app->sb_theme != app->settings.theme);

    if (app->current_screen == NEXA_SCREEN_BOOT || app->current_screen == NEXA_SCREEN_MAP) {
        if (force || app->sb_screen != app->current_screen) {
            lv_obj_add_flag(app->status_bar, LV_OBJ_FLAG_HIDDEN);
            app->sb_screen = app->current_screen;
            app->sb_theme = app->settings.theme;
            app->sb_inited = true;
        }
        return;
    }

    if (force || app->sb_screen == NEXA_SCREEN_BOOT || app->sb_screen == NEXA_SCREEN_MAP) {
        lv_obj_clear_flag(app->status_bar, LV_OBJ_FLAG_HIDDEN);
        force = true;
    }

    bool show_home = (app->current_screen != NEXA_SCREEN_LAUNCHER);
    bool prev_show_home = (app->sb_screen != NEXA_SCREEN_LAUNCHER);
    bool back_mode = (app->back_override_cb != NULL || is_sub_screen(app->current_screen));
    if (force || show_home != prev_show_home || back_mode != app->sb_back_mode) {
        if (show_home) {
            nexa_ui_set_label_if_changed(app->lbl_home_ico, back_mode ? LV_SYMBOL_LEFT : LV_SYMBOL_HOME);
            lv_obj_clear_flag(app->btn_home, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(app->btn_home, LV_OBJ_FLAG_HIDDEN);
        }
        app->sb_back_mode = back_mode;
    }

    if (force || app->sb_screen != app->current_screen) {
        nexa_ui_set_label_if_changed(app->lbl_title, screen_title(app->current_screen));
    }

    /* Focus timer pill */
    bool focus_vis = (app->focus.state == NEXA_TIMER_RUNNING || app->focus.state == NEXA_TIMER_PAUSED);
    bool focus_run = (app->focus.state == NEXA_TIMER_RUNNING);
    char focus_buf[20] = {0};
    if (focus_vis) {
        uint32_t sec = nexa_focus_remaining_sec(&app->focus);
        snprintf(focus_buf, sizeof(focus_buf), "%s %02u:%02u",
                 app->focus.phase == NEXA_FOCUS_WORK ? "F" : "B",
                 (unsigned)(sec / 60U), (unsigned)(sec % 60U));
    }
    if (force || focus_vis != app->sb_focus_vis) {
        if (focus_vis) lv_obj_clear_flag(app->pill_focus, LV_OBJ_FLAG_HIDDEN);
        else           lv_obj_add_flag(app->pill_focus, LV_OBJ_FLAG_HIDDEN);
        app->sb_focus_vis = focus_vis;
    }
    if (focus_vis && (force || focus_run != app->sb_focus_run || strcmp(focus_buf, app->sb_focus_txt) != 0)) {
        nexa_ui_set_label_if_changed(app->lbl_focus_pill, focus_buf);
        if (force || focus_run != app->sb_focus_run) {
            lv_obj_set_style_bg_color(app->pill_focus, focus_run ? pal->accent_dim : pal->surface_alt, 0);
            lv_obj_set_style_border_color(app->pill_focus, pal->accent, 0);
            app->sb_focus_run = focus_run;
        }
        snprintf(app->sb_focus_txt, sizeof(app->sb_focus_txt), "%s", focus_buf);
    }

    /* Live recording badge */
    nexa_rec_status_t rec = {0};
    if (app->hal && app->hal->audio_get_record_status) {
        app->hal->audio_get_record_status(app->hal->ctx, &rec);
    }
    if (force || rec.active != app->sb_rec) {
        if (rec.active) lv_obj_clear_flag(app->pill_rec, LV_OBJ_FLAG_HIDDEN);
        else            lv_obj_add_flag(app->pill_rec, LV_OBJ_FLAG_HIDDEN);
        app->sb_rec = rec.active;
    }

    /* Wi-Fi status pill */
    int8_t wifi_kind = -1;
    if (app->hal && app->hal->wifi_get_status) {
        nexa_wifi_status_t wst = {0};
        app->hal->wifi_get_status(app->hal->ctx, &wst);
        if (wst.ap_active) wifi_kind = 3;
        else if (wst.sta_connected) wifi_kind = 2;
        else if (wst.scanning || wst.connecting) wifi_kind = 1;
        else wifi_kind = 0;
    }
    if (force || wifi_kind != app->sb_wifi_kind) {
        if (wifi_kind < 0) {
            lv_obj_add_flag(app->pill_wifi, LV_OBJ_FLAG_HIDDEN);
        } else {
            if (wifi_kind == 3) {
                nexa_ui_set_label_if_changed(app->lbl_wifi_pill, "AP");
                lv_obj_set_style_bg_color(app->pill_wifi, pal->accent_dim, 0);
                lv_obj_set_style_border_color(app->pill_wifi, pal->accent, 0);
                lv_obj_set_style_text_color(app->lbl_wifi_pill, pal->accent, 0);
            } else if (wifi_kind == 2) {
                nexa_ui_set_label_if_changed(app->lbl_wifi_pill, "STA");
                lv_obj_set_style_bg_color(app->pill_wifi, pal->surface_alt, 0);
                lv_obj_set_style_border_color(app->pill_wifi, pal->ok, 0);
                lv_obj_set_style_text_color(app->lbl_wifi_pill, pal->ok, 0);
            } else if (wifi_kind == 1) {
                nexa_ui_set_label_if_changed(app->lbl_wifi_pill, "SCAN");
                lv_obj_set_style_bg_color(app->pill_wifi, pal->surface_alt, 0);
                lv_obj_set_style_border_color(app->pill_wifi, pal->warn, 0);
                lv_obj_set_style_text_color(app->lbl_wifi_pill, pal->warn, 0);
            } else {
                nexa_ui_set_label_if_changed(app->lbl_wifi_pill, LV_SYMBOL_WIFI);
                lv_obj_set_style_bg_color(app->pill_wifi, pal->surface_alt, 0);
                lv_obj_set_style_border_color(app->pill_wifi, pal->border, 0);
                lv_obj_set_style_text_color(app->lbl_wifi_pill, pal->text_muted, 0);
            }
            lv_obj_clear_flag(app->pill_wifi, LV_OBJ_FLAG_HIDDEN);
        }
        app->sb_wifi_kind = wifi_kind;
    }

    /* SD status pill button */
    bool sd_ok = (app->hal && app->hal->sd_is_mounted && app->hal->sd_is_mounted(app->hal->ctx));
    if (force || sd_ok != app->sb_sd_ok) {
        nexa_ui_set_label_if_changed(app->lbl_sd, sd_ok ? "SD" : "NO SD");
        lv_obj_set_style_bg_color(app->pill_sd, pal->surface_alt, 0);
        lv_obj_set_style_border_color(app->pill_sd, sd_ok ? pal->ok : pal->warn, 0);
        lv_obj_set_style_text_color(app->lbl_sd, sd_ok ? pal->ok : pal->warn, 0);
        app->sb_sd_ok = sd_ok;
    }

    /* Live Radxa RX pill button (hidden when offline so standalone stays clean) */
    bool rx_conn = false;
    if (app->hal && app->hal->radxa_get_telemetry) {
        nexa_radxa_telemetry_t rt = {0};
        app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
        rx_conn = rt.connected;
    }
    if (force || rx_conn != app->sb_radxa_conn) {
        if (rx_conn) {
            lv_obj_set_style_bg_color(app->pill_rx, pal->surface_alt, 0);
            lv_obj_set_style_border_color(app->pill_rx, pal->ok, 0);
            lv_obj_set_style_text_color(app->lbl_rx, pal->ok, 0);
            lv_obj_clear_flag(app->pill_rx, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(app->pill_rx, LV_OBJ_FLAG_HIDDEN);
        }
        app->sb_radxa_conn = rx_conn;
    }

    /* Wall clock HH:MM if synced/set, else uptime MM:SS */
    uint64_t up_ms = (app->hal && app->hal->monotonic_ms) ? app->hal->monotonic_ms(app->hal->ctx) : 0;
    if (app->hal && app->hal->net_get_wall_epoch && !app->clock.ntp_synced) {
        int64_t ep = 0;
        bool synced = false;
        if (app->hal->net_get_wall_epoch(app->hal->ctx, &ep, &synced) && synced && ep > 1700000000LL) {
            nexa_clock_set_epoch(&app->clock, ep, up_ms, true);
        }
    }
    char up_buf[16];
    if (app->clock.valid_time) {
        uint8_t ch = 0, cm = 0, cs = 0;
        nexa_clock_get_hm_s(&app->clock, up_ms, &ch, &cm, &cs);
        snprintf(up_buf, sizeof(up_buf), "%02u:%02u", (unsigned)ch, (unsigned)cm);
    } else {
        uint32_t up_sec = (uint32_t)(up_ms / 1000ULL);
        if (up_sec >= 3600U) {
            snprintf(up_buf, sizeof(up_buf), "%02u:%02u",
                     (unsigned)(up_sec / 3600U), (unsigned)((up_sec % 3600U) / 60U));
        } else {
            snprintf(up_buf, sizeof(up_buf), "%02u:%02u",
                     (unsigned)(up_sec / 60U), (unsigned)(up_sec % 60U));
        }
    }
    if (force || strcmp(up_buf, app->sb_time_txt) != 0) {
        nexa_ui_set_label_if_changed(app->lbl_uptime, up_buf);
        snprintf(app->sb_time_txt, sizeof(app->sb_time_txt), "%s", up_buf);
    }

    app->sb_screen = app->current_screen;
    app->sb_theme = app->settings.theme;
    app->sb_inited = true;
}

/* Reusable Alpha + NEXA ONE loading card */
void nexa_ui_loading_create(nexa_loading_box_t *box, lv_obj_t *parent,
                            const nexa_palette_t *pal, int w, int h) {
    if (!box || !parent || !pal) return;
    memset(box, 0, sizeof(*box));
    box->pal = pal;

    box->card = lv_obj_create(parent);
    lv_obj_set_size(box->card, w, h);
    lv_obj_center(box->card);
    nexa_theme_apply_card(box->card, pal, true);
    lv_obj_remove_flag(box->card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(box->card, 12, 0);
    lv_obj_set_flex_flow(box->card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box->card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(box->card, 6, 0);

    box->alpha = nexa_alpha_create(box->card, 4); /* 64x64 */
    nexa_alpha_draw(box->alpha, NEXA_ALPHA_SCANNING, pal, 0, 4);

    box->lbl_brand = lv_label_create(box->card);
    lv_label_set_text(box->lbl_brand, "NEXA ONE  //  ALPHA BOT");
    lv_obj_set_style_text_font(box->lbl_brand, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(box->lbl_brand, pal->accent, 0);

    box->lbl_msg = lv_label_create(box->card);
    lv_label_set_text(box->lbl_msg, "Processing...");
    lv_obj_set_width(box->lbl_msg, w - 28);
    lv_label_set_long_mode(box->lbl_msg, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(box->lbl_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(box->lbl_msg, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(box->lbl_msg, pal->text, 0);

    lv_obj_add_flag(box->card, LV_OBJ_FLAG_HIDDEN);
}

void nexa_ui_loading_set(nexa_loading_box_t *box, bool show, const char *msg) {
    if (!box || !box->card) return;
    box->active = show;
    if (msg) {
        lv_label_set_text(box->lbl_msg, msg);
    }
    if (show) {
        lv_obj_clear_flag(box->card, LV_OBJ_FLAG_HIDDEN);
        nexa_ui_loading_tick(box);
    } else {
        lv_obj_add_flag(box->card, LV_OBJ_FLAG_HIDDEN);
    }
}

void nexa_ui_loading_tick(nexa_loading_box_t *box) {
    if (!box || !box->active || !box->pal) return;
    box->anim_step++;
    nexa_alpha_draw(box->alpha, NEXA_ALPHA_SCANNING, box->pal, box->anim_step, 4);
}

void nexa_ui_refresh_theme(nexa_ui_app_t *app) {
    if (!app) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    lv_obj_set_style_bg_color(app->root_scr, pal->bg, 0);
    lv_obj_set_style_bg_opa(app->root_scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(app->root_scr, pal->text, 0);

    lv_obj_set_style_bg_color(app->status_bar, pal->surface, 0);
    lv_obj_set_style_border_color(app->status_bar, pal->border, 0);
    lv_obj_set_style_text_color(app->lbl_title, pal->text, 0);
    lv_obj_set_style_text_color(app->lbl_uptime, pal->text_muted, 0);

    nexa_theme_apply_btn(app->btn_home, pal, pal->accent_dim, pal->accent);
    lv_obj_set_style_border_color(app->btn_home, pal->accent, 0);
    lv_obj_set_style_text_color(app->lbl_focus_pill, pal->text, 0);
    lv_obj_set_style_bg_color(app->pill_rec, pal->danger, 0);
    app->sb_inited = false;
}

/* The board starts at 270 degrees and the simulator at 0. Leave raw
 * input to LVGL so the panel and touch use exactly one transform. */
void nexa_ui_rotate(nexa_ui_app_t *app, unsigned quarter_turns) {
    lv_display_t *disp = lv_display_get_default();
    unsigned rotation = app->base_rotation + (app->settings.flip_screen ? 2U : 0U) + quarter_turns;
    lv_display_rotation_t target = (lv_display_rotation_t)(rotation % 4U);
    if (lv_display_get_rotation(disp) != target) lv_display_set_rotation(disp, target);
}

void nexa_ui_init(nexa_ui_app_t *app, const nexa_hal_t *hal) {
    if (!app || !hal) return;
    *app = (nexa_ui_app_t){0};
    app->hal = hal;

    nexa_settings_load(hal, &app->settings);
    app->base_rotation = lv_display_get_rotation(lv_display_get_default());
    nexa_ui_rotate(app, 0);
    nexa_focus_init(&app->focus);
    nexa_calc_init(&app->calc);
    nexa_fb_init(&app->fb);
    nexa_companion_init(&app->companion);
    uint64_t now = hal->monotonic_ms ? hal->monotonic_ms(hal->ctx) : 0;
    nexa_wake_guard_init(&app->wake_guard, now);
    nexa_clock_init(&app->clock, now);
    app->auto_rules_mask = NEXA_RULE_ALARM_RGB | NEXA_RULE_FOCUS_BEEP_LED | NEXA_RULE_WIFI_NTP;
    if (hal->nvs_get_i32) {
        int32_t v = 0;
        if (hal->nvs_get_i32(hal->ctx, "auto_rules", &v) == NEXA_OK) {
            app->auto_rules_mask = (uint32_t)v;
        }
        if (hal->nvs_get_i32(hal->ctx, "tz_hr", &v) == NEXA_OK && v >= -12 && v <= 14) {
            app->clock.tz_offset_hr = (int8_t)v;
        }
        if (hal->nvs_get_i32(hal->ctx, "alm_en", &v) == NEXA_OK) {
            app->clock.alarm_enabled = (v != 0);
        }
        if (hal->nvs_get_i32(hal->ctx, "alm_hh", &v) == NEXA_OK && v >= 0 && v <= 23) {
            app->clock.alarm_hour = (uint8_t)v;
        }
        if (hal->nvs_get_i32(hal->ctx, "alm_mm", &v) == NEXA_OK && v >= 0 && v <= 59) {
            app->clock.alarm_min = (uint8_t)v;
        }
    }

    if (hal->set_backlight) {
        hal->set_backlight(hal->ctx, app->settings.brightness_pct);
    }
    if (hal->audio_set_volume) {
        hal->audio_set_volume(hal->ctx, app->settings.volume_pct, app->settings.audio_muted);
    }

    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    app->root_scr = lv_screen_active();
    lv_obj_remove_flag(app->root_scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Top status bar (480x36) */
    app->status_bar = lv_obj_create(app->root_scr);
    lv_obj_remove_style_all(app->status_bar);
    lv_obj_set_size(app->status_bar, NEXA_SCREEN_WIDTH, NEXA_STATUS_BAR_H);
    lv_obj_set_pos(app->status_bar, 0, 0);
    lv_obj_set_style_bg_opa(app->status_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(app->status_bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(app->status_bar, 1, 0);
    lv_obj_set_style_pad_hor(app->status_bar, 8, 0);
    lv_obj_set_flex_flow(app->status_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(app->status_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(app->status_bar, 6, 0);

    /* Large tactile Home/Back icon button (48x30) */
    app->btn_home = lv_button_create(app->status_bar);
    lv_obj_set_size(app->btn_home, 48, 30);
    lv_obj_add_event_cb(app->btn_home, on_home_clicked, LV_EVENT_CLICKED, app);
    app->lbl_home_ico = lv_label_create(app->btn_home);
    lv_label_set_text(app->lbl_home_ico, LV_SYMBOL_HOME);
    lv_obj_set_style_text_font(app->lbl_home_ico, &lv_font_montserrat_16, 0);
    lv_obj_center(app->lbl_home_ico);

    app->lbl_title = lv_label_create(app->status_bar);
    lv_obj_set_style_text_font(app->lbl_title, &lv_font_montserrat_16, 0);
    lv_label_set_long_mode(app->lbl_title, LV_LABEL_LONG_DOT);
    lv_label_set_text(app->lbl_title, "NEXA ONE");
    lv_obj_set_flex_grow(app->lbl_title, 1);

    app->pill_focus = lv_button_create(app->status_bar);
    lv_obj_set_size(app->pill_focus, LV_SIZE_CONTENT, 24);
    lv_obj_set_style_pad_hor(app->pill_focus, 7, 0);
    lv_obj_set_style_radius(app->pill_focus, 12, 0);
    lv_obj_set_style_border_width(app->pill_focus, 1, 0);
    lv_obj_set_style_shadow_width(app->pill_focus, 0, 0);
    lv_obj_add_event_cb(app->pill_focus, on_focus_pill_clicked, LV_EVENT_CLICKED, app);
    app->lbl_focus_pill = lv_label_create(app->pill_focus);
    lv_obj_set_style_text_font(app->lbl_focus_pill, &lv_font_montserrat_12, 0);
    lv_obj_center(app->lbl_focus_pill);
    lv_obj_add_flag(app->pill_focus, LV_OBJ_FLAG_HIDDEN);

    app->pill_rec = lv_button_create(app->status_bar);
    lv_obj_set_size(app->pill_rec, 38, 24);
    lv_obj_set_style_radius(app->pill_rec, 12, 0);
    lv_obj_set_style_shadow_width(app->pill_rec, 0, 0);
    lv_obj_add_event_cb(app->pill_rec, on_rec_pill_clicked, LV_EVENT_CLICKED, app);
    lv_obj_t *lbl_r = lv_label_create(app->pill_rec);
    lv_label_set_text(lbl_r, "REC");
    lv_obj_set_style_text_font(lbl_r, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl_r, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(lbl_r);
    lv_obj_add_flag(app->pill_rec, LV_OBJ_FLAG_HIDDEN);

    app->pill_wifi = lv_button_create(app->status_bar);
    lv_obj_set_size(app->pill_wifi, LV_SIZE_CONTENT, 24);
    lv_obj_set_style_pad_hor(app->pill_wifi, 8, 0);
    lv_obj_set_style_radius(app->pill_wifi, 12, 0);
    lv_obj_set_style_border_width(app->pill_wifi, 1, 0);
    lv_obj_set_style_shadow_width(app->pill_wifi, 0, 0);
    lv_obj_add_event_cb(app->pill_wifi, on_wifi_pill_clicked, LV_EVENT_CLICKED, app);
    app->lbl_wifi_pill = lv_label_create(app->pill_wifi);
    lv_label_set_text(app->lbl_wifi_pill, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(app->lbl_wifi_pill, &lv_font_montserrat_12, 0);
    lv_obj_center(app->lbl_wifi_pill);

    nexa_device_info_t dinfo = {0};
    if (hal->get_device_info) {
        hal->get_device_info(hal->ctx, &dinfo);
    }

    app->lbl_sim = lv_label_create(app->status_bar);
    lv_label_set_text(app->lbl_sim, "SIM");
    lv_obj_set_style_text_font(app->lbl_sim, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(app->lbl_sim, pal->accent, 0);
    if (!dinfo.is_simulator) {
        lv_obj_add_flag(app->lbl_sim, LV_OBJ_FLAG_HIDDEN);
    }

    app->pill_sd = lv_button_create(app->status_bar);
    lv_obj_set_size(app->pill_sd, LV_SIZE_CONTENT, 24);
    lv_obj_set_style_pad_hor(app->pill_sd, 7, 0);
    lv_obj_set_style_radius(app->pill_sd, 12, 0);
    lv_obj_set_style_border_width(app->pill_sd, 1, 0);
    lv_obj_set_style_shadow_width(app->pill_sd, 0, 0);
    lv_obj_add_event_cb(app->pill_sd, on_sd_pill_clicked, LV_EVENT_CLICKED, app);
    app->lbl_sd = lv_label_create(app->pill_sd);
    lv_obj_set_style_text_font(app->lbl_sd, &lv_font_montserrat_12, 0);
    lv_label_set_text(app->lbl_sd, "NO SD");
    lv_obj_center(app->lbl_sd);

    app->pill_rx = lv_button_create(app->status_bar);
    lv_obj_set_size(app->pill_rx, LV_SIZE_CONTENT, 24);
    lv_obj_set_style_pad_hor(app->pill_rx, 7, 0);
    lv_obj_set_style_radius(app->pill_rx, 12, 0);
    lv_obj_set_style_border_width(app->pill_rx, 1, 0);
    lv_obj_set_style_shadow_width(app->pill_rx, 0, 0);
    lv_obj_add_event_cb(app->pill_rx, on_rx_pill_clicked, LV_EVENT_CLICKED, app);
    app->lbl_rx = lv_label_create(app->pill_rx);
    lv_obj_set_style_text_font(app->lbl_rx, &lv_font_montserrat_12, 0);
    lv_label_set_text(app->lbl_rx, "RX");
    lv_obj_center(app->lbl_rx);
    lv_obj_add_flag(app->pill_rx, LV_OBJ_FLAG_HIDDEN);

    app->lbl_uptime = lv_label_create(app->status_bar);
    lv_obj_set_style_text_font(app->lbl_uptime, &lv_font_montserrat_12, 0);
    lv_label_set_text(app->lbl_uptime, "00:00");

    /* Main content area below status bar (480x284) */
    app->content_area = lv_obj_create(app->root_scr);
    lv_obj_remove_style_all(app->content_area);
    lv_obj_set_size(app->content_area, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_pos(app->content_area, 0, NEXA_STATUS_BAR_H);
    lv_obj_remove_flag(app->content_area, LV_OBJ_FLAG_SCROLLABLE);

    /* Sleep curtain overlay */
    app->sleep_overlay = lv_obj_create(app->root_scr);
    lv_obj_remove_style_all(app->sleep_overlay);
    lv_obj_set_size(app->sleep_overlay, lv_pct(100), lv_pct(100));
    lv_obj_set_pos(app->sleep_overlay, 0, 0);
    lv_obj_set_style_bg_color(app->sleep_overlay, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(app->sleep_overlay, LV_OPA_COVER, 0);
    lv_obj_t *lbl_sleep = lv_label_create(app->sleep_overlay);
    lv_label_set_text(lbl_sleep, "Display sleeping\nTap to wake");
    lv_obj_set_style_text_align(lbl_sleep, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(lbl_sleep, lv_color_hex(0x475569), 0);
    lv_obj_set_style_text_font(lbl_sleep, &lv_font_montserrat_14, 0);
    lv_obj_center(lbl_sleep);
    lv_obj_add_flag(app->sleep_overlay, LV_OBJ_FLAG_HIDDEN);

    nexa_ui_refresh_theme(app);
    nexa_ui_navigate(app, NEXA_SCREEN_BOOT);

    app->tick_timer = lv_timer_create(ui_tick_timer_cb, 200, app);
}

void nexa_ui_save_rules(nexa_ui_app_t *app) {
    if (!app || !app->hal || !app->hal->nvs_set_i32) return;
    (void)app->hal->nvs_set_i32(app->hal->ctx, "auto_rules", (int32_t)app->auto_rules_mask);
    if (app->hal->nvs_commit) (void)app->hal->nvs_commit(app->hal->ctx);
}

void nexa_ui_set_back_override(nexa_ui_app_t *app, bool (*cb)(void *app_ptr)) {
    if (!app) return;
    app->back_override_cb = cb;
    update_status_bar(app);
}

bool nexa_ui_use_orb(const nexa_ui_app_t *app) {
    if (!app) return false;
    if (app->settings.avatar_style == NEXA_AVATAR_ORB) return true;
    if (app->settings.avatar_style == NEXA_AVATAR_PIXEL) return false;
    nexa_radxa_telemetry_t rt = {0};
    if (app->hal && app->hal->radxa_get_telemetry) {
        app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
    }
    return rt.connected;
}

const char *nexa_avatar_mode_label(uint8_t style) {
    if (style == NEXA_AVATAR_PIXEL) return "Bot";
    if (style == NEXA_AVATAR_ORB) return "Orb";
    return "Auto";
}

void nexa_ui_navigate_radxa(nexa_ui_app_t *app, uint8_t tab) {
    if (!app) return;
    app->radxa_tab = (tab < 6U) ? tab : 0U;
    nexa_ui_navigate(app, NEXA_SCREEN_RADXA);
}

void nexa_ui_navigate_radxa_net_bt(nexa_ui_app_t *app) {
    if (!app) return;
    app->radxa_tab = 3U;
    app->radxa_net_subtab = 1U;
    nexa_ui_navigate(app, NEXA_SCREEN_RADXA);
}

void nexa_ui_navigate(nexa_ui_app_t *app, nexa_screen_id_t screen) {
    if (!app || !app->content_area) return;

    app->back_override_cb = NULL;
    lv_obj_clean(app->content_area);
    free(app->screen_ctx);
    app->screen_ctx = NULL;
    if (app->current_screen == NEXA_SCREEN_MAP) nexa_ui_rotate(app, 0);

    app->prev_screen = app->current_screen;
    app->current_screen = screen;

    if (screen == NEXA_SCREEN_BOOT || screen == NEXA_SCREEN_MAP) {
        lv_obj_set_size(app->content_area, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT);
        lv_obj_set_pos(app->content_area, 0, 0);
    } else {
        lv_obj_set_size(app->content_area, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
        lv_obj_set_pos(app->content_area, 0, NEXA_STATUS_BAR_H);
    }

    switch (screen) {
        case NEXA_SCREEN_MAP:        nexa_screen_map_build(app); break;
        case NEXA_SCREEN_BOOT:       nexa_screen_boot_build(app); break;
        case NEXA_SCREEN_LAUNCHER:   nexa_screen_launcher_build(app); break;
        case NEXA_SCREEN_FOCUS:      nexa_screen_focus_build(app); break;
        case NEXA_SCREEN_CALC:       nexa_screen_calc_build(app); break;
        case NEXA_SCREEN_FILES:      nexa_screen_files_build(app); break;
        case NEXA_SCREEN_RECORDER:   nexa_screen_recorder_build(app); break;
        case NEXA_SCREEN_DEVICE:     nexa_screen_device_build(app); break;
        case NEXA_SCREEN_TOUCH_TEST: nexa_screen_touch_test_build(app); break;
        case NEXA_SCREEN_SETTINGS:   nexa_screen_settings_build(app); break;
        case NEXA_SCREEN_ABOUT:      nexa_screen_about_build(app); break;
        case NEXA_SCREEN_WIFI:       nexa_screen_wifi_build(app); break;
        case NEXA_SCREEN_TORCH:      nexa_screen_torch_build(app); break;
        case NEXA_SCREEN_RADXA:      nexa_screen_radxa_build(app); break;
        case NEXA_SCREEN_CLOCK:      nexa_screen_clock_build(app); break;
        case NEXA_SCREEN_MUSIC:      nexa_screen_music_build(app); break;
        case NEXA_SCREEN_WEATHER:    nexa_screen_weather_build(app); break;
        case NEXA_SCREEN_VOICE:      nexa_screen_voice_build(app); break;
        case NEXA_SCREEN_IOT:        nexa_screen_iot_build(app); break;
        case NEXA_SCREEN_SERIAL:     nexa_screen_serial_build(app); break;
        case NEXA_SCREEN_GPIO:       nexa_screen_gpio_build(app); break;
        case NEXA_SCREEN_GAMES:      nexa_screen_games_build(app); break;
        case NEXA_SCREEN_BT:         nexa_screen_bt_build(app); break;
        default:                     nexa_screen_launcher_build(app); break;
    }
    update_status_bar(app);
}

void nexa_ui_on_touch_activity(nexa_ui_app_t *app, bool pressed) {
    if (!app || !app->hal || !app->hal->monotonic_ms) return;
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    bool sleep_changed = false;
    bool pass_to_ui = true;
    nexa_wake_guard_process(&app->wake_guard, now, app->settings.screen_timeout_sec,
                            pressed, &sleep_changed, &pass_to_ui);
    if (sleep_changed) {
        if (app->wake_guard.asleep) {
            lv_obj_clear_flag(app->sleep_overlay, LV_OBJ_FLAG_HIDDEN);
            if (app->hal->set_backlight) app->hal->set_backlight(app->hal->ctx, 0);
        } else {
            lv_obj_add_flag(app->sleep_overlay, LV_OBJ_FLAG_HIDDEN);
            if (app->hal->set_backlight) app->hal->set_backlight(app->hal->ctx, app->settings.brightness_pct);
        }
    }
}

void nexa_ui_tick(nexa_ui_app_t *app) {
    if (!app || !app->hal || !app->hal->monotonic_ms) return;
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    app->anim_frame++;

    (void)nexa_focus_tick(&app->focus, now);
    if (nexa_focus_consume_completed(&app->focus)) {
        nexa_companion_trigger_happy(&app->companion, now, 4000);
        if (app->auto_rules_mask & NEXA_RULE_FOCUS_BEEP_LED) {
            if (app->hal->audio_play_beep) app->hal->audio_play_beep(app->hal->ctx, 1046, 180);
            if (app->hal->set_rgb) app->hal->set_rgb(app->hal->ctx, 0, 56, 16);
        }
    }

    /* Alarm check & active ring alert */
    (void)nexa_clock_check_alarm(&app->clock, now);
    if (app->clock.alarm_ringing) {
        if ((app->anim_frame % 5U) == 0U && app->hal->audio_play_beep) {
            app->hal->audio_play_beep(app->hal->ctx, 880, 140);
        }
        if ((app->auto_rules_mask & NEXA_RULE_ALARM_RGB) && app->hal->set_rgb) {
            bool on = ((app->anim_frame % 2U) == 0U);
            app->hal->set_rgb(app->hal->ctx, on ? 72 : 0, on ? 16 : 0, 0);
        }
    } else if ((app->auto_rules_mask & NEXA_RULE_GPIO45_LED) &&
               (app->anim_frame % 5U) == 0U &&
               app->hal->gpio_read && app->hal->set_rgb &&
               app->current_screen != NEXA_SCREEN_TORCH) {
        int val = app->hal->gpio_read(app->hal->ctx, 45);
        app->hal->set_rgb(app->hal->ctx, 0, val > 0 ? 36 : 0, val > 0 ? 64 : 0);
    }

    /* Auto NTP sync once STA Wi-Fi connects */
    if ((app->auto_rules_mask & NEXA_RULE_WIFI_NTP) && !app->auto_ntp_done &&
        (app->anim_frame % 10U) == 0U && app->hal->wifi_get_status && app->hal->net_sync_ntp) {
        nexa_wifi_status_t wst = {0};
        app->hal->wifi_get_status(app->hal->ctx, &wst);
        if (wst.sta_connected) {
            app->auto_ntp_done = true;
            (void)app->hal->net_sync_ntp(app->hal->ctx);
        }
    }

    bool sleep_changed = false;
    nexa_wake_guard_process(&app->wake_guard, now, app->settings.screen_timeout_sec,
                            false, &sleep_changed, NULL);
    if (sleep_changed && app->wake_guard.asleep) {
        lv_obj_clear_flag(app->sleep_overlay, LV_OBJ_FLAG_HIDDEN);
        if (app->hal->set_backlight) app->hal->set_backlight(app->hal->ctx, 0);
    }

    update_status_bar(app);
}
