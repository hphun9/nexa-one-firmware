#include "nexa_ui/ui_app.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    lv_obj_t *canvas, *hint;
    uint64_t last_seen;
    uint32_t frame;
    bool tracking, exit_armed;
    uint64_t exit_start;
    lv_obj_t *exit_label;
    unsigned count;
    nexa_gesture_t start, gestures[8];
    uint32_t pixels[480 * 320 / 2];
} mirror_t;

bool nexa_mirror_boot(nexa_ui_app_t *app, uint64_t held_ms) {
    if (held_ms < 3000 || app->current_screen != NEXA_SCREEN_MIRROR || app->wake_guard.asleep) return false;
    nexa_ui_navigate(app, NEXA_SCREEN_LAUNCHER);
    return true;
}

/* The top-right control belongs to the panel, even when Linux is offline.
 * Act only on release so the same finger cannot activate a launcher item. */
static void local_exit(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING &&
        code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    if (app->current_screen != NEXA_SCREEN_MIRROR || !app->screen_ctx) return;
    mirror_t *v = app->screen_ctx;
    lv_indev_t *dev = lv_indev_active();
    lv_point_t pt = {-1, -1};
    if (dev) lv_indev_get_point(dev, &pt);
    int w=app->pocket_portrait?320:480;
    if (code == LV_EVENT_PRESS_LOST || app->wake_guard.asleep ||
        pt.x < w-120 || pt.x >= w || pt.y < 0 || pt.y >= 28) {
        v->exit_armed = false;
        lv_label_set_text_static(v->exit_label, "Standard 2s");
        return;
    }
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    if (code == LV_EVENT_PRESSED) {
        v->exit_start = now;
        v->exit_armed = true;
    }
    if (!v->exit_armed) return;
    uint64_t elapsed = now - v->exit_start;
    if (code == LV_EVENT_RELEASED) {
        v->exit_armed = false;
        if (elapsed >= 2000) {
            nexa_ui_navigate(app, NEXA_SCREEN_LAUNCHER);
            return;
        }
        lv_label_set_text_static(v->exit_label, "Standard 2s");
    } else {
        const char *text = elapsed >= 2000 ? "Thả tay" : elapsed >= 1000 ? "Giữ 1s" : "Giữ 2s";
        if (strcmp(lv_label_get_text(v->exit_label),text)) lv_label_set_text_static(v->exit_label,text);
    }
}

/* Queue complete gestures, never unpaired button downs. LVGL has already
 * transformed the touch controller coordinates to the current viewport. */
static void panel_input(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    mirror_t *v = app->screen_ctx;
    if (!v || app->current_screen != NEXA_SCREEN_MIRROR || app->wake_guard.asleep) return;
    lv_indev_t *dev = lv_indev_active();
    if (!dev || !v->frame || code == LV_EVENT_PRESS_LOST) { v->tracking = false; return; }
    lv_point_t p;
    lv_indev_get_point(dev, &p);
    if (p.x < 0 || p.y < 0 || p.x >= (app->pocket_portrait?320:480) || p.y >= (app->pocket_portrait?480:320)) { v->tracking = false; return; }
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    if (code == LV_EVENT_PRESSED) {
        v->tracking = true;
        v->start = (nexa_gesture_t){.at=now, .x=p.x, .y=p.y};
    } else if (v->tracking) {
        v->tracking = false;
        if (v->count >= 8) return;
        nexa_gesture_t g = v->start;
        int dx = abs(p.x-g.x), dy = abs(p.y-g.y);
        uint64_t elapsed = now-g.at;
        g.to_x=p.x; g.to_y=p.y; g.at=now;
        if (dx < 10 && dy < 10) g.kind = elapsed >= 550 ? 'R' : 'C';
        else g.kind = (dy > dx && elapsed < 550) ? 'S' : 'D';
        v->gestures[v->count++] = g;
    }
}

bool nexa_mirror_pop(nexa_ui_app_t *app, uint32_t session, nexa_gesture_t *out) {
    uint32_t frame;
    if (!session || nexa_mirror_get(app,&frame) != session || !frame) return false;
    mirror_t *v = app->screen_ctx;
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    while (v->count) {
        *out = v->gestures[0];
        memmove(v->gestures, v->gestures+1, --v->count * sizeof(*out));
        if (now-out->at < 1800) return true;
    }
    return false;
}

static void rotate_pocket(lv_event_t *e) {
    nexa_ui_app_t *app=lv_event_get_user_data(e);
    if (app->current_screen!=NEXA_SCREEN_MIRROR || app->wake_guard.asleep) return;
    app->pocket_portrait=!app->pocket_portrait;
    nexa_ui_navigate(app,NEXA_SCREEN_MIRROR);
}

void nexa_mirror_build(nexa_ui_app_t *app) {
    lv_obj_t *root = app->content_area;
    mirror_t *v = calloc(1, sizeof(*v));
    if (!v) { nexa_ui_navigate(app, NEXA_SCREEN_LAUNCHER); return; }
    app->screen_ctx = v;
    /* Bit 30 selects 320x480; low bits identify a fresh session on rotation. */
    uint32_t serial=(app->mirror_session+1U)&0x3fffffffU;
    app->mirror_session=(serial?serial:1U)|(app->pocket_portrait?0x40000000U:0U);
    int w=app->pocket_portrait?320:480,h=app->pocket_portrait?480:320;
    v->canvas = lv_canvas_create(root);
    lv_canvas_set_buffer(v->canvas, v->pixels, w, h, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(v->canvas, 0, 0);
    v->hint = lv_obj_create(root);
    lv_obj_remove_style_all(v->hint);
    lv_obj_set_size(v->hint, w,h);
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
    lv_label_set_text(desc,"Đang chờ hình qua cổng USB HOST...\n\nGiữ Standard 2 giây rồi thả để về Home");
    lv_obj_set_width(desc,w-22);
    lv_obj_align(desc, LV_ALIGN_CENTER, 0, 18);
    lv_obj_add_flag(v->canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(v->canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(v->canvas, panel_input, LV_EVENT_ALL, app);

    lv_obj_t *exit_btn = lv_obj_create(root);
    lv_obj_remove_style_all(exit_btn);
    lv_obj_set_size(exit_btn,120,28);
    lv_obj_set_pos(exit_btn,w-120,0);
    lv_obj_set_style_bg_color(exit_btn,lv_color_hex(0x165354),0);
    lv_obj_set_style_bg_opa(exit_btn,LV_OPA_COVER,0);
    lv_obj_set_style_radius(exit_btn,6,0);
    lv_obj_remove_flag(exit_btn, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_flag(exit_btn, LV_OBJ_FLAG_CLICKABLE);
    v->exit_label = lv_label_create(exit_btn);
    lv_obj_set_style_text_font(v->exit_label,&nexa_vi_14,0);
    lv_obj_set_style_text_color(v->exit_label,lv_color_hex(0x87efdb),0);
    lv_label_set_text_static(v->exit_label,"Standard 2s");
    lv_obj_center(v->exit_label);
    lv_obj_add_event_cb(exit_btn,local_exit,LV_EVENT_ALL,app);
    lv_obj_t *turn=lv_button_create(root);
    lv_obj_set_size(turn,48,28);
    lv_obj_set_pos(turn,w-172,0);
    lv_obj_set_style_bg_color(turn,lv_color_hex(0x165354),0);
    lv_obj_set_style_shadow_width(turn,0,0);
    lv_obj_set_style_pad_all(turn,0,0);
    lv_obj_t *ico=lv_label_create(turn);
    lv_label_set_text_static(ico,LV_SYMBOL_REFRESH);
    lv_obj_center(ico);
    lv_obj_add_event_cb(turn,rotate_pocket,LV_EVENT_CLICKED,app);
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
    v->tracking = false;
    v->count = 0;
    v->frame = 0;
    lv_obj_invalidate(v->canvas);
    lv_obj_remove_flag(v->hint, LV_OBJ_FLAG_HIDDEN);
}