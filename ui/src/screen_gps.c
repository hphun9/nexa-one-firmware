#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    lv_obj_t *badge;
    lv_obj_t *lbl_badge;
    lv_obj_t *lbl_sats;
    lv_obj_t *lbl_qual;
    lv_obj_t *lbl_lat;
    lv_obj_t *lbl_lon;
    lv_obj_t *lbl_alt_spd;
    lv_obj_t *lbl_utc;
    lv_obj_t *lbl_rx;
    lv_obj_t *lbl_hdop;

    lv_obj_t *btn_toggle;
    lv_obj_t *lbl_toggle;
    lv_obj_t *btn_baud[3];
    lv_obj_t *lbl_nmea;
    lv_timer_t *timer;
} gps_ctx_t;

static const uint32_t GPS_BAUDS[3] = { 38400U, 9600U, 115200U };

typedef struct {
    nexa_ui_app_t *app;
    uint32_t baud;
} gps_baud_bind_t;

static gps_baud_bind_t g_baud_binds[3];

static void refresh_gps_ui(nexa_ui_app_t *app) {
    gps_ctx_t *ctx = (gps_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    nexa_gps_status_t st = {0};
    st.baud_rate = app->settings.gps_baud;
    if (app->hal && app->hal->gps_poll) {
        (void)app->hal->gps_poll(app->hal->ctx, &st);
    }

    if (!st.uart_open) {
        nexa_ui_set_label_if_changed(ctx->lbl_badge, "UART CLOSED");
        lv_obj_set_style_border_color(ctx->badge, pal->border, 0);
        lv_obj_set_style_text_color(ctx->lbl_badge, pal->text_muted, 0);
    } else if (!st.connected) {
        nexa_ui_set_label_if_changed(ctx->lbl_badge, "DISCONNECTED (NO NMEA)");
        lv_obj_set_style_border_color(ctx->badge, pal->warn, 0);
        lv_obj_set_style_text_color(ctx->lbl_badge, pal->warn, 0);
    } else if (!st.has_fix) {
        nexa_ui_set_label_if_changed(ctx->lbl_badge, "CONNECTED - NO FIX");
        lv_obj_set_style_border_color(ctx->badge, pal->accent, 0);
        lv_obj_set_style_text_color(ctx->lbl_badge, pal->accent, 0);
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_badge, "GPS FIX ACQUIRED");
        lv_obj_set_style_border_color(ctx->badge, pal->ok, 0);
        lv_obj_set_style_text_color(ctx->lbl_badge, pal->ok, 0);
    }

    char buf[96];
    snprintf(buf, sizeof(buf), "%u", (unsigned)st.satellites);
    nexa_ui_set_label_if_changed(ctx->lbl_sats, buf);

    const char *qstr = "0 (None)";
    if (st.fix_quality == 1) qstr = "1 (GPS SPS)";
    else if (st.fix_quality == 2) qstr = "2 (DGPS)";
    else if (st.fix_quality > 2) qstr = "RTK / Float";
    nexa_ui_set_label_if_changed(ctx->lbl_qual, qstr);

    if (st.has_fix) {
        snprintf(buf, sizeof(buf), "%.6f deg", st.latitude);
        nexa_ui_set_label_if_changed(ctx->lbl_lat, buf);
        snprintf(buf, sizeof(buf), "%.6f deg", st.longitude);
        nexa_ui_set_label_if_changed(ctx->lbl_lon, buf);
        snprintf(buf, sizeof(buf), "%.1f m / %.1f kt", (double)st.altitude_m, (double)st.speed_knots);
        nexa_ui_set_label_if_changed(ctx->lbl_alt_spd, buf);
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_lat, st.connected ? "Searching sats..." : "--");
        nexa_ui_set_label_if_changed(ctx->lbl_lon, "--");
        nexa_ui_set_label_if_changed(ctx->lbl_alt_spd, "--");
    }

    nexa_ui_set_label_if_changed(ctx->lbl_utc, st.utc_time[0] ? st.utc_time : "--:--:--");

    snprintf(buf, sizeof(buf), "%u ok / %u B (%u err)",
             (unsigned)st.sentences_ok, (unsigned)st.bytes_rx, (unsigned)st.checksum_err);
    nexa_ui_set_label_if_changed(ctx->lbl_rx, buf);

    if (st.hdop > 0.0f) {
        snprintf(buf, sizeof(buf), "%.2f", (double)st.hdop);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    nexa_ui_set_label_if_changed(ctx->lbl_hdop, buf);

    nexa_ui_set_label_if_changed(ctx->lbl_toggle, st.uart_open ? "Close GPS UART" : "Open GPS UART");

    for (int i = 0; i < 3; i++) {
        bool active = (app->settings.gps_baud == GPS_BAUDS[i]);
        nexa_theme_apply_btn(ctx->btn_baud[i], pal,
                             active ? pal->accent : pal->surface_alt,
                             active ? lv_color_hex(0x0B1220) : pal->text);
    }

    if (st.last_sentence[0]) {
        nexa_ui_set_label_if_changed(ctx->lbl_nmea, st.last_sentence);
    } else if (st.uart_open) {
        nexa_ui_set_label_if_changed(ctx->lbl_nmea,
            "Listening on UART0 RX=IO44...\nUSB debug stays on USB-JTAG.");
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_nmea,
            "GPS UART closed.\nTap Open GPS UART to listen.");
    }
}

static void on_gps_toggle(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->hal) return;
    nexa_gps_status_t st = {0};
    if (app->hal->gps_poll) (void)app->hal->gps_poll(app->hal->ctx, &st);
    if (st.uart_open) {
        if (app->hal->gps_close) app->hal->gps_close(app->hal->ctx);
    } else if (app->hal->gps_open) {
        (void)app->hal->gps_open(app->hal->ctx, app->settings.gps_baud);
    }
    refresh_gps_ui(app);
}

static void on_gps_baud(lv_event_t *e) {
    gps_baud_bind_t *bind = (gps_baud_bind_t *)lv_event_get_user_data(e);
    if (!bind || !bind->app) return;
    nexa_ui_app_t *app = bind->app;
    app->settings.gps_baud = bind->baud;
    (void)nexa_settings_save(app->hal, &app->settings);
    if (app->hal && app->hal->gps_open) {
        (void)app->hal->gps_open(app->hal->ctx, bind->baud);
    }
    refresh_gps_ui(app);
}

static void on_gps_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_GPS) {
        lv_timer_delete(t);
        return;
    }
    refresh_gps_ui(app);
}

static lv_obj_t *add_gps_row(lv_obj_t *parent, int y, const char *k, const nexa_palette_t *pal) {
    lv_obj_t *lk = lv_label_create(parent);
    lv_label_set_text(lk, k);
    lv_obj_set_pos(lk, 2, y);
    lv_obj_set_style_text_font(lk, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lk, pal->text_muted, 0);

    lv_obj_t *lv = lv_label_create(parent);
    lv_label_set_text(lv, "--");
    lv_obj_set_pos(lv, 82, y);
    lv_obj_set_width(lv, 156);
    lv_label_set_long_mode(lv, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(lv, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lv, pal->text, 0);
    return lv;
}

void nexa_screen_gps_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    gps_ctx_t *ctx = (gps_ctx_t *)calloc(1, sizeof(gps_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Telemetry Card */
    lv_obj_t *left = lv_obj_create(root);
    lv_obj_set_pos(left, 8, 8);
    lv_obj_set_size(left, 258, 268);
    nexa_theme_apply_card(left, pal, false);
    lv_obj_remove_flag(left, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lh = lv_label_create(left);
    lv_label_set_text(lh, "NEO-M10N TELEMETRY");
    lv_obj_set_style_text_font(lh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lh, pal->accent, 0);
    lv_obj_set_pos(lh, 2, 0);

    ctx->badge = lv_obj_create(left);
    lv_obj_set_pos(ctx->badge, 0, 20);
    lv_obj_set_size(ctx->badge, 240, 28);
    nexa_theme_apply_card(ctx->badge, pal, false);
    lv_obj_set_style_pad_all(ctx->badge, 4, 0);
    lv_obj_remove_flag(ctx->badge, LV_OBJ_FLAG_SCROLLABLE);
    ctx->lbl_badge = lv_label_create(ctx->badge);
    lv_label_set_text(ctx->lbl_badge, "CHECKING...");
    lv_obj_set_style_text_font(ctx->lbl_badge, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_badge);

    ctx->lbl_sats    = add_gps_row(left, 56,  "Satellites", pal);
    ctx->lbl_qual    = add_gps_row(left, 80,  "Fix Qual",   pal);
    ctx->lbl_lat     = add_gps_row(left, 104, "Latitude",   pal);
    ctx->lbl_lon     = add_gps_row(left, 128, "Longitude",  pal);
    ctx->lbl_alt_spd = add_gps_row(left, 152, "Alt / Spd",  pal);
    ctx->lbl_utc     = add_gps_row(left, 176, "UTC Time",   pal);
    ctx->lbl_rx      = add_gps_row(left, 200, "NMEA RX",    pal);
    ctx->lbl_hdop    = add_gps_row(left, 224, "HDOP",       pal);

    /* Right UART Configuration & NMEA Monitor Card */
    lv_obj_t *right = lv_obj_create(root);
    lv_obj_set_pos(right, 274, 8);
    lv_obj_set_size(right, 198, 268);
    nexa_theme_apply_card(right, pal, true);
    lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *rh = lv_label_create(right);
    lv_label_set_text(rh, "UART0 (IO43/IO44)");
    lv_obj_set_style_text_font(rh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(rh, pal->accent, 0);
    lv_obj_set_pos(rh, 2, 0);

    ctx->btn_toggle = lv_button_create(right);
    lv_obj_set_pos(ctx->btn_toggle, 0, 22);
    lv_obj_set_size(ctx->btn_toggle, 180, 34);
    nexa_theme_apply_btn(ctx->btn_toggle, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(ctx->btn_toggle, on_gps_toggle, LV_EVENT_CLICKED, app);
    ctx->lbl_toggle = lv_label_create(ctx->btn_toggle);
    lv_label_set_text(ctx->lbl_toggle, "Open GPS UART");
    lv_obj_set_style_text_font(ctx->lbl_toggle, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_toggle);

    lv_obj_t *lb = lv_label_create(right);
    lv_label_set_text(lb, "Baud Rate (NVS saved):");
    lv_obj_set_pos(lb, 2, 62);
    lv_obj_set_style_text_font(lb, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lb, pal->text_muted, 0);

    const char *baud_lbls[3] = { "38400", "9600", "115200" };
    for (int i = 0; i < 3; i++) {
        ctx->btn_baud[i] = lv_button_create(right);
        lv_obj_set_pos(ctx->btn_baud[i], i * 62, 82);
        lv_obj_set_size(ctx->btn_baud[i], 56, 34);
        g_baud_binds[i] = (gps_baud_bind_t){ app, GPS_BAUDS[i] };
        lv_obj_add_event_cb(ctx->btn_baud[i], on_gps_baud, LV_EVENT_CLICKED, &g_baud_binds[i]);
        lv_obj_t *bl = lv_label_create(ctx->btn_baud[i]);
        lv_label_set_text(bl, baud_lbls[i]);
        lv_obj_set_style_text_font(bl, &lv_font_montserrat_12, 0);
        lv_obj_center(bl);
    }

    lv_obj_t *ln = lv_label_create(right);
    lv_label_set_text(ln, "Latest NMEA Frame:");
    lv_obj_set_pos(ln, 2, 124);
    lv_obj_set_style_text_font(ln, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ln, pal->text_muted, 0);

    lv_obj_t *nmea_box = lv_obj_create(right);
    lv_obj_set_pos(nmea_box, 0, 142);
    lv_obj_set_size(nmea_box, 180, 106);
    lv_obj_set_style_bg_color(nmea_box, pal->surface_alt, 0);
    lv_obj_set_style_bg_opa(nmea_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(nmea_box, pal->border, 0);
    lv_obj_set_style_border_width(nmea_box, 1, 0);
    lv_obj_set_style_radius(nmea_box, 8, 0);
    lv_obj_set_style_pad_all(nmea_box, 6, 0);
    lv_obj_remove_flag(nmea_box, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_nmea = lv_label_create(nmea_box);
    lv_label_set_text(ctx->lbl_nmea, "--");
    lv_obj_set_width(ctx->lbl_nmea, 164);
    lv_label_set_long_mode(ctx->lbl_nmea, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_nmea, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_nmea, pal->text, 0);

    refresh_gps_ui(app);
    ctx->timer = lv_timer_create(on_gps_timer, 250, app);
}
