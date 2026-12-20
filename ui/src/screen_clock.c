#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    CLK_TAB_CLOCK = 0,
    CLK_TAB_ALARM,
    CLK_TAB_SW
} clk_tab_t;

typedef struct {
    clk_tab_t tab;
    lv_obj_t *tab_btns[3];
    lv_obj_t *panes[3];

    lv_obj_t *lbl_big_time;
    lv_obj_t *lbl_clk_meta;
    lv_obj_t *lbl_tz;

    lv_obj_t *lbl_alm_time;
    lv_obj_t *lbl_alm_state;
    lv_obj_t *sw_alm;

    lv_obj_t *lbl_sw_time;
    lv_obj_t *lbl_sw_laps;
    lv_obj_t *lbl_sw_btn;
    lv_timer_t *timer;
} clock_ctx_t;

static void refresh_clock_ui(nexa_ui_app_t *app);

static void save_clock_nvs(nexa_ui_app_t *app) {
    if (!app || !app->hal || !app->hal->nvs_set_i32) return;
    (void)app->hal->nvs_set_i32(app->hal->ctx, "tz_hr", (int32_t)app->clock.tz_offset_hr);
    (void)app->hal->nvs_set_i32(app->hal->ctx, "alm_en", app->clock.alarm_enabled ? 1 : 0);
    (void)app->hal->nvs_set_i32(app->hal->ctx, "alm_hh", (int32_t)app->clock.alarm_hour);
    (void)app->hal->nvs_set_i32(app->hal->ctx, "alm_mm", (int32_t)app->clock.alarm_min);
    if (app->hal->nvs_commit) (void)app->hal->nvs_commit(app->hal->ctx);
}

static void on_clk_tab(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    clock_ctx_t *ctx = (clock_ctx_t *)app->screen_ctx;
    int t = (int)(uintptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    if (ctx) {
        ctx->tab = (clk_tab_t)t;
        refresh_clock_ui(app);
    }
}

static void on_tz_delta(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    int d = (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    int nt = (int)app->clock.tz_offset_hr + d;
    if (nt > 14) nt = -12;
    if (nt < -12) nt = 14;
    app->clock.tz_offset_hr = (int8_t)nt;
    save_clock_nvs(app);
    refresh_clock_ui(app);
}

static void on_adj_time(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    int sec = (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    nexa_clock_adjust_manual(&app->clock, sec, now);
    refresh_clock_ui(app);
}

static void on_ntp_sync(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal && app->hal->net_sync_ntp) {
        (void)app->hal->net_sync_ntp(app->hal->ctx);
        app->auto_ntp_done = true;
    }
    refresh_clock_ui(app);
}

static void on_alm_toggle(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
    app->clock.alarm_enabled = lv_obj_has_state(sw, LV_STATE_CHECKED);
    save_clock_nvs(app);
    refresh_clock_ui(app);
}

static void on_alm_hr(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    int d = (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    app->clock.alarm_hour = (uint8_t)(((int)app->clock.alarm_hour + d + 24) % 24);
    save_clock_nvs(app);
    refresh_clock_ui(app);
}

static void on_alm_min(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    int d = (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    app->clock.alarm_min = (uint8_t)(((int)app->clock.alarm_min + d + 60) % 60);
    save_clock_nvs(app);
    refresh_clock_ui(app);
}

static void on_test_beep(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal && app->hal->audio_play_beep) {
        app->hal->audio_play_beep(app->hal->ctx, 880, 180);
    }
}

static void on_stop_alm(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    nexa_clock_stop_alarm(&app->clock);
    if (app->hal && app->hal->set_rgb) app->hal->set_rgb(app->hal->ctx, 0, 0, 0);
    refresh_clock_ui(app);
}

static void on_snooze_alm(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    nexa_clock_snooze_alarm(&app->clock, now, 5);
    if (app->hal && app->hal->set_rgb) app->hal->set_rgb(app->hal->ctx, 0, 0, 0);
    save_clock_nvs(app);
    refresh_clock_ui(app);
}

static void on_sw_start(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    nexa_sw_toggle(&app->clock, app->hal->monotonic_ms(app->hal->ctx));
    refresh_clock_ui(app);
}

static void on_sw_lap(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    nexa_sw_lap(&app->clock, app->hal->monotonic_ms(app->hal->ctx));
    refresh_clock_ui(app);
}

static void on_sw_reset(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    nexa_sw_reset(&app->clock, app->hal->monotonic_ms(app->hal->ctx));
    refresh_clock_ui(app);
}

static void refresh_clock_ui(nexa_ui_app_t *app) {
    clock_ctx_t *ctx = (clock_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);

    for (int i = 0; i < 3; i++) {
        bool act = ((int)ctx->tab == i);
        nexa_theme_apply_btn(ctx->tab_btns[i], pal,
                             act ? pal->accent_dim : pal->surface_alt,
                             act ? pal->accent : pal->text_muted);
        if (act) lv_obj_clear_flag(ctx->panes[i], LV_OBJ_FLAG_HIDDEN);
        else     lv_obj_add_flag(ctx->panes[i], LV_OBJ_FLAG_HIDDEN);
    }

    uint8_t h = 0, m = 0, s = 0;
    nexa_clock_get_hm_s(&app->clock, now, &h, &m, &s);
    char b[64];
    snprintf(b, sizeof(b), "%02u:%02u:%02u", (unsigned)h, (unsigned)m, (unsigned)s);
    lv_label_set_text(ctx->lbl_big_time, b);

    if (app->clock.ntp_synced) {
        lv_label_set_text(ctx->lbl_clk_meta, "Source: NTP Network Synced");
        lv_obj_set_style_text_color(ctx->lbl_clk_meta, pal->ok, 0);
    } else if (app->clock.valid_time) {
        lv_label_set_text(ctx->lbl_clk_meta, "Source: Manual Local Clock");
        lv_obj_set_style_text_color(ctx->lbl_clk_meta, pal->accent, 0);
    } else {
        lv_label_set_text(ctx->lbl_clk_meta, "Offline Default (Connect Wi-Fi or adjust)");
        lv_obj_set_style_text_color(ctx->lbl_clk_meta, pal->text_muted, 0);
    }
    snprintf(b, sizeof(b), "UTC%+d", (int)app->clock.tz_offset_hr);
    lv_label_set_text(ctx->lbl_tz, b);

    snprintf(b, sizeof(b), "%02u:%02u", (unsigned)app->clock.alarm_hour, (unsigned)app->clock.alarm_min);
    lv_label_set_text(ctx->lbl_alm_time, b);
    if (app->clock.alarm_ringing) {
        lv_label_set_text(ctx->lbl_alm_state, "ALARM RINGING!");
        lv_obj_set_style_text_color(ctx->lbl_alm_state, pal->danger, 0);
    } else if (app->clock.alarm_enabled) {
        lv_label_set_text(ctx->lbl_alm_state, "Alarm Armed");
        lv_obj_set_style_text_color(ctx->lbl_alm_state, pal->ok, 0);
    } else {
        lv_label_set_text(ctx->lbl_alm_state, "Alarm Off");
        lv_obj_set_style_text_color(ctx->lbl_alm_state, pal->text_muted, 0);
    }

    uint32_t ms = nexa_sw_elapsed_ms(&app->clock, now);
    uint32_t tot_s = ms / 1000U;
    snprintf(b, sizeof(b), "%02u:%02u.%u",
             (unsigned)(tot_s / 60U), (unsigned)(tot_s % 60U), (unsigned)((ms % 1000U) / 100U));
    lv_label_set_text(ctx->lbl_sw_time, b);
    lv_label_set_text(ctx->lbl_sw_btn, app->clock.sw_running ? "Pause" : "Start");

    if (app->clock.sw_lap_count == 0) {
        lv_label_set_text(ctx->lbl_sw_laps, "No laps recorded");
    } else {
        char lbuf[160] = {0};
        for (uint8_t i = 0; i < app->clock.sw_lap_count; i++) {
            uint32_t lm = app->clock.sw_laps[i];
            char line[36];
            snprintf(line, sizeof(line), "%sL%u: %02u:%02u.%u",
                     i > 0 ? "\n" : "", (unsigned)(i + 1),
                     (unsigned)((lm / 1000U) / 60U), (unsigned)((lm / 1000U) % 60U),
                     (unsigned)((lm % 1000U) / 100U));
            snprintf(lbuf + strlen(lbuf), sizeof(lbuf) - strlen(lbuf), "%s", line);
        }
        lv_label_set_text(ctx->lbl_sw_laps, lbuf);
    }
}

static void on_clock_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_CLOCK) {
        lv_timer_delete(t);
        return;
    }
    refresh_clock_ui(app);
}

static lv_obj_t *make_btn(lv_obj_t *p, int x, int y, int w, int h, const char *txt,
                          const nexa_palette_t *pal, lv_color_t bg, lv_color_t fg,
                          lv_event_cb_t cb, nexa_ui_app_t *app, intptr_t udata) {
    lv_obj_t *b = lv_button_create(p);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_user_data(b, (void *)udata);
    nexa_theme_apply_btn(b, pal, bg, fg);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, app);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
    lv_obj_center(l);
    return b;
}

void nexa_screen_clock_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    clock_ctx_t *ctx = (clock_ctx_t *)calloc(1, sizeof(clock_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;
    const bool tall = app->portrait;
    const char *tn[3] = { "Clock", "Alarm", "Stopwatch" };
    for (int i = 0; i < 3; i++) {
        ctx->tab_btns[i] = make_btn(root, 8 + i * (tall ? 103 : 156), 6, tall ? 98 : 150, 30, tn[i],
                                    pal, pal->surface_alt, pal->text, on_clk_tab, app, i);
        ctx->panes[i] = lv_obj_create(root);
        lv_obj_remove_style_all(ctx->panes[i]);
        lv_obj_set_pos(ctx->panes[i], 8, 42);
        lv_obj_set_size(ctx->panes[i], tall ? 304 : 464, tall ? 396 : 234);
        lv_obj_remove_flag(ctx->panes[i], LV_OBJ_FLAG_SCROLLABLE);
    }

    /* Tab 0: Clock */
    lv_obj_t *c0 = lv_obj_create(ctx->panes[0]);
    lv_obj_set_pos(c0, 0, 0);
    lv_obj_set_size(c0, tall ? 304 : 464, 150);
    nexa_theme_apply_card(c0, pal, true);
    lv_obj_remove_flag(c0, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_big_time = lv_label_create(c0);
    lv_obj_set_style_text_font(ctx->lbl_big_time, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(ctx->lbl_big_time, pal->text, 0);
    lv_obj_align(ctx->lbl_big_time, LV_ALIGN_TOP_MID, 0, 12);

    ctx->lbl_clk_meta = lv_label_create(c0);
    lv_obj_set_style_text_font(ctx->lbl_clk_meta, &lv_font_montserrat_12, 0);
    lv_obj_align(ctx->lbl_clk_meta, LV_ALIGN_TOP_MID, 0, 62);

    ctx->lbl_tz = lv_label_create(c0);
    lv_obj_set_style_text_font(ctx->lbl_tz, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_tz, pal->accent, 0);
    lv_obj_align(ctx->lbl_tz, LV_ALIGN_BOTTOM_MID, 0, -6);

    make_btn(ctx->panes[0], tall ? 0 : 0, tall ? 168 : 160, tall ? 148 : 68, 48, "TZ -1", pal, pal->surface_alt, pal->text, on_tz_delta, app, -1);
    make_btn(ctx->panes[0], tall ? 156 : 74, tall ? 168 : 160, tall ? 148 : 68, 48, "TZ +1", pal, pal->surface_alt, pal->text, on_tz_delta, app, 1);
    make_btn(ctx->panes[0], tall ? 0 : 148, tall ? 226 : 160, tall ? 148 : 96, 48, "+1 Hour", pal, pal->surface_alt, pal->accent, on_adj_time, app, 3600);
    make_btn(ctx->panes[0], tall ? 156 : 250, tall ? 226 : 160, tall ? 148 : 96, 48, "+1 Min", pal, pal->surface_alt, pal->accent, on_adj_time, app, 60);
    make_btn(ctx->panes[0], tall ? 0 : 352, tall ? 284 : 160, tall ? 304 : 112, 48, "NTP Sync", pal, pal->accent, lv_color_hex(0x0B1220), on_ntp_sync, app, 0);

    /* Tab 1: Alarm */
    lv_obj_t *c1 = lv_obj_create(ctx->panes[1]);
    lv_obj_set_pos(c1, 0, 0);
    lv_obj_set_size(c1, tall ? 304 : 464, tall ? 170 : 140);
    nexa_theme_apply_card(c1, pal, true);
    lv_obj_remove_flag(c1, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_alm_time = lv_label_create(c1);
    lv_obj_set_style_text_font(ctx->lbl_alm_time, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(ctx->lbl_alm_time, pal->text, 0);
    lv_obj_set_pos(ctx->lbl_alm_time, 12, 12);

    ctx->lbl_alm_state = lv_label_create(c1);
    lv_obj_set_style_text_font(ctx->lbl_alm_state, &lv_font_montserrat_14, 0);
    lv_obj_set_pos(ctx->lbl_alm_state, 12, 64);

    ctx->sw_alm = lv_switch_create(c1);
    lv_obj_align(ctx->sw_alm, LV_ALIGN_TOP_RIGHT, -10, 18);
    if (app->clock.alarm_enabled) lv_obj_add_state(ctx->sw_alm, LV_STATE_CHECKED);
    lv_obj_add_event_cb(ctx->sw_alm, on_alm_toggle, LV_EVENT_VALUE_CHANGED, app);

    make_btn(c1, tall ? 4 : 220, tall ? 104 : 74, 52, 36, "H-", pal, pal->surface_alt, pal->text, on_alm_hr, app, -1);
    make_btn(c1, tall ? 75 : 276, tall ? 104 : 74, 52, 36, "H+", pal, pal->surface_alt, pal->text, on_alm_hr, app, 1);
    make_btn(c1, tall ? 146 : 336, tall ? 104 : 74, 52, 36, "M-", pal, pal->surface_alt, pal->text, on_alm_min, app, -1);
    make_btn(c1, tall ? 217 : 392, tall ? 104 : 74, 52, 36, "M+", pal, pal->surface_alt, pal->text, on_alm_min, app, 1);

    make_btn(ctx->panes[1], tall ? 0 : 0, tall ? 180 : 152, tall ? 304 : 146, 52, "Test Beep", pal, pal->surface_alt, pal->accent, on_test_beep, app, 0);
    make_btn(ctx->panes[1], tall ? 0 : 158, tall ? 244 : 152, tall ? 304 : 148, 52, "Snooze 5m", pal, pal->accent_dim, pal->accent, on_snooze_alm, app, 0);
    make_btn(ctx->panes[1], tall ? 0 : 318, tall ? 308 : 152, tall ? 304 : 146, 52, "Stop Alarm", pal, pal->danger, lv_color_hex(0xFFFFFF), on_stop_alm, app, 0);

    /* Tab 2: Stopwatch */
    lv_obj_t *c2l = lv_obj_create(ctx->panes[2]);
    lv_obj_set_pos(c2l, tall ? 27 : 0, 0);
    lv_obj_set_size(c2l, 250, 224);
    nexa_theme_apply_card(c2l, pal, true);
    lv_obj_remove_flag(c2l, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_sw_time = lv_label_create(c2l);
    lv_obj_set_style_text_font(ctx->lbl_sw_time, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(ctx->lbl_sw_time, pal->text, 0);
    lv_obj_align(ctx->lbl_sw_time, LV_ALIGN_TOP_MID, 0, 18);

    lv_obj_t *b_sw = make_btn(c2l, 8, 100, 214, 48, "Start", pal, pal->accent, lv_color_hex(0x0B1220), on_sw_start, app, 0);
    ctx->lbl_sw_btn = lv_obj_get_child(b_sw, 0);
    make_btn(c2l, 8, 156, 102, 42, "Lap", pal, pal->accent_dim, pal->accent, on_sw_lap, app, 0);
    make_btn(c2l, 120, 156, 102, 42, "Reset", pal, pal->surface_alt, pal->text, on_sw_reset, app, 0);

    lv_obj_t *c2r = lv_obj_create(ctx->panes[2]);
    lv_obj_set_pos(c2r, tall ? 0 : 258, tall ? 232 : 0);
    lv_obj_set_size(c2r, tall ? 304 : 206, tall ? 158 : 224);
    nexa_theme_apply_card(c2r, pal, false);
    lv_obj_remove_flag(c2r, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lh = lv_label_create(c2r);
    lv_label_set_text(lh, "LAPS (MAX 4)");
    lv_obj_set_style_text_font(lh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lh, pal->accent, 0);
    lv_obj_set_pos(lh, 2, 0);

    ctx->lbl_sw_laps = lv_label_create(c2r);
    lv_obj_set_pos(ctx->lbl_sw_laps, 2, 26);
    lv_obj_set_style_text_font(ctx->lbl_sw_laps, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_sw_laps, pal->text, 0);

    refresh_clock_ui(app);
    ctx->timer = lv_timer_create(on_clock_timer, 150, app);
}
