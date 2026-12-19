#include "nexa_ui/ui_app.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    lv_obj_t *canvas, *hint;
    uint64_t last_seen;
    uint32_t frame;
    uint32_t pixels[480 * 320 / 2];
} mirror_t;

static void leave(lv_event_t *e) {
    nexa_ui_navigate(lv_event_get_user_data(e), NEXA_SCREEN_LAUNCHER);
}

void nexa_mirror_build(nexa_ui_app_t *app) {
    lv_obj_t *root = app->content_area;
    mirror_t *v = calloc(1, sizeof(*v));
    if (!v) { nexa_ui_navigate(app, NEXA_SCREEN_LAUNCHER); return; }
    app->screen_ctx = v;
    if (!++app->mirror_session) ++app->mirror_session;
    v->canvas = lv_canvas_create(root);
    lv_canvas_set_buffer(v->canvas, v->pixels, 480, 320, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(v->canvas, 0, 0);
    v->hint = lv_obj_create(root);
    lv_obj_remove_style_all(v->hint);
    lv_obj_set_size(v->hint, 480, 320);
    lv_obj_remove_flag(v->hint, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *title = lv_label_create(v->hint);
    lv_label_set_text(title, "Radxa Zero 3W");
    lv_obj_set_style_text_color(title, lv_color_hex(0x54e7c6), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -48);
    lv_obj_t *desc = lv_label_create(v->hint);
    lv_obj_set_style_text_color(desc, lv_color_white(), 0);
    lv_obj_set_style_text_font(desc, &nexa_vi_16, 0);
    lv_obj_set_style_text_align(desc, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(desc,"Đang chờ hình qua cổng USB HOST...\n\nChạm màn hình để về Home");
    lv_obj_align(desc, LV_ALIGN_CENTER, 0, 18);
    lv_obj_add_flag(v->canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(v->canvas, leave, LV_EVENT_CLICKED, app);
}

/* All helpers run under the LVGL lock. A frame from a closed view is invalid. */
uint32_t nexa_mirror_get(nexa_ui_app_t *app, uint32_t *last) {
    *last = 0;
    if (app->current_screen != NEXA_SCREEN_MIRROR || !app->screen_ctx || app->wake_guard.asleep) return 0;
    mirror_t *v = app->screen_ctx;
    *last = v->frame;
    return app->mirror_session;
}

bool nexa_mirror_present(nexa_ui_app_t *app, uint32_t session, uint32_t frame,
                         const void *pixels, size_t size) {
    uint32_t previous;
    if (!session || !frame || !pixels || nexa_mirror_get(app, &previous) != session) return false;
    mirror_t *v = app->screen_ctx;
    if (size != sizeof(v->pixels)) return false;
    memcpy(v->pixels, pixels, size);
    v->last_seen = app->hal->monotonic_ms(app->hal->ctx);
    app->wake_guard.last_activity_ms = v->last_seen;
    v->frame = frame;
    lv_obj_add_flag(v->hint, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(v->canvas);
    return true;
}

void nexa_mirror_tick(nexa_ui_app_t *app, uint64_t now) {
    mirror_t *v = app->screen_ctx;
    if (!v || !v->frame || now < v->last_seen || now - v->last_seen < 4500) return;
    memset(v->pixels, 0, sizeof(v->pixels));
    v->frame = 0;
    lv_obj_invalidate(v->canvas);
    lv_obj_remove_flag(v->hint, LV_OBJ_FLAG_HIDDEN);
}
