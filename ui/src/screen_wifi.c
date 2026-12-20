#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    WIFI_TAB_SCAN = 0,
    WIFI_TAB_ANALYZER,
    WIFI_TAB_NET_DIAG,
    WIFI_TAB_HOTSPOT
} wifi_tab_t;

typedef struct {
    wifi_tab_t tab;
    uint8_t ap_channel;
    bool ap_use_pass;

    lv_obj_t *tab_btns[4];
    lv_obj_t *btn_radio_off;

    /* Tab 1: Scan / STA */
    lv_obj_t *pane_scan;
    lv_obj_t *lbl_sta_status;
    lv_obj_t *ap_list;
    lv_obj_t *lbl_scan_hint;

    /* Tab 2: Analyzer */
    lv_obj_t *pane_analyzer;
    lv_obj_t *ch_bars[13];
    lv_obj_t *ch_cnt_lbls[13];
    lv_obj_t *lbl_best_ch;
    lv_obj_t *lbl_track_ssid;
    lv_obj_t *lbl_track_rssi;
    lv_obj_t *bar_track_rssi;
    char tracked_ssid[33];
    bool tracked_has_bssid;
    uint8_t tracked_bssid[6];

    /* Tab 3: Net Diag & Ping */
    lv_obj_t *pane_diag;
    lv_obj_t *lbl_diag_info;
    lv_obj_t *lbl_ping_res;
    lv_obj_t *lbl_port_res;

    /* Tab 4: Hotspot (SoftAP) */
    lv_obj_t *pane_ap;
    lv_obj_t *lbl_ap_state;
    lv_obj_t *lbl_ap_ssid;
    lv_obj_t *lbl_ap_ip;
    lv_obj_t *lbl_ap_clients;
    lv_obj_t *lbl_ap_macs;
    lv_obj_t *lbl_ap_chan;
    lv_obj_t *lbl_ap_sec;
    lv_obj_t *btn_ap_toggle;
    lv_obj_t *lbl_ap_toggle;

    /* AP Detail Sheet */
    lv_obj_t *detail_modal;
    lv_obj_t *lbl_det_ssid;
    lv_obj_t *lbl_det_meta;
    lv_obj_t *btn_dconn;
    lv_obj_t *lbl_dconn;
    lv_obj_t *btn_dedit;
    lv_obj_t *btn_dfgt;
    nexa_wifi_ap_record_t selected_ap;

    /* Password / Manual SSID Modal + Keyboard */
    lv_obj_t *pass_modal;
    lv_obj_t *ta_ssid;
    lv_obj_t *ta_pass;
    lv_obj_t *btn_join_ok;
    lv_obj_t *kb;
    bool manual_join;

    /* Alpha + NEXA ONE Loading Overlay */
    nexa_loading_box_t loader;

    nexa_wifi_saved_list_t saved;
    nexa_wifi_ap_record_t scan_recs[NEXA_WIFI_MAX_SCAN];
    size_t scan_count;
    bool last_scanning;
    bool last_connecting;
    int last_rendered_tab;
    int last_radio_mode;
    int last_ap_active;
    int last_sta_kind;
    lv_timer_t *timer;
} wifi_ctx_t;

typedef struct {
    nexa_ui_app_t *app;
    size_t index;
} wifi_row_bind_t;

static wifi_row_bind_t g_wifi_binds[NEXA_WIFI_MAX_SCAN];

static void refresh_wifi_view(nexa_ui_app_t *app, bool rebuild_list);

static void select_tab(nexa_ui_app_t *app, wifi_tab_t tab) {
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->tab = tab;
    refresh_wifi_view(app, tab == WIFI_TAB_SCAN);
}

static void on_tab_0(lv_event_t *e) { select_tab((nexa_ui_app_t *)lv_event_get_user_data(e), WIFI_TAB_SCAN); }
static void on_tab_1(lv_event_t *e) { select_tab((nexa_ui_app_t *)lv_event_get_user_data(e), WIFI_TAB_ANALYZER); }
static void on_tab_2(lv_event_t *e) { select_tab((nexa_ui_app_t *)lv_event_get_user_data(e), WIFI_TAB_NET_DIAG); }
static void on_tab_3(lv_event_t *e) { select_tab((nexa_ui_app_t *)lv_event_get_user_data(e), WIFI_TAB_HOTSPOT); }

static void on_radio_off(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal && app->hal->wifi_set_off) {
        (void)app->hal->wifi_set_off(app->hal->ctx);
        refresh_wifi_view(app, false);
    }
}

static void on_scan_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal && app->hal->wifi_start_scan) {
        (void)app->hal->wifi_start_scan(app->hal->ctx);
        refresh_wifi_view(app, true);
    }
}

static void on_passive_scan_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal) {
        if (app->hal->wifi_start_passive_scan) {
            (void)app->hal->wifi_start_passive_scan(app->hal->ctx);
        } else if (app->hal->wifi_start_scan) {
            (void)app->hal->wifi_start_scan(app->hal->ctx);
        }
        refresh_wifi_view(app, true);
    }
}

static void on_disc_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal && app->hal->wifi_disconnect_sta) {
        (void)app->hal->wifi_disconnect_sta(app->hal->ctx);
        refresh_wifi_view(app, false);
    }
}

static void close_pass_modal(nexa_ui_app_t *app, wifi_ctx_t *ctx) {
    if (!ctx) return;
    lv_textarea_set_text(ctx->ta_ssid, "");
    lv_textarea_set_text(ctx->ta_pass, "");
    lv_obj_add_flag(ctx->pass_modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, NULL);
}

static bool wifi_on_back_override(void *app_ptr) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)app_ptr;
    if (!app || !app->screen_ctx) return false;
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (ctx->pass_modal && !lv_obj_has_flag(ctx->pass_modal, LV_OBJ_FLAG_HIDDEN)) {
        close_pass_modal(app, ctx);
        return true;
    }
    if (ctx->detail_modal && !lv_obj_has_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);
        nexa_ui_set_back_override(app, NULL);
        return true;
    }
    return false;
}

static void open_join_modal(nexa_ui_app_t *app, bool manual,
                            const char *prefill_ssid, const char *prefill_pass) {
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->manual_join = manual;
    lv_textarea_set_text(ctx->ta_pass, prefill_pass ? prefill_pass : "");
    if (manual) {
        lv_textarea_set_text(ctx->ta_ssid, prefill_ssid ? prefill_ssid : "");
        lv_textarea_set_placeholder_text(ctx->ta_pass, "Password (empty if Open)...");
        lv_obj_clear_flag(ctx->ta_ssid, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(ctx->ta_ssid, 8, 4);
        lv_obj_set_size(ctx->ta_ssid, app->portrait ? 210 : 372, 36);
        lv_obj_set_pos(ctx->ta_pass, 8, 44);
        lv_obj_set_size(ctx->ta_pass, app->portrait ? 210 : 372, 36);
        lv_obj_set_pos(ctx->btn_join_ok, app->portrait ? 226 : 386, 4);
        lv_obj_set_size(ctx->btn_join_ok, 86, 76);
        lv_obj_set_size(ctx->kb, lv_pct(100), app->portrait ? 294 : 196);
        lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_keyboard_set_textarea(ctx->kb, ctx->ta_ssid);
    } else {
        char ph[64];
        snprintf(ph, sizeof(ph), "Password for %.32s...", prefill_ssid ? prefill_ssid : "Wi-Fi");
        lv_textarea_set_placeholder_text(ctx->ta_pass, ph);
        lv_obj_add_flag(ctx->ta_ssid, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(ctx->ta_pass, 8, 6);
        lv_obj_set_size(ctx->ta_pass, app->portrait ? 210 : 372, 42);
        lv_obj_set_pos(ctx->btn_join_ok, app->portrait ? 226 : 386, 6);
        lv_obj_set_size(ctx->btn_join_ok, 86, 42);
        lv_obj_set_size(ctx->kb, lv_pct(100), app->portrait ? 300 : 228);
        lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_keyboard_set_textarea(ctx->kb, ctx->ta_pass);
    }
    lv_obj_clear_flag(ctx->pass_modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, wifi_on_back_override);
}

static void on_manual_join_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) open_join_modal(app, true, "", "");
}

static void on_ta_focused(lv_event_t *e) {
    wifi_ctx_t *ctx = (wifi_ctx_t *)lv_event_get_user_data(e);
    lv_obj_t *ta = (lv_obj_t *)lv_event_get_target(e);
    if (ctx && ta && ctx->kb) {
        lv_keyboard_set_textarea(ctx->kb, ta);
    }
}

static void connect_sta_and_save(nexa_ui_app_t *app, const char *ssid, const char *pw) {
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx || !ssid || ssid[0] == '\0') return;
    const char *pass = pw ? pw : "";
    nexa_wifi_saved_upsert(app->hal, &ctx->saved, ssid, pass);
    if (app->hal && app->hal->wifi_connect_sta) {
        (void)app->hal->wifi_connect_sta(app->hal->ctx, ssid, pass);
    }
}

static void submit_pass_connect(nexa_ui_app_t *app) {
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const char *ssid = ctx->manual_join ? lv_textarea_get_text(ctx->ta_ssid)
                                        : ctx->selected_ap.ssid;
    const char *pw = lv_textarea_get_text(ctx->ta_pass);
    if (ssid && ssid[0] != '\0') {
        connect_sta_and_save(app, ssid, pw);
    }
    close_pass_modal(app, ctx);
    refresh_wifi_view(app, true);
}

static void on_pass_connect(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) submit_pass_connect(app);
}

static void on_kb_event(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->screen_ctx) return;
    if (code == LV_EVENT_READY) {
        submit_pass_connect(app);
    } else if (code == LV_EVENT_CANCEL) {
        close_pass_modal(app, (wifi_ctx_t *)app->screen_ctx);
    }
}

static void on_saved_row_clicked(lv_event_t *e) {
    wifi_row_bind_t *b = (wifi_row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->app || !b->app->screen_ctx) return;
    nexa_ui_app_t *app = b->app;
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (b->index >= ctx->saved.count) return;
    connect_sta_and_save(app, ctx->saved.entries[b->index].ssid, ctx->saved.entries[b->index].pass);
    refresh_wifi_view(app, false);
}

static void on_saved_forget_clicked(lv_event_t *e) {
    wifi_row_bind_t *b = (wifi_row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->app || !b->app->screen_ctx) return;
    nexa_ui_app_t *app = b->app;
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (b->index >= ctx->saved.count) return;
    char target[33];
    snprintf(target, sizeof(target), "%s", ctx->saved.entries[b->index].ssid);
    nexa_wifi_saved_remove(app->hal, &ctx->saved, target);
    refresh_wifi_view(app, true);
}

static void on_ap_row_clicked(lv_event_t *e) {
    wifi_row_bind_t *b = (wifi_row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->app || !b->app->screen_ctx) return;
    nexa_ui_app_t *app = b->app;
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (b->index >= ctx->scan_count) return;

    ctx->selected_ap = ctx->scan_recs[b->index];
    char sbuf[40];
    if (ctx->selected_ap.ssid[0] != '\0') {
        snprintf(sbuf, sizeof(sbuf), "%s", ctx->selected_ap.ssid);
    } else {
        snprintf(sbuf, sizeof(sbuf), "<Hidden CH%u>", (unsigned)ctx->selected_ap.channel);
    }
    lv_label_set_text(ctx->lbl_det_ssid, sbuf);
    bool is_saved = (!ctx->selected_ap.hidden &&
                     nexa_wifi_saved_find(&ctx->saved, ctx->selected_ap.ssid, NULL, 0));
    char mbuf[144];
    snprintf(mbuf, sizeof(mbuf),
             "BSSID: %02X:%02X:%02X:%02X:%02X:%02X%s\n"
             "Channel: %u   Auth: %s\n"
             "Signal: %d dBm (%u/4 bars)",
             ctx->selected_ap.bssid[0], ctx->selected_ap.bssid[1], ctx->selected_ap.bssid[2],
             ctx->selected_ap.bssid[3], ctx->selected_ap.bssid[4], ctx->selected_ap.bssid[5],
             is_saved ? "  [SAVED]" : "",
             (unsigned)ctx->selected_ap.channel,
             ctx->selected_ap.auth_str[0] ? ctx->selected_ap.auth_str : (ctx->selected_ap.secured ? "WPA" : "OPEN"),
             (int)ctx->selected_ap.rssi,
             (unsigned)nexa_wifi_rssi_bars(ctx->selected_ap.rssi));
    lv_label_set_text(ctx->lbl_det_meta, mbuf);
    lv_label_set_text(ctx->lbl_dconn, is_saved ? "Connect (Saved)" : "Connect");
    if (is_saved) {
        lv_obj_clear_flag(ctx->btn_dedit, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(ctx->btn_dfgt, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(ctx->btn_dedit, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(ctx->btn_dfgt, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_clear_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, wifi_on_back_override);
}

static void on_detail_close(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (ctx) {
        lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);
        nexa_ui_set_back_override(app, NULL);
    }
}

static void on_detail_connect(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);
    if (ctx->selected_ap.hidden) {
        open_join_modal(app, true, "", "");
        return;
    }
    char saved_pw[65] = {0};
    if (nexa_wifi_saved_find(&ctx->saved, ctx->selected_ap.ssid, saved_pw, sizeof(saved_pw))) {
        nexa_ui_set_back_override(app, NULL);
        connect_sta_and_save(app, ctx->selected_ap.ssid, saved_pw);
        refresh_wifi_view(app, true);
    } else if (!ctx->selected_ap.secured) {
        nexa_ui_set_back_override(app, NULL);
        connect_sta_and_save(app, ctx->selected_ap.ssid, "");
        refresh_wifi_view(app, true);
    } else {
        open_join_modal(app, false, ctx->selected_ap.ssid, "");
    }
}

static void on_detail_edit_pass(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    char saved_pw[65] = {0};
    (void)nexa_wifi_saved_find(&ctx->saved, ctx->selected_ap.ssid, saved_pw, sizeof(saved_pw));
    lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);
    open_join_modal(app, false, ctx->selected_ap.ssid, saved_pw);
}

static void on_detail_forget(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    nexa_wifi_saved_remove(app->hal, &ctx->saved, ctx->selected_ap.ssid);
    lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, NULL);
    refresh_wifi_view(app, true);
}

static void on_detail_track(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    snprintf(ctx->tracked_ssid, sizeof(ctx->tracked_ssid), "%s", ctx->selected_ap.ssid);
    memcpy(ctx->tracked_bssid, ctx->selected_ap.bssid, 6);
    ctx->tracked_has_bssid = true;
    lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, NULL);
    select_tab(app, WIFI_TAB_ANALYZER);
}

static void on_ping_gw(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal && app->hal->wifi_start_ping) {
        (void)app->hal->wifi_start_ping(app->hal->ctx, "gateway");
        refresh_wifi_view(app, false);
    }
}

static void on_ping_dns(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal && app->hal->wifi_start_ping) {
        (void)app->hal->wifi_start_ping(app->hal->ctx, "1.1.1.1");
        refresh_wifi_view(app, false);
    }
}

static void on_port_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    uint16_t port = (uint16_t)(uintptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    if (app && app->hal && app->hal->net_port_check_start) {
        nexa_wifi_status_t wst = {0};
        if (app->hal->wifi_get_status) app->hal->wifi_get_status(app->hal->ctx, &wst);
        const char *host = (port == 443) ? "1.1.1.1" : (wst.sta_gw[0] ? wst.sta_gw : "192.168.1.1");
        (void)app->hal->net_port_check_start(app->hal->ctx, host, port);
        refresh_wifi_view(app, false);
    }
}

static void on_ap_cycle_chan(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    if (ctx->ap_channel == 1) ctx->ap_channel = 6;
    else if (ctx->ap_channel == 6) ctx->ap_channel = 11;
    else ctx->ap_channel = 1;
    refresh_wifi_view(app, false);
}

static void on_ap_toggle_sec(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->ap_use_pass = !ctx->ap_use_pass;
    refresh_wifi_view(app, false);
}

static void on_ap_toggle_start(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!app || !ctx || !app->hal) return;

    nexa_wifi_status_t wst = {0};
    if (app->hal->wifi_get_status) app->hal->wifi_get_status(app->hal->ctx, &wst);

    if (wst.ap_active) {
        if (app->hal->wifi_set_off) (void)app->hal->wifi_set_off(app->hal->ctx);
    } else if (app->hal->wifi_start_ap) {
        const char *ssid = wst.ap_ssid[0] ? wst.ap_ssid : "NEXA-ONE";
        const char *pass = ctx->ap_use_pass ? "nexa1234" : "";
        (void)app->hal->wifi_start_ap(app->hal->ctx, ssid, pass, ctx->ap_channel);
    }
    refresh_wifi_view(app, false);
}

static void rebuild_ap_list(nexa_ui_app_t *app, wifi_ctx_t *ctx, const nexa_palette_t *pal, bool scanning) {
    lv_obj_clean(ctx->ap_list);

    if (app->hal && app->hal->wifi_get_scan_results) {
        ctx->scan_count = app->hal->wifi_get_scan_results(
            app->hal->ctx, ctx->scan_recs, NEXA_WIFI_MAX_SCAN);
    } else {
        ctx->scan_count = 0;
    }

    if (ctx->scan_count == 0) {
        if (!scanning && ctx->saved.count > 0) {
            lv_obj_t *hdr = lv_label_create(ctx->ap_list);
            lv_label_set_text(hdr, "SAVED NETWORKS (TAP TO RECONNECT)");
            lv_obj_set_style_text_font(hdr, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(hdr, pal->accent, 0);

            for (size_t i = 0; i < ctx->saved.count && i < NEXA_WIFI_MAX_SAVED; i++) {
                g_wifi_binds[i].app = app;
                g_wifi_binds[i].index = i;

                lv_obj_t *wrap = lv_obj_create(ctx->ap_list);
                lv_obj_remove_style_all(wrap);
                lv_obj_set_width(wrap, lv_pct(100));
                lv_obj_set_height(wrap, 36);
                lv_obj_set_flex_flow(wrap, LV_FLEX_FLOW_ROW);
                lv_obj_set_flex_align(wrap, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
                lv_obj_set_style_pad_column(wrap, 6, 0);
                lv_obj_remove_flag(wrap, LV_OBJ_FLAG_SCROLLABLE);

                lv_obj_t *row = lv_button_create(wrap);
                lv_obj_set_height(row, 36);
                lv_obj_set_flex_grow(row, 1);
                nexa_theme_apply_btn(row, pal, pal->surface_alt, pal->text);
                lv_obj_set_style_pad_hor(row, 8, 0);
                lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
                lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
                lv_obj_set_style_pad_column(row, 6, 0);
                lv_obj_add_event_cb(row, on_saved_row_clicked, LV_EVENT_CLICKED, &g_wifi_binds[i]);

                lv_obj_t *ico = lv_label_create(row);
                lv_label_set_text(ico, LV_SYMBOL_OK);
                lv_obj_set_style_text_font(ico, &lv_font_montserrat_12, 0);
                lv_obj_set_style_text_color(ico, pal->ok, 0);

                lv_obj_t *name = lv_label_create(row);
                lv_label_set_text(name, ctx->saved.entries[i].ssid);
                lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
                lv_obj_set_flex_grow(name, 1);
                lv_obj_set_style_text_font(name, &lv_font_montserrat_14, 0);

                lv_obj_t *tag = lv_label_create(row);
                lv_label_set_text(tag, "SAVED");
                lv_obj_set_style_text_font(tag, &lv_font_montserrat_12, 0);
                lv_obj_set_style_text_color(tag, pal->ok, 0);

                lv_obj_t *fgt = lv_button_create(wrap);
                lv_obj_set_size(fgt, 36, 36);
                nexa_theme_apply_btn(fgt, pal, lv_color_hex(0x3A1219), pal->danger);
                lv_obj_set_style_border_color(fgt, pal->danger, 0);
                lv_obj_add_event_cb(fgt, on_saved_forget_clicked, LV_EVENT_CLICKED, &g_wifi_binds[i]);
                lv_obj_t *lf = lv_label_create(fgt);
                lv_label_set_text(lf, LV_SYMBOL_TRASH);
                lv_obj_set_style_text_font(lf, &lv_font_montserrat_12, 0);
                lv_obj_center(lf);
            }
            return;
        }
        lv_obj_t *lbl = lv_label_create(ctx->ap_list);
        lv_label_set_text(lbl, scanning
            ? "Scanning 2.4 GHz channels 1-13..."
            : "Tap Scan to discover 2.4 GHz networks.\nPhone hotspot not listed? Enable 2.4 GHz / Max Compatibility on phone, or use + Join.");
        lv_obj_set_width(lbl, lv_pct(98));
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lbl, pal->text_muted, 0);
        return;
    }

    for (size_t i = 0; i < ctx->scan_count; i++) {
        const nexa_wifi_ap_record_t *rec = &ctx->scan_recs[i];
        lv_obj_t *row = lv_button_create(ctx->ap_list);
        lv_obj_set_width(row, lv_pct(100));
        lv_obj_set_height(row, 34);
        nexa_theme_apply_btn(row, pal, pal->surface_alt, pal->text);
        lv_obj_set_style_pad_hor(row, 8, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 6, 0);

        g_wifi_binds[i].app = app;
        g_wifi_binds[i].index = i;
        lv_obj_add_event_cb(row, on_ap_row_clicked, LV_EVENT_CLICKED, &g_wifi_binds[i]);

        char sbuf[40];
        if (rec->ssid[0] != '\0') {
            snprintf(sbuf, sizeof(sbuf), "%s", rec->ssid);
        } else {
            snprintf(sbuf, sizeof(sbuf), "<Hidden CH%u>", (unsigned)rec->channel);
        }
        lv_obj_t *name = lv_label_create(row);
        lv_label_set_text(name, sbuf);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(name, 1);
        lv_obj_set_style_text_font(name, &lv_font_montserrat_14, 0);
        if (rec->hidden || rec->ssid[0] == '\0') {
            lv_obj_set_style_text_color(name, pal->text_muted, 0);
        }

        if (!rec->hidden && nexa_wifi_saved_find(&ctx->saved, rec->ssid, NULL, 0)) {
            lv_obj_t *sv = lv_label_create(row);
            lv_label_set_text(sv, "SAVED");
            lv_obj_set_style_text_font(sv, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(sv, pal->ok, 0);
        }

        const char *auth = rec->auth_str[0] ? rec->auth_str : (rec->secured ? "WPA" : "OPEN");
        lv_obj_t *sec = lv_label_create(row);
        lv_label_set_text(sec, auth);
        lv_obj_set_style_text_font(sec, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(sec, rec->secured ? pal->warn : pal->ok, 0);

        char rbuf[24];
        snprintf(rbuf, sizeof(rbuf), "CH%u %ddB", (unsigned)rec->channel, (int)rec->rssi);
        lv_obj_t *sig = lv_label_create(row);
        lv_label_set_text(sig, rbuf);
        lv_obj_set_style_text_font(sig, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(sig, pal->text_muted, 0);
    }
}

static void refresh_analyzer(nexa_ui_app_t *app, wifi_ctx_t *ctx, const nexa_palette_t *pal, const nexa_wifi_status_t *wst) {
    if (app->hal && app->hal->wifi_get_scan_results) {
        ctx->scan_count = app->hal->wifi_get_scan_results(
            app->hal->ctx, ctx->scan_recs, NEXA_WIFI_MAX_SCAN);
    }
    nexa_wifi_channel_stats_t chs;
    nexa_wifi_analyze_channels(ctx->scan_recs, ctx->scan_count, &chs);

    char bbuf[48];
    snprintf(bbuf, sizeof(bbuf), "Best AP CH: %u (%u APs total)",
             (unsigned)chs.best_channel, (unsigned)ctx->scan_count);
    nexa_ui_set_label_if_changed(ctx->lbl_best_ch, bbuf);

    for (int ch = 1; ch <= 13; ch++) {
        int val = 0;
        if (chs.count[ch] > 0) {
            val = (int)chs.peak_rssi[ch] + 100;
            if (val < 18) val = 18;
            if (val > 100) val = 100;
        }
        if (lv_bar_get_value(ctx->ch_bars[ch - 1]) != val) {
            lv_bar_set_value(ctx->ch_bars[ch - 1], val, LV_ANIM_OFF);
            lv_color_t col = (chs.count[ch] == 0) ? pal->surface_alt :
                             (chs.count[ch] >= 3) ? pal->warn : pal->accent;
            lv_obj_set_style_bg_color(ctx->ch_bars[ch - 1], col, LV_PART_INDICATOR);
        }

        char cbuf[8];
        if (chs.count[ch] > 0) snprintf(cbuf, sizeof(cbuf), "%u", (unsigned)chs.count[ch]);
        else snprintf(cbuf, sizeof(cbuf), "-");
        nexa_ui_set_label_if_changed(ctx->ch_cnt_lbls[ch - 1], cbuf);
    }

    /* Tracked AP or connected AP meter */
    const char *t_name = ctx->tracked_ssid[0] ? ctx->tracked_ssid :
                         (wst->sta_connected ? wst->sta_ssid : "Tap AP -> Track RSSI");
    int8_t t_rssi = -100;
    bool found = false;
    if (ctx->tracked_ssid[0] || ctx->tracked_has_bssid) {
        for (size_t i = 0; i < ctx->scan_count; i++) {
            if ((ctx->tracked_has_bssid && memcmp(ctx->scan_recs[i].bssid, ctx->tracked_bssid, 6) == 0) ||
                (!ctx->tracked_has_bssid && strcmp(ctx->scan_recs[i].ssid, ctx->tracked_ssid) == 0)) {
                t_rssi = ctx->scan_recs[i].rssi;
                found = true;
                break;
            }
        }
    } else if (wst->sta_connected) {
        t_rssi = wst->sta_rssi;
        found = true;
    }
    nexa_ui_set_label_if_changed(ctx->lbl_track_ssid, t_name);
    if (found) {
        char rbuf[32];
        snprintf(rbuf, sizeof(rbuf), "%d dBm (%u/4)", (int)t_rssi, (unsigned)nexa_wifi_rssi_bars(t_rssi));
        nexa_ui_set_label_if_changed(ctx->lbl_track_rssi, rbuf);
        int pct = (int)t_rssi + 100;
        if (pct < 5) pct = 5;
        if (pct > 100) pct = 100;
        if (lv_bar_get_value(ctx->bar_track_rssi) != pct) {
            lv_bar_set_value(ctx->bar_track_rssi, pct, LV_ANIM_OFF);
        }
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_track_rssi, "-- dBm");
        if (lv_bar_get_value(ctx->bar_track_rssi) != 0) {
            lv_bar_set_value(ctx->bar_track_rssi, 0, LV_ANIM_OFF);
        }
    }
}

static void refresh_diag(nexa_ui_app_t *app, wifi_ctx_t *ctx, const nexa_wifi_status_t *wst) {
    char dbuf[220];
    snprintf(dbuf, sizeof(dbuf),
             "Mode: %s    MAC: %s\n"
             "SSID: %s (CH %u, %d dBm)\n"
             "IP: %s    Mask: %s\n"
             "Gateway: %s    DNS: %s",
             wst->sta_connected ? "STA Connected" : wst->ap_active ? "SoftAP" : "Idle/Off",
             wst->mac_str[0] ? wst->mac_str : "--",
             wst->sta_connected ? wst->sta_ssid : "--",
             (unsigned)wst->sta_channel, (int)wst->sta_rssi,
             wst->sta_ip[0] ? wst->sta_ip : "--",
             wst->sta_mask[0] ? wst->sta_mask : "--",
             wst->sta_gw[0] ? wst->sta_gw : "--",
             wst->sta_dns[0] ? wst->sta_dns : "--");
    nexa_ui_set_label_if_changed(ctx->lbl_diag_info, dbuf);

    nexa_wifi_ping_result_t pr = {0};
    if (app->hal && app->hal->wifi_get_ping_result) {
        app->hal->wifi_get_ping_result(app->hal->ctx, &pr);
    }
    if (pr.running) {
        char pbuf[64];
        snprintf(pbuf, sizeof(pbuf), "Pinging %s (%u/4)...", pr.target, (unsigned)pr.tx);
        nexa_ui_set_label_if_changed(ctx->lbl_ping_res, pbuf);
    } else if (pr.done) {
        char pbuf[96];
        snprintf(pbuf, sizeof(pbuf), "%s: TX=%u RX=%u  avg=%ums (min=%u max=%u)",
                 pr.target, (unsigned)pr.tx, (unsigned)pr.rx,
                 (unsigned)pr.avg_ms, (unsigned)pr.min_ms, (unsigned)pr.max_ms);
        nexa_ui_set_label_if_changed(ctx->lbl_ping_res, pbuf);
    } else if (pr.status_msg[0] != '\0') {
        nexa_ui_set_label_if_changed(ctx->lbl_ping_res, pr.status_msg);
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_ping_res, "Connect STA Wi-Fi, then Ping Gateway or 1.1.1.1");
    }

    if (ctx->lbl_port_res) {
        if (app->hal && app->hal->net_port_check_get) {
            char pmsg[96] = {0};
            bool running = false;
            app->hal->net_port_check_get(app->hal->ctx, pmsg, sizeof(pmsg), &running);
            nexa_ui_set_label_if_changed(ctx->lbl_port_res, pmsg[0] ? pmsg : "TCP Port Check: tap 80/443/1883/8123");
        } else {
            nexa_ui_set_label_if_changed(ctx->lbl_port_res, "TCP Port Check ready");
        }
    }
}

static void refresh_wifi_view(nexa_ui_app_t *app, bool rebuild_list) {
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    nexa_wifi_status_t wst = {0};
    if (app->hal && app->hal->wifi_get_status) {
        app->hal->wifi_get_status(app->hal->ctx, &wst);
    }
    nexa_wifi_ping_result_t ping = {0};
    if (app->hal && app->hal->wifi_get_ping_result) {
        app->hal->wifi_get_ping_result(app->hal->ctx, &ping);
    }

    if (ctx->last_rendered_tab != (int)ctx->tab) {
        ctx->last_rendered_tab = (int)ctx->tab;
        for (int i = 0; i < 4; i++) {
            bool active = ((int)ctx->tab == i);
            nexa_theme_apply_btn(ctx->tab_btns[i], pal,
                                 active ? pal->accent_dim : pal->surface_alt,
                                 active ? pal->accent : pal->text_muted);
        }
        if (ctx->tab == WIFI_TAB_SCAN)     lv_obj_clear_flag(ctx->pane_scan, LV_OBJ_FLAG_HIDDEN);
        else                               lv_obj_add_flag(ctx->pane_scan, LV_OBJ_FLAG_HIDDEN);
        if (ctx->tab == WIFI_TAB_ANALYZER) lv_obj_clear_flag(ctx->pane_analyzer, LV_OBJ_FLAG_HIDDEN);
        else                               lv_obj_add_flag(ctx->pane_analyzer, LV_OBJ_FLAG_HIDDEN);
        if (ctx->tab == WIFI_TAB_NET_DIAG) lv_obj_clear_flag(ctx->pane_diag, LV_OBJ_FLAG_HIDDEN);
        else                               lv_obj_add_flag(ctx->pane_diag, LV_OBJ_FLAG_HIDDEN);
        if (ctx->tab == WIFI_TAB_HOTSPOT)  lv_obj_clear_flag(ctx->pane_ap, LV_OBJ_FLAG_HIDDEN);
        else                               lv_obj_add_flag(ctx->pane_ap, LV_OBJ_FLAG_HIDDEN);
    }

    int rmode = (wst.mode == NEXA_WIFI_OFF) ? 0 : 1;
    if (ctx->last_radio_mode != rmode) {
        ctx->last_radio_mode = rmode;
        nexa_theme_apply_btn(ctx->btn_radio_off, pal,
                             rmode == 0 ? pal->surface_alt : pal->danger,
                             rmode == 0 ? pal->text_muted : lv_color_hex(0xFFFFFF));
    }

    /* STA status text */
    char sbuf[96];
    int sta_kind = 0;
    if (wst.sta_connected) {
        sta_kind = 1;
        snprintf(sbuf, sizeof(sbuf), "Connected: %.20s (%s)", wst.sta_ssid, wst.sta_ip);
    } else if (wst.connecting) {
        sta_kind = 2;
        snprintf(sbuf, sizeof(sbuf), "Connecting to %.24s...", wst.sta_ssid);
    } else if (wst.scanning) {
        sta_kind = 2;
        snprintf(sbuf, sizeof(sbuf), "Scanning CH 1-13...");
    } else if (wst.last_error[0] != '\0') {
        sta_kind = 3;
        snprintf(sbuf, sizeof(sbuf), "%.56s", wst.last_error);
    } else if (wst.ap_active) {
        sta_kind = 2;
        snprintf(sbuf, sizeof(sbuf), "Hotspot active (%s)", wst.ap_ssid);
    } else if (wst.mode == NEXA_WIFI_STA) {
        sta_kind = 0;
        snprintf(sbuf, sizeof(sbuf), "STA Ready - Tap network");
    } else {
        sta_kind = 0;
        snprintf(sbuf, sizeof(sbuf), "Wi-Fi Radio OFF");
    }
    if (ctx->last_sta_kind != sta_kind) {
        ctx->last_sta_kind = sta_kind;
        lv_color_t scol = (sta_kind == 1) ? pal->ok :
                          (sta_kind == 2) ? pal->accent :
                          (sta_kind == 3) ? pal->warn : pal->text_muted;
        lv_obj_set_style_text_color(ctx->lbl_sta_status, scol, 0);
    }
    nexa_ui_set_label_if_changed(ctx->lbl_sta_status, sbuf);

    if (rebuild_list || (ctx->last_scanning && !wst.scanning) || (ctx->last_connecting && !wst.connecting)) {
        rebuild_ap_list(app, ctx, pal, wst.scanning);
    }
    ctx->last_scanning = wst.scanning;
    ctx->last_connecting = wst.connecting;

    if (ctx->tab == WIFI_TAB_ANALYZER) refresh_analyzer(app, ctx, pal, &wst);
    if (ctx->tab == WIFI_TAB_NET_DIAG) refresh_diag(app, ctx, &wst);

    /* Hotspot pane */
    int ap_act = wst.ap_active ? 1 : 0;
    if (ctx->last_ap_active != ap_act) {
        ctx->last_ap_active = ap_act;
        if (wst.ap_active) {
            nexa_ui_set_label_if_changed(ctx->lbl_ap_state, "BROADCASTING 2.4 GHz");
            lv_obj_set_style_text_color(ctx->lbl_ap_state, pal->ok, 0);
            nexa_ui_set_label_if_changed(ctx->lbl_ap_toggle, "STOP HOTSPOT");
            nexa_theme_apply_btn(ctx->btn_ap_toggle, pal, pal->danger, lv_color_hex(0xFFFFFF));
        } else {
            nexa_ui_set_label_if_changed(ctx->lbl_ap_state, "HOTSPOT STOPPED");
            lv_obj_set_style_text_color(ctx->lbl_ap_state, pal->text_muted, 0);
            nexa_ui_set_label_if_changed(ctx->lbl_ap_toggle, "START HOTSPOT");
            nexa_theme_apply_btn(ctx->btn_ap_toggle, pal, pal->accent, lv_color_hex(0x0B1220));
        }
    }

    char abuf[64];
    snprintf(abuf, sizeof(abuf), "SSID: %s", wst.ap_ssid[0] ? wst.ap_ssid : "NEXA-ONE");
    nexa_ui_set_label_if_changed(ctx->lbl_ap_ssid, abuf);
    snprintf(abuf, sizeof(abuf), "Portal: http://%s/", wst.ap_ip[0] ? wst.ap_ip : "192.168.4.1");
    nexa_ui_set_label_if_changed(ctx->lbl_ap_ip, abuf);
    snprintf(abuf, sizeof(abuf), "Clients: %u / 4", (unsigned)wst.ap_clients);
    nexa_ui_set_label_if_changed(ctx->lbl_ap_clients, abuf);

    if (wst.ap_clients > 0) {
        char mbuf[96] = {0};
        for (uint8_t i = 0; i < wst.ap_clients && i < 4; i++) {
            if (i > 0) strncat(mbuf, "\n", sizeof(mbuf) - strlen(mbuf) - 1);
            strncat(mbuf, wst.ap_client_macs[i], sizeof(mbuf) - strlen(mbuf) - 1);
        }
        nexa_ui_set_label_if_changed(ctx->lbl_ap_macs, mbuf);
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_ap_macs, "No clients connected");
    }

    snprintf(abuf, sizeof(abuf), "Channel: %u", (unsigned)ctx->ap_channel);
    nexa_ui_set_label_if_changed(ctx->lbl_ap_chan, abuf);
    nexa_ui_set_label_if_changed(ctx->lbl_ap_sec, ctx->ap_use_pass ? "WPA2: nexa1234" : "Open (No Pass)");

    /* Alpha + NEXA ONE loading overlay for scan / connect / ping */
    if (wst.scanning) {
        if (!ctx->loader.active) nexa_ui_loading_set(&ctx->loader, true, "Scanning 2.4 GHz CH 1-13...");
    } else if (wst.connecting) {
        char cmsg[64];
        snprintf(cmsg, sizeof(cmsg), "Connecting to %.24s...", wst.sta_ssid);
        if (!ctx->loader.active) nexa_ui_loading_set(&ctx->loader, true, cmsg);
        else nexa_ui_set_label_if_changed(ctx->loader.lbl_msg, cmsg);
    } else if (ping.running) {
        char pmsg[64];
        snprintf(pmsg, sizeof(pmsg), "Pinging %.24s...", ping.target);
        if (!ctx->loader.active) nexa_ui_loading_set(&ctx->loader, true, pmsg);
        else nexa_ui_set_label_if_changed(ctx->loader.lbl_msg, pmsg);
    } else if (ctx->loader.active) {
        nexa_ui_loading_set(&ctx->loader, false, NULL);
    }
}

static void on_wifi_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_WIFI) {
        lv_timer_delete(t);
        return;
    }
    wifi_ctx_t *ctx = (wifi_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    if (ctx->pass_modal && !lv_obj_has_flag(ctx->pass_modal, LV_OBJ_FLAG_HIDDEN)) {
        return;
    }
    if (ctx->loader.active) {
        nexa_ui_loading_tick(&ctx->loader);
    }
    refresh_wifi_view(app, false);
}

void nexa_screen_wifi_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    wifi_ctx_t *ctx = (wifi_ctx_t *)calloc(1, sizeof(wifi_ctx_t));
    ctx->ap_channel = 6;
    ctx->ap_use_pass = true;
    ctx->last_rendered_tab = -1;
    ctx->last_radio_mode = -1;
    ctx->last_ap_active = -1;
    ctx->last_sta_kind = -1;
    nexa_wifi_saved_load(app->hal, &ctx->saved);
    app->screen_ctx = ctx;

    nexa_wifi_status_t wst = {0};
    if (app->hal && app->hal->wifi_get_status) {
        app->hal->wifi_get_status(app->hal->ctx, &wst);
        if (wst.ap_active) ctx->tab = WIFI_TAB_HOTSPOT;
    }

    lv_obj_t *root = app->content_area;

    const bool tall = app->portrait;
    const char *tab_names[4] = { "Scan", "Analyzer", "Net Diag", "Hotspot" };
    lv_event_cb_t tab_cbs[4] = { on_tab_0, on_tab_1, on_tab_2, on_tab_3 };
    const int tw[4] = { 84, 94, 96, 94 };
    int tx = 8;
    for (int i = 0; i < 4; i++) {
        ctx->tab_btns[i] = lv_button_create(root);
        lv_obj_set_pos(ctx->tab_btns[i], tx, 6);
        lv_obj_set_size(ctx->tab_btns[i], tall ? (i == 3 ? 76 : 52) : tw[i], 30);
        lv_obj_add_event_cb(ctx->tab_btns[i], tab_cbs[i], LV_EVENT_CLICKED, app);
        lv_obj_t *tl = lv_label_create(ctx->tab_btns[i]);
        lv_label_set_text(tl, tall && i == 1 ? "RF" : tall && i == 2 ? "Diag" : tab_names[i]);
        lv_obj_set_style_text_font(tl, &lv_font_montserrat_12, 0);
        lv_obj_center(tl);
        tx += tall ? 57 : tw[i] + 5;
    }

    ctx->btn_radio_off = lv_button_create(root);
    lv_obj_set_pos(ctx->btn_radio_off, tall ? 261 : 404, 6);
    lv_obj_set_size(ctx->btn_radio_off, tall ? 51 : 68, 30);
    lv_obj_add_event_cb(ctx->btn_radio_off, on_radio_off, LV_EVENT_CLICKED, app);
    lv_obj_t *loff = lv_label_create(ctx->btn_radio_off);
    lv_label_set_text(loff, "OFF");
    lv_obj_set_style_text_font(loff, &lv_font_montserrat_12, 0);
    lv_obj_center(loff);

    /* ---------------- Tab 1: Scan / STA ---------------- */
    ctx->pane_scan = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->pane_scan);
    lv_obj_set_pos(ctx->pane_scan, 8, 42);
    lv_obj_set_size(ctx->pane_scan, tall ? 304 : 464, tall ? 396 : 236);
    lv_obj_remove_flag(ctx->pane_scan, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *sta_bar = lv_obj_create(ctx->pane_scan);
    lv_obj_set_pos(sta_bar, 0, 0);
    lv_obj_set_size(sta_bar, tall ? 304 : 464, 40);
    nexa_theme_apply_card(sta_bar, pal, false);
    lv_obj_set_style_pad_all(sta_bar, 4, 0);
    lv_obj_set_flex_flow(sta_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(sta_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(sta_bar, 5, 0);
    lv_obj_remove_flag(sta_bar, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_sta_status = lv_label_create(sta_bar);
    lv_label_set_long_mode(ctx->lbl_sta_status, LV_LABEL_LONG_DOT);
    lv_obj_set_flex_grow(ctx->lbl_sta_status, 1);
    lv_obj_set_style_text_font(ctx->lbl_sta_status, &lv_font_montserrat_12, 0);

    lv_obj_t *btn_scan = lv_button_create(sta_bar);
    lv_obj_set_size(btn_scan, 46, 28);
    nexa_theme_apply_btn(btn_scan, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(btn_scan, on_scan_clicked, LV_EVENT_CLICKED, app);
    lv_obj_t *ls = lv_label_create(btn_scan);
    lv_label_set_text(ls, "Scan");
    lv_obj_set_style_text_font(ls, &lv_font_montserrat_12, 0);
    lv_obj_center(ls);

    lv_obj_t *btn_pscan = lv_button_create(sta_bar);
    lv_obj_set_size(btn_pscan, 52, 28);
    nexa_theme_apply_btn(btn_pscan, pal, pal->surface_alt, pal->accent);
    lv_obj_add_event_cb(btn_pscan, on_passive_scan_clicked, LV_EVENT_CLICKED, app);
    lv_obj_t *lps = lv_label_create(btn_pscan);
    lv_label_set_text(lps, "Deep");
    lv_obj_set_style_text_font(lps, &lv_font_montserrat_12, 0);
    lv_obj_center(lps);

    lv_obj_t *btn_join = lv_button_create(sta_bar);
    lv_obj_set_size(btn_join, 52, 28);
    nexa_theme_apply_btn(btn_join, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_join, on_manual_join_btn, LV_EVENT_CLICKED, app);
    lv_obj_t *lj = lv_label_create(btn_join);
    lv_label_set_text(lj, "+ Join");
    lv_obj_set_style_text_font(lj, &lv_font_montserrat_12, 0);
    lv_obj_center(lj);

    lv_obj_t *btn_disc = lv_button_create(sta_bar);
    lv_obj_set_size(btn_disc, 44, 28);
    nexa_theme_apply_btn(btn_disc, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_disc, on_disc_clicked, LV_EVENT_CLICKED, app);
    lv_obj_t *ld = lv_label_create(btn_disc);
    lv_label_set_text(ld, "Disc");
    lv_obj_set_style_text_font(ld, &lv_font_montserrat_12, 0);
    lv_obj_center(ld);

    ctx->ap_list = lv_obj_create(ctx->pane_scan);
    lv_obj_set_pos(ctx->ap_list, 0, 44);
    lv_obj_set_size(ctx->ap_list, tall ? 304 : 464, tall ? 346 : 190);
    nexa_theme_apply_card(ctx->ap_list, pal, false);
    lv_obj_set_flex_flow(ctx->ap_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ctx->ap_list, 5, 0);

    /* ---------------- Tab 2: 2.4 GHz Channel Analyzer ---------------- */
    ctx->pane_analyzer = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->pane_analyzer);
    lv_obj_set_pos(ctx->pane_analyzer, 8, 42);
    lv_obj_set_size(ctx->pane_analyzer, tall ? 304 : 464, tall ? 396 : 236);
    lv_obj_remove_flag(ctx->pane_analyzer, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *spec_card = lv_obj_create(ctx->pane_analyzer);
    lv_obj_set_pos(spec_card, 0, 0);
    lv_obj_set_size(spec_card, tall ? 304 : 464, 162);
    nexa_theme_apply_card(spec_card, pal, false);
    lv_obj_remove_flag(spec_card, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_best_ch = lv_label_create(spec_card);
    lv_obj_set_pos(ctx->lbl_best_ch, 2, 0);
    lv_obj_set_style_text_font(ctx->lbl_best_ch, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_best_ch, pal->accent, 0);

    lv_obj_t *btn_rescan = lv_button_create(spec_card);
    lv_obj_set_size(btn_rescan, 72, 24);
    lv_obj_align(btn_rescan, LV_ALIGN_TOP_RIGHT, 0, -2);
    nexa_theme_apply_btn(btn_rescan, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_rescan, on_scan_clicked, LV_EVENT_CLICKED, app);
    lv_obj_t *lrs = lv_label_create(btn_rescan);
    lv_label_set_text(lrs, "Rescan");
    lv_obj_set_style_text_font(lrs, &lv_font_montserrat_12, 0);
    lv_obj_center(lrs);

    for (int i = 0; i < 13; i++) {
        int col_x = tall ? i * 22 : 6 + i * 34;
        ctx->ch_cnt_lbls[i] = lv_label_create(spec_card);
        lv_label_set_text(ctx->ch_cnt_lbls[i], "-");
        lv_obj_set_pos(ctx->ch_cnt_lbls[i], col_x, 26);
        lv_obj_set_width(ctx->ch_cnt_lbls[i], 24);
        lv_obj_set_style_text_align(ctx->ch_cnt_lbls[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(ctx->ch_cnt_lbls[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(ctx->ch_cnt_lbls[i], pal->text_muted, 0);

        ctx->ch_bars[i] = lv_bar_create(spec_card);
        lv_obj_set_pos(ctx->ch_bars[i], col_x + (tall ? 2 : 4), 44);
        lv_obj_set_size(ctx->ch_bars[i], 16, 80);
        lv_bar_set_range(ctx->ch_bars[i], 0, 100);
        lv_obj_set_style_bg_color(ctx->ch_bars[i], pal->surface_alt, LV_PART_MAIN);
        lv_obj_set_style_radius(ctx->ch_bars[i], 3, LV_PART_MAIN);
        lv_obj_set_style_radius(ctx->ch_bars[i], 3, LV_PART_INDICATOR);

        char chs[4];
        snprintf(chs, sizeof(chs), "%d", i + 1);
        lv_obj_t *chl = lv_label_create(spec_card);
        lv_label_set_text(chl, chs);
        lv_obj_set_pos(chl, col_x, 128);
        lv_obj_set_width(chl, 24);
        lv_obj_set_style_text_align(chl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(chl, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(chl, (i == 0 || i == 5 || i == 10) ? pal->accent : pal->text_muted, 0);
    }

    lv_obj_t *track_card = lv_obj_create(ctx->pane_analyzer);
    lv_obj_set_pos(track_card, 0, 168);
    lv_obj_set_size(track_card, tall ? 304 : 464, 66);
    nexa_theme_apply_card(track_card, pal, true);
    lv_obj_remove_flag(track_card, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_track_ssid = lv_label_create(track_card);
    lv_obj_set_pos(ctx->lbl_track_ssid, 2, 0);
    lv_obj_set_width(ctx->lbl_track_ssid, tall ? 163 : 280);
    lv_label_set_long_mode(ctx->lbl_track_ssid, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(ctx->lbl_track_ssid, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_track_ssid, pal->text, 0);

    ctx->lbl_track_rssi = lv_label_create(track_card);
    lv_obj_align(ctx->lbl_track_rssi, LV_ALIGN_TOP_RIGHT, -2, 2);
    lv_obj_set_style_text_font(ctx->lbl_track_rssi, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_track_rssi, pal->accent, 0);

    ctx->bar_track_rssi = lv_bar_create(track_card);
    lv_obj_set_pos(ctx->bar_track_rssi, 2, 28);
    lv_obj_set_size(ctx->bar_track_rssi, tall ? 280 : 442, 14);
    lv_bar_set_range(ctx->bar_track_rssi, 0, 100);
    lv_obj_set_style_bg_color(ctx->bar_track_rssi, pal->surface_alt, LV_PART_MAIN);
    lv_obj_set_style_bg_color(ctx->bar_track_rssi, pal->ok, LV_PART_INDICATOR);

    /* ---------------- Tab 3: Net Diag & Ping ---------------- */
    ctx->pane_diag = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->pane_diag);
    lv_obj_set_pos(ctx->pane_diag, 8, 42);
    lv_obj_set_size(ctx->pane_diag, tall ? 304 : 464, tall ? 396 : 236);
    lv_obj_remove_flag(ctx->pane_diag, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *diag_card = lv_obj_create(ctx->pane_diag);
    lv_obj_set_pos(diag_card, 0, 0);
    lv_obj_set_size(diag_card, tall ? 304 : 464, tall ? 156 : 108);
    nexa_theme_apply_card(diag_card, pal, false);
    lv_obj_remove_flag(diag_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ldh = lv_label_create(diag_card);
    lv_label_set_text(ldh, "INTERFACE STATUS");
    lv_obj_set_style_text_font(ldh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ldh, pal->accent, 0);
    lv_obj_set_pos(ldh, 2, 0);

    ctx->lbl_diag_info = lv_label_create(diag_card);
    lv_obj_set_pos(ctx->lbl_diag_info, 2, 18);
    lv_obj_set_width(ctx->lbl_diag_info, tall ? 280 : 444);
    lv_label_set_long_mode(ctx->lbl_diag_info, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_diag_info, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_diag_info, pal->text, 0);

    lv_obj_t *ping_card = lv_obj_create(ctx->pane_diag);
    lv_obj_set_pos(ping_card, 0, tall ? 164 : 112);
    lv_obj_set_size(ping_card, tall ? 304 : 464, tall ? 224 : 122);
    nexa_theme_apply_card(ping_card, pal, true);
    lv_obj_remove_flag(ping_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *btn_pgw = lv_button_create(ping_card);
    lv_obj_set_pos(btn_pgw, 2, 0);
    lv_obj_set_size(btn_pgw, 130, 30);
    nexa_theme_apply_btn(btn_pgw, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_pgw, on_ping_gw, LV_EVENT_CLICKED, app);
    lv_obj_t *lpgw = lv_label_create(btn_pgw);
    lv_label_set_text(lpgw, "Ping GW");
    lv_obj_set_style_text_font(lpgw, &lv_font_montserrat_12, 0);
    lv_obj_center(lpgw);

    lv_obj_t *btn_p11 = lv_button_create(ping_card);
    lv_obj_set_pos(btn_p11, 138, 0);
    lv_obj_set_size(btn_p11, 108, 30);
    nexa_theme_apply_btn(btn_p11, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_p11, on_ping_dns, LV_EVENT_CLICKED, app);
    lv_obj_t *lp11 = lv_label_create(btn_p11);
    lv_label_set_text(lp11, "Ping 1.1.1.1");
    lv_obj_set_style_text_font(lp11, &lv_font_montserrat_12, 0);
    lv_obj_center(lp11);

    const uint16_t ports[4] = { 80, 443, 1883, 8123 };
    const char *plbls[4] = { ":80", ":443", "MQTT", "HA" };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *bp = lv_button_create(ping_card);
        lv_obj_set_pos(bp, (tall ? 2 : 252) + i * 48, tall ? 40 : 0);
        lv_obj_set_size(bp, 44, 30);
        lv_obj_set_user_data(bp, (void *)(uintptr_t)ports[i]);
        nexa_theme_apply_btn(bp, pal, pal->surface_alt, pal->accent);
        lv_obj_add_event_cb(bp, on_port_btn, LV_EVENT_CLICKED, app);
        lv_obj_t *pl = lv_label_create(bp);
        lv_label_set_text(pl, plbls[i]);
        lv_obj_set_style_text_font(pl, &lv_font_montserrat_12, 0);
        lv_obj_center(pl);
    }

    ctx->lbl_ping_res = lv_label_create(ping_card);
    lv_obj_set_pos(ctx->lbl_ping_res, 2, tall ? 84 : 36);
    lv_obj_set_width(ctx->lbl_ping_res, tall ? 280 : 442);
    lv_label_set_long_mode(ctx->lbl_ping_res, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_ping_res, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_ping_res, pal->text, 0);

    ctx->lbl_port_res = lv_label_create(ping_card);
    lv_obj_set_pos(ctx->lbl_port_res, 2, tall ? 144 : 72);
    lv_obj_set_width(ctx->lbl_port_res, tall ? 280 : 442);
    lv_label_set_long_mode(ctx->lbl_port_res, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(ctx->lbl_port_res, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_port_res, pal->accent, 0);

    /* ---------------- Tab 4: Hotspot (SoftAP) ---------------- */
    ctx->pane_ap = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->pane_ap);
    lv_obj_set_pos(ctx->pane_ap, 8, 42);
    lv_obj_set_size(ctx->pane_ap, tall ? 304 : 464, tall ? 396 : 236);
    lv_obj_remove_flag(ctx->pane_ap, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ap_info = lv_obj_create(ctx->pane_ap);
    lv_obj_set_pos(ap_info, 0, 0);
    lv_obj_set_size(ap_info, tall ? 304 : 254, tall ? 210 : 234);
    nexa_theme_apply_card(ap_info, pal, true);
    lv_obj_remove_flag(ap_info, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lh = lv_label_create(ap_info);
    lv_label_set_text(lh, "ESP32-S3 SOFTAP (2.4 GHz)");
    lv_obj_set_style_text_font(lh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lh, pal->accent, 0);
    lv_obj_set_pos(lh, 2, 0);

    ctx->lbl_ap_state = lv_label_create(ap_info);
    lv_obj_set_pos(ctx->lbl_ap_state, 2, 24);
    lv_obj_set_style_text_font(ctx->lbl_ap_state, &lv_font_montserrat_16, 0);

    ctx->lbl_ap_ssid = lv_label_create(ap_info);
    lv_obj_set_pos(ctx->lbl_ap_ssid, 2, 54);
    lv_obj_set_style_text_font(ctx->lbl_ap_ssid, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_ap_ssid, pal->text, 0);

    ctx->lbl_ap_ip = lv_label_create(ap_info);
    lv_obj_set_pos(ctx->lbl_ap_ip, 2, 80);
    lv_obj_set_style_text_font(ctx->lbl_ap_ip, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_ap_ip, pal->accent, 0);

    ctx->lbl_ap_clients = lv_label_create(ap_info);
    lv_obj_set_pos(ctx->lbl_ap_clients, 2, 108);
    lv_obj_set_style_text_font(ctx->lbl_ap_clients, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_ap_clients, pal->text, 0);

    ctx->lbl_ap_macs = lv_label_create(ap_info);
    lv_obj_set_pos(ctx->lbl_ap_macs, 2, 130);
    lv_obj_set_width(ctx->lbl_ap_macs, 232);
    lv_label_set_long_mode(ctx->lbl_ap_macs, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_ap_macs, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_ap_macs, pal->text_muted, 0);

    lv_obj_t *ap_ctrl = lv_obj_create(ctx->pane_ap);
    lv_obj_set_pos(ap_ctrl, tall ? 0 : 264, tall ? 220 : 0);
    lv_obj_set_size(ap_ctrl, tall ? 304 : 200, tall ? 170 : 234);
    nexa_theme_apply_card(ap_ctrl, pal, false);
    lv_obj_remove_flag(ap_ctrl, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *btn_chan = lv_button_create(ap_ctrl);
    lv_obj_set_pos(btn_chan, 2, 6);
    lv_obj_set_size(btn_chan, tall ? 135 : 178, 42);
    nexa_theme_apply_btn(btn_chan, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_chan, on_ap_cycle_chan, LV_EVENT_CLICKED, app);
    ctx->lbl_ap_chan = lv_label_create(btn_chan);
    lv_obj_set_style_text_font(ctx->lbl_ap_chan, &lv_font_montserrat_14, 0);
    lv_obj_center(ctx->lbl_ap_chan);

    lv_obj_t *btn_sec = lv_button_create(ap_ctrl);
    lv_obj_set_pos(btn_sec, tall ? 145 : 2, tall ? 6 : 58);
    lv_obj_set_size(btn_sec, tall ? 135 : 178, 42);
    nexa_theme_apply_btn(btn_sec, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_sec, on_ap_toggle_sec, LV_EVENT_CLICKED, app);
    ctx->lbl_ap_sec = lv_label_create(btn_sec);
    lv_obj_set_style_text_font(ctx->lbl_ap_sec, &lv_font_montserrat_14, 0);
    lv_obj_center(ctx->lbl_ap_sec);

    ctx->btn_ap_toggle = lv_button_create(ap_ctrl);
    lv_obj_set_pos(ctx->btn_ap_toggle, 2, tall ? 62 : 126);
    lv_obj_set_size(ctx->btn_ap_toggle, tall ? 278 : 178, 82);
    lv_obj_add_event_cb(ctx->btn_ap_toggle, on_ap_toggle_start, LV_EVENT_CLICKED, app);
    ctx->lbl_ap_toggle = lv_label_create(ctx->btn_ap_toggle);
    lv_obj_set_style_text_font(ctx->lbl_ap_toggle, &lv_font_montserrat_16, 0);
    lv_obj_center(ctx->lbl_ap_toggle);

    /* ---------------- AP Detail Modal ---------------- */
    ctx->detail_modal = lv_obj_create(root);
    lv_obj_set_pos(ctx->detail_modal, tall ? 8 : 34, 24);
    lv_obj_set_size(ctx->detail_modal, tall ? 304 : 412, tall ? 304 : 230);
    nexa_theme_apply_card(ctx->detail_modal, pal, true);
    lv_obj_remove_flag(ctx->detail_modal, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_det_ssid = lv_label_create(ctx->detail_modal);
    lv_obj_set_pos(ctx->lbl_det_ssid, 4, 2);
    lv_obj_set_width(ctx->lbl_det_ssid, tall ? 232 : 346);
    lv_label_set_long_mode(ctx->lbl_det_ssid, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(ctx->lbl_det_ssid, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ctx->lbl_det_ssid, pal->accent, 0);

    lv_obj_t *btn_dclose = lv_button_create(ctx->detail_modal);
    lv_obj_set_size(btn_dclose, 32, 28);
    lv_obj_align(btn_dclose, LV_ALIGN_TOP_RIGHT, 0, 0);
    nexa_theme_apply_btn(btn_dclose, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_dclose, on_detail_close, LV_EVENT_CLICKED, app);
    lv_obj_t *ldc = lv_label_create(btn_dclose);
    lv_label_set_text(ldc, LV_SYMBOL_CLOSE);
    lv_obj_set_style_text_font(ldc, &lv_font_montserrat_12, 0);
    lv_obj_center(ldc);

    ctx->lbl_det_meta = lv_label_create(ctx->detail_modal);
    lv_obj_set_pos(ctx->lbl_det_meta, 4, 34);
    lv_obj_set_width(ctx->lbl_det_meta, tall ? 274 : 388);
    lv_label_set_long_mode(ctx->lbl_det_meta, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_det_meta, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_det_meta, pal->text, 0);

    ctx->btn_dconn = lv_button_create(ctx->detail_modal);
    lv_obj_set_pos(ctx->btn_dconn, 4, tall ? 170 : 118);
    lv_obj_set_size(ctx->btn_dconn, tall ? 132 : 188, 42);
    nexa_theme_apply_btn(ctx->btn_dconn, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(ctx->btn_dconn, on_detail_connect, LV_EVENT_CLICKED, app);
    ctx->lbl_dconn = lv_label_create(ctx->btn_dconn);
    lv_label_set_text(ctx->lbl_dconn, "Connect");
    lv_obj_set_style_text_font(ctx->lbl_dconn, &lv_font_montserrat_14, 0);
    lv_obj_center(ctx->lbl_dconn);

    lv_obj_t *btn_dtrk = lv_button_create(ctx->detail_modal);
    lv_obj_set_pos(btn_dtrk, tall ? 144 : 202, tall ? 170 : 118);
    lv_obj_set_size(btn_dtrk, tall ? 132 : 188, 42);
    nexa_theme_apply_btn(btn_dtrk, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_dtrk, on_detail_track, LV_EVENT_CLICKED, app);
    lv_obj_t *ldt = lv_label_create(btn_dtrk);
    lv_label_set_text(ldt, "Track RSSI");
    lv_obj_set_style_text_font(ldt, &lv_font_montserrat_14, 0);
    lv_obj_center(ldt);

    ctx->btn_dedit = lv_button_create(ctx->detail_modal);
    lv_obj_set_pos(ctx->btn_dedit, 4, tall ? 222 : 166);
    lv_obj_set_size(ctx->btn_dedit, tall ? 132 : 188, 36);
    nexa_theme_apply_btn(ctx->btn_dedit, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(ctx->btn_dedit, on_detail_edit_pass, LV_EVENT_CLICKED, app);
    lv_obj_t *lded = lv_label_create(ctx->btn_dedit);
    lv_label_set_text(lded, "Edit Pass");
    lv_obj_set_style_text_font(lded, &lv_font_montserrat_12, 0);
    lv_obj_center(lded);

    ctx->btn_dfgt = lv_button_create(ctx->detail_modal);
    lv_obj_set_pos(ctx->btn_dfgt, tall ? 144 : 202, tall ? 222 : 166);
    lv_obj_set_size(ctx->btn_dfgt, tall ? 132 : 188, 36);
    nexa_theme_apply_btn(ctx->btn_dfgt, pal, lv_color_hex(0x3A1219), pal->danger);
    lv_obj_set_style_border_color(ctx->btn_dfgt, pal->danger, 0);
    lv_obj_add_event_cb(ctx->btn_dfgt, on_detail_forget, LV_EVENT_CLICKED, app);
    lv_obj_t *ldf = lv_label_create(ctx->btn_dfgt);
    lv_label_set_text(ldf, "Forget");
    lv_obj_set_style_text_font(ldf, &lv_font_montserrat_12, 0);
    lv_obj_center(ldf);

    lv_obj_add_flag(ctx->detail_modal, LV_OBJ_FLAG_HIDDEN);

    /* ---------------- Compact 3.5" Password / Manual SSID Modal + Keyboard ---------------- */
    ctx->pass_modal = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->pass_modal);
    lv_obj_set_pos(ctx->pass_modal, 0, 0);
    lv_obj_set_size(ctx->pass_modal, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(ctx->pass_modal, pal->bg, 0);
    lv_obj_set_style_bg_opa(ctx->pass_modal, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ctx->pass_modal, LV_OBJ_FLAG_SCROLLABLE);

    ctx->ta_ssid = lv_textarea_create(ctx->pass_modal);
    lv_obj_set_pos(ctx->ta_ssid, 8, 4);
    lv_obj_set_size(ctx->ta_ssid, app->portrait ? 210 : 372, 36);
    lv_textarea_set_one_line(ctx->ta_ssid, true);
    lv_textarea_set_placeholder_text(ctx->ta_ssid, "Network SSID...");
    lv_obj_set_style_bg_color(ctx->ta_ssid, pal->surface, 0);
    lv_obj_set_style_text_color(ctx->ta_ssid, pal->text, 0);
    lv_obj_set_style_border_color(ctx->ta_ssid, pal->accent, 0);
    lv_obj_add_event_cb(ctx->ta_ssid, on_ta_focused, LV_EVENT_FOCUSED, ctx);
    lv_obj_add_flag(ctx->ta_ssid, LV_OBJ_FLAG_HIDDEN);

    ctx->ta_pass = lv_textarea_create(ctx->pass_modal);
    lv_obj_set_pos(ctx->ta_pass, 8, 6);
    lv_obj_set_size(ctx->ta_pass, app->portrait ? 210 : 372, 42);
    lv_textarea_set_one_line(ctx->ta_pass, true);
    lv_textarea_set_placeholder_text(ctx->ta_pass, "Password (empty if Open)...");
    lv_obj_set_style_bg_color(ctx->ta_pass, pal->surface, 0);
    lv_obj_set_style_text_color(ctx->ta_pass, pal->text, 0);
    lv_obj_set_style_border_color(ctx->ta_pass, pal->accent, 0);
    lv_obj_add_event_cb(ctx->ta_pass, on_ta_focused, LV_EVENT_FOCUSED, ctx);

    ctx->btn_join_ok = lv_button_create(ctx->pass_modal);
    lv_obj_set_pos(ctx->btn_join_ok, app->portrait ? 226 : 386, 6);
    lv_obj_set_size(ctx->btn_join_ok, 86, 42);
    nexa_theme_apply_btn(ctx->btn_join_ok, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(ctx->btn_join_ok, on_pass_connect, LV_EVENT_CLICKED, app);
    lv_obj_t *lco = lv_label_create(ctx->btn_join_ok);
    lv_label_set_text(lco, "Join");
    lv_obj_set_style_text_font(lco, &lv_font_montserrat_14, 0);
    lv_obj_center(lco);

    ctx->kb = lv_keyboard_create(ctx->pass_modal);
    lv_obj_set_size(ctx->kb, lv_pct(100), app->portrait ? 300 : 228);
    lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(ctx->kb, ctx->ta_pass);
    lv_obj_add_event_cb(ctx->kb, on_kb_event, LV_EVENT_READY, app);
    lv_obj_add_event_cb(ctx->kb, on_kb_event, LV_EVENT_CANCEL, app);

    lv_obj_add_flag(ctx->pass_modal, LV_OBJ_FLAG_HIDDEN);

    /* Alpha Bot + NEXA ONE Loading Overlay */
    nexa_ui_loading_create(&ctx->loader, root, pal, 286, 146);

    refresh_wifi_view(app, true);
    ctx->timer = lv_timer_create(on_wifi_timer, 300, app);
}
