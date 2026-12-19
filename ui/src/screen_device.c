#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    lv_obj_t *lbl_uptime;
    lv_obj_t *lbl_heap;
    lv_obj_t *lbl_psram;
    lv_obj_t *lbl_flash;
    lv_obj_t *lbl_sd;
    lv_obj_t *lbl_audio;
    lv_obj_t *lbl_rgb_status;
    lv_timer_t *timer;
} device_ctx_t;

typedef struct {
    nexa_ui_app_t *app;
    uint8_t r, g, b;
    const char *label;
} rgb_preset_t;

static rgb_preset_t g_rgb_presets[5];

static void refresh_device(nexa_ui_app_t *app) {
    device_ctx_t *ctx = (device_ctx_t *)app->screen_ctx;
    if (!ctx || !app->hal || !app->hal->get_device_info) return;

    nexa_device_info_t info = {0};
    app->hal->get_device_info(app->hal->ctx, &info);

    char b[64];
    uint32_t s = (uint32_t)(info.uptime_ms / 1000ULL);
    snprintf(b, sizeof(b), "%02u:%02u:%02u", (unsigned)(s / 3600U), (unsigned)((s % 3600U) / 60U), (unsigned)(s % 60U));
    lv_label_set_text(ctx->lbl_uptime, b);

    snprintf(b, sizeof(b), "%u / %u KB",
             (unsigned)(info.heap_free_bytes / 1024U),
             (unsigned)(info.heap_total_bytes / 1024U));
    lv_label_set_text(ctx->lbl_heap, b);

    if (info.psram_total_bytes > 0) {
        snprintf(b, sizeof(b), "%u / %u KB (OPI)",
                 (unsigned)(info.psram_free_bytes / 1024U),
                 (unsigned)(info.psram_total_bytes / 1024U));
    } else {
        snprintf(b, sizeof(b), "Not detected");
    }
    lv_label_set_text(ctx->lbl_psram, b);

    snprintf(b, sizeof(b), "%u MB QSPI", (unsigned)(info.flash_size_bytes / (1024U * 1024U)));
    lv_label_set_text(ctx->lbl_flash, b);

    if (info.sd_mounted) {
        snprintf(b, sizeof(b), "%u / %u MB free",
                 (unsigned)info.sd_free_mb, (unsigned)info.sd_total_mb);
    } else {
        snprintf(b, sizeof(b), "Not mounted");
    }
    lv_label_set_text(ctx->lbl_sd, b);

    lv_label_set_text(ctx->lbl_audio, info.audio_available ? "ES8311 Ready" : "Unavailable");
}

static void on_touch_test_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate(app, NEXA_SCREEN_TOUCH_TEST);
}

static void on_open_diag_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate(app, NEXA_SCREEN_DIAG);
}

static void on_rgb_auto_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    device_ctx_t *ctx = (device_ctx_t *)app->screen_ctx;
    app->led_manual_override = false;
    uint8_t r = 0, g = 0, b = 0;
    app->led_policy_state = nexa_power_compute_led(&app->last_power, &r, &g, &b);
    app->last_rgb_r = r;
    app->last_rgb_g = g;
    app->last_rgb_b = b;
    if (app->hal && app->hal->set_rgb) {
        app->hal->set_rgb(app->hal->ctx, r, g, b);
    }
    if (ctx) {
        lv_label_set_text(ctx->lbl_rgb_status, "LED: Auto Policy");
    }
}

static void on_rgb_btn(lv_event_t *e) {
    rgb_preset_t *p = (rgb_preset_t *)lv_event_get_user_data(e);
    if (!p || !p->app) return;
    nexa_ui_app_t *app = p->app;
    device_ctx_t *ctx = (device_ctx_t *)app->screen_ctx;
    app->led_manual_override = true;
    app->last_rgb_r = p->r;
    app->last_rgb_g = p->g;
    app->last_rgb_b = p->b;
    if (app->hal && app->hal->set_rgb) {
        app->hal->set_rgb(app->hal->ctx, p->r, p->g, p->b);
    }
    if (ctx) {
        char buf[32];
        snprintf(buf, sizeof(buf), "LED: %s", p->label);
        lv_label_set_text(ctx->lbl_rgb_status, buf);
    }
}

static void on_dev_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_DEVICE) {
        lv_timer_delete(t);
        return;
    }
    refresh_device(app);
}

static lv_obj_t *add_kv_row(lv_obj_t *parent, int y, const char *k, const nexa_palette_t *pal) {
    lv_obj_t *lk = lv_label_create(parent);
    lv_label_set_text(lk, k);
    lv_obj_set_pos(lk, 2, y);
    lv_obj_set_style_text_font(lk, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lk, pal->text_muted, 0);

    lv_obj_t *lv = lv_label_create(parent);
    lv_label_set_text(lv, "--");
    lv_obj_set_pos(lv, 90, y);
    lv_obj_set_width(lv, 166);
    lv_label_set_long_mode(lv, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(lv, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lv, pal->text, 0);
    return lv;
}

void nexa_screen_device_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    device_ctx_t *ctx = (device_ctx_t *)calloc(1, sizeof(device_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Hardware Info Card */
    lv_obj_t *info_card = lv_obj_create(root);
    lv_obj_set_pos(info_card, 8, 8);
    lv_obj_set_size(info_card, 278, 268);
    nexa_theme_apply_card(info_card, pal, false);
    lv_obj_remove_flag(info_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lh = lv_label_create(info_card);
    lv_label_set_text(lh, "SYSTEM TELEMETRY");
    lv_obj_set_style_text_font(lh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lh, pal->accent, 0);
    lv_obj_set_pos(lh, 2, 0);

    lv_obj_t *lbl_fw = add_kv_row(info_card, 28, "Firmware", pal);
    lv_label_set_text(lbl_fw, "v" NEXA_FW_VERSION " (ES3C35P)");
    ctx->lbl_uptime = add_kv_row(info_card, 56, "Uptime", pal);
    ctx->lbl_heap   = add_kv_row(info_card, 84, "Int Heap", pal);
    ctx->lbl_psram  = add_kv_row(info_card, 112, "PSRAM", pal);
    ctx->lbl_flash  = add_kv_row(info_card, 140, "Flash", pal);
    ctx->lbl_sd     = add_kv_row(info_card, 168, "microSD", pal);
    ctx->lbl_audio  = add_kv_row(info_card, 196, "Audio", pal);

    lv_obj_t *lbl_note = lv_label_create(info_card);
    lv_label_set_text(lbl_note, "LCD: ST77922 | NFC/IR: Ext Mod (P3/P4)");
    lv_obj_set_pos(lbl_note, 2, 226);
    lv_obj_set_style_text_font(lbl_note, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl_note, pal->text_muted, 0);

    /* Right Diagnostics Panel */
    lv_obj_t *diag_card = lv_obj_create(root);
    lv_obj_set_pos(diag_card, 294, 8);
    lv_obj_set_size(diag_card, 178, 268);
    nexa_theme_apply_card(diag_card, pal, true);
    lv_obj_remove_flag(diag_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ld = lv_label_create(diag_card);
    lv_label_set_text(ld, "HW DIAGNOSTICS");
    lv_obj_set_style_text_font(ld, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ld, pal->accent, 0);
    lv_obj_set_pos(ld, 2, 0);

    lv_obj_t *btn_touch = lv_button_create(diag_card);
    lv_obj_set_pos(btn_touch, 2, 24);
    lv_obj_set_size(btn_touch, 84, 38);
    nexa_theme_apply_btn(btn_touch, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(btn_touch, on_touch_test_btn, LV_EVENT_CLICKED, app);
    lv_obj_t *lt = lv_label_create(btn_touch);
    lv_label_set_text(lt, "Touch");
    lv_obj_set_style_text_font(lt, &lv_font_montserrat_12, 0);
    lv_obj_center(lt);

    lv_obj_t *btn_diag = lv_button_create(diag_card);
    lv_obj_set_pos(btn_diag, 92, 24);
    lv_obj_set_size(btn_diag, 66, 38);
    nexa_theme_apply_btn(btn_diag, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_diag, on_open_diag_btn, LV_EVENT_CLICKED, app);
    lv_obj_t *ldi = lv_label_create(btn_diag);
    lv_label_set_text(ldi, "Diag");
    lv_obj_set_style_text_font(ldi, &lv_font_montserrat_12, 0);
    lv_obj_center(ldi);

    ctx->lbl_rgb_status = lv_label_create(diag_card);
    lv_label_set_text(ctx->lbl_rgb_status, app->led_manual_override ? "LED: Manual" : "LED: Auto Policy");
    lv_obj_set_pos(ctx->lbl_rgb_status, 2, 74);
    lv_obj_set_style_text_font(ctx->lbl_rgb_status, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_rgb_status, pal->text_muted, 0);

    const struct { uint8_t r, g, b; const char *lbl; lv_color_t bg; } presets[5] = {
        { 0,   40,  40,  "Cyan",  lv_color_hex(0x0891B2) },
        { 45,  25,  0,   "Amber", lv_color_hex(0xD97706) },
        { 0,   45,  10,  "Green", lv_color_hex(0x059669) },
        { 45,  0,   0,   "Red",   lv_color_hex(0xDC2626) },
        { 0,   0,   0,   "Off",   lv_color_hex(0x1E293B) }
    };

    for (int i = 0; i < 5; i++) {
        int col = i % 2;
        int row = i / 2;
        int x = 2 + col * 80;
        int y = 98 + row * 46;
        int w = 76;

        lv_obj_t *b = lv_button_create(diag_card);
        lv_obj_set_pos(b, x, y);
        lv_obj_set_size(b, w, 40);
        nexa_theme_apply_btn(b, pal, presets[i].bg, lv_color_hex(0xFFFFFF));

        g_rgb_presets[i] = (rgb_preset_t){ app, presets[i].r, presets[i].g, presets[i].b, presets[i].lbl };
        lv_obj_add_event_cb(b, on_rgb_btn, LV_EVENT_CLICKED, &g_rgb_presets[i]);

        lv_obj_t *bl = lv_label_create(b);
        lv_label_set_text(bl, presets[i].lbl);
        lv_obj_set_style_text_font(bl, &lv_font_montserrat_12, 0);
        lv_obj_center(bl);
    }

    lv_obj_t *b_auto = lv_button_create(diag_card);
    lv_obj_set_pos(b_auto, 82, 190);
    lv_obj_set_size(b_auto, 76, 40);
    nexa_theme_apply_btn(b_auto, pal, pal->surface_alt, pal->ok);
    lv_obj_add_event_cb(b_auto, on_rgb_auto_btn, LV_EVENT_CLICKED, app);
    lv_obj_t *ba_lbl = lv_label_create(b_auto);
    lv_label_set_text(ba_lbl, "Auto");
    lv_obj_set_style_text_font(ba_lbl, &lv_font_montserrat_12, 0);
    lv_obj_center(ba_lbl);

    refresh_device(app);
    ctx->timer = lv_timer_create(on_dev_timer, 500, app);
}
