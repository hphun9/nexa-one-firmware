#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    IOT_TAB_MQTT = 0,
    IOT_TAB_HA,
    IOT_TAB_RULES
} iot_tab_t;

typedef enum {
    IOT_EDIT_MQTT_BROKER = 0,
    IOT_EDIT_MQTT_PUB,
    IOT_EDIT_HA_URL_TOK,
    IOT_EDIT_HA_ENT
} iot_edit_kind_t;

typedef struct {
    iot_tab_t tab;
    char mqtt_uri[64];
    char mqtt_topic[48];
    char mqtt_msg[64];
    char ha_url[96];
    char ha_tok[96];
    char ha_ent[48];

    lv_obj_t *tab_btns[3];
    lv_obj_t *panes[3];
    lv_obj_t *lbl_mqtt_cfg;
    lv_obj_t *lbl_mqtt_rx;
    lv_obj_t *lbl_mqtt_conn;
    lv_obj_t *lbl_ha_cfg;
    lv_obj_t *lbl_ha_st;

    lv_obj_t *modal;
    lv_obj_t *ta1;
    lv_obj_t *ta2;
    lv_obj_t *btn_msave;
    lv_obj_t *kb;
    iot_edit_kind_t edit_kind;
    int last_tab;
    lv_timer_t *timer;
} iot_ctx_t;

static void refresh_iot_ui(nexa_ui_app_t *app);

static void close_iot_modal(nexa_ui_app_t *app, iot_ctx_t *ctx) {
    if (!ctx) return;
    lv_obj_add_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, NULL);
}

static bool iot_back_override(void *app_ptr) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)app_ptr;
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    if (ctx && ctx->modal && !lv_obj_has_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN)) {
        close_iot_modal(app, ctx);
        return true;
    }
    return false;
}

static void open_iot_modal(nexa_ui_app_t *app, iot_edit_kind_t kind) {
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->edit_kind = kind;
    bool two_fields = (kind == IOT_EDIT_MQTT_PUB || kind == IOT_EDIT_HA_URL_TOK);
    if (kind == IOT_EDIT_MQTT_BROKER) {
        lv_textarea_set_text(ctx->ta1, ctx->mqtt_uri);
        lv_textarea_set_placeholder_text(ctx->ta1, "MQTT Broker (mqtt://broker.hivemq.com)");
    } else if (kind == IOT_EDIT_MQTT_PUB) {
        lv_textarea_set_text(ctx->ta1, ctx->mqtt_topic);
        lv_textarea_set_text(ctx->ta2, ctx->mqtt_msg);
        lv_textarea_set_placeholder_text(ctx->ta1, "Topic (e.g. nexa/cmd)");
        lv_textarea_set_placeholder_text(ctx->ta2, "Payload (e.g. {\"led\":1})");
    } else if (kind == IOT_EDIT_HA_URL_TOK) {
        lv_textarea_set_text(ctx->ta1, ctx->ha_url);
        lv_textarea_set_text(ctx->ta2, ctx->ha_tok);
        lv_textarea_set_placeholder_text(ctx->ta1, "HA URL (http://192.168.1.10:8123)");
        lv_textarea_set_placeholder_text(ctx->ta2, "Long-Lived Access Token");
    } else {
        lv_textarea_set_text(ctx->ta1, ctx->ha_ent);
        lv_textarea_set_placeholder_text(ctx->ta1, "Entity ID (light.living_room)");
    }
    if (two_fields) {
        lv_obj_set_pos(ctx->ta1, 8, 4);
        lv_obj_set_size(ctx->ta1, 372, 36);
        lv_obj_set_pos(ctx->ta2, 8, 44);
        lv_obj_set_size(ctx->ta2, 372, 36);
        lv_obj_clear_flag(ctx->ta2, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(ctx->btn_msave, 386, 4);
        lv_obj_set_size(ctx->btn_msave, 86, 76);
        lv_obj_set_size(ctx->kb, NEXA_SCREEN_WIDTH, 196);
    } else {
        lv_obj_set_pos(ctx->ta1, 8, 6);
        lv_obj_set_size(ctx->ta1, 372, 42);
        lv_obj_add_flag(ctx->ta2, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(ctx->btn_msave, 386, 6);
        lv_obj_set_size(ctx->btn_msave, 86, 42);
        lv_obj_set_size(ctx->kb, NEXA_SCREEN_WIDTH, 228);
    }
    lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(ctx->kb, ctx->ta1);
    lv_obj_clear_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, iot_back_override);
}

static void save_iot_modal(nexa_ui_app_t *app) {
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    if (ctx->edit_kind == IOT_EDIT_MQTT_BROKER) {
        snprintf(ctx->mqtt_uri, sizeof(ctx->mqtt_uri), "%s", lv_textarea_get_text(ctx->ta1));
        if (app->hal->nvs_set_str) (void)app->hal->nvs_set_str(app->hal->ctx, "mq_uri", ctx->mqtt_uri);
    } else if (ctx->edit_kind == IOT_EDIT_MQTT_PUB) {
        snprintf(ctx->mqtt_topic, sizeof(ctx->mqtt_topic), "%s", lv_textarea_get_text(ctx->ta1));
        snprintf(ctx->mqtt_msg, sizeof(ctx->mqtt_msg), "%s", lv_textarea_get_text(ctx->ta2));
        if (app->hal->nvs_set_str) (void)app->hal->nvs_set_str(app->hal->ctx, "mq_top", ctx->mqtt_topic);
    } else if (ctx->edit_kind == IOT_EDIT_HA_URL_TOK) {
        snprintf(ctx->ha_url, sizeof(ctx->ha_url), "%s", lv_textarea_get_text(ctx->ta1));
        snprintf(ctx->ha_tok, sizeof(ctx->ha_tok), "%s", lv_textarea_get_text(ctx->ta2));
        if (app->hal->nvs_set_str) {
            (void)app->hal->nvs_set_str(app->hal->ctx, "ha_url", ctx->ha_url);
            (void)app->hal->nvs_set_str(app->hal->ctx, "ha_tok", ctx->ha_tok);
        }
    } else {
        snprintf(ctx->ha_ent, sizeof(ctx->ha_ent), "%s", lv_textarea_get_text(ctx->ta1));
        if (app->hal->nvs_set_str) (void)app->hal->nvs_set_str(app->hal->ctx, "ha_ent", ctx->ha_ent);
    }
    if (app->hal->nvs_commit) (void)app->hal->nvs_commit(app->hal->ctx);
    close_iot_modal(app, ctx);
    refresh_iot_ui(app);
}

static void on_iot_tab(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    ctx->tab = (iot_tab_t)(uintptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    refresh_iot_ui(app);
}

static void on_edit_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    iot_edit_kind_t k = (iot_edit_kind_t)(uintptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    open_iot_modal(app, k);
}

static void on_mqtt_conn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    nexa_mqtt_state_t ms = {0};
    if (app->hal->mqtt_get_status) app->hal->mqtt_get_status(app->hal->ctx, &ms);
    if (ms.connected || ms.connecting) {
        if (app->hal->mqtt_disconnect) (void)app->hal->mqtt_disconnect(app->hal->ctx);
    } else if (app->hal->mqtt_connect) {
        (void)app->hal->mqtt_connect(app->hal->ctx, ctx->mqtt_uri);
    }
    refresh_iot_ui(app);
}

static void on_mqtt_sub(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    if (app->hal->mqtt_subscribe) (void)app->hal->mqtt_subscribe(app->hal->ctx, ctx->mqtt_topic);
    refresh_iot_ui(app);
}

static void on_mqtt_pub(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    if (app->hal->mqtt_publish) (void)app->hal->mqtt_publish(app->hal->ctx, ctx->mqtt_topic, ctx->mqtt_msg);
    refresh_iot_ui(app);
}

static void on_ha_action(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    const char *svc = (const char *)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    if (app->hal->net_ha_call) {
        (void)app->hal->net_ha_call(app->hal->ctx, ctx->ha_url, ctx->ha_tok, "homeassistant", svc, ctx->ha_ent);
    }
    refresh_iot_ui(app);
}

static void on_rule_sw(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
    uint32_t bit = (uint32_t)(uintptr_t)lv_obj_get_user_data(sw);
    if (lv_obj_has_state(sw, LV_STATE_CHECKED)) app->auto_rules_mask |= bit;
    else app->auto_rules_mask &= ~bit;
    nexa_ui_save_rules(app);
}

static void on_m_focus(lv_event_t *e) {
    iot_ctx_t *ctx = (iot_ctx_t *)lv_event_get_user_data(e);
    lv_keyboard_set_textarea(ctx->kb, (lv_obj_t *)lv_event_get_target(e));
}
static void on_m_save(lv_event_t *e) { save_iot_modal((nexa_ui_app_t *)lv_event_get_user_data(e)); }
static void on_m_kb(lv_event_t *e) {
    lv_event_code_t c = lv_event_get_code(e);
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (c == LV_EVENT_READY) save_iot_modal(app);
    else if (c == LV_EVENT_CANCEL) close_iot_modal(app, (iot_ctx_t *)app->screen_ctx);
}

static void refresh_iot_ui(nexa_ui_app_t *app) {
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    if (ctx->last_tab != (int)ctx->tab) {
        ctx->last_tab = (int)ctx->tab;
        for (int i = 0; i < 3; i++) {
            bool act = ((int)ctx->tab == i);
            nexa_theme_apply_btn(ctx->tab_btns[i], pal,
                                 act ? pal->accent_dim : pal->surface_alt,
                                 act ? pal->accent : pal->text_muted);
            if (act) lv_obj_clear_flag(ctx->panes[i], LV_OBJ_FLAG_HIDDEN);
            else     lv_obj_add_flag(ctx->panes[i], LV_OBJ_FLAG_HIDDEN);
        }
    }

    nexa_mqtt_state_t ms = {0};
    if (app->hal->mqtt_get_status) app->hal->mqtt_get_status(app->hal->ctx, &ms);
    nexa_ui_set_label_if_changed(ctx->lbl_mqtt_conn,
                                 ms.connected ? "Disconnect" : (ms.connecting ? "Connecting" : "Connect"));

    char b[220];
    snprintf(b, sizeof(b), "Broker: %.38s\nTopic: %.32s | Payload: %.24s\nState: %s",
             ctx->mqtt_uri, ctx->mqtt_topic, ctx->mqtt_msg,
             ms.status[0] ? ms.status : (ms.connected ? "Connected" : "Disconnected"));
    nexa_ui_set_label_if_changed(ctx->lbl_mqtt_cfg, b);

    if (ms.last_msg[0] != '\0') {
        snprintf(b, sizeof(b), "Last RX [%s]: %s", ms.last_topic, ms.last_msg);
        nexa_ui_set_label_if_changed(ctx->lbl_mqtt_rx, b);
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_mqtt_rx, "No MQTT messages received yet");
    }

    snprintf(b, sizeof(b), "HA URL: %.42s\nToken: %s\nEntity: %.40s",
             ctx->ha_url[0] ? ctx->ha_url : "(Not set)",
             ctx->ha_tok[0] ? "******** (Saved)" : "(Empty)",
             ctx->ha_ent[0] ? ctx->ha_ent : "light.living_room");
    nexa_ui_set_label_if_changed(ctx->lbl_ha_cfg, b);

    if (app->hal->net_ha_get_status) {
        char st[96] = {0};
        app->hal->net_ha_get_status(app->hal->ctx, st, sizeof(st));
        nexa_ui_set_label_if_changed(ctx->lbl_ha_st, st[0] ? st : "Ready (requires Wi-Fi STA)");
    }
}

static void on_iot_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_IOT) {
        lv_timer_delete(t);
        return;
    }
    iot_ctx_t *ctx = (iot_ctx_t *)app->screen_ctx;
    if (ctx && ctx->modal && !lv_obj_has_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN)) {
        return;
    }
    refresh_iot_ui(app);
}

static lv_obj_t *iot_btn(lv_obj_t *p, int x, int y, int w, int h, const char *txt,
                          const nexa_palette_t *pal, lv_color_t bg, lv_color_t fg,
                          lv_event_cb_t cb, nexa_ui_app_t *app, const void *udata) {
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

void nexa_screen_iot_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    iot_ctx_t *ctx = (iot_ctx_t *)calloc(1, sizeof(iot_ctx_t));
    ctx->last_tab = -1;
    app->screen_ctx = ctx;

    snprintf(ctx->mqtt_uri, sizeof(ctx->mqtt_uri), "mqtt://broker.hivemq.com");
    snprintf(ctx->mqtt_topic, sizeof(ctx->mqtt_topic), "nexa/one/cmd");
    snprintf(ctx->mqtt_msg, sizeof(ctx->mqtt_msg), "{\"hello\":\"nexa\"}");
    snprintf(ctx->ha_url, sizeof(ctx->ha_url), "http://192.168.1.10:8123");
    snprintf(ctx->ha_ent, sizeof(ctx->ha_ent), "light.living_room");

    if (app->hal->nvs_get_str) {
        (void)app->hal->nvs_get_str(app->hal->ctx, "mq_uri", ctx->mqtt_uri, sizeof(ctx->mqtt_uri));
        (void)app->hal->nvs_get_str(app->hal->ctx, "mq_top", ctx->mqtt_topic, sizeof(ctx->mqtt_topic));
        (void)app->hal->nvs_get_str(app->hal->ctx, "ha_url", ctx->ha_url, sizeof(ctx->ha_url));
        (void)app->hal->nvs_get_str(app->hal->ctx, "ha_tok", ctx->ha_tok, sizeof(ctx->ha_tok));
        (void)app->hal->nvs_get_str(app->hal->ctx, "ha_ent", ctx->ha_ent, sizeof(ctx->ha_ent));
    }

    lv_obj_t *root = app->content_area;
    const char *tn[3] = { "MQTT Client", "Home Asst", "Rules" };
    for (int i = 0; i < 3; i++) {
        ctx->tab_btns[i] = iot_btn(root, 8 + i * 156, 6, 150, 30, tn[i],
                                   pal, pal->surface_alt, pal->text, on_iot_tab, app, (const void *)(uintptr_t)i);
        ctx->panes[i] = lv_obj_create(root);
        lv_obj_remove_style_all(ctx->panes[i]);
        lv_obj_set_pos(ctx->panes[i], 8, 42);
        lv_obj_set_size(ctx->panes[i], 464, 234);
        lv_obj_remove_flag(ctx->panes[i], LV_OBJ_FLAG_SCROLLABLE);
    }

    /* Tab 0: MQTT */
    lv_obj_t *mc = lv_obj_create(ctx->panes[0]);
    lv_obj_set_pos(mc, 0, 0);
    lv_obj_set_size(mc, 464, 130);
    nexa_theme_apply_card(mc, pal, false);
    lv_obj_remove_flag(mc, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_mqtt_cfg = lv_label_create(mc);
    lv_obj_set_pos(ctx->lbl_mqtt_cfg, 2, 0);
    lv_obj_set_width(ctx->lbl_mqtt_cfg, 442);
    lv_label_set_long_mode(ctx->lbl_mqtt_cfg, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_mqtt_cfg, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_mqtt_cfg, pal->text, 0);

    ctx->lbl_mqtt_rx = lv_label_create(mc);
    lv_obj_set_pos(ctx->lbl_mqtt_rx, 2, 68);
    lv_obj_set_width(ctx->lbl_mqtt_rx, 442);
    lv_label_set_long_mode(ctx->lbl_mqtt_rx, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_mqtt_rx, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_mqtt_rx, pal->accent, 0);

    iot_btn(ctx->panes[0], 0, 140, 146, 40, "Edit Broker", pal, pal->surface_alt, pal->text, on_edit_btn, app, (const void *)IOT_EDIT_MQTT_BROKER);
    iot_btn(ctx->panes[0], 158, 140, 148, 40, "Edit Topic/Msg", pal, pal->surface_alt, pal->text, on_edit_btn, app, (const void *)IOT_EDIT_MQTT_PUB);
    lv_obj_t *bmc = iot_btn(ctx->panes[0], 318, 140, 146, 40, "Connect", pal, pal->accent, lv_color_hex(0x0B1220), on_mqtt_conn, app, NULL);
    ctx->lbl_mqtt_conn = lv_obj_get_child(bmc, 0);

    iot_btn(ctx->panes[0], 0, 188, 226, 42, "Subscribe Topic", pal, pal->accent_dim, pal->accent, on_mqtt_sub, app, NULL);
    iot_btn(ctx->panes[0], 238, 188, 226, 42, "Publish Payload", pal, pal->accent, lv_color_hex(0x0B1220), on_mqtt_pub, app, NULL);

    /* Tab 1: Home Assistant */
    lv_obj_t *hc = lv_obj_create(ctx->panes[1]);
    lv_obj_set_pos(hc, 0, 0);
    lv_obj_set_size(hc, 464, 130);
    nexa_theme_apply_card(hc, pal, false);
    lv_obj_remove_flag(hc, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_ha_cfg = lv_label_create(hc);
    lv_obj_set_pos(ctx->lbl_ha_cfg, 2, 0);
    lv_obj_set_width(ctx->lbl_ha_cfg, 442);
    lv_label_set_long_mode(ctx->lbl_ha_cfg, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_ha_cfg, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_ha_cfg, pal->text, 0);

    ctx->lbl_ha_st = lv_label_create(hc);
    lv_obj_set_pos(ctx->lbl_ha_st, 2, 74);
    lv_obj_set_width(ctx->lbl_ha_st, 442);
    lv_label_set_long_mode(ctx->lbl_ha_st, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_ha_st, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_ha_st, pal->accent, 0);

    iot_btn(ctx->panes[1], 0, 140, 226, 40, "Edit URL / Token", pal, pal->surface_alt, pal->text, on_edit_btn, app, (const void *)IOT_EDIT_HA_URL_TOK);
    iot_btn(ctx->panes[1], 238, 140, 226, 40, "Edit Entity ID", pal, pal->surface_alt, pal->text, on_edit_btn, app, (const void *)IOT_EDIT_HA_ENT);

    iot_btn(ctx->panes[1], 0, 188, 146, 42, "Turn ON", pal, pal->ok, lv_color_hex(0x0B1220), on_ha_action, app, "turn_on");
    iot_btn(ctx->panes[1], 158, 188, 148, 42, "Toggle", pal, pal->accent, lv_color_hex(0x0B1220), on_ha_action, app, "toggle");
    iot_btn(ctx->panes[1], 318, 188, 146, 42, "Turn OFF", pal, pal->danger, lv_color_hex(0xFFFFFF), on_ha_action, app, "turn_off");

    /* Tab 2: Local Automation Rules */
    lv_obj_t *rc = lv_obj_create(ctx->panes[2]);
    lv_obj_set_pos(rc, 0, 0);
    lv_obj_set_size(rc, 464, 232);
    nexa_theme_apply_card(rc, pal, true);
    lv_obj_remove_flag(rc, LV_OBJ_FLAG_SCROLLABLE);

    const struct { const char *lbl; uint32_t bit; } rules[4] = {
        { "Alarm Ring -> Flash Red RGB + Beep", NEXA_RULE_ALARM_RGB },
        { "Focus Complete -> Chime + Green LED", NEXA_RULE_FOCUS_BEEP_LED },
        { "GPIO45 HIGH -> Blue RGB Mirror", NEXA_RULE_GPIO45_LED },
        { "Wi-Fi Connect -> Auto NTP Time Sync", NEXA_RULE_WIFI_NTP }
    };
    for (int i = 0; i < 4; i++) {
        int y = 6 + i * 52;
        lv_obj_t *rl = lv_label_create(rc);
        lv_label_set_text(rl, rules[i].lbl);
        lv_obj_set_pos(rl, 4, y + 8);
        lv_obj_set_style_text_font(rl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(rl, pal->text, 0);

        lv_obj_t *sw = lv_switch_create(rc);
        lv_obj_align(sw, LV_ALIGN_TOP_RIGHT, -6, y);
        lv_obj_set_user_data(sw, (void *)(uintptr_t)rules[i].bit);
        if (app->auto_rules_mask & rules[i].bit) lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(sw, on_rule_sw, LV_EVENT_VALUE_CHANGED, app);
    }

    /* Compact 3.5" Keyboard Modal (same-row input + Save, status bar '<' handles back) */
    ctx->modal = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->modal);
    lv_obj_set_pos(ctx->modal, 0, 0);
    lv_obj_set_size(ctx->modal, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_style_bg_color(ctx->modal, pal->bg, 0);
    lv_obj_set_style_bg_opa(ctx->modal, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ctx->modal, LV_OBJ_FLAG_SCROLLABLE);

    ctx->btn_msave = iot_btn(ctx->modal, 386, 6, 86, 42, "Save", pal, pal->accent, lv_color_hex(0x0B1220), on_m_save, app, NULL);

    ctx->ta1 = lv_textarea_create(ctx->modal);
    lv_obj_set_pos(ctx->ta1, 8, 6);
    lv_obj_set_size(ctx->ta1, 372, 42);
    lv_textarea_set_one_line(ctx->ta1, true);
    lv_obj_set_style_bg_color(ctx->ta1, pal->surface, 0);
    lv_obj_set_style_text_color(ctx->ta1, pal->text, 0);
    lv_obj_set_style_border_color(ctx->ta1, pal->accent, 0);
    lv_obj_add_event_cb(ctx->ta1, on_m_focus, LV_EVENT_FOCUSED, ctx);

    ctx->ta2 = lv_textarea_create(ctx->modal);
    lv_obj_set_pos(ctx->ta2, 8, 44);
    lv_obj_set_size(ctx->ta2, 372, 36);
    lv_textarea_set_one_line(ctx->ta2, true);
    lv_obj_set_style_bg_color(ctx->ta2, pal->surface, 0);
    lv_obj_set_style_text_color(ctx->ta2, pal->text, 0);
    lv_obj_set_style_border_color(ctx->ta2, pal->accent, 0);
    lv_obj_add_event_cb(ctx->ta2, on_m_focus, LV_EVENT_FOCUSED, ctx);

    ctx->kb = lv_keyboard_create(ctx->modal);
    lv_obj_set_size(ctx->kb, NEXA_SCREEN_WIDTH, 228);
    lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(ctx->kb, on_m_kb, LV_EVENT_READY, app);
    lv_obj_add_event_cb(ctx->kb, on_m_kb, LV_EVENT_CANCEL, app);
    lv_obj_add_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);

    refresh_iot_ui(app);
    ctx->timer = lv_timer_create(on_iot_timer, 400, app);
}
