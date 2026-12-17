#include "nexa_ui/ui_app.h"
#include "nexa/vietnam_map.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER = 48, MAX_LABELS = 18, PAGE_SIZE = 10 };

typedef struct {
    nexa_map_t view;
    const nexa_palette_t *pal;
    const nexa_place_t *selected;
    unsigned turns;
    lv_point_t last;
    bool dragged;
    lv_obj_t *canvas, *zoom_in, *zoom_out, *zoom, *info, *scale;
    lv_obj_t *labels[MAX_LABELS];
    lv_area_t bounds[MAX_LABELS];
    const nexa_place_t *shown[MAX_LABELS];
    int used, page, zoom_y;
    bool show_center;
    lv_obj_t *next, *hint;
    lv_obj_t *picker, *page_label, *entries[PAGE_SIZE];
    /* One allocation, released with screen_ctx. Portrait is the larger area. */
    uint16_t pixels[NEXA_SCREEN_HEIGHT * (NEXA_SCREEN_WIDTH - HEADER)];
} map_ctx_t;

static lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y, lv_color_t color) {
    lv_obj_t *obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_style_text_color(obj, color, 0);
    lv_obj_set_style_text_font(obj, &lv_font_montserrat_12, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

static lv_obj_t *button(nexa_ui_app_t *app, lv_obj_t *parent, const char *text,
                        int x, int y, int w, int h, lv_event_cb_t cb) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    nexa_theme_apply_btn(btn, pal, pal->surface_alt, pal->accent);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, app);
    lv_obj_t *txt = lv_label_create(btn);
    lv_label_set_text(txt, text);
    lv_obj_center(txt);
    return btn;
}

static void on_home(lv_event_t *e) {
    nexa_ui_navigate(lv_event_get_user_data(e), NEXA_SCREEN_LAUNCHER);
}

static void marker(map_ctx_t *ctx, nexa_pixel_t p, bool selected) {
    int r = selected ? 5 : 3;
    uint16_t fill = lv_color_to_u16(selected ? ctx->pal->warn : ctx->pal->text);
    uint16_t rim = lv_color_to_u16(ctx->pal->bg);
    for (int y = -r; y <= r; ++y) {
        for (int x = -r; x <= r; ++x) {
            int d = x*x + y*y;
            if (d <= r*r) {
                ctx->pixels[(p.y + y) * ctx->view.width + p.x + x] =
                    d <= (r-1)*(r-1) ? fill : rim;
            }
        }
    }
}

static bool fits(map_ctx_t *ctx, lv_area_t box) {
    int w = ctx->view.width, h = ctx->view.height;
    if (box.x1 < 4 || box.x2 >= w-4 || box.y1 < 2 || box.y2 >= h-2) return false;
    if (box.x1 < 40 && box.y1 < 44) return false;
    int scale_top = h - ((ctx->selected || ctx->show_center) ? 56 : 36);
    if (box.x1 < 110 && box.y2 >= scale_top) return false;
    if (ctx->show_center && !ctx->selected && box.x1 < w/2+8 && box.x2 > w/2-8 &&
        box.y1 < h/2+8 && box.y2 > h/2-8) return false;
    if (box.x2 >= w-60 && box.y1 < ctx->zoom_y+54 && box.y2 > ctx->zoom_y-54) return false;
    if ((ctx->selected || ctx->show_center) && box.y2 >= h-26) return false;
    for (int i = 0; i < ctx->used; ++i) {
        lv_area_t b = ctx->bounds[i];
        if (box.x1 <= b.x2+3 && box.x2 >= b.x1-3 && box.y1 <= b.y2+2 && box.y2 >= b.y1-2)
            return false;
    }
    return true;
}

static void draw_place(map_ctx_t *ctx, const nexa_place_t *place) {
    if (ctx->used == MAX_LABELS) return;
    nexa_pixel_t p = nexa_map_project(&ctx->view, place->point);
    if (p.x < 6 || p.y < 6 || p.x >= ctx->view.width-6 || p.y >= ctx->view.height-6) return;
    int width = lv_text_get_width(place->name, strlen(place->name), &lv_font_montserrat_12, 0) + 6;
    bool selected = ctx->selected == place;
    /* Keep the central coast and the offshore labels apart at 1x. */
    bool left_first = !ctx->view.zoom && (place->point.lon < 105000 ||
                       (place->point.lat > 15000 && place->point.lat < 17000 && place->point.lon < 110000));
    for (int attempt = 0; attempt < 2; ++attempt) {
        int side = attempt ^ left_first;
        int x = side == 0 ? p.x+7 : p.x-width-7;
        lv_area_t box = {x, p.y-8, x+width, p.y+8};
        if (side == 0) box.x1 = p.x-4;
        else box.x2 = p.x+4;
        if (!fits(ctx, box)) continue;
        lv_obj_t *lbl = ctx->labels[ctx->used];
        ctx->bounds[ctx->used] = box;
        ctx->shown[ctx->used++] = place;
        lv_label_set_text_static(lbl, place->name);
        lv_obj_set_pos(lbl, x, p.y-7);
        lv_obj_set_style_text_color(lbl, selected ? ctx->pal->warn : ctx->pal->text, 0);
        lv_obj_remove_flag(lbl, LV_OBJ_FLAG_HIDDEN);
        marker(ctx, p, selected);
        return;
    }
    if (selected) marker(ctx, p, true);
}

static void redraw(map_ctx_t *ctx) {
    nexa_map_t *v = &ctx->view;
    const nexa_palette_t *pal = ctx->pal;
    nexa_map_render(v, ctx->pixels, lv_color_to_u16(pal->bg), lv_color_to_u16(pal->border),
                    lv_color_to_u16(pal->accent_dim), lv_color_to_u16(pal->accent));
    ctx->used = 0;
    if (ctx->selected) draw_place(ctx, ctx->selected);
    for (int z = 0; z <= v->zoom; ++z) {
        for (size_t i = 0; i < nexa_map_place_count(); ++i) {
            const nexa_place_t *place = nexa_map_place(i);
            if (place != ctx->selected && place->min_zoom == z) draw_place(ctx, place);
        }
    }
    for (int i = ctx->used; i < MAX_LABELS; ++i)
        lv_obj_add_flag(ctx->labels[i], LV_OBJ_FLAG_HIDDEN);

    char text[80];
    snprintf(text, sizeof(text), "Offline %dx", 1 << v->zoom);
    lv_label_set_text(ctx->zoom, text);
    bool detail = ctx->selected || ctx->show_center;
    if (detail) {
        nexa_geo_t c = ctx->selected ? ctx->selected->point : v->center;
        if (!ctx->selected) {
            int center = v->width * (v->height/2) + v->width/2;
            for (int i = -6; i <= 6; ++i) {
                ctx->pixels[center+i] = lv_color_to_u16(pal->warn);
                ctx->pixels[center+i*v->width] = lv_color_to_u16(pal->warn);
            }
        }
        snprintf(text, sizeof(text), "%s   %d.%03d N   %d.%03d E", ctx->selected ? ctx->selected->name : "Center",
                 (int)c.lat/1000, (int)c.lat%1000, (int)c.lon/1000, (int)c.lon%1000);
        lv_label_set_text(ctx->info, text);
        lv_obj_remove_flag(ctx->info, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(ctx->info, LV_OBJ_FLAG_HIDDEN);
    }

    int km = 400 >> v->zoom;
    int length = nexa_map_scale_pixels(v, km);
    snprintf(text, sizeof(text), "~%d km", km);
    lv_label_set_text(ctx->scale, text);
    int y = v->height - (detail ? 33 : 10);
    lv_obj_set_pos(ctx->scale, 12, y-20);
    for (int x = 0; x <= length; ++x) {
        int height = (x == 0 || x == length) ? 6 : 2;
        for (int j = 0; j < height; ++j)
            ctx->pixels[(y-j)*v->width + 12+x] = lv_color_to_u16(pal->text_muted);
    }
    lv_obj_set_state(ctx->zoom_in, LV_STATE_DISABLED, v->zoom == NEXA_MAP_MAX_ZOOM);
    lv_obj_set_state(ctx->zoom_out, LV_STATE_DISABLED, v->zoom == 0);
    lv_obj_invalidate(ctx->canvas);
}

static void on_map_touch(lv_event_t *e) {
    map_ctx_t *ctx = lv_event_get_user_data(e);
    lv_indev_t *indev = lv_indev_active();
    if (!indev) return;
    lv_point_t pt;
    lv_indev_get_point(indev, &pt);
    pt.y -= HEADER;
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        ctx->last = pt;
        ctx->dragged = false;
    } else if (code == LV_EVENT_PRESSING) {
        int dx = pt.x - ctx->last.x, dy = pt.y - ctx->last.y;
        if (abs(dx) + abs(dy) < (ctx->dragged ? 2 : 6)) return;
        ctx->dragged = true;
        ctx->show_center = true;
        ctx->last = pt;
        ctx->selected = NULL;
        nexa_map_pan(&ctx->view, dx, dy);
        redraw(ctx);
    } else if (code == LV_EVENT_RELEASED && !ctx->dragged) {
        for (int i = 0; i < ctx->used; ++i) {
            lv_area_t b = ctx->bounds[i];
            if (pt.x >= b.x1-4 && pt.x <= b.x2+4 && pt.y >= b.y1-4 && pt.y <= b.y2+4) {
                ctx->selected = ctx->shown[i];
                nexa_map_focus(&ctx->view, ctx->selected->point);
                redraw(ctx);
                break;
            }
        }
    }
}

static void on_zoom(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *ctx = app->screen_ctx;
    nexa_map_zoom(&ctx->view, lv_event_get_target(e) == ctx->zoom_in ? 1 : -1);
    if (!ctx->view.zoom) {
        ctx->selected = NULL;
        ctx->show_center = false;
    }
    redraw(ctx);
}

static void on_fit(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *ctx = app->screen_ctx;
    nexa_map_fit(&ctx->view);
    ctx->selected = NULL;
    ctx->show_center = false;
    redraw(ctx);
}

static void layout(nexa_ui_app_t *app) {
    map_ctx_t *ctx = app->screen_ctx;
    nexa_ui_rotate(app, ctx->turns);
    int w = lv_display_get_horizontal_resolution(NULL);
    int h = lv_display_get_vertical_resolution(NULL);
    lv_obj_set_size(app->content_area, w, h);
    if (w < h) lv_obj_add_flag(ctx->hint, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(ctx->hint, LV_OBJ_FLAG_HIDDEN);
    ctx->view.width = w;
    ctx->view.height = h - HEADER;
    lv_canvas_set_buffer(ctx->canvas, ctx->pixels, w, h - HEADER, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_size(ctx->canvas, w, h - HEADER);
    ctx->zoom_y = w < h ? 72 : ctx->view.height/2;
    lv_obj_set_pos(ctx->zoom_in, w-54, HEADER+ctx->zoom_y-49);
    lv_obj_set_pos(ctx->zoom_out, w-54, HEADER+ctx->zoom_y+3);
    redraw(ctx);
}

static void on_rotate(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *ctx = app->screen_ctx;
    ctx->turns = (ctx->turns + 1U) % 4U;
    layout(app);
}

static int page_count(void) {
    return (int)(nexa_map_place_count() + PAGE_SIZE - 1) / PAGE_SIZE;
}

static void on_pick(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *ctx = app->screen_ctx;
    for (int i = 0; i < PAGE_SIZE; ++i) {
        if (lv_event_get_target(e) != ctx->entries[i]) continue;
        ctx->selected = nexa_map_place(ctx->page*PAGE_SIZE+i);
        if (!ctx->selected) return;
        nexa_map_focus(&ctx->view, ctx->selected->point);
        lv_obj_add_flag(ctx->picker, LV_OBJ_FLAG_HIDDEN);
        redraw(ctx);
        return;
    }
}

static void update_page(map_ctx_t *ctx) {
    lv_label_set_text_fmt(ctx->page_label, "Places   %d / %d", ctx->page+1, page_count());
    for (int i = 0; i < PAGE_SIZE; ++i) {
        lv_obj_t *btn = ctx->entries[i];
        const nexa_place_t *p = nexa_map_place(ctx->page*PAGE_SIZE+i);
        if (p) {
            lv_label_set_text_static(lv_obj_get_child(btn, 0), p->name);
            lv_obj_remove_flag(btn, LV_OBJ_FLAG_HIDDEN);
        } else lv_obj_add_flag(btn, LV_OBJ_FLAG_HIDDEN);
    }
}

static void on_page(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *ctx = app->screen_ctx;
    lv_obj_t *btn = lv_event_get_target(e);
    int step = btn == ctx->next ? 1 : -1;
    ctx->page = (ctx->page + step + page_count()) % page_count();
    update_page(ctx);
}

static void on_picker(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *ctx = app->screen_ctx;
    if (!lv_obj_has_flag(ctx->picker, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(ctx->picker, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    int w = ctx->view.width, row = ctx->view.height / 5;
    for (int i = 0; i < PAGE_SIZE; ++i) {
        lv_obj_set_pos(ctx->entries[i], 6 + i%2 * (w/2), HEADER + i/2 * row);
        lv_obj_set_size(ctx->entries[i], w/2 - 12, row-6);
    }
    update_page(ctx);
    lv_obj_remove_flag(ctx->picker, LV_OBJ_FLAG_HIDDEN);
}

void nexa_screen_map_build(nexa_ui_app_t *app) {
    lv_obj_t *root = app->content_area;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    button(app, root, LV_SYMBOL_HOME, 4, 4, 44, 40, on_home);
    /* A quarter turn exchanges these dimensions without changing their product. */
    if (lv_display_get_horizontal_resolution(NULL) != NEXA_SCREEN_WIDTH ||
        lv_display_get_vertical_resolution(NULL) != NEXA_SCREEN_HEIGHT) {
        label(root, "Unsupported map resolution", 64, 14, pal->warn);
        return;
    }
    map_ctx_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) {
        label(root, "Map memory unavailable", 64, 14, pal->warn);
        return;
    }
    app->screen_ctx = ctx;
    ctx->pal = pal;
    nexa_map_fit(&ctx->view);
    lv_obj_t *title = label(root, "Vietnam", 56, 5, pal->text);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    ctx->zoom = label(root, "", 56, 25, pal->accent);
    ctx->hint = label(root, "Drag or tap a place", 155, 16, pal->text_muted);
    lv_obj_align(button(app, root, "Places", 0, 0, 70, 40, on_picker), LV_ALIGN_TOP_RIGHT, -112, 4);
    lv_obj_align(button(app, root, "Fit", 0, 0, 48, 40, on_fit), LV_ALIGN_TOP_RIGHT, -58, 4);
    lv_obj_align(button(app, root, LV_SYMBOL_REFRESH, 0, 0, 48, 40, on_rotate), LV_ALIGN_TOP_RIGHT, -4, 4);

    ctx->canvas = lv_canvas_create(root);
    lv_obj_set_pos(ctx->canvas, 0, HEADER);
    lv_obj_add_flag(ctx->canvas, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_remove_flag(ctx->canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(ctx->canvas, on_map_touch, LV_EVENT_PRESSED, ctx);
    lv_obj_add_event_cb(ctx->canvas, on_map_touch, LV_EVENT_PRESSING, ctx);
    lv_obj_add_event_cb(ctx->canvas, on_map_touch, LV_EVENT_RELEASED, ctx);
    for (int i = 0; i < MAX_LABELS; ++i) {
        lv_obj_t *lbl = label(ctx->canvas, "", 0, 0, pal->text);
        lv_obj_set_style_pad_hor(lbl, 3, 0);
        lv_obj_set_style_radius(lbl, 3, 0);
        lv_obj_set_style_bg_color(lbl, pal->surface, 0);
        lv_obj_set_style_bg_opa(lbl, LV_OPA_90, 0);
        ctx->labels[i] = lbl;
    }
    label(ctx->canvas, LV_SYMBOL_UP "\nN", 16, 8, pal->accent);
    ctx->scale = label(ctx->canvas, "", 0, 0, pal->text_muted);
    ctx->info = label(root, "", 0, 0, pal->warn);
    lv_obj_set_style_bg_color(ctx->info, pal->surface, 0);
    lv_obj_set_style_bg_opa(ctx->info, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(ctx->info, 4, 0);
    lv_obj_set_style_radius(ctx->info, 4, 0);
    lv_obj_align(ctx->info, LV_ALIGN_BOTTOM_MID, 0, -2);
    ctx->zoom_in = button(app, root, LV_SYMBOL_PLUS, 0, 0, 46, 46, on_zoom);
    ctx->zoom_out = button(app, root, LV_SYMBOL_MINUS, 0, 0, 46, 46, on_zoom);

    ctx->picker = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->picker);
    lv_obj_set_size(ctx->picker, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(ctx->picker, pal->bg, 0);
    lv_obj_set_style_bg_opa(ctx->picker, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ctx->picker, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ctx->picker, LV_OBJ_FLAG_HIDDEN);
    button(app, ctx->picker, LV_SYMBOL_LEFT, 6, 3, 44, 40, on_page);
    ctx->page_label = label(ctx->picker, "", 60, 15, pal->text);
    ctx->next = button(app, ctx->picker, LV_SYMBOL_RIGHT, 0, 0, 44, 40, on_page);
    lv_obj_align(ctx->next, LV_ALIGN_TOP_RIGHT, -76, 3);
    lv_obj_align(button(app, ctx->picker, "Close", 0, 0, 64, 40, on_picker),
                 LV_ALIGN_TOP_RIGHT, -6, 3);
    for (int i = 0; i < PAGE_SIZE; ++i)
        ctx->entries[i] = button(app, ctx->picker, "", 0, 0, 1, 1, on_pick);
    layout(app);
}
