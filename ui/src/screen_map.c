#include "nexa_ui/ui_app.h"
#include "nexa/osm_tiles.h"
#include "nexa/vietnam_map.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    HEADER = 48,
    MAX_LABELS = 18,
    PAGE_SIZE = 10,
    OSM_CACHE_SLOTS = 6,
    OSM_TILE_BYTES = NEXA_OSM_TILE_SIZE * NEXA_OSM_TILE_SIZE * 2
};

typedef struct { int x,y,score;char name[48];lv_obj_t *btn; } city_hit_t;
#define CITY_PATH "/maps/HCM099.BIN"
#define CITY_BLOCK 49152
#define CITY_SIDE 2048
#define CITY_SLOTS 9

typedef struct {
    int id;
    unsigned tick;
    uint8_t data[CITY_BLOCK];
} city_block_t;
typedef struct {
    uint8_t index[98304];
    uint32_t count, directory, directory_crc, base, size;
    unsigned clock;
    city_block_t cache[CITY_SLOTS];
} city_t;

typedef struct {
    bool valid;
    bool missing;
    uint8_t zoom;
    int32_t tx;
    int32_t ty;
    uint32_t lru_seq;
    uint16_t px[NEXA_OSM_TILE_SIZE * NEXA_OSM_TILE_SIZE];
} osm_tile_slot_t;

typedef struct {
    nexa_ui_app_t *app;
    nexa_map_t view;
    city_t city;
    city_hit_t hit[12];
    int hits;
    lv_obj_t *find, *dialog, *field, *notice, *keys, *north;
    const nexa_palette_t *pal;
    const nexa_place_t *selected;
    unsigned turns;
    lv_point_t last;
    bool dragged;

    lv_obj_t *canvas, *zoom_in, *zoom_out, *zoom, *info, *scale;
    lv_obj_t *btn_osm, *lbl_osm;
    lv_obj_t *labels[MAX_LABELS];
    lv_area_t bounds[MAX_LABELS];
    const nexa_place_t *shown[MAX_LABELS];
    int used, page, zoom_y;
    bool show_center;
    lv_obj_t *next, *hint;
    lv_obj_t *picker, *page_label, *entries[PAGE_SIZE];

    bool has_target;
    char target_name[48];
    double target_lat;
    double target_lon;

    /* MicroSD OSM street tile mode */
    bool has_osm_sd;
    bool osm_mode, zoom_limit;
    lv_obj_t *title;
    uint8_t osm_zoom;
    double osm_lat;
    double osm_lon;
    uint32_t lru_clock;
    osm_tile_slot_t tiles[OSM_CACHE_SLOTS];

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

static void draw_dot(map_ctx_t *ctx, int px, int py, int r, uint16_t fill, uint16_t rim) {
    int w = ctx->view.width;
    int h = ctx->view.height;
    for (int y = -r; y <= r; ++y) {
        int yy = py + y;
        if (yy < 0 || yy >= h) continue;
        for (int x = -r; x <= r; ++x) {
            int xx = px + x;
            if (xx < 0 || xx >= w) continue;
            int d = x * x + y * y;
            if (d <= r * r) {
                ctx->pixels[yy * w + xx] = d <= (r - 1) * (r - 1) ? fill : rim;
            }
        }
    }
}

/* The tip, not the centre of the head, is the selected coordinate. */
static void pin(map_ctx_t *ctx, int x, int y) {
    const uint16_t red=lv_color_to_u16(lv_color_hex(0xEF3949));
    const uint16_t edge=lv_color_to_u16(lv_color_white());
    for (int j=0;j<17;j++) {
        int half=(j*9+8)/17;
        for (int i=-half;i<=half;i++) {
            int px=x+i,py=y-j;
            if (px>=0 && px<ctx->view.width && py>=0 && py<ctx->view.height)
                ctx->pixels[py*ctx->view.width+px]=abs(i)==half ? edge : red;
        }
    }
    draw_dot(ctx,x,y-17,11,red,edge);
    draw_dot(ctx,x,y-17,4,edge,edge);
}

static void marker(map_ctx_t *ctx, nexa_pixel_t p, bool selected) {
    if (selected) return; /* drawn last as a pin */
    int r = 3;
    uint16_t fill = lv_color_to_u16(ctx->pal->text);
    uint16_t rim = lv_color_to_u16(ctx->pal->bg);
    draw_dot(ctx, p.x, p.y, r, fill, rim);
}

static bool probe_osm_sd(nexa_ui_app_t *app) {
    if (!app || !app->hal || !app->hal->sd_is_mounted || !app->hal->sd_file_exists) return false;
    if (!app->hal->sd_is_mounted(app->hal->ctx)) return false;
    static const uint8_t ZOOMS[] = { 12, 13, 14, 10, 8, 7, 6 };
    for (size_t i = 0; i < sizeof(ZOOMS) / sizeof(ZOOMS[0]); i++) {
        int32_t wx = 0, wy = 0;
        nexa_osm_latlon_to_world_px(10.7725, 106.6980, ZOOMS[i], &wx, &wy);
        char path[64];
        snprintf(path, sizeof(path), "/maps/%u/%ld/%ld.r565",
                 (unsigned)ZOOMS[i], (long)(wx >> 8), (long)(wy >> 8));
        if (app->hal->sd_file_exists(app->hal->ctx, path)) {
            return true;
        }
    }
    return false;
}

static const osm_tile_slot_t *fetch_osm_tile(map_ctx_t *ctx, uint8_t zoom, int32_t tx, int32_t ty) {
    int32_t max_t = 1L << zoom;
    if (tx < 0 || ty < 0 || tx >= max_t || ty >= max_t) return NULL;

    for (int i = 0; i < OSM_CACHE_SLOTS; i++) {
        if ((ctx->tiles[i].valid || ctx->tiles[i].missing) &&
            ctx->tiles[i].zoom == zoom && ctx->tiles[i].tx == tx && ctx->tiles[i].ty == ty) {
            ctx->tiles[i].lru_seq = ++ctx->lru_clock;
            return ctx->tiles[i].valid ? &ctx->tiles[i] : NULL;
        }
    }

    int slot_idx = 0;
    uint32_t oldest = UINT32_MAX;
    for (int i = 0; i < OSM_CACHE_SLOTS; i++) {
        if (!ctx->tiles[i].valid && !ctx->tiles[i].missing) {
            slot_idx = i;
            break;
        }
        if (ctx->tiles[i].lru_seq < oldest) {
            oldest = ctx->tiles[i].lru_seq;
            slot_idx = i;
        }
    }

    osm_tile_slot_t *slot = &ctx->tiles[slot_idx];
    slot->valid = false;
    slot->missing = true;
    slot->zoom = zoom;
    slot->tx = tx;
    slot->ty = ty;
    slot->lru_seq = ++ctx->lru_clock;

    if (!ctx->app || !ctx->app->hal || !ctx->app->hal->sd_read_file_chunk) return NULL;

    char path[64];
    snprintf(path, sizeof(path), "/maps/%u/%ld/%ld.r565", (unsigned)zoom, (long)tx, (long)ty);
    size_t nread = 0;
    uint32_t total = 0;
    if (ctx->app->hal->sd_read_file_chunk(ctx->app->hal->ctx, path, 0,
                                          (uint8_t *)slot->px, OSM_TILE_BYTES,
                                          &nread, &total) == NEXA_OK &&
        nread == OSM_TILE_BYTES) {
        slot->valid = true;
        slot->missing = false;
        return slot;
    }
    return NULL;
}

static bool fits(map_ctx_t *ctx, lv_area_t box) {
    int w = ctx->view.width, h = ctx->view.height;
    if (box.x1 < 4 || box.x2 >= w-4 || box.y1 < 2 || box.y2 >= h-2) return false;
    if (box.x1 < 40 && box.y1 < 44) return false;
    int scale_top = h - ((ctx->selected || ctx->show_center || ctx->has_target) ? 56 : 36);
    if (box.x1 < 110 && box.y2 >= scale_top) return false;
    if (ctx->show_center && !ctx->selected && box.x1 < w/2+8 && box.x2 > w/2-8 &&
        box.y1 < h/2+8 && box.y2 > h/2-8) return false;
    if (box.x2 >= w-60 && box.y1 < ctx->zoom_y+88 && box.y2 > ctx->zoom_y-54) return false;
    if ((ctx->selected || ctx->show_center || ctx->has_target) && box.y2 >= h-26) return false;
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
    bool left_first = !ctx->view.zoom && (place->point.lon < 105000 ||
                       (place->point.lat > 15000 && place->point.lat < 17000 && place->point.lon < 110000));
    for (int attempt = 0; attempt < 2; ++attempt) {
        int side = attempt ^ left_first;
        int x = side == 0 ? p.x+7 : p.x-width-7;
        lv_area_t box = {x, p.y-8, x+width, p.y+8};
        if (side == 0) box.x1 = p.x-4;
        else box.x2 = p.x+4;
        if (!fits(ctx, box)) continue;
        if (!selected && (ctx->selected || ctx->show_center) &&
            box.x1 < ctx->view.width/2+13 && box.x2 > ctx->view.width/2-13 &&
            box.y1 < ctx->view.height/2 && box.y2 > ctx->view.height/2-30) continue;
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

#include "map_city.inc"

/* Zoom only to actual tiles at the focus. Adjacent gaps may use a parent. */
static bool native_center(map_ctx_t *ctx, int z) {
    if(z>=15 && city_here(ctx))return true;
    int32_t x=0,y=0;
    nexa_osm_latlon_to_world_px(ctx->osm_lat,ctx->osm_lon,(uint8_t)z,&x,&y);
    return fetch_osm_tile(ctx,(uint8_t)z,x>>8,y>>8)!=NULL;
}
static void snap_native(map_ctx_t *ctx) {
    ctx->zoom_limit=false;
    for (int z=ctx->osm_zoom;z>=NEXA_OSM_MIN_ZOOM;--z)
        if (native_center(ctx,z)) { ctx->osm_zoom=(uint8_t)z; return; }
    for (int z=ctx->osm_zoom+1;z<=NEXA_OSM_MAX_ZOOM;++z)
        if (native_center(ctx,z)) { ctx->osm_zoom=(uint8_t)z; return; }
}
static uint16_t interpolate(uint16_t a,uint16_t b,unsigned f,unsigned n) {
    unsigned rb=((a&0xf81fu)*(n-f)+(b&0xf81fu)*f)/n;
    unsigned g=((a&0x07e0u)*(n-f)+(b&0x07e0u)*f)/n;
    return (uint16_t)((rb&0xf81fu)|(g&0x07e0u));
}
static void render_osm_pixels(map_ctx_t *ctx) {
    int w = ctx->view.width;
    int h = ctx->view.height;
    int32_t cwx = 0, cwy = 0;
    nexa_osm_latlon_to_world_px(ctx->osm_lat, ctx->osm_lon, ctx->osm_zoom, &cwx, &cwy);

    int32_t wx0 = cwx - w / 2;
    int32_t wy0 = cwy - h / 2;
    int32_t wx1 = wx0 + w - 1;
    int32_t wy1 = wy0 + h - 1;

    uint16_t bg_c = lv_color_to_u16(ctx->pal->bg);
    uint16_t grid_c = lv_color_to_u16(ctx->pal->surface);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            bool g = (((wx0 + x) & 31) == 0 || ((wy0 + y) & 31) == 0);
            ctx->pixels[y * w + x] = g ? grid_c : bg_c;
        }
    }

    int32_t tx0 = wx0 >> 8;
    int32_t ty0 = wy0 >> 8;
    int32_t tx1 = wx1 >> 8;
    int32_t ty1 = wy1 >> 8;

    for (int32_t ty = ty0; ty <= ty1; ty++) {
        for (int32_t tx = tx0; tx <= tx1; tx++) {
            int32_t tile_wx = tx * 256;
            int32_t tile_wy = ty * 256;
            int sx0 = tile_wx - wx0;
            int sy0 = tile_wy - wy0;

            int rx0 = sx0 < 0 ? 0 : sx0;
            int ry0 = sy0 < 0 ? 0 : sy0;
            int rx1 = (sx0 + 256) > w ? w : (sx0 + 256);
            int ry1 = (sy0 + 256) > h ? h : (sy0 + 256);

            const osm_tile_slot_t *tile = fetch_osm_tile(ctx, ctx->osm_zoom, tx, ty);
            if (tile) {
                for (int dy = ry0; dy < ry1; dy++) {
                    int py = dy - sy0;
                    const uint16_t *src = &tile->px[py * 256 + (rx0 - sx0)];
                    uint16_t *dst = &ctx->pixels[dy * w + rx0];
                    memcpy(dst, src, (size_t)(rx1 - rx0) * sizeof(uint16_t));
                }
            } else {
                /* Fallback up to 2 parent zoom levels with integer upscaling */
                for (uint8_t up = 1; up <= 2 && ctx->osm_zoom >= up + NEXA_OSM_MIN_ZOOM; up++) {
                    const osm_tile_slot_t *pt = fetch_osm_tile(ctx, (uint8_t)(ctx->osm_zoom - up),
                                                               tx >> up, ty >> up);
                    if (!pt) continue;
                    int shift = up;
                    int sub_mask = (1 << up) - 1;
                    int sub_x = (tx & sub_mask) * (256 >> up);
                    int sub_y = (ty & sub_mask) * (256 >> up);
                    for (int dy = ry0; dy < ry1; dy++) {
                        int py = sub_y + ((dy - sy0) >> shift);
                        const uint16_t *prow = &pt->px[py * 256];
                        uint16_t *dst = &ctx->pixels[dy * w];
                        for (int dx = rx0; dx < rx1; dx++) {
                            int px=sub_x+((dx-sx0)>>shift), nx=px<255?px+1:px;
                            const uint16_t *next=py<255?prow+256:prow;
                            unsigned f=(dx-sx0)&sub_mask,n=1U<<shift;
                            dst[dx]=interpolate(interpolate(prow[px],prow[nx],f,n),
                                interpolate(next[px],next[nx],f,n),(dy-sy0)&sub_mask,n);
                        }
                    }
                    break;
                }
            }
        }
    }
}

static void redraw(map_ctx_t *ctx) {
    nexa_map_t *v = &ctx->view;
    const nexa_palette_t *pal = ctx->pal;
    char text[96];

    if (ctx->osm_mode) {
        for (int i = 0; i < MAX_LABELS; ++i) lv_obj_add_flag(ctx->labels[i], LV_OBJ_FLAG_HIDDEN);
        ctx->used=0;
        if(ctx->osm_zoom>=15 && city_here(ctx)) {
            if(!city_draw(ctx)) {
                ctx->city.count=0;ctx->osm_zoom=14;snap_native(ctx);
                for(int i=0;i<MAX_LABELS;i++)lv_obj_add_flag(ctx->labels[i],LV_OBJ_FLAG_HIDDEN);
                render_osm_pixels(ctx);
            }
        } else render_osm_pixels(ctx);
        snprintf(text, sizeof(text), "OSM z%u%s", (unsigned)ctx->osm_zoom,ctx->zoom_limit?" MAX":"");
        lv_label_set_text(ctx->zoom, text);
        if (ctx->lbl_osm) lv_label_set_text(ctx->lbl_osm, "Vector");
    } else {
        if(ctx->city.size)for(int i=0;i<MAX_LABELS;i++) {
            lv_obj_set_style_text_font(ctx->labels[i],&lv_font_montserrat_12,0);
            lv_obj_set_style_text_color(ctx->labels[i],pal->text,0);
            lv_obj_set_style_bg_color(ctx->labels[i],pal->surface,0);
        }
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

        snprintf(text, sizeof(text), "Offline %dx", 1 << v->zoom);
        lv_label_set_text(ctx->zoom, text);
        if (ctx->lbl_osm) lv_label_set_text(ctx->lbl_osm, "OSM SD");
    }

    /* Draw destination target pin */
    double tlat = 0.0, tlon = 0.0;
    const char *tname = NULL;
    if (ctx->has_target) {
        tlat = ctx->target_lat;
        tlon = ctx->target_lon;
        tname = ctx->target_name;
    } else if (ctx->selected) {
        tlat = (double)ctx->selected->point.lat / 1000.0;
        tlon = (double)ctx->selected->point.lon / 1000.0;
        tname = ctx->selected->name;
    }
    if (tname) {
        int px = 0, py = 0;
        if (ctx->osm_mode) {
            int32_t cwx = 0, cwy = 0, twx = 0, twy = 0;
            nexa_osm_latlon_to_world_px(ctx->osm_lat, ctx->osm_lon, ctx->osm_zoom, &cwx, &cwy);
            nexa_osm_latlon_to_world_px(tlat, tlon, ctx->osm_zoom, &twx, &twy);
            px = v->width / 2 + (twx - cwx);
            py = v->height / 2 + (twy - cwy);
        } else {
            nexa_pixel_t gp = nexa_map_project(v, (nexa_geo_t){(int32_t)llround(tlat * 1000.0), (int32_t)llround(tlon * 1000.0)});
            px = gp.x; py = gp.y;
        }
        if (ctx->has_target || ctx->selected) {
            pin(ctx,px,py);
        }
    }

    bool detail = ctx->selected || ctx->show_center || ctx->has_target || ctx->osm_mode;
    if (detail) {
        if (!ctx->selected && !ctx->has_target && (ctx->show_center || ctx->osm_mode)) {
            pin(ctx,v->width/2,v->height/2);
        }
        if (tname && !ctx->osm_mode && ctx->selected && !ctx->has_target) {
            nexa_geo_t c = ctx->selected->point;
            snprintf(text, sizeof(text), "%s   %d.%03d N   %d.%03d E",
                     ctx->selected->name, (int)c.lat / 1000, (int)c.lat % 1000,
                     (int)c.lon / 1000, (int)c.lon % 1000);
        } else if (tname) {
            if(ctx->osm_mode && ctx->city.count && ctx->has_target)
                snprintf(text,sizeof(text),"%s",tname);
            else snprintf(text, sizeof(text), "%s   %.4f N   %.4f E", tname, tlat, tlon);
        } else if (ctx->osm_mode) {
            snprintf(text, sizeof(text), "Center   %.4f N   %.4f E", ctx->osm_lat, ctx->osm_lon);
        } else {
            nexa_geo_t c = v->center;
            snprintf(text, sizeof(text), "Center   %d.%03d N   %d.%03d E",
                     (int)c.lat / 1000, (int)c.lat % 1000, (int)c.lon / 1000, (int)c.lon % 1000);
        }
        lv_obj_set_style_max_width(ctx->info,v->width-8,0);
        lv_label_set_long_mode(ctx->info,LV_LABEL_LONG_DOT);
        lv_label_set_text(ctx->info, text);
        lv_obj_remove_flag(ctx->info, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(ctx->info, LV_OBJ_FLAG_HIDDEN);
    }

    int y = v->height - (detail ? 33 : 10);
    if (ctx->osm_mode) {
        double m_per_px = 156543.03 * cos(ctx->osm_lat * 3.14159265 / 180.0) / (double)(1UL << ctx->osm_zoom);
        int target_m = 1000;
        if (ctx->osm_zoom >= 18) target_m = 50;
        else if (ctx->osm_zoom == 17) target_m = 100;
        else if (ctx->osm_zoom >= 15) target_m = 200;
        else if (ctx->osm_zoom >= 13) target_m = 500;
        else if (ctx->osm_zoom >= 11) target_m = 2000;
        else if (ctx->osm_zoom >= 9) target_m = 10000;
        else target_m = 50000;
        int len = (int)llround((double)target_m / (m_per_px > 0.01 ? m_per_px : 1.0));
        if (len < 20) len = 20;
        if (len > 100) len = 100;
        if (target_m >= 1000) snprintf(text, sizeof(text), "~%d km", target_m / 1000);
        else snprintf(text, sizeof(text), "~%d m", target_m);
        lv_label_set_text(ctx->scale, text);
        lv_obj_set_pos(ctx->scale, 12, y - 20);
        for (int x = 0; x <= len; ++x) {
            int height = (x == 0 || x == len) ? 6 : 2;
            for (int j = 0; j < height; ++j)
                ctx->pixels[(y - j) * v->width + 12 + x] = lv_color_to_u16(pal->text_muted);
        }
        lv_obj_set_state(ctx->zoom_in, LV_STATE_DISABLED, ctx->osm_zoom >= NEXA_OSM_MAX_ZOOM);
        lv_obj_set_state(ctx->zoom_out, LV_STATE_DISABLED, ctx->osm_zoom <= NEXA_OSM_MIN_ZOOM && !ctx->has_osm_sd);
    } else {
        int km = 400 >> v->zoom;
        int length = nexa_map_scale_pixels(v, km);
        snprintf(text, sizeof(text), "~%d km", km);
        lv_label_set_text(ctx->scale, text);
        lv_obj_set_pos(ctx->scale, 12, y - 20);
        for (int x = 0; x <= length; ++x) {
            int height = (x == 0 || x == length) ? 6 : 2;
            for (int j = 0; j < height; ++j)
                ctx->pixels[(y - j) * v->width + 12 + x] = lv_color_to_u16(pal->text_muted);
        }
        lv_obj_set_state(ctx->zoom_in, LV_STATE_DISABLED, v->zoom == NEXA_MAP_MAX_ZOOM && !ctx->has_osm_sd);
        lv_obj_set_state(ctx->zoom_out, LV_STATE_DISABLED, v->zoom == 0);
    }

    bool show=ctx->osm_mode && ctx->city.count;
    if(ctx->find)lv_obj_set_flag(ctx->find,LV_OBJ_FLAG_HIDDEN,!show);
    lv_obj_set_flag(ctx->north,LV_OBJ_FLAG_HIDDEN,show);
    lv_obj_invalidate(ctx->canvas);
}

#include "map_find.inc"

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
        if (ctx->osm_mode) {
            int32_t wx = 0, wy = 0;
            nexa_osm_latlon_to_world_px(ctx->osm_lat, ctx->osm_lon, ctx->osm_zoom, &wx, &wy);
            wx -= dx;
            wy -= dy;
            nexa_osm_world_px_to_latlon(wx, wy, ctx->osm_zoom, &ctx->osm_lat, &ctx->osm_lon);
        } else {
            nexa_map_pan(&ctx->view, dx, dy);
        }
        redraw(ctx);
    } else if (code == LV_EVENT_RELEASED && ctx->osm_mode) {
        if (!ctx->dragged && pt.x>=0 && pt.x<ctx->view.width && pt.y>=0 && pt.y<ctx->view.height) {
            int32_t x=0,y=0;
            nexa_osm_latlon_to_world_px(ctx->osm_lat,ctx->osm_lon,ctx->osm_zoom,&x,&y);
            nexa_osm_world_px_to_latlon(x+pt.x-ctx->view.width/2,y+pt.y-ctx->view.height/2,
                                      ctx->osm_zoom,&ctx->osm_lat,&ctx->osm_lon);
            ctx->selected=NULL;ctx->has_target=false;
        }
        snap_native(ctx);redraw(ctx);
    } else if (code == LV_EVENT_RELEASED && !ctx->dragged && !ctx->osm_mode) {
        for (int i = 0; i < ctx->used; ++i) {
            lv_area_t b = ctx->bounds[i];
            if (pt.x >= b.x1 - 4 && pt.x <= b.x2 + 4 && pt.y >= b.y1 - 4 && pt.y <= b.y2 + 4) {
                ctx->selected = ctx->shown[i];
                ctx->has_target = false;
                nexa_map_focus(&ctx->view, ctx->selected->point);
                redraw(ctx);
                return;
            }
        }
        if(pt.x<0 || pt.x>=ctx->view.width || pt.y<0 || pt.y>=ctx->view.height) return;
        ctx->selected=NULL;
        ctx->has_target=false;
        ctx->show_center=true;
        nexa_map_pan(&ctx->view,ctx->view.width/2-pt.x,ctx->view.height/2-pt.y);
        redraw(ctx);
    }
}

static void on_zoom(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *ctx = app->screen_ctx;
    bool zin = (lv_event_get_target(e) == ctx->zoom_in);
    if (ctx->osm_mode) {
        int step=zin?1:-1,z=ctx->osm_zoom+step;
        while (z>=NEXA_OSM_MIN_ZOOM && z<=NEXA_OSM_MAX_ZOOM && !native_center(ctx,z)) z+=step;
        ctx->zoom_limit=z>NEXA_OSM_MAX_ZOOM;
        if (z>=NEXA_OSM_MIN_ZOOM && !ctx->zoom_limit) ctx->osm_zoom=(uint8_t)z;
        else if (!zin) {
            ctx->osm_mode = false;
            nexa_map_focus(&ctx->view, (nexa_geo_t){
                (int32_t)llround(ctx->osm_lat * 1000.0),
                (int32_t)llround(ctx->osm_lon * 1000.0)});
        }
    } else {
        if (zin && ctx->view.zoom == NEXA_MAP_MAX_ZOOM && ctx->has_osm_sd) {
            ctx->osm_mode = true;
            ctx->osm_zoom = 11;
            ctx->osm_lat = (double)ctx->view.center.lat / 1000.0;
            ctx->osm_lon = (double)ctx->view.center.lon / 1000.0;
            snap_native(ctx);
        } else {
            nexa_map_zoom(&ctx->view, zin ? 1 : -1);
            if (!ctx->view.zoom) {
                ctx->selected = NULL;
                ctx->show_center = false;
            }
        }
    }
    redraw(ctx);
}

static void on_fit(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *ctx = app->screen_ctx;
    ctx->osm_mode = false;
    nexa_map_fit(&ctx->view);
    ctx->selected = NULL;
    ctx->has_target = false;
    ctx->show_center = false;
    redraw(ctx);
}

static void on_toggle_osm(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *ctx = app->screen_ctx;
    if (!ctx || !ctx->has_osm_sd) return;
    ctx->osm_mode = !ctx->osm_mode;
    if (ctx->osm_mode) {
        if (ctx->has_target) {
            ctx->osm_lat = ctx->target_lat;
            ctx->osm_lon = ctx->target_lon;
            ctx->osm_zoom = 13;
        } else if (ctx->selected) {
            ctx->osm_lat = (double)ctx->selected->point.lat / 1000.0;
            ctx->osm_lon = (double)ctx->selected->point.lon / 1000.0;
            ctx->osm_zoom = 12;
        } else {
            /* Default to TP.HCM street view when OSM toggled without GPS fix */
            ctx->osm_lat = 10.7725;
            ctx->osm_lon = 106.6980;
            ctx->osm_zoom = city_here(ctx)?17:13;
        }
        snap_native(ctx);
    }
    redraw(ctx);
}

static void layout(nexa_ui_app_t *app) {
    map_ctx_t *ctx = app->screen_ctx;
    nexa_ui_rotate(app, ctx->turns);
    int w = lv_display_get_horizontal_resolution(NULL);
    int h = lv_display_get_vertical_resolution(NULL);
    lv_obj_set_size(app->content_area, w, h);
    if (ctx->hint) {
        if (w < h || ctx->has_osm_sd) lv_obj_add_flag(ctx->hint, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(ctx->hint, LV_OBJ_FLAG_HIDDEN);
    }
    if (ctx->btn_osm) {
        lv_obj_set_pos(ctx->btn_osm,w<h?55:160,4);
        lv_obj_set_height(ctx->btn_osm,w<h?24:40);
        lv_obj_set_pos(ctx->zoom,56,w<h?29:25);
        if(w<h) lv_obj_add_flag(ctx->title,LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(ctx->title,LV_OBJ_FLAG_HIDDEN);
    }
    ctx->view.width = w;
    ctx->view.height = h - HEADER;
    lv_canvas_set_buffer(ctx->canvas, ctx->pixels, w, h - HEADER, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_size(ctx->canvas, w, h - HEADER);
    ctx->zoom_y = w < h ? 72 : ctx->view.height / 2;
    lv_obj_set_pos(ctx->zoom_in, w - 54, HEADER + ctx->zoom_y - 49);
    lv_obj_set_pos(ctx->zoom_out, w - 54, HEADER + ctx->zoom_y + 3);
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
        ctx->selected = nexa_map_place(ctx->page * PAGE_SIZE + i);
        if (!ctx->selected) return;
        ctx->has_target = false;
        if (ctx->osm_mode) {
            ctx->osm_lat = (double)ctx->selected->point.lat / 1000.0;
            ctx->osm_lon = (double)ctx->selected->point.lon / 1000.0;
            ctx->osm_zoom = 12;
            snap_native(ctx);
        } else {
            nexa_map_focus(&ctx->view, ctx->selected->point);
        }
        lv_obj_add_flag(ctx->picker, LV_OBJ_FLAG_HIDDEN);
        redraw(ctx);
        return;
    }
}

static void update_page(map_ctx_t *ctx) {
    lv_label_set_text_fmt(ctx->page_label, "Places   %d / %d", ctx->page + 1, page_count());
    for (int i = 0; i < PAGE_SIZE; ++i) {
        lv_obj_t *btn = ctx->entries[i];
        const nexa_place_t *p = nexa_map_place(ctx->page * PAGE_SIZE + i);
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
        lv_obj_set_pos(ctx->entries[i], 6 + i % 2 * (w / 2), HEADER + i / 2 * row);
        lv_obj_set_size(ctx->entries[i], w / 2 - 12, row - 6);
    }
    update_page(ctx);
    lv_obj_remove_flag(ctx->picker, LV_OBJ_FLAG_HIDDEN);
}


void nexa_screen_map_build(nexa_ui_app_t *app) {
    lv_obj_t *root = app->content_area;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    button(app, root, LV_SYMBOL_HOME, 4, 4, 44, 40, on_home);
    int32_t width = lv_display_get_horizontal_resolution(NULL);
    int32_t height = lv_display_get_vertical_resolution(NULL);
    if (!((width == NEXA_SCREEN_WIDTH && height == NEXA_SCREEN_HEIGHT) ||
          (width == NEXA_SCREEN_HEIGHT && height == NEXA_SCREEN_WIDTH))) {
        label(root, "Unsupported map resolution", 64, 14, pal->warn);
        return;
    }
    map_ctx_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) {
        label(root, "Map memory unavailable", 64, 14, pal->warn);
        return;
    }
    app->screen_ctx = ctx;
    ctx->app = app;
    ctx->turns=app->portrait?1U:0U;
    ctx->pal = pal;
    ctx->has_osm_sd = city_open(ctx) || probe_osm_sd(app);
    nexa_map_fit(&ctx->view);

    if (app->map_pending_target) {
        app->map_pending_target = false;
        ctx->has_target = true;
        snprintf(ctx->target_name, sizeof(ctx->target_name), "%s", app->map_target_name);
        ctx->target_lat = app->map_target_lat;
        ctx->target_lon = app->map_target_lon;
        if (ctx->has_osm_sd) {
            ctx->osm_mode = true;
            ctx->osm_lat = ctx->target_lat;
            ctx->osm_lon = ctx->target_lon;
            ctx->osm_zoom = 13;
            snap_native(ctx);
        } else {
            nexa_map_focus(&ctx->view, (nexa_geo_t){
                (int32_t)llround(ctx->target_lat * 1000.0),
                (int32_t)llround(ctx->target_lon * 1000.0)});
        }
    }

    lv_obj_t *title = ctx->title = label(root, "Vietnam", 56, 5, pal->text);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    ctx->zoom = label(root, "", 56, 25, pal->accent);
    ctx->hint = label(root, "Drag or tap a place", 155, 16, pal->text_muted);

    if (ctx->has_osm_sd) {
        ctx->btn_osm = button(app, root, "OSM SD", 160, 4, 72, 40, on_toggle_osm);
        ctx->lbl_osm = lv_obj_get_child(ctx->btn_osm, 0);
    }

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
    ctx->north=label(ctx->canvas, LV_SYMBOL_UP "\nN", 16, 8, pal->accent);
    ctx->scale = label(ctx->canvas, "", 0, 0, pal->text_muted);
    ctx->info = label(root, "", 0, 0, pal->warn);
    lv_obj_set_style_bg_color(ctx->info, pal->surface, 0);
    lv_obj_set_style_bg_opa(ctx->info, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(ctx->info, 4, 0);
    lv_obj_set_style_radius(ctx->info, 4, 0);
    lv_obj_align(ctx->info, LV_ALIGN_BOTTOM_MID, 0, -2);
    ctx->zoom_in = button(app, root, LV_SYMBOL_PLUS, 0, 0, 46, 46, on_zoom);
    ctx->zoom_out = button(app, root, LV_SYMBOL_MINUS, 0, 0, 46, 46, on_zoom);

    if(ctx->city.count){
        ctx->find=button(app,root,"Tìm",5,HEADER+5,62,40,city_find);
        lv_obj_set_style_text_font(lv_obj_get_child(ctx->find,0),&nexa_vi_16,0);
        lv_obj_set_style_text_font(ctx->info,&nexa_vi_14,0);
    }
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