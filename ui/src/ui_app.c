#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *screen_title(nexa_screen_id_t id) {
    switch (id) {
        case NEXA_SCREEN_BOOT:       return "BOOT";
        case NEXA_SCREEN_LAUNCHER:   return "NEXA ONE";
        case NEXA_SCREEN_FILES:      return "FILES";
        case NEXA_SCREEN_RECORDER:   return "RECORDER";
        case NEXA_SCREEN_TOUCH_TEST: return "TOUCH TEST";
        case NEXA_SCREEN_SETTINGS:   return "SETTINGS";
        case NEXA_SCREEN_ABOUT:      return "ABOUT";
        case NEXA_SCREEN_WIFI:       return "WI-FI TOOLS";
        case NEXA_SCREEN_CLOCK:      return "CLOCK & ALARM";
        case NEXA_SCREEN_MUSIC:      return "MUSIC PLAYER";
        case NEXA_SCREEN_VOICE:      return "ALPHA";
        case NEXA_SCREEN_I2C:        return "I2C";
        case NEXA_SCREEN_DIAG:       return "DIAGNOSTICS";
        default:                     return "NEXA ONE";
    }
}

static bool is_sub_screen(nexa_screen_id_t id) {
    return (id == NEXA_SCREEN_TOUCH_TEST || id == NEXA_SCREEN_ABOUT);
}

static void on_home_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    if (app->current_screen==NEXA_SCREEN_LAUNCHER) {
        app->portrait=!app->portrait;
        app->pocket_portrait=app->portrait;
        nexa_ui_navigate(app,NEXA_SCREEN_LAUNCHER);
        return;
    }
    if (app->back_override_cb && app->back_override_cb(app)) {
        return;
    }
    if (app->current_screen == NEXA_SCREEN_TOUCH_TEST) {
        nexa_ui_navigate(app, NEXA_SCREEN_DIAG);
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

static void on_bat_pill_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->current_screen != NEXA_SCREEN_BOOT) {
        nexa_ui_navigate(app, NEXA_SCREEN_DIAG);
    }
}

static void on_lock_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->current_screen != NEXA_SCREEN_BOOT) {
        nexa_ui_enter_screen_off(app);
    }
}

void nexa_ui_enter_screen_off(nexa_ui_app_t *app) {
    if (!app) return;
    uint64_t now = (app->hal && app->hal->monotonic_ms) ? app->hal->monotonic_ms(app->hal->ctx) : 0ULL;
    nexa_aod_enter(app, now, true);
}

void nexa_ui_wake_screen(nexa_ui_app_t *app) {
    if (!app) return;
    uint64_t now = (app->hal && app->hal->monotonic_ms) ? app->hal->monotonic_ms(app->hal->ctx) : 0ULL;
    if (app->hal->standby_budget) app->hal->standby_budget(app->hal->ctx, false);
    app->idle_mode = NEXA_AOD_OFF;
    app->last_power.voltage_rising = false;
    app->tap_start = app->tap_release = app->tap_until = 0;
    app->wake_guard.asleep = false;
    app->wake_guard.swallow_until_release = app->touch_down;
    app->wake_guard.sleep_entered_ms = 0ULL;
    app->wake_guard.last_activity_ms = now;
    if (app->sleep_overlay) {
        lv_obj_add_flag(app->sleep_overlay, LV_OBJ_FLAG_HIDDEN);
    }
    if (app->hal && app->hal->set_backlight) {
        uint8_t bl = nexa_ui_effective_brightness(&app->settings);
        app->hal->set_backlight(app->hal->ctx, bl);
        app->last_applied_bl = bl;
    }
}

void nexa_ui_toggle_screen_off(nexa_ui_app_t *app) {
    if (!app) return;
    if (app->wake_guard.asleep) {
        nexa_ui_wake_screen(app);
    } else {
        nexa_ui_enter_screen_off(app);
    }
}

uint16_t nexa_ui_effective_timeout_sec(const nexa_settings_t *s) {
    if (!s) return 60;
    if (s->power_saving) {
        if (s->screen_timeout_sec == 0 || s->screen_timeout_sec > 30) {
            return 30;
        }
    }
    return s->screen_timeout_sec;
}

uint8_t nexa_ui_effective_brightness(const nexa_settings_t *s) {
    if (!s) return 85;
    uint8_t b = s->brightness_pct;
    if (s->power_saving && b > 45) {
        b = 45;
    }
    if (b < 20) b = 20;
    return b;
}

void nexa_ui_apply_backlight_setting(nexa_ui_app_t *app) {
    if (!app || !app->hal || !app->hal->set_backlight) return;
    if (app->wake_guard.asleep) return;
    uint8_t b = nexa_ui_effective_brightness(&app->settings);
    if (b != app->last_applied_bl) {
        app->hal->set_backlight(app->hal->ctx, b);
        app->last_applied_bl = b;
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

    if (app->current_screen == NEXA_SCREEN_BOOT || app->current_screen == NEXA_SCREEN_MAP ||
        app->current_screen == NEXA_SCREEN_MIRROR) {
        if (force || app->sb_screen != app->current_screen) {
            lv_obj_add_flag(app->status_bar, LV_OBJ_FLAG_HIDDEN);
            app->sb_screen = app->current_screen;
            app->sb_theme = app->settings.theme;
            app->sb_inited = true;
        }
        return;
    }

    if (force || app->sb_screen == NEXA_SCREEN_BOOT || app->sb_screen == NEXA_SCREEN_MAP ||
        app->sb_screen == NEXA_SCREEN_MIRROR) {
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
            nexa_ui_set_label_if_changed(app->lbl_home_ico, LV_SYMBOL_REFRESH);
            lv_obj_remove_flag(app->btn_home, LV_OBJ_FLAG_HIDDEN);
        }
        app->sb_back_mode = back_mode;
    }

    if (force || app->sb_screen != app->current_screen) {
        const char *title = screen_title(app->current_screen);
    if (app->portrait) {
        switch (app->current_screen) {
            case NEXA_SCREEN_CLOCK: title = "CLOCK"; break;
            case NEXA_SCREEN_DIAG: title = "DIAG"; break;
            case NEXA_SCREEN_MUSIC: title = "MUSIC"; break;
            case NEXA_SCREEN_WIFI: title = "WI-FI"; break;
            case NEXA_SCREEN_TOUCH_TEST: title = "TOUCH"; break;
            default: break;
        }
    }
    nexa_ui_set_label_if_changed(app->lbl_title, title);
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


    /* Battery / Power pill button (est. % or --) */
    char bat_buf[16] = "--%";
    int8_t bat_kind = 0; /* 0=unknown, 1=normal, 2=full, 3=low, 4=crit */
    if (app->last_power.vbat_valid) {
        if (app->last_power.critical_battery) {
            snprintf(bat_buf, sizeof(bat_buf), "!%u%%", (unsigned)app->last_power.est_pct);
            bat_kind = 4;
        } else if (app->last_power.low_battery) {
            snprintf(bat_buf, sizeof(bat_buf), "~%u%%", (unsigned)app->last_power.est_pct);
            bat_kind = 3;
        } else if (app->last_power.battery_full) {
            snprintf(bat_buf, sizeof(bat_buf), "~%u%%", (unsigned)app->last_power.est_pct);
            bat_kind = 2;
        } else {
            snprintf(bat_buf, sizeof(bat_buf), "~%u%%", (unsigned)app->last_power.est_pct);
            bat_kind = 1;
        }
    }
    if (force || bat_kind != app->sb_bat_kind || strcmp(bat_buf, app->sb_bat_txt) != 0) {
        nexa_ui_set_label_if_changed(app->lbl_bat_pill, bat_buf);
        lv_color_t bcol = pal->border;
        lv_color_t tcol = pal->text_muted;
        if (bat_kind == 4) {
            bcol = pal->danger;
            tcol = pal->danger;
        } else if (bat_kind == 3) {
            bcol = pal->warn;
            tcol = pal->warn;
        } else if (bat_kind == 2) {
            bcol = pal->ok;
            tcol = pal->ok;
        } else if (bat_kind == 1) {
            bcol = pal->accent;
            tcol = pal->text;
        }
        lv_obj_set_style_bg_color(app->pill_bat, pal->surface_alt, 0);
        lv_obj_set_style_border_color(app->pill_bat, bcol, 0);
        lv_obj_set_style_text_color(app->lbl_bat_pill, tcol, 0);
        app->sb_bat_kind = bat_kind;
        snprintf(app->sb_bat_txt, sizeof(app->sb_bat_txt), "%s", bat_buf);
    }

    /* Wall clock HH:MM if synced/set, else uptime MM:SS */
    uint64_t up_ms = (app->hal && app->hal->monotonic_ms) ? app->hal->monotonic_ms(app->hal->ctx) : 0;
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
    if (app->btn_lock) {
        nexa_theme_apply_btn(app->btn_lock, pal, pal->surface_alt, pal->text);
        lv_obj_set_style_border_color(app->btn_lock, pal->border, 0);
    }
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
            app->auto_rules_mask = (uint32_t)v & (NEXA_RULE_WIFI_NTP | NEXA_RULE_ALARM_RGB);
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
        uint8_t bl = nexa_ui_effective_brightness(&app->settings);
        hal->set_backlight(hal->ctx, bl);
        app->last_applied_bl = bl;
    }
    if (hal->power_set_saving) {
        (void)hal->power_set_saving(hal->ctx, app->settings.power_saving);
        app->power_saving_applied = app->settings.power_saving;
    }
    if (hal->power_set_cal_mv) {
        hal->power_set_cal_mv(hal->ctx, app->settings.bat_cal_mv);
    }
    if (hal->power_get_status) {
        (void)hal->power_get_status(hal->ctx, &app->last_power);
        app->last_power_poll_ms = now;
        uint8_t r = 0, g = 0, b = 0;
        app->led_policy_state = nexa_power_compute_led(&app->last_power, &r, &g, &b);
        app->last_rgb_r = r;
        app->last_rgb_g = g;
        app->last_rgb_b = b;
        if (hal->set_rgb) hal->set_rgb(hal->ctx, r, g, b);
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


    app->pill_bat = lv_button_create(app->status_bar);
    lv_obj_set_size(app->pill_bat, LV_SIZE_CONTENT, 24);
    lv_obj_set_style_pad_hor(app->pill_bat, 6, 0);
    lv_obj_set_style_radius(app->pill_bat, 12, 0);
    lv_obj_set_style_border_width(app->pill_bat, 1, 0);
    lv_obj_set_style_shadow_width(app->pill_bat, 0, 0);
    lv_obj_add_event_cb(app->pill_bat, on_bat_pill_clicked, LV_EVENT_CLICKED, app);
    app->lbl_bat_pill = lv_label_create(app->pill_bat);
    lv_obj_set_style_text_font(app->lbl_bat_pill, &lv_font_montserrat_12, 0);
    lv_label_set_text(app->lbl_bat_pill, "--%");
    lv_obj_center(app->lbl_bat_pill);

    app->lbl_uptime = lv_label_create(app->status_bar);
    lv_obj_set_style_text_font(app->lbl_uptime, &lv_font_montserrat_12, 0);
    lv_label_set_text(app->lbl_uptime, "00:00");

    /* Quick Screen Off / Lock button (top-right) */
    app->btn_lock = lv_button_create(app->status_bar);
    lv_obj_set_size(app->btn_lock, 28, 24);
    lv_obj_set_style_radius(app->btn_lock, 12, 0);
    lv_obj_set_style_border_width(app->btn_lock, 1, 0);
    lv_obj_set_style_shadow_width(app->btn_lock, 0, 0);
    lv_obj_add_event_cb(app->btn_lock, on_lock_clicked, LV_EVENT_CLICKED, app);
    app->lbl_lock = lv_label_create(app->btn_lock);
    lv_label_set_text(app->lbl_lock, LV_SYMBOL_POWER);
    lv_obj_set_style_text_font(app->lbl_lock, &lv_font_montserrat_12, 0);
    lv_obj_center(app->lbl_lock);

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
    nexa_aod_build(app);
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
    return false;
}

const char *nexa_avatar_mode_label(uint8_t style) {
    if (style == NEXA_AVATAR_PIXEL) return "Bot";
    if (style == NEXA_AVATAR_ORB) return "Orb";
    return "Auto";
}

void nexa_ui_navigate_map_target(nexa_ui_app_t *app, const char *name, double lat, double lon) {
    if (!app) return;
    app->map_pending_target = true;
    snprintf(app->map_target_name, sizeof(app->map_target_name), "%s",
             (name && name[0]) ? name : "Target");
    app->map_target_lat = lat;
    app->map_target_lon = lon;
    nexa_ui_navigate(app, NEXA_SCREEN_MAP);
}

void nexa_ui_navigate(nexa_ui_app_t *app, nexa_screen_id_t screen) {
    if (!app || !app->content_area) return;
    switch (screen) {
        case NEXA_SCREEN_BOOT:
        case NEXA_SCREEN_LAUNCHER:
        case NEXA_SCREEN_FILES:
        case NEXA_SCREEN_RECORDER:
        case NEXA_SCREEN_TOUCH_TEST:
        case NEXA_SCREEN_SETTINGS:
        case NEXA_SCREEN_ABOUT:
        case NEXA_SCREEN_WIFI:
        case NEXA_SCREEN_CLOCK:
        case NEXA_SCREEN_MUSIC:
        case NEXA_SCREEN_VOICE:
        case NEXA_SCREEN_MAP:
        case NEXA_SCREEN_DIAG:
        case NEXA_SCREEN_I2C:
        case NEXA_SCREEN_MIRROR:
            break;
        default: return;
    }

    nexa_bot_cancel(app,true);
    nexa_settings_stop_lamp(app);
    app->back_override_cb = NULL;
    lv_obj_clean(app->content_area);
    free(app->screen_ctx);
    app->screen_ctx = NULL;
    bool tall = screen == NEXA_SCREEN_MIRROR ? app->pocket_portrait : app->portrait;
    if (screen == NEXA_SCREEN_BOOT) tall = false;
    nexa_ui_rotate(app,tall?1:0);
    int width=tall?320:480, height=tall?480:320;
    lv_obj_set_width(app->status_bar,width);
    lv_obj_set_flag(app->lbl_uptime,LV_OBJ_FLAG_HIDDEN,tall);
    lv_obj_set_flag(app->pill_sd,LV_OBJ_FLAG_HIDDEN,tall);
    app->sb_inited=false;

    app->prev_screen = app->current_screen;
    app->current_screen = screen;

    if (screen == NEXA_SCREEN_BOOT || screen == NEXA_SCREEN_MAP || screen == NEXA_SCREEN_MIRROR) {
        lv_obj_set_size(app->content_area, width,height);
        lv_obj_set_pos(app->content_area, 0, 0);
    } else {
        lv_obj_set_size(app->content_area,width,height-NEXA_STATUS_BAR_H);
        lv_obj_set_pos(app->content_area, 0, NEXA_STATUS_BAR_H);
    }

    switch (screen) {
        case NEXA_SCREEN_MIRROR:     nexa_mirror_build(app); break;
        case NEXA_SCREEN_MAP:        nexa_screen_map_build(app); break;
        case NEXA_SCREEN_BOOT:       nexa_screen_boot_build(app); break;
        case NEXA_SCREEN_LAUNCHER:   nexa_screen_launcher_build(app); break;
        case NEXA_SCREEN_FILES:      nexa_screen_files_build(app); break;
        case NEXA_SCREEN_RECORDER:   nexa_screen_recorder_build(app); break;
        case NEXA_SCREEN_TOUCH_TEST: nexa_screen_touch_test_build(app); break;
        case NEXA_SCREEN_SETTINGS:   nexa_screen_settings_build(app); break;
        case NEXA_SCREEN_ABOUT:      nexa_screen_about_build(app); break;
        case NEXA_SCREEN_WIFI:       nexa_screen_wifi_build(app); break;
        case NEXA_SCREEN_CLOCK:      nexa_screen_clock_build(app); break;
        case NEXA_SCREEN_MUSIC:      nexa_screen_music_build(app); break;
        case NEXA_SCREEN_VOICE:      nexa_screen_voice_build(app); break;
        case NEXA_SCREEN_I2C:        nexa_screen_i2c_build(app); break;
        case NEXA_SCREEN_DIAG:       nexa_screen_diag_build(app); break;
        default:                     nexa_screen_launcher_build(app); break;
    }
    update_status_bar(app);
}

bool nexa_ui_on_touch_activity(nexa_ui_app_t *app, bool pressed) {
    if (!app || !app->hal || !app->hal->monotonic_ms) return false;
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    bool was_down = app->touch_down;
    app->touch_down = pressed;
    if (app->wait_touch_up) {
        app->wait_touch_up = pressed;
        return false;
    }
    if (app->wake_guard.asleep) {
        /* IRQ only resumes polling. Require two edges separated by a stable release.
         * Ignore the locking gesture, repeated reports, long holds and bounce. */
        if (now < app->wake_guard.sleep_entered_ms + 350) {
            app->wait_touch_up = pressed;
            return false;
        }
        if (pressed && !was_down) {
            if (app->tap_release && now >= app->tap_release + 55 && now <= app->tap_until) {
                nexa_ui_wake_screen(app);
            } else {
                if (!app->tap_release || now >= app->tap_release + 55) app->tap_start = now;
                app->tap_release = app->tap_until = 0;
            }
        } else if (!pressed && was_down && app->tap_start) {
            if (now >= app->tap_start && now - app->tap_start <= 320) {
                app->tap_release = now;
                app->tap_until = now + 440;
            }
            app->tap_start = 0;
        }
        return false;
    }
    bool changed = false, pass = false;
    nexa_wake_guard_process(&app->wake_guard, now, nexa_ui_effective_timeout_sec(&app->settings),
                            pressed, &changed, &pass);
    if (changed) {
        if (app->wake_guard.asleep) nexa_aod_enter(app, now, false);
        else nexa_ui_wake_screen(app);
    }
    return pass;
}

void nexa_ui_tick(nexa_ui_app_t *app) {
    if (!app || !app->hal || !app->hal->monotonic_ms) return;
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    app->anim_frame++;
    if (app->current_screen == NEXA_SCREEN_MIRROR) nexa_mirror_tick(app, now);
    if (!app->wake_guard.asleep && app->current_screen == NEXA_SCREEN_VOICE) nexa_bot_tick(app,now);

    (void)nexa_focus_tick(&app->focus, now);
    if (nexa_focus_consume_completed(&app->focus)) {
        nexa_companion_trigger_happy(&app->companion, now, 4000);
        if (app->auto_rules_mask & NEXA_RULE_FOCUS_BEEP_LED) {
            nexa_settings_stop_lamp(app);
            if (app->hal->audio_play_beep) app->hal->audio_play_beep(app->hal->ctx, 1046, 180);
            if (app->hal->set_rgb) app->hal->set_rgb(app->hal->ctx, 0, 56, 16);
        }
    }

    /* Pick up an already completed time sync even behind the overlay. */
    if (app->hal && app->hal->net_get_wall_epoch && !app->clock.ntp_synced) {
        int64_t ep = 0;
        bool synced = false;
        if (app->hal->net_get_wall_epoch(app->hal->ctx, &ep, &synced) && synced && ep > 1700000000LL) {
            nexa_clock_set_epoch(&app->clock, ep, now, true);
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

    /* Power Manager poll (every ~1000ms) + Status LED policy */
    if (app->hal->power_set_saving && app->power_saving_applied != app->settings.power_saving) {
        (void)app->hal->power_set_saving(app->hal->ctx, app->settings.power_saving);
        app->power_saving_applied = app->settings.power_saving;
    }
    uint64_t interval = app->wake_guard.asleep ? 15000ULL : 1000ULL;
    if (!app->last_power_poll_ms || now - app->last_power_poll_ms >= interval) {
        nexa_ui_sample_power(app, now);
        if (app->current_screen == NEXA_SCREEN_SETTINGS) nexa_settings_power_labels(app);
    }
    if (!nexa_settings_lamp_tick(app, now) && !app->led_manual_override &&
        !app->clock.alarm_ringing &&
        !(app->auto_rules_mask & NEXA_RULE_GPIO45_LED) &&
        app->current_screen != NEXA_SCREEN_TORCH) {
        uint8_t r = 0, g = 0, b = 0;
        app->led_policy_state = nexa_power_compute_led(&app->last_power, &r, &g, &b);
        /* Pulse on fresh samples. Dark standby never leaves status RGB latched
         * without a host. Intentional torch/manual/alarm outputs stay separate. */
        bool dark = app->wake_guard.asleep && app->idle_mode == NEXA_AOD_OFF;
        if ((app->led_policy_state == NEXA_LED_POLICY_RED_RISE ||
             (dark && !app->last_power.usb_connected)) && now - app->last_power_poll_ms >= 400)
            r = g = b = 0;
        if (r != app->last_rgb_r || g != app->last_rgb_g || b != app->last_rgb_b) {
            app->last_rgb_r = r;
            app->last_rgb_g = g;
            app->last_rgb_b = b;
            if (app->hal->set_rgb) {
                app->hal->set_rgb(app->hal->ctx, r, g, b);
            }
        }
    }

    /* The timer is not a touch release. Only the sensor can clear the wake guard. */
    if (!app->wake_guard.asleep && !app->wake_guard.swallow_until_release && !app->touch_down) {
        bool changed = false;
        nexa_wake_guard_process(&app->wake_guard, now, nexa_ui_effective_timeout_sec(&app->settings),
                                false, &changed, NULL);
        if (changed) nexa_aod_enter(app, now, false);
    }
    if (app->wake_guard.asleep) nexa_aod_tick(app, now);
    else update_status_bar(app);
}