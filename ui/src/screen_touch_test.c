#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    lv_obj_t *lbl_coords;
    lv_obj_t *cursor;
} touch_ctx_t;

static void on_pad_event(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    touch_ctx_t *ctx = (touch_ctx_t *)app->screen_ctx;
    if (!ctx) return;

    lv_indev_t *indev = lv_indev_active();
    if (!indev) return;
    lv_point_t pt;
    lv_indev_get_point(indev, &pt);

    char buf[48];
    snprintf(buf, sizeof(buf), "X: %d   Y: %d", (int)pt.x, (int)pt.y);
    lv_label_set_text(ctx->lbl_coords, buf);

    /* Position dot relative to content_area (starts at y=NEXA_STATUS_BAR_H) */
    int cy = (int)pt.y - NEXA_STATUS_BAR_H - 9;
    int cx = (int)pt.x - 9;
    if (cy < 0) cy = 0;
    lv_obj_set_pos(ctx->cursor, cx, cy);
    lv_obj_clear_flag(ctx->cursor, LV_OBJ_FLAG_HIDDEN);
}

static void on_done(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate(app, NEXA_SCREEN_DIAG);
}

static void add_corner_target(lv_obj_t *parent, int x, int y, const char *txt, const nexa_palette_t *pal) {
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, 36, 36);
    lv_obj_set_style_border_color(box, pal->accent, 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_radius(box, 18, 0);
    lv_obj_add_flag(box, LV_OBJ_FLAG_EVENT_BUBBLE);

    lv_obj_t *l = lv_label_create(box);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(l, pal->accent, 0);
    lv_obj_center(l);
}

void nexa_screen_touch_test_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    touch_ctx_t *ctx = (touch_ctx_t *)calloc(1, sizeof(touch_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *pad = lv_obj_create(app->content_area);
    lv_obj_remove_style_all(pad);
    lv_obj_set_size(pad, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(pad, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(pad, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(pad, on_pad_event, LV_EVENT_PRESSING, app);
    lv_obj_add_event_cb(pad, on_pad_event, LV_EVENT_PRESSED, app);

    add_corner_target(pad, 6, 6, "TL", pal);
    add_corner_target(pad, app->portrait ? 278 : 438, 6, "TR", pal);
    add_corner_target(pad, 6, app->portrait ? 402 : 242, "BL", pal);
    add_corner_target(pad, app->portrait ? 278 : 438, app->portrait ? 402 : 242, "BR", pal);

    ctx->lbl_coords = lv_label_create(pad);
    lv_label_set_text(ctx->lbl_coords, "Tap corners & drag to verify");
    lv_obj_set_style_text_font(ctx->lbl_coords, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ctx->lbl_coords, pal->text, 0);
    lv_obj_align(ctx->lbl_coords, LV_ALIGN_CENTER, 0, -24);

    lv_obj_t *btn_done = lv_button_create(pad);
    lv_obj_set_size(btn_done, 110, 38);
    lv_obj_align(btn_done, LV_ALIGN_CENTER, 0, 24);
    nexa_theme_apply_btn(btn_done, pal, pal->surface, pal->accent);
    lv_obj_add_event_cb(btn_done, on_done, LV_EVENT_CLICKED, app);
    lv_obj_t *ld = lv_label_create(btn_done);
    lv_label_set_text(ld, "Done");
    lv_obj_set_style_text_font(ld, &lv_font_montserrat_14, 0);
    lv_obj_center(ld);

    ctx->cursor = lv_obj_create(pad);
    lv_obj_remove_style_all(ctx->cursor);
    lv_obj_set_size(ctx->cursor, 18, 18);
    lv_obj_set_style_radius(ctx->cursor, 9, 0);
    lv_obj_set_style_bg_color(ctx->cursor, pal->warn, 0);
    lv_obj_set_style_bg_opa(ctx->cursor, LV_OPA_COVER, 0);
    lv_obj_add_flag(ctx->cursor, LV_OBJ_FLAG_HIDDEN);
}