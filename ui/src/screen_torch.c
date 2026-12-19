#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef enum {
    LAMP_OFF = 0,
    LAMP_WHITE,
    LAMP_AMBER,
    LAMP_RED,
    LAMP_SOS
} lamp_mode_t;

typedef struct {
    lamp_mode_t lamp;
    bool beacon_on;
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint32_t step;

    lv_obj_t *lamp_overlay;
    lv_obj_t *lbl_lamp_hint;
    lv_obj_t *preview_dot;
    lv_obj_t *lbl_rgb_val;
    lv_obj_t *sl_r;
    lv_obj_t *sl_g;
    lv_obj_t *sl_b;
    lv_obj_t *btn_beacon;
    lv_timer_t *timer;
} torch_ctx_t;

static void apply_rgb_display(torch_ctx_t *ctx) {
    lv_obj_set_style_bg_color(ctx->preview_dot, lv_color_make(ctx->r, ctx->g, ctx->b), 0);
    char b[32];
    snprintf(b, sizeof(b), "R:%u  G:%u  B:%u", (unsigned)ctx->r, (unsigned)ctx->g, (unsigned)ctx->b);
    lv_label_set_text(ctx->lbl_rgb_val, b);
}

static void apply_rgb(nexa_ui_app_t *app, torch_ctx_t *ctx) {
    app->led_manual_override = true;
    app->last_rgb_r = ctx->r;
    app->last_rgb_g = ctx->g;
    app->last_rgb_b = ctx->b;
    if (app->hal && app->hal->set_rgb) {
        app->hal->set_rgb(app->hal->ctx, ctx->r, ctx->g, ctx->b);
    }
    apply_rgb_display(ctx);
}

static void start_lamp(nexa_ui_app_t *app, lamp_mode_t m) {
    torch_ctx_t *ctx = (torch_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->lamp = m;
    ctx->step = 0;

    if (m == LAMP_WHITE) {
        lv_obj_set_style_bg_color(ctx->lamp_overlay, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_color(ctx->lbl_lamp_hint, lv_color_hex(0x475569), 0);
    } else if (m == LAMP_AMBER) {
        lv_obj_set_style_bg_color(ctx->lamp_overlay, lv_color_hex(0xFFB020), 0);
        lv_obj_set_style_text_color(ctx->lbl_lamp_hint, lv_color_hex(0x3F2700), 0);
    } else if (m == LAMP_RED) {
        lv_obj_set_style_bg_color(ctx->lamp_overlay, lv_color_hex(0xDC2626), 0);
        lv_obj_set_style_text_color(ctx->lbl_lamp_hint, lv_color_hex(0xFEE2E2), 0);
    } else if (m == LAMP_SOS) {
        lv_obj_set_style_bg_color(ctx->lamp_overlay, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_color(ctx->lbl_lamp_hint, lv_color_hex(0x475569), 0);
    }
    if (app->hal && app->hal->set_backlight) {
        app->hal->set_backlight(app->hal->ctx, 100);
    }
    lv_obj_clear_flag(ctx->lamp_overlay, LV_OBJ_FLAG_HIDDEN);
}

static void on_lamp_white(lv_event_t *e) { start_lamp((nexa_ui_app_t *)lv_event_get_user_data(e), LAMP_WHITE); }
static void on_lamp_amber(lv_event_t *e) { start_lamp((nexa_ui_app_t *)lv_event_get_user_data(e), LAMP_AMBER); }
static void on_lamp_red(lv_event_t *e)   { start_lamp((nexa_ui_app_t *)lv_event_get_user_data(e), LAMP_RED); }
static void on_lamp_sos(lv_event_t *e)   { start_lamp((nexa_ui_app_t *)lv_event_get_user_data(e), LAMP_SOS); }

static void on_lamp_exit(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    torch_ctx_t *ctx = (torch_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->lamp = LAMP_OFF;
    lv_obj_add_flag(ctx->lamp_overlay, LV_OBJ_FLAG_HIDDEN);
    if (app->hal && app->hal->set_backlight) {
        app->hal->set_backlight(app->hal->ctx, app->settings.brightness_pct);
    }
}

static void on_rgb_slider(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    torch_ctx_t *ctx = (torch_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->beacon_on = false;
    ctx->r = (uint8_t)lv_slider_get_value(ctx->sl_r);
    ctx->g = (uint8_t)lv_slider_get_value(ctx->sl_g);
    ctx->b = (uint8_t)lv_slider_get_value(ctx->sl_b);
    apply_rgb(app, ctx);
}

static void on_rgb_off(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    torch_ctx_t *ctx = (torch_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->beacon_on = false;
    ctx->r = 0; ctx->g = 0; ctx->b = 0;
    lv_slider_set_value(ctx->sl_r, 0, LV_ANIM_OFF);
    lv_slider_set_value(ctx->sl_g, 0, LV_ANIM_OFF);
    lv_slider_set_value(ctx->sl_b, 0, LV_ANIM_OFF);
    apply_rgb(app, ctx);
}

static void on_toggle_beacon(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    torch_ctx_t *ctx = (torch_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->beacon_on = !ctx->beacon_on;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    nexa_theme_apply_btn(ctx->btn_beacon, pal,
                         ctx->beacon_on ? pal->accent : pal->surface_alt,
                         ctx->beacon_on ? lv_color_hex(0x0B1220) : pal->text);
    if (!ctx->beacon_on) {
        on_rgb_off(e);
    }
}

static void on_torch_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_TORCH) {
        lv_timer_delete(t);
        return;
    }
    torch_ctx_t *ctx = (torch_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->step++;

    if (ctx->lamp == LAMP_SOS) {
        static const uint8_t SOS_PAT[18] = {1,0,1,0,1,0, 1,1,0,1,1,0,1,1,0, 1,0,1};
        bool lit = SOS_PAT[ctx->step % 18U] != 0;
        lv_obj_set_style_bg_color(ctx->lamp_overlay,
                                  lit ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x000000), 0);
    }

    if (ctx->beacon_on) {
        uint32_t ph = ctx->step % 6U;
        if (ph == 0 || ph == 2) {
            ctx->r = 0; ctx->g = 50; ctx->b = 60;
        } else {
            ctx->r = 0; ctx->g = 0; ctx->b = 0;
        }
        apply_rgb(app, ctx);
    }
}

void nexa_screen_torch_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    torch_ctx_t *ctx = (torch_ctx_t *)calloc(1, sizeof(torch_ctx_t));
    ctx->r = app->last_rgb_r;
    ctx->g = app->last_rgb_g;
    ctx->b = app->last_rgb_b;
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Screen Flashlight Card */
    lv_obj_t *left = lv_obj_create(root);
    lv_obj_set_pos(left, 8, 8);
    lv_obj_set_size(left, 206, 268);
    nexa_theme_apply_card(left, pal, true);
    lv_obj_remove_flag(left, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lh = lv_label_create(left);
    lv_label_set_text(lh, "SCREEN FLASHLIGHT");
    lv_obj_set_style_text_font(lh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lh, pal->accent, 0);
    lv_obj_set_pos(lh, 2, 0);

    const struct { const char *lbl; lv_color_t bg; lv_color_t fg; lv_event_cb_t cb; } lamps[4] = {
        { "White 100%",   lv_color_hex(0xF8FAFC), lv_color_hex(0x0B1220), on_lamp_white },
        { "Warm Amber",   lv_color_hex(0xF59E0B), lv_color_hex(0x0B1220), on_lamp_amber },
        { "Night Red",    lv_color_hex(0xDC2626), lv_color_hex(0xFFFFFF), on_lamp_red },
        { "Tactical SOS", lv_color_hex(0x1F2D46), lv_color_hex(0x22D3EE), on_lamp_sos }
    };

    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = lv_button_create(left);
        lv_obj_set_pos(b, 2, 28 + i * 54);
        lv_obj_set_size(b, 184, 46);
        nexa_theme_apply_btn(b, pal, lamps[i].bg, lamps[i].fg);
        lv_obj_add_event_cb(b, lamps[i].cb, LV_EVENT_CLICKED, app);
        lv_obj_t *bl = lv_label_create(b);
        lv_label_set_text(bl, lamps[i].lbl);
        lv_obj_set_style_text_font(bl, &lv_font_montserrat_14, 0);
        lv_obj_center(bl);
    }

    /* Right WS2812B RGB Mixer Card */
    lv_obj_t *right = lv_obj_create(root);
    lv_obj_set_pos(right, 222, 8);
    lv_obj_set_size(right, 250, 268);
    nexa_theme_apply_card(right, pal, false);
    lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *rh = lv_label_create(right);
    lv_label_set_text(rh, "WS2812B RGB (GPIO40)");
    lv_obj_set_style_text_font(rh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(rh, pal->accent, 0);
    lv_obj_set_pos(rh, 2, 0);

    ctx->preview_dot = lv_obj_create(right);
    lv_obj_remove_style_all(ctx->preview_dot);
    lv_obj_set_pos(ctx->preview_dot, 204, 0);
    lv_obj_set_size(ctx->preview_dot, 24, 24);
    lv_obj_set_style_radius(ctx->preview_dot, 12, 0);
    lv_obj_set_style_bg_opa(ctx->preview_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ctx->preview_dot, pal->border, 0);
    lv_obj_set_style_border_width(ctx->preview_dot, 1, 0);

    ctx->lbl_rgb_val = lv_label_create(right);
    lv_obj_set_pos(ctx->lbl_rgb_val, 2, 26);
    lv_obj_set_style_text_font(ctx->lbl_rgb_val, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_rgb_val, pal->text, 0);

    const struct { const char *n; lv_color_t col; uint8_t init; lv_obj_t **out; } chs[3] = {
        { "R", lv_color_hex(0xEF4444), ctx->r, &ctx->sl_r },
        { "G", lv_color_hex(0x10B981), ctx->g, &ctx->sl_g },
        { "B", lv_color_hex(0x3B82F6), ctx->b, &ctx->sl_b }
    };
    for (int i = 0; i < 3; i++) {
        int y = 54 + i * 44;
        lv_obj_t *lbl = lv_label_create(right);
        lv_label_set_text(lbl, chs[i].n);
        lv_obj_set_pos(lbl, 2, y);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(lbl, chs[i].col, 0);

        lv_obj_t *sl = lv_slider_create(right);
        lv_obj_set_pos(sl, 36, y + 3);
        lv_obj_set_size(sl, 184, 12);
        lv_slider_set_range(sl, 0, 128);
        lv_slider_set_value(sl, chs[i].init, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(sl, pal->surface_alt, LV_PART_MAIN);
        lv_obj_set_style_bg_color(sl, chs[i].col, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(sl, pal->text, LV_PART_KNOB);
        lv_obj_add_event_cb(sl, on_rgb_slider, LV_EVENT_VALUE_CHANGED, app);
        *chs[i].out = sl;
    }

    ctx->btn_beacon = lv_button_create(right);
    lv_obj_set_pos(ctx->btn_beacon, 2, 198);
    lv_obj_set_size(ctx->btn_beacon, 128, 44);
    nexa_theme_apply_btn(ctx->btn_beacon, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(ctx->btn_beacon, on_toggle_beacon, LV_EVENT_CLICKED, app);
    lv_obj_t *lbc = lv_label_create(ctx->btn_beacon);
    lv_label_set_text(lbc, "Beacon Pulse");
    lv_obj_set_style_text_font(lbc, &lv_font_montserrat_12, 0);
    lv_obj_center(lbc);

    lv_obj_t *btn_off = lv_button_create(right);
    lv_obj_set_pos(btn_off, 138, 198);
    lv_obj_set_size(btn_off, 90, 44);
    nexa_theme_apply_btn(btn_off, pal, pal->surface_alt, pal->warn);
    lv_obj_add_event_cb(btn_off, on_rgb_off, LV_EVENT_CLICKED, app);
    lv_obj_t *lof = lv_label_create(btn_off);
    lv_label_set_text(lof, "LED Off");
    lv_obj_set_style_text_font(lof, &lv_font_montserrat_12, 0);
    lv_obj_center(lof);

    /* Fullscreen lamp overlay */
    ctx->lamp_overlay = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->lamp_overlay);
    lv_obj_set_pos(ctx->lamp_overlay, 0, 0);
    lv_obj_set_size(ctx->lamp_overlay, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_style_bg_opa(ctx->lamp_overlay, LV_OPA_COVER, 0);
    lv_obj_add_flag(ctx->lamp_overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ctx->lamp_overlay, on_lamp_exit, LV_EVENT_CLICKED, app);
    ctx->lbl_lamp_hint = lv_label_create(ctx->lamp_overlay);
    lv_label_set_text(ctx->lbl_lamp_hint, "Tap anywhere to close lamp");
    lv_obj_set_style_text_font(ctx->lbl_lamp_hint, &lv_font_montserrat_14, 0);
    lv_obj_align(ctx->lbl_lamp_hint, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_obj_add_flag(ctx->lamp_overlay, LV_OBJ_FLAG_HIDDEN);

    apply_rgb_display(ctx);
    ctx->timer = lv_timer_create(on_torch_timer, 200, app);
}
