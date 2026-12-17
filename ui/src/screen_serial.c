#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t baud;
    bool hex_mode;
    lv_obj_t *lbl_open;
    lv_obj_t *lbl_baud;
    lv_obj_t *lbl_hex;
    lv_obj_t *lbl_log;

    lv_obj_t *modal;
    lv_obj_t *ta_tx;
    lv_obj_t *kb;
    lv_timer_t *timer;
} serial_ctx_t;

static void refresh_serial_ui(nexa_ui_app_t *app);

static void close_tx_modal(nexa_ui_app_t *app, serial_ctx_t *ctx) {
    if (!ctx) return;
    lv_obj_add_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, NULL);
}

static bool serial_back_override(void *app_ptr) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)app_ptr;
    serial_ctx_t *ctx = (serial_ctx_t *)app->screen_ctx;
    if (ctx && ctx->modal && !lv_obj_has_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN)) {
        close_tx_modal(app, ctx);
        return true;
    }
    return false;
}

static void on_toggle_open(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    serial_ctx_t *ctx = (serial_ctx_t *)app->screen_ctx;
    if (!ctx || !app->hal) return;
    bool open = app->hal->uart_is_open && app->hal->uart_is_open(app->hal->ctx);
    if (open) {
        if (app->hal->uart_close) app->hal->uart_close(app->hal->ctx);
    } else if (app->hal->uart_open) {
        (void)app->hal->uart_open(app->hal->ctx, ctx->baud);
    }
    refresh_serial_ui(app);
}

static void on_cycle_baud(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    serial_ctx_t *ctx = (serial_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->baud = (ctx->baud == 115200U) ? 9600U : 115200U;
    if (app->hal->uart_is_open && app->hal->uart_is_open(app->hal->ctx) && app->hal->uart_open) {
        (void)app->hal->uart_open(app->hal->ctx, ctx->baud);
    }
    refresh_serial_ui(app);
}

static void on_toggle_hex(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    serial_ctx_t *ctx = (serial_ctx_t *)app->screen_ctx;
    if (ctx) {
        ctx->hex_mode = !ctx->hex_mode;
        refresh_serial_ui(app);
    }
}

static void on_clear_log(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal && app->hal->uart_clear_log) app->hal->uart_clear_log(app->hal->ctx);
    refresh_serial_ui(app);
}

static void on_open_tx(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    serial_ctx_t *ctx = (serial_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    lv_textarea_set_text(ctx->ta_tx, "");
    lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(ctx->kb, ctx->ta_tx);
    lv_obj_clear_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, serial_back_override);
}

static void submit_tx(nexa_ui_app_t *app) {
    serial_ctx_t *ctx = (serial_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const char *txt = lv_textarea_get_text(ctx->ta_tx);
    if (txt && txt[0] != '\0' && app->hal && app->hal->uart_send) {
        char line[160];
        snprintf(line, sizeof(line), "%s\r\n", txt);
        (void)app->hal->uart_send(app->hal->ctx, (const uint8_t *)line, strlen(line));
    }
    close_tx_modal(app, ctx);
    refresh_serial_ui(app);
}

static void on_tx_send(lv_event_t *e) { submit_tx((nexa_ui_app_t *)lv_event_get_user_data(e)); }
static void on_tx_kb(lv_event_t *e) {
    lv_event_code_t c = lv_event_get_code(e);
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (c == LV_EVENT_READY) submit_tx(app);
    else if (c == LV_EVENT_CANCEL) close_tx_modal(app, (serial_ctx_t *)app->screen_ctx);
}

static void refresh_serial_ui(nexa_ui_app_t *app) {
    serial_ctx_t *ctx = (serial_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    bool open = app->hal->uart_is_open && app->hal->uart_is_open(app->hal->ctx);
    nexa_ui_set_label_if_changed(ctx->lbl_open, open ? "Close" : "Open");

    char bb[24];
    snprintf(bb, sizeof(bb), "%lu", (unsigned long)ctx->baud);
    nexa_ui_set_label_if_changed(ctx->lbl_baud, bb);
    nexa_ui_set_label_if_changed(ctx->lbl_hex, ctx->hex_mode ? "HEX" : "ASCII");

    char raw[512] = {0};
    size_t n = 0;
    if (app->hal->uart_get_log) n = app->hal->uart_get_log(app->hal->ctx, raw, sizeof(raw) - 1);
    if (n == 0) {
        nexa_ui_set_label_if_changed(ctx->lbl_log,
                          "UART0 P2 Header: TX=GPIO43, RX=GPIO44 (3.3V).\n"
                          "Tap Open, then connect USB-TTL or Radxa UART.");
    } else if (ctx->hex_mode) {
        char hexbuf[768] = {0};
        size_t pos = 0;
        for (size_t i = 0; i < n && pos + 4 < sizeof(hexbuf); i++) {
            pos += (size_t)snprintf(hexbuf + pos, sizeof(hexbuf) - pos, "%02X ", (uint8_t)raw[i]);
        }
        nexa_ui_set_label_if_changed(ctx->lbl_log, hexbuf);
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_log, raw);
    }
}

static void on_serial_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_SERIAL) {
        lv_timer_delete(t);
        return;
    }
    serial_ctx_t *ctx = (serial_ctx_t *)app->screen_ctx;
    if (ctx && ctx->modal && !lv_obj_has_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN)) {
        return;
    }
    refresh_serial_ui(app);
}

static lv_obj_t *s_btn(lv_obj_t *p, int x, int y, int w, int h, const char *txt,
                        const nexa_palette_t *pal, lv_color_t bg, lv_color_t fg,
                        lv_event_cb_t cb, nexa_ui_app_t *app) {
    lv_obj_t *b = lv_button_create(p);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    nexa_theme_apply_btn(b, pal, bg, fg);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, app);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
    lv_obj_center(l);
    return b;
}

void nexa_screen_serial_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    serial_ctx_t *ctx = (serial_ctx_t *)calloc(1, sizeof(serial_ctx_t));
    ctx->baud = 115200U;
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    lv_obj_t *bo = s_btn(root, 8, 6, 86, 30, "Open", pal, pal->accent, lv_color_hex(0x0B1220), on_toggle_open, app);
    ctx->lbl_open = lv_obj_get_child(bo, 0);

    lv_obj_t *bb = s_btn(root, 100, 6, 86, 30, "115200", pal, pal->surface_alt, pal->accent, on_cycle_baud, app);
    ctx->lbl_baud = lv_obj_get_child(bb, 0);

    lv_obj_t *bh = s_btn(root, 192, 6, 76, 30, "ASCII", pal, pal->surface_alt, pal->text, on_toggle_hex, app);
    ctx->lbl_hex = lv_obj_get_child(bh, 0);

    s_btn(root, 274, 6, 76, 30, "Clear", pal, pal->surface_alt, pal->warn, on_clear_log, app);
    s_btn(root, 356, 6, 116, 30, "Send TX", pal, pal->accent_dim, pal->accent, on_open_tx, app);

    lv_obj_t *con = lv_obj_create(root);
    lv_obj_set_pos(con, 8, 42);
    lv_obj_set_size(con, 464, 234);
    nexa_theme_apply_card(con, pal, false);

    ctx->lbl_log = lv_label_create(con);
    lv_obj_set_width(ctx->lbl_log, 434);
    lv_label_set_long_mode(ctx->lbl_log, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_log, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_log, pal->text, 0);

    /* Compact 3.5" TX Keyboard Modal (same-row input + Send, status bar '<' handles back) */
    ctx->modal = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->modal);
    lv_obj_set_pos(ctx->modal, 0, 0);
    lv_obj_set_size(ctx->modal, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_style_bg_color(ctx->modal, pal->bg, 0);
    lv_obj_set_style_bg_opa(ctx->modal, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ctx->modal, LV_OBJ_FLAG_SCROLLABLE);

    ctx->ta_tx = lv_textarea_create(ctx->modal);
    lv_obj_set_pos(ctx->ta_tx, 8, 6);
    lv_obj_set_size(ctx->ta_tx, 372, 42);
    lv_textarea_set_one_line(ctx->ta_tx, true);
    lv_textarea_set_placeholder_text(ctx->ta_tx, "Send UART0 cmd (+CRLF)...");
    lv_obj_set_style_bg_color(ctx->ta_tx, pal->surface, 0);
    lv_obj_set_style_text_color(ctx->ta_tx, pal->text, 0);
    lv_obj_set_style_border_color(ctx->ta_tx, pal->accent, 0);

    s_btn(ctx->modal, 386, 6, 86, 42, "Send", pal, pal->accent, lv_color_hex(0x0B1220), on_tx_send, app);

    ctx->kb = lv_keyboard_create(ctx->modal);
    lv_obj_set_size(ctx->kb, NEXA_SCREEN_WIDTH, 228);
    lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(ctx->kb, on_tx_kb, LV_EVENT_READY, app);
    lv_obj_add_event_cb(ctx->kb, on_tx_kb, LV_EVENT_CANCEL, app);
    lv_obj_add_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);

    refresh_serial_ui(app);
    ctx->timer = lv_timer_create(on_serial_timer, 350, app);
}
