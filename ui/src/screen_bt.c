#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    void *ctx_void;
    int idx;
} bt_row_bind_t;

typedef struct {
    nexa_ui_app_t *app;
    lv_obj_t *lbl_state;
    lv_obj_t *lbl_sub;
    lv_obj_t *btn_adv;
    lv_obj_t *lbl_adv;
    lv_obj_t *btn_radxa;
    lv_obj_t *list;

    lv_obj_t *detail_modal;
    lv_obj_t *lbl_det_title;
    lv_obj_t *lbl_det_body;

    nexa_ble_device_t devs[NEXA_BLE_MAX_DEVS];
    size_t dev_count;
    bt_row_bind_t binds[NEXA_BLE_MAX_DEVS];

    bool was_scanning;
    bool list_dirty;
    uint16_t last_dev_count;
    nexa_loading_box_t loader;
    lv_timer_t *timer;
} bt_ctx_t;

static void refresh_bt_ui(nexa_ui_app_t *app);

static bool bt_back_override(void *app_ptr) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)app_ptr;
    bt_ctx_t *ctx = (bt_ctx_t *)app->screen_ctx;
    if (ctx && ctx->detail_modal && !lv_obj_has_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);
        nexa_ui_set_back_override(app, NULL);
        return true;
    }
    return false;
}

static void on_close_detail(lv_event_t *e) {
    (void)bt_back_override(lv_event_get_user_data(e));
}

static void on_row_clicked(lv_event_t *e) {
    bt_row_bind_t *b = (bt_row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    bt_ctx_t *ctx = (bt_ctx_t *)b->ctx_void;
    if (b->idx < 0 || (size_t)b->idx >= ctx->dev_count) return;
    const nexa_ble_device_t *d = &ctx->devs[b->idx];

    lv_label_set_text(ctx->lbl_det_title, d->name[0] ? d->name : "<Unnamed BLE Device>");
    char body[224];
    snprintf(body, sizeof(body),
             "MAC: %s\nRSSI: %d dBm (%u/4 bars)\nType: %s | Connectable: %s\n\n"
             "Note: ESP32-S3 Standalone supports BLE 5.0.\n"
             "For Classic BT audio/keyboard, use Radxa -> Net -> BT.",
             d->addr, (int)d->rssi, (unsigned)nexa_ble_rssi_bars(d->rssi),
             (d->addr_type == 0) ? "Public" : "Random",
             d->connectable ? "Yes" : "Non-conn");
    lv_label_set_text(ctx->lbl_det_body, body);
    lv_obj_clear_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(ctx->detail_modal);
    nexa_ui_set_back_override(ctx->app, bt_back_override);
}

static void on_scan_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    bt_ctx_t *ctx = (bt_ctx_t *)app->screen_ctx;
    if (!ctx || !app->hal || !app->hal->ble_start_scan) return;
    if (app->hal->ble_start_scan(app->hal->ctx) == NEXA_OK) {
        ctx->was_scanning = true;
        ctx->list_dirty = true;
        nexa_ui_loading_set(&ctx->loader, true, "Scanning BLE 5.0 (5s)...");
    }
    refresh_bt_ui(app);
}

static void on_beacon_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    bt_ctx_t *ctx = (bt_ctx_t *)app->screen_ctx;
    if (!ctx || !app->hal || !app->hal->ble_get_status) return;
    nexa_ble_status_t st = {0};
    app->hal->ble_get_status(app->hal->ctx, &st);
    if (st.advertising) {
        if (app->hal->ble_stop_adv) (void)app->hal->ble_stop_adv(app->hal->ctx);
    } else {
        if (app->hal->ble_start_adv) (void)app->hal->ble_start_adv(app->hal->ctx, "NEXA-ONE-BLE");
    }
    refresh_bt_ui(app);
}

static void on_off_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    bt_ctx_t *ctx = (bt_ctx_t *)app->screen_ctx;
    if (!ctx || !app->hal || !app->hal->ble_set_off) return;
    (void)app->hal->ble_set_off(app->hal->ctx);
    ctx->dev_count = 0;
    ctx->was_scanning = false;
    ctx->list_dirty = true;
    nexa_ui_loading_set(&ctx->loader, false, NULL);
    refresh_bt_ui(app);
}

static void on_radxa_bt_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate_radxa_net_bt(app);
}

static void rebuild_dev_list(bt_ctx_t *ctx, const nexa_palette_t *pal, const nexa_ble_status_t *st) {
    if (!ctx || !ctx->list) return;
    lv_obj_clean(ctx->list);

    if (ctx->dev_count == 0) {
        lv_obj_t *l = lv_label_create(ctx->list);
        lv_obj_set_width(l, 434);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(l, pal->text_muted, 0);
        if (!st->enabled) {
            lv_label_set_text(l,
                              "ESP32-S3 Bluetooth LE is OFF at boot to save RAM.\n"
                              "Tap 'Scan BLE' to discover nearby BLE devices, or 'Beacon' to broadcast.");
        } else if (st->scanning) {
            lv_label_set_text(l, "Scanning BLE advertisements...");
        } else {
            lv_label_set_text(l, "No BLE devices cached yet. Tap 'Scan BLE'.");
        }
        return;
    }

    for (size_t i = 0; i < ctx->dev_count; i++) {
        const nexa_ble_device_t *d = &ctx->devs[i];
        ctx->binds[i].ctx_void = ctx;
        ctx->binds[i].idx = (int)i;

        lv_obj_t *row = lv_button_create(ctx->list);
        lv_obj_set_size(row, 434, 38);
        nexa_theme_apply_btn(row, pal, pal->surface_alt, pal->text);
        lv_obj_set_style_pad_hor(row, 8, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 8, 0);
        lv_obj_add_event_cb(row, on_row_clicked, LV_EVENT_CLICKED, &ctx->binds[i]);

        lv_obj_t *ico = lv_label_create(row);
        lv_label_set_text(ico, LV_SYMBOL_BLUETOOTH);
        lv_obj_set_style_text_font(ico, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(ico, d->connectable ? pal->accent : pal->text_muted, 0);

        lv_obj_t *lname = lv_label_create(row);
        char title[56];
        snprintf(title, sizeof(title), "%s (%s)",
                 d->name[0] ? d->name : "<Unnamed>", d->addr);
        lv_label_set_text(lname, title);
        lv_label_set_long_mode(lname, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(lname, 1);
        lv_obj_set_style_text_font(lname, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lname, pal->text, 0);

        lv_obj_t *lrssi = lv_label_create(row);
        char rb[24];
        snprintf(rb, sizeof(rb), "%d dBm", (int)d->rssi);
        lv_label_set_text(lrssi, rb);
        lv_obj_set_style_text_font(lrssi, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lrssi,
                                    (d->rssi >= -65) ? pal->ok : ((d->rssi >= -80) ? pal->warn : pal->text_muted), 0);
    }
}

static void refresh_bt_ui(nexa_ui_app_t *app) {
    bt_ctx_t *ctx = (bt_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    nexa_ble_status_t st = {0};
    if (app->hal && app->hal->ble_get_status) {
        app->hal->ble_get_status(app->hal->ctx, &st);
    }

    if (st.advertising) {
        nexa_ui_set_label_if_changed(ctx->lbl_state, "BLE Beacon ON");
        lv_obj_set_style_text_color(ctx->lbl_state, pal->ok, 0);
    } else if (st.scanning) {
        nexa_ui_set_label_if_changed(ctx->lbl_state, "BLE Scanning...");
        lv_obj_set_style_text_color(ctx->lbl_state, pal->accent, 0);
    } else if (st.enabled) {
        nexa_ui_set_label_if_changed(ctx->lbl_state, "BLE Ready (ESP32-S3)");
        lv_obj_set_style_text_color(ctx->lbl_state, pal->ok, 0);
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_state, "BLE OFF (ESP32-S3)");
        lv_obj_set_style_text_color(ctx->lbl_state, pal->text_muted, 0);
    }
    nexa_ui_set_label_if_changed(ctx->lbl_sub, st.status_msg[0] ? st.status_msg : "Standby");
    nexa_ui_set_label_if_changed(ctx->lbl_adv, st.advertising ? "Stop Adv" : "Beacon");
    nexa_theme_apply_btn(ctx->btn_adv, pal,
                         st.advertising ? pal->ok : pal->surface_alt,
                         st.advertising ? lv_color_hex(0x0B1220) : pal->text);

    bool rx_on = false;
    if (app->hal && app->hal->radxa_get_telemetry) {
        nexa_radxa_telemetry_t rt = {0};
        app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
        rx_on = rt.connected;
    }
    nexa_theme_apply_btn(ctx->btn_radxa, pal,
                         rx_on ? pal->accent_dim : pal->surface_alt,
                         rx_on ? pal->accent : pal->text_muted);

    if (ctx->was_scanning && !st.scanning) {
        ctx->was_scanning = false;
        nexa_ui_loading_set(&ctx->loader, false, NULL);
        ctx->list_dirty = true;
    }
    if (st.device_count != ctx->last_dev_count) {
        ctx->last_dev_count = st.device_count;
        ctx->list_dirty = true;
    }

    if (ctx->list_dirty) {
        ctx->list_dirty = false;
        if (app->hal && app->hal->ble_get_scan_results) {
            ctx->dev_count = app->hal->ble_get_scan_results(app->hal->ctx, ctx->devs, NEXA_BLE_MAX_DEVS);
        } else {
            ctx->dev_count = 0;
        }
        rebuild_dev_list(ctx, pal, &st);
    }
}

static void on_bt_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_BT) {
        lv_timer_delete(t);
        return;
    }
    bt_ctx_t *ctx = (bt_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    nexa_ui_loading_tick(&ctx->loader);
    refresh_bt_ui(app);
}

void nexa_screen_bt_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    bt_ctx_t *ctx = (bt_ctx_t *)calloc(1, sizeof(bt_ctx_t));
    ctx->app = app;
    ctx->list_dirty = true;
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Status Card (464x52) */
    lv_obj_t *hdr = lv_obj_create(root);
    lv_obj_set_pos(hdr, 8, 6);
    lv_obj_set_size(hdr, 464, 52);
    nexa_theme_apply_card(hdr, pal, true);
    lv_obj_set_style_pad_all(hdr, 8, 0);
    lv_obj_remove_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_state = lv_label_create(hdr);
    lv_obj_set_pos(ctx->lbl_state, 2, 0);
    lv_obj_set_width(ctx->lbl_state, 340);
    lv_obj_set_style_text_font(ctx->lbl_state, &lv_font_montserrat_14, 0);

    ctx->lbl_sub = lv_label_create(hdr);
    lv_obj_set_pos(ctx->lbl_sub, 2, 20);
    lv_obj_set_width(ctx->lbl_sub, 340);
    lv_label_set_long_mode(ctx->lbl_sub, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(ctx->lbl_sub, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_sub, pal->text_muted, 0);

    ctx->btn_radxa = lv_button_create(hdr);
    lv_obj_set_pos(ctx->btn_radxa, 350, 4);
    lv_obj_set_size(ctx->btn_radxa, 96, 28);
    nexa_theme_apply_btn(ctx->btn_radxa, pal, pal->surface_alt, pal->text_muted);
    lv_obj_add_event_cb(ctx->btn_radxa, on_radxa_bt_btn, LV_EVENT_CLICKED, app);
    lv_obj_t *lr = lv_label_create(ctx->btn_radxa);
    lv_label_set_text(lr, "Radxa BT");
    lv_obj_set_style_text_font(lr, &lv_font_montserrat_12, 0);
    lv_obj_center(lr);

    /* Action Row (464x34) */
    lv_obj_t *act = lv_obj_create(root);
    lv_obj_remove_style_all(act);
    lv_obj_set_pos(act, 8, 64);
    lv_obj_set_size(act, 464, 34);
    lv_obj_set_flex_flow(act, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(act, 6, 0);

    lv_obj_t *bscan = lv_button_create(act);
    lv_obj_set_height(bscan, 32);
    lv_obj_set_flex_grow(bscan, 1);
    nexa_theme_apply_btn(bscan, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(bscan, on_scan_btn, LV_EVENT_CLICKED, app);
    lv_obj_t *lsc = lv_label_create(bscan);
    lv_label_set_text(lsc, LV_SYMBOL_REFRESH " Scan BLE");
    lv_obj_set_style_text_font(lsc, &lv_font_montserrat_12, 0);
    lv_obj_center(lsc);

    ctx->btn_adv = lv_button_create(act);
    lv_obj_set_height(ctx->btn_adv, 32);
    lv_obj_set_flex_grow(ctx->btn_adv, 1);
    nexa_theme_apply_btn(ctx->btn_adv, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(ctx->btn_adv, on_beacon_btn, LV_EVENT_CLICKED, app);
    ctx->lbl_adv = lv_label_create(ctx->btn_adv);
    lv_label_set_text(ctx->lbl_adv, "Beacon");
    lv_obj_set_style_text_font(ctx->lbl_adv, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_adv);

    lv_obj_t *boff = lv_button_create(act);
    lv_obj_set_height(boff, 32);
    lv_obj_set_flex_grow(boff, 1);
    nexa_theme_apply_btn(boff, pal, lv_color_hex(0x3A1219), pal->danger);
    lv_obj_set_style_border_color(boff, pal->danger, 0);
    lv_obj_add_event_cb(boff, on_off_btn, LV_EVENT_CLICKED, app);
    lv_obj_t *lof = lv_label_create(boff);
    lv_label_set_text(lof, "BT OFF");
    lv_obj_set_style_text_font(lof, &lv_font_montserrat_12, 0);
    lv_obj_center(lof);

    /* Scrollable Device List (464x176) */
    ctx->list = lv_obj_create(root);
    lv_obj_set_pos(ctx->list, 8, 102);
    lv_obj_set_size(ctx->list, 464, 176);
    nexa_theme_apply_card(ctx->list, pal, false);
    lv_obj_set_style_pad_all(ctx->list, 6, 0);
    lv_obj_set_flex_flow(ctx->list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ctx->list, 5, 0);

    /* Device Detail Modal */
    ctx->detail_modal = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->detail_modal);
    lv_obj_set_pos(ctx->detail_modal, 0, 0);
    lv_obj_set_size(ctx->detail_modal, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_style_bg_color(ctx->detail_modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(ctx->detail_modal, LV_OPA_60, 0);
    lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(ctx->detail_modal, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *card = lv_obj_create(ctx->detail_modal);
    lv_obj_set_size(card, 400, 198);
    lv_obj_center(card);
    nexa_theme_apply_card(card, pal, true);
    lv_obj_set_style_pad_all(card, 12, 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_det_title = lv_label_create(card);
    lv_obj_set_width(ctx->lbl_det_title, 368);
    lv_label_set_long_mode(ctx->lbl_det_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(ctx->lbl_det_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ctx->lbl_det_title, pal->accent, 0);

    ctx->lbl_det_body = lv_label_create(card);
    lv_obj_set_pos(ctx->lbl_det_body, 0, 26);
    lv_obj_set_width(ctx->lbl_det_body, 368);
    lv_label_set_long_mode(ctx->lbl_det_body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_det_body, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_det_body, pal->text, 0);

    lv_obj_t *bcl = lv_button_create(card);
    lv_obj_set_size(bcl, 110, 32);
    lv_obj_align(bcl, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    nexa_theme_apply_btn(bcl, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(bcl, on_close_detail, LV_EVENT_CLICKED, app);
    lv_obj_t *lcl = lv_label_create(bcl);
    lv_label_set_text(lcl, "Close");
    lv_obj_set_style_text_font(lcl, &lv_font_montserrat_12, 0);
    lv_obj_center(lcl);
    lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);

    nexa_ui_loading_create(&ctx->loader, root, pal, 286, 146);

    refresh_bt_ui(app);
    ctx->timer = lv_timer_create(on_bt_timer, 250, app);
}
