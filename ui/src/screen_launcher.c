#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    lv_obj_t *alpha;
    lv_obj_t *lbl_tag;
    lv_obj_t *lbl_avatar_mode;
    lv_obj_t *lbl_caption;
    lv_obj_t *lbl_sub;
    lv_obj_t *lbl_info_sd;
    lv_obj_t *lbl_info_wifi;
    lv_obj_t *lbl_wifi_sub;
    lv_obj_t *lbl_radxa_sub;
    lv_timer_t *anim_timer;
    bool last_sd_mounted;
    bool sd_stat_valid;
    uint32_t sd_free_mb;
    int8_t last_wifi_kind;
    int8_t last_radxa_mode;
} launcher_ctx_t;

typedef struct {
    nexa_screen_id_t target;
    const char *icon_sym;
    const char *title;
    const char *subtitle;
} app_tile_def_t;

static const app_tile_def_t APP_TILES[] = {
    { NEXA_SCREEN_CLOCK,    LV_SYMBOL_BELL,      "Clock",     "Alarm / SW" },
    { NEXA_SCREEN_FOCUS,    LV_SYMBOL_LOOP,      "Focus",     "25/5 Timer" },
    { NEXA_SCREEN_WIFI,     LV_SYMBOL_WIFI,      "Wi-Fi",     "Net Tools" },
    { NEXA_SCREEN_BT,       LV_SYMBOL_BLUETOOTH, "Bluetooth", "BLE / Radxa" },
    { NEXA_SCREEN_MAP,      LV_SYMBOL_GPS,      "Map",       "Vietnam" },
    { NEXA_SCREEN_WEATHER,  LV_SYMBOL_EYE_OPEN,  "Weather",   "Forecast" },
    { NEXA_SCREEN_VOICE,    LV_SYMBOL_CALL,     "Voice AI", "Cloud Bot" },
    { NEXA_SCREEN_IOT,      LV_SYMBOL_HOME,     "IoT Hub",  "MQTT / HA" },
    { NEXA_SCREEN_MUSIC,    LV_SYMBOL_AUDIO,    "Music",    "WAV Player" },
    { NEXA_SCREEN_RECORDER, LV_SYMBOL_VOLUME_MAX,"Recorder", "WAV Mic" },
    { NEXA_SCREEN_FILES,    LV_SYMBOL_SD_CARD,  "Files",    "microSD" },
    { NEXA_SCREEN_GAMES,    LV_SYMBOL_PLAY,     "Games",    "Snake/2048" },
    { NEXA_SCREEN_CALC,     LV_SYMBOL_EDIT,     "Calc",     "Decimal" },
    { NEXA_SCREEN_TORCH,    LV_SYMBOL_CHARGE,   "Torch",    "Lamp & RGB" },
    { NEXA_SCREEN_SERIAL,   LV_SYMBOL_KEYBOARD, "Serial",   "UART0 P2" },
    { NEXA_SCREEN_GPIO,     LV_SYMBOL_SHUFFLE,  "GPIO",     "Pins / ADC" },
    { NEXA_SCREEN_SETTINGS, LV_SYMBOL_SETTINGS, "Settings", "Prefs" },
    { NEXA_SCREEN_DEVICE,   LV_SYMBOL_LIST,     "Device",   "HW & Test" },
    { NEXA_SCREEN_RADXA,    LV_SYMBOL_USB,      "Radxa",    "Full / Desk" }
};

typedef struct {
    nexa_ui_app_t *app;
    nexa_screen_id_t target;
} tile_bind_t;

enum { LAUNCHER_APP_COUNT = sizeof(APP_TILES) / sizeof(APP_TILES[0]) };
static tile_bind_t g_tile_binds[LAUNCHER_APP_COUNT];

static void refresh_launcher_companion(nexa_ui_app_t *app);

static void on_tile_clicked(lv_event_t *e) {
    tile_bind_t *bind = (tile_bind_t *)lv_event_get_user_data(e);
    if (bind && bind->app) {
        nexa_ui_navigate(bind->app, bind->target);
    }
}

static void on_alpha_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    if (app->hal && app->hal->radxa_get_telemetry) {
        nexa_radxa_telemetry_t rt = {0};
        app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
        if (rt.connected) {
            nexa_ui_navigate_radxa(app, 1); /* Jump straight to Codex AI tab */
            return;
        }
    }
    if (!app->hal || !app->hal->monotonic_ms) return;
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    nexa_companion_trigger_happy(&app->companion, now, 2200);
}

static void on_toggle_avatar_mode(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    app->settings.avatar_style = (uint8_t)((app->settings.avatar_style + 1U) % NEXA_AVATAR_COUNT);
    (void)nexa_settings_save(app->hal, &app->settings);
    refresh_launcher_companion(app);
}

static void update_dynamic_subtitles(nexa_ui_app_t *app, launcher_ctx_t *ctx, const nexa_palette_t *pal) {
    if (!app || !ctx) return;

    int8_t wkind = 0;
    if (app->hal && app->hal->wifi_get_status) {
        nexa_wifi_status_t wst = {0};
        app->hal->wifi_get_status(app->hal->ctx, &wst);
        if (wst.ap_active) wkind = 2;
        else if (wst.sta_connected) wkind = 1;
    }
    nexa_radxa_telemetry_t rt = {0};
    if (app->hal && app->hal->radxa_get_telemetry) {
        app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
    }

    if (wkind != ctx->last_wifi_kind) {
        ctx->last_wifi_kind = wkind;
        if (ctx->lbl_wifi_sub) {
            if (wkind == 2) {
                nexa_ui_set_label_if_changed(ctx->lbl_wifi_sub, "AP Active");
                lv_obj_set_style_text_color(ctx->lbl_wifi_sub, pal->accent, 0);
            } else if (wkind == 1) {
                nexa_ui_set_label_if_changed(ctx->lbl_wifi_sub, "Connected");
                lv_obj_set_style_text_color(ctx->lbl_wifi_sub, pal->ok, 0);
            } else {
                nexa_ui_set_label_if_changed(ctx->lbl_wifi_sub, "Net Tools");
                lv_obj_set_style_text_color(ctx->lbl_wifi_sub, pal->text_muted, 0);
            }
        }
    }

    if (ctx->lbl_info_wifi) {
        if (rt.connected) {
            char rbuf[28];
            if (rt.has_temp) snprintf(rbuf, sizeof(rbuf), "Radxa %.0fC", (double)rt.temp_c);
            else snprintf(rbuf, sizeof(rbuf), "Radxa Online");
            nexa_ui_set_label_if_changed(ctx->lbl_info_wifi, rbuf);
            lv_obj_set_style_text_color(ctx->lbl_info_wifi, pal->ok, 0);
        } else if (wkind == 2) {
            nexa_ui_set_label_if_changed(ctx->lbl_info_wifi, "Wi-Fi: AP");
            lv_obj_set_style_text_color(ctx->lbl_info_wifi, pal->accent, 0);
        } else if (wkind == 1) {
            nexa_ui_set_label_if_changed(ctx->lbl_info_wifi, "Wi-Fi: STA");
            lv_obj_set_style_text_color(ctx->lbl_info_wifi, pal->ok, 0);
        } else {
            nexa_ui_set_label_if_changed(ctx->lbl_info_wifi, "Wi-Fi: OFF");
            lv_obj_set_style_text_color(ctx->lbl_info_wifi, pal->text_muted, 0);
        }
    }

    int8_t rmode = rt.connected ? 99 : (int8_t)app->settings.op_mode;
    if (ctx->lbl_radxa_sub) {
        if (rt.connected) {
            char sub[24];
            if (rt.has_temp) snprintf(sub, sizeof(sub), "Online %.0fC", (double)rt.temp_c);
            else snprintf(sub, sizeof(sub), "Online");
            nexa_ui_set_label_if_changed(ctx->lbl_radxa_sub, sub);
            if (ctx->last_radxa_mode != rmode) lv_obj_set_style_text_color(ctx->lbl_radxa_sub, pal->ok, 0);
        } else if (rmode != ctx->last_radxa_mode) {
            if (app->settings.op_mode == NEXA_MODE_DESKTOP_HDMI) {
                nexa_ui_set_label_if_changed(ctx->lbl_radxa_sub, "Desktop HDMI");
                lv_obj_set_style_text_color(ctx->lbl_radxa_sub, pal->accent, 0);
            } else if (app->settings.op_mode == NEXA_MODE_FULL_RADXA) {
                nexa_ui_set_label_if_changed(ctx->lbl_radxa_sub, "Full Prep");
                lv_obj_set_style_text_color(ctx->lbl_radxa_sub, pal->warn, 0);
            } else {
                nexa_ui_set_label_if_changed(ctx->lbl_radxa_sub, "Standalone");
                lv_obj_set_style_text_color(ctx->lbl_radxa_sub, pal->text_muted, 0);
            }
        }
        ctx->last_radxa_mode = rmode;
    }

    if (ctx->lbl_info_sd) {
        bool mounted = (app->hal && app->hal->sd_is_mounted && app->hal->sd_is_mounted(app->hal->ctx));
        if (mounted != ctx->last_sd_mounted || (mounted && !ctx->sd_stat_valid)) {
            ctx->last_sd_mounted = mounted;
            ctx->sd_stat_valid = false;
            if (mounted && app->hal && app->hal->sd_stat_info) {
                nexa_sd_info_t sdi = {0};
                if (app->hal->sd_stat_info(app->hal->ctx, &sdi) == NEXA_OK && sdi.mounted) {
                    ctx->sd_free_mb = sdi.free_mb;
                    ctx->sd_stat_valid = true;
                }
            }
            if (mounted && ctx->sd_stat_valid) {
                char buf[28];
                snprintf(buf, sizeof(buf), "SD %uMB", (unsigned)ctx->sd_free_mb);
                nexa_ui_set_label_if_changed(ctx->lbl_info_sd, buf);
                lv_obj_set_style_text_color(ctx->lbl_info_sd, pal->ok, 0);
            } else if (mounted) {
                nexa_ui_set_label_if_changed(ctx->lbl_info_sd, "SD Ready");
                lv_obj_set_style_text_color(ctx->lbl_info_sd, pal->ok, 0);
            } else {
                nexa_ui_set_label_if_changed(ctx->lbl_info_sd, "No microSD");
                lv_obj_set_style_text_color(ctx->lbl_info_sd, pal->warn, 0);
            }
        }
    }
}

static void refresh_launcher_companion(nexa_ui_app_t *app) {
    if (!app || app->current_screen != NEXA_SCREEN_LAUNCHER) return;
    launcher_ctx_t *ctx = (launcher_ctx_t *)app->screen_ctx;
    if (!ctx) return;

    uint64_t now = (app->hal && app->hal->monotonic_ms) ? app->hal->monotonic_ms(app->hal->ctx) : 0;
    nexa_rec_status_t rec = {0};
    if (app->hal && app->hal->audio_get_record_status) {
        app->hal->audio_get_record_status(app->hal->ctx, &rec);
    }
    nexa_alpha_state_t st = nexa_companion_resolve(
        &app->companion, now, app->wake_guard.asleep,
        rec.active,
        app->focus.state == NEXA_TIMER_RUNNING,
        app->focus.state == NEXA_TIMER_COMPLETED);

    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    nexa_radxa_telemetry_t rt = {0};
    if (app->hal && app->hal->radxa_get_telemetry) {
        app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
    }
    if (rt.connected && rt.ai_busy) {
        st = NEXA_ALPHA_SCANNING;
    }

    nexa_avatar_draw(app, ctx->alpha, st, pal, app->anim_frame, 4);
    if (ctx->lbl_avatar_mode) {
        nexa_ui_set_label_if_changed(ctx->lbl_avatar_mode, nexa_avatar_mode_label(app->settings.avatar_style));
    }
    if (ctx->lbl_tag) {
        nexa_ui_set_label_if_changed(ctx->lbl_tag, rt.connected ? "CODEX" : "ALPHA");
    }
    if (rt.connected && rt.ai_busy) {
        nexa_ui_set_label_if_changed(ctx->lbl_caption, "Codex Thinking...");
    } else if (rt.connected && nexa_ui_use_orb(app)) {
        nexa_ui_set_label_if_changed(ctx->lbl_caption, "GPT Orb - Online");
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_caption, nexa_companion_caption(st));
    }

    if (app->focus.state == NEXA_TIMER_RUNNING) {
        uint32_t s = nexa_focus_remaining_sec(&app->focus);
        char buf[32];
        snprintf(buf, sizeof(buf), "Focus %02u:%02u", (unsigned)(s / 60U), (unsigned)(s % 60U));
        nexa_ui_set_label_if_changed(ctx->lbl_sub, buf);
    } else if (app->focus.state == NEXA_TIMER_COMPLETED) {
        nexa_ui_set_label_if_changed(ctx->lbl_sub, "Session complete!");
    } else if (rt.connected) {
        nexa_ui_set_label_if_changed(ctx->lbl_sub, "Tap: Codex AI");
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_sub, "Tap Alpha!");
    }
    update_dynamic_subtitles(app, ctx, pal);
}

static void on_launcher_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_LAUNCHER || !app->screen_ctx) {
        lv_timer_delete(t);
        return;
    }
    refresh_launcher_companion(app);
}

void nexa_screen_launcher_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    launcher_ctx_t *ctx = (launcher_ctx_t *)calloc(1, sizeof(launcher_ctx_t));
    ctx->last_wifi_kind = -1;
    ctx->last_radxa_mode = -1;
    ctx->last_sd_mounted = true; /* forces initial SD label update */
    if (app->hal && app->hal->sd_is_mounted && app->hal->sd_is_mounted(app->hal->ctx)) {
        ctx->last_sd_mounted = false;
    }
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Alpha Companion Panel (bot only): x=8, y=8, w=126, h=268 */
    lv_obj_t *alpha_card = lv_obj_create(root);
    lv_obj_set_pos(alpha_card, 8, 8);
    lv_obj_set_size(alpha_card, 126, 268);
    nexa_theme_apply_card(alpha_card, pal, true);
    lv_obj_remove_flag(alpha_card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(alpha_card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(alpha_card, on_alpha_clicked, LV_EVENT_CLICKED, app);

    ctx->lbl_tag = lv_label_create(alpha_card);
    lv_label_set_text(ctx->lbl_tag, "ALPHA");
    lv_obj_set_width(ctx->lbl_tag, 64);
    lv_label_set_long_mode(ctx->lbl_tag, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(ctx->lbl_tag, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_tag, pal->accent, 0);
    lv_obj_align(ctx->lbl_tag, LV_ALIGN_TOP_LEFT, 0, 2);

    lv_obj_t *btn_mode = lv_button_create(alpha_card);
    lv_obj_set_size(btn_mode, 38, 18);
    lv_obj_align(btn_mode, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(btn_mode, pal->surface_alt, 0);
    lv_obj_set_style_border_color(btn_mode, pal->border, 0);
    lv_obj_set_style_border_width(btn_mode, 1, 0);
    lv_obj_set_style_radius(btn_mode, 5, 0);
    lv_obj_set_style_pad_all(btn_mode, 0, 0);
    lv_obj_set_style_shadow_width(btn_mode, 0, 0);
    lv_obj_add_event_cb(btn_mode, on_toggle_avatar_mode, LV_EVENT_CLICKED, app);
    ctx->lbl_avatar_mode = lv_label_create(btn_mode);
    lv_label_set_text(ctx->lbl_avatar_mode, nexa_avatar_mode_label(app->settings.avatar_style));
    lv_obj_set_style_text_font(ctx->lbl_avatar_mode, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_avatar_mode, pal->text, 0);
    lv_obj_center(ctx->lbl_avatar_mode);

    ctx->alpha = nexa_alpha_create(alpha_card, 4);
    lv_obj_align(ctx->alpha, LV_ALIGN_TOP_MID, 0, 26);
    lv_obj_add_flag(ctx->alpha, LV_OBJ_FLAG_EVENT_BUBBLE);

    ctx->lbl_caption = lv_label_create(alpha_card);
    lv_label_set_text(ctx->lbl_caption, "Alpha - Ready");
    lv_obj_set_width(ctx->lbl_caption, 108);
    lv_label_set_long_mode(ctx->lbl_caption, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(ctx->lbl_caption, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ctx->lbl_caption, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_caption, pal->text, 0);
    lv_obj_align(ctx->lbl_caption, LV_ALIGN_TOP_MID, 0, 100);

    ctx->lbl_sub = lv_label_create(alpha_card);
    lv_label_set_text(ctx->lbl_sub, "Tap Alpha!");
    lv_obj_set_width(ctx->lbl_sub, 108);
    lv_obj_set_style_text_align(ctx->lbl_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ctx->lbl_sub, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_sub, pal->text_muted, 0);
    lv_obj_align(ctx->lbl_sub, LV_ALIGN_TOP_MID, 0, 140);

    lv_obj_t *info_box = lv_obj_create(alpha_card);
    lv_obj_set_size(info_box, 108, 62);
    lv_obj_align(info_box, LV_ALIGN_TOP_MID, 0, 184);
    lv_obj_set_style_bg_color(info_box, pal->surface_alt, 0);
    lv_obj_set_style_bg_opa(info_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(info_box, pal->border, 0);
    lv_obj_set_style_border_width(info_box, 1, 0);
    lv_obj_set_style_radius(info_box, 8, 0);
    lv_obj_set_style_pad_all(info_box, 6, 0);
    lv_obj_set_flex_flow(info_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(info_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(info_box, 4, 0);
    lv_obj_remove_flag(info_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(info_box, LV_OBJ_FLAG_EVENT_BUBBLE);

    ctx->lbl_info_sd = lv_label_create(info_box);
    lv_label_set_text(ctx->lbl_info_sd, "No microSD");
    lv_label_set_long_mode(ctx->lbl_info_sd, LV_LABEL_LONG_DOT);
    lv_obj_set_width(ctx->lbl_info_sd, 94);
    lv_obj_set_style_text_align(ctx->lbl_info_sd, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ctx->lbl_info_sd, &lv_font_montserrat_12, 0);
    lv_obj_add_flag(ctx->lbl_info_sd, LV_OBJ_FLAG_EVENT_BUBBLE);

    ctx->lbl_info_wifi = lv_label_create(info_box);
    lv_label_set_text(ctx->lbl_info_wifi, "Wi-Fi: OFF");
    lv_obj_set_style_text_font(ctx->lbl_info_wifi, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_info_wifi, pal->text_muted, 0);
    lv_obj_add_flag(ctx->lbl_info_wifi, LV_OBJ_FLAG_EVENT_BUBBLE);

    /* Right Scrollable 3x3 App Grid: x=142, y=8, w=332, h=268 */
    lv_obj_t *grid = lv_obj_create(root);
    lv_obj_remove_style_all(grid);
    lv_obj_set_pos(grid, 142, 8);
    lv_obj_set_size(grid, 332, 268);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_all(grid, 2, 0);
    lv_obj_set_style_pad_column(grid, 8, 0);
    lv_obj_set_style_pad_row(grid, 6, 0);

    for (int i = 0; i < LAUNCHER_APP_COUNT; i++) {
        lv_obj_t *tile = lv_button_create(grid);
        lv_obj_set_size(tile, 102, 84);
        nexa_theme_apply_btn(tile, pal, pal->surface, pal->text);
        lv_obj_set_style_radius(tile, 10, 0);
        lv_obj_set_style_border_color(tile, pal->border, 0);
        lv_obj_set_style_border_width(tile, 1, 0);
        lv_obj_set_style_pad_all(tile, 4, 0);
        lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);

        g_tile_binds[i].app = app;
        g_tile_binds[i].target = APP_TILES[i].target;
        lv_obj_add_event_cb(tile, on_tile_clicked, LV_EVENT_CLICKED, &g_tile_binds[i]);

        lv_obj_t *badge = lv_obj_create(tile);
        lv_obj_remove_style_all(badge);
        lv_obj_set_size(badge, 34, 34);
        lv_obj_align(badge, LV_ALIGN_TOP_MID, 0, 2);
        lv_obj_set_style_bg_color(badge, pal->accent_dim, 0);
        lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(badge, pal->accent, 0);
        lv_obj_set_style_border_width(badge, 1, 0);
        lv_obj_set_style_radius(badge, 9, 0);
        lv_obj_add_flag(badge, LV_OBJ_FLAG_EVENT_BUBBLE);

        lv_obj_t *ico = lv_label_create(badge);
        lv_label_set_text(ico, APP_TILES[i].icon_sym);
        lv_obj_set_style_text_font(ico, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(ico, pal->accent, 0);
        lv_obj_center(ico);

        lv_obj_t *lbl_name = lv_label_create(tile);
        lv_label_set_text(lbl_name, APP_TILES[i].title);
        lv_obj_set_style_text_font(lbl_name, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(lbl_name, pal->text, 0);
        lv_obj_align(lbl_name, LV_ALIGN_TOP_MID, 0, 40);

        lv_obj_t *lbl_sub = lv_label_create(tile);
        lv_label_set_text(lbl_sub, APP_TILES[i].subtitle);
        lv_obj_set_style_text_font(lbl_sub, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lbl_sub, pal->text_muted, 0);
        lv_obj_align(lbl_sub, LV_ALIGN_TOP_MID, 0, 58);

        if (APP_TILES[i].target == NEXA_SCREEN_WIFI)  ctx->lbl_wifi_sub = lbl_sub;
        if (APP_TILES[i].target == NEXA_SCREEN_RADXA) ctx->lbl_radxa_sub = lbl_sub;
    }

    refresh_launcher_companion(app);
    ctx->anim_timer = lv_timer_create(on_launcher_timer, 500, app);
}
