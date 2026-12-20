#include "nexa_ui/ui_app.h"
#include <string.h>

/*
 * Original 16x16 tactical pixel-art companion "Alpha":
 * Legend:
 *  '.' = transparent/bg
 *  'B' = dark chassis border
 *  'S' = body slate
 *  'V' = visor dark glass
 *  'A' = accent eyes/antenna glow
 *  'W' = highlight / white
 *  'M' = amber / warm glow (warning / happy)
 *  'R' = red mic glow (recording)
 */
static const char *ALPHA_IDLE_A[16] = {
    ".......AA.......",
    ".......BB.......",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVVVVVSB..",
    "..BSVAAVVAAVSB..",
    "..BSVAAVVAAVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVVWWWWVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSAASSSSSB..",
    "..B.BSSSSSSB.B..",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_IDLE_B[16] = {
    ".......WW.......",
    ".......BB.......",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVVVVVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVAAVVAAVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVVWWWWVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSAASSSSSB..",
    "..B.BSSSSSSB.B..",
    "....BBB..BBB....",
    "................"
};

/* Same chassis and eyes as idle. Only the two mouth rows open. */
static const char *ALPHA_REPLY[16] = {
    ".......AA.......",
    ".......BB.......",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVVVVVSB..",
    "..BSVAAVVAAVSB..",
    "..BSVAAVVAAVSB..",
    "..BSVVWAAWVVSB..",
    "..BSVVVWWVVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSAASSSSSB..",
    "..B.BSSSSSSB.B..",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_HAPPY[16] = {
    ".M.....AA.....M.",
    ".......BB.......",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVVVVVSB..",
    "..BSVAWVVWAVSB..",
    "..BSVAAVVAAVSB..",
    "..BSVVMMMMVVSB..",
    "..BSVVWWWWVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "..WBSSSSSSSSBW..",
    "..B.BSSMMSSB.B..",
    "....BSSSSSSB....",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_FOCUS[16] = {
    ".......AA.......",
    ".......BB.......",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVVVVVSB..",
    "..BSVAAVVAAVSB..",
    "..BSVWWWWWWVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVVAAAAVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSAASSSSSB..",
    "....BSSSSSSB....",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_REC[16] = {
    ".......RR.......",
    ".......BB.......",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVVVVVSB..",
    "..BSVRRVVRRVSB..",
    "..BSVRRVVRRVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVVWWWWVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSRRSSSSSB..",
    "..B.BSSSSSSB.B..",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_SCAN_0[16] = {
    "....A..AA..A....",
    ".......BB.......",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVVVVVSB..",
    "..BSVAAWVVVVSB..",
    "..BSVAAWVVVVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVVAAAAVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSAASSSSSB..",
    "..B.BSSSSSSB.B..",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_SCAN_1[16] = {
    "..A....WW....A..",
    ".A.....BB.....A.",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVAAWVVSB..",
    "..BSVVVAAWVVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVVWWWWVVSB..",
    "..BSVVAAAAVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSSAAASSSB..",
    "..B.BSSSSSSB.B..",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_SCAN_2[16] = {
    "A......AA......A",
    ".A.....BB.....A.",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVWAAVSB..",
    "..BSVVVVWAAVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVVAAAAVVSB..",
    "...BSSSSSSSSB...",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSSSSAAASB..",
    "..B.BSSSSSSB.B..",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_SCAN_3[16] = {
    "..A....WW....A..",
    "...A...BB...A...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVWWAVVSB..",
    "..BSVVVWWAVVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVVAAAAVVSB..",
    "...BSSSSSSSSB...",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSSAAASSSB..",
    "..B.BSSSSSSB.B..",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_WARN[16] = {
    ".......MM.......",
    ".......BB.......",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVVVVVSB..",
    "..BSVMMVVMMVSB..",
    "..BSVVMMMMVVSB..",
    "..BSVMMVVMMVSB..",
    "..BSVVVVVVVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSMMSSSSSB..",
    "....BSSSSSSB....",
    "....BBB..BBB....",
    "................"
};

static const char *ALPHA_SLEEP[16] = {
    "............MM..",
    ".......BB..M....",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSVVVVVVVVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVAAVVAAVSB..",
    "..BSVVVVVVVVSB..",
    "..BSVVVVVVVVSB..",
    "...BSSSSSSSSB...",
    "....BBBBBBBB....",
    "...BSSSSSSSSB...",
    "..BSSSSSSSSSSB..",
    "....BSSSSSSB....",
    "....BBB..BBB....",
    "................"
};

static void release_canvas(lv_event_t *e) {
    lv_draw_buf_destroy(lv_event_get_user_data(e));
}

lv_obj_t *nexa_alpha_create(lv_obj_t *parent, int scale) {
    if (scale < 1) scale = 1;
    int px = 16 * scale;
    lv_obj_t *canvas = lv_canvas_create(parent);
    lv_draw_buf_t *dbuf = lv_draw_buf_create((uint32_t)px, (uint32_t)px, LV_COLOR_FORMAT_RGB565, 0);
    if (dbuf) {
        lv_canvas_set_draw_buf(canvas, dbuf);
        lv_obj_add_event_cb(canvas, release_canvas, LV_EVENT_DELETE, dbuf);
    }
    lv_obj_set_size(canvas, px, px);
    return canvas;
}

void nexa_alpha_draw(lv_obj_t *canvas, nexa_alpha_state_t state,
                     const nexa_palette_t *pal, uint32_t anim_frame, int scale) {
    if (!canvas || !pal) return;
    lv_draw_buf_t *dbuf = lv_canvas_get_draw_buf(canvas);
    if (!dbuf || !dbuf->data) return;

    const char **sprite = ALPHA_IDLE_A;
    switch (state) {
        case NEXA_ALPHA_BOOT:
        case NEXA_ALPHA_IDLE:
            sprite = ((anim_frame % 6) == 5) ? ALPHA_IDLE_B : ALPHA_IDLE_A;
            break;
        case NEXA_ALPHA_HAPPY:
        case NEXA_ALPHA_DONE:
            sprite = ((anim_frame % 2) == 0) ? ALPHA_HAPPY : ALPHA_IDLE_A;
            break;
        case NEXA_ALPHA_SPEAKING:
            sprite = (anim_frame & 1U) ? ALPHA_IDLE_A : ALPHA_REPLY;
            break;
        case NEXA_ALPHA_FOCUS:
            sprite = ALPHA_FOCUS;
            break;
        case NEXA_ALPHA_RECORDING:
            sprite = ((anim_frame % 2) == 0) ? ALPHA_REC : ALPHA_IDLE_A;
            break;
        case NEXA_ALPHA_SCANNING: {
            static const char **const scan_frames[4] = {
                ALPHA_SCAN_0, ALPHA_SCAN_1, ALPHA_SCAN_2, ALPHA_SCAN_3
            };
            sprite = scan_frames[anim_frame % 4U];
            break;
        }
        case NEXA_ALPHA_WARNING:
            sprite = ALPHA_WARN;
            break;
        case NEXA_ALPHA_SLEEP:
            sprite = ALPHA_SLEEP;
            break;
    }

    void *cache_tag = (void *)((uintptr_t)sprite ^ ((uintptr_t)pal << 3));
    if (lv_obj_get_user_data(canvas) == cache_tag) {
        return;
    }

    uint16_t *pixels = (uint16_t *)dbuf->data;
    uint32_t stride_px = dbuf->header.stride / 2;
    int px_size = 16 * scale;

    uint16_t c_bg = lv_color_to_u16(pal->surface);
    uint16_t c_b  = lv_color_to_u16(lv_color_hex(0x090D16));
    uint16_t c_s  = lv_color_to_u16(pal->surface_alt);
    uint16_t c_v  = lv_color_to_u16(lv_color_hex(0x0A101D));
    uint16_t c_a  = lv_color_to_u16(pal->accent);
    uint16_t c_w  = lv_color_to_u16(pal->text);
    uint16_t c_m  = lv_color_to_u16(pal->warn);
    uint16_t c_r  = lv_color_to_u16(pal->danger);

    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            char ch = sprite[y][x];
            uint16_t col = c_bg;
            switch (ch) {
                case 'B': col = c_b; break;
                case 'S': col = c_s; break;
                case 'V': col = c_v; break;
                case 'A': col = c_a; break;
                case 'W': col = c_w; break;
                case 'M': col = c_m; break;
                case 'R': col = c_r; break;
                default:  col = c_bg; break;
            }
            for (int sy = 0; sy < scale; sy++) {
                int dy = y * scale + sy;
                if (dy >= px_size) continue;
                for (int sx = 0; sx < scale; sx++) {
                    int dx = x * scale + sx;
                    if (dx < px_size) {
                        pixels[(uint32_t)dy * stride_px + (uint32_t)dx] = col;
                    }
                }
            }
        }
    }
    lv_obj_set_user_data(canvas, cache_tag);
    lv_obj_invalidate(canvas);
}

static uint16_t blend_rgb565(lv_color_t a, lv_color_t b, uint8_t t255) {
    uint16_t inv = (uint16_t)(255U - t255);
    uint8_t r = (uint8_t)(((uint16_t)a.red * inv + (uint16_t)b.red * t255) / 255U);
    uint8_t g = (uint8_t)(((uint16_t)a.green * inv + (uint16_t)b.green * t255) / 255U);
    uint8_t bl = (uint8_t)(((uint16_t)a.blue * inv + (uint16_t)b.blue * t255) / 255U);
    return lv_color_to_u16(lv_color_make(r, g, bl));
}

void nexa_orb_draw(lv_obj_t *canvas, nexa_alpha_state_t state,
                   const nexa_palette_t *pal, uint32_t anim_frame, int scale) {
    if (!canvas || !pal) return;
    lv_draw_buf_t *dbuf = lv_canvas_get_draw_buf(canvas);
    if (!dbuf || !dbuf->data) return;

    static const uint8_t ORB_CACHE_TAGS[9][8] = { {0} };
    uint32_t ph = (state == NEXA_ALPHA_SLEEP) ? 0U : (anim_frame & 7U);
    uint32_t st_idx = ((uint32_t)state < 9U) ? (uint32_t)state : 1U;
    void *cache_tag = (void *)&ORB_CACHE_TAGS[st_idx][ph];
    if (lv_obj_get_user_data(canvas) == cache_tag) {
        return;
    }

    static const int8_t BREATHE[8] = { 0, 1, 2, 1, 0, -1, -2, -1 };
    static const int8_t COS8[8]    = { 100, 71, 0, -71, -100, -71, 0, 71 };
    static const int8_t SIN8[8]    = { 0, 71, 100, 71, 0, -71, -100, -71 };

    lv_color_t c_bg = pal->surface;
    lv_color_t c_core = lv_color_hex(0x10A37F); /* ChatGPT teal-emerald glow */
    lv_color_t c_rim  = pal->accent;
    lv_color_t c_hi   = lv_color_hex(0xE8FFF9);

    if (state == NEXA_ALPHA_SCANNING) {
        c_core = pal->accent;
        c_rim  = lv_color_hex(0x10A37F);
        c_hi   = lv_color_hex(0xFFFFFF);
    } else if (state == NEXA_ALPHA_RECORDING) {
        c_core = pal->danger;
        c_rim  = lv_color_hex(0xFF8A80);
        c_hi   = lv_color_hex(0xFFE4E6);
    } else if (state == NEXA_ALPHA_WARNING) {
        c_core = pal->warn;
        c_rim  = lv_color_hex(0xFDE68A);
        c_hi   = lv_color_hex(0xFFFBEB);
    } else if (state == NEXA_ALPHA_HAPPY || state == NEXA_ALPHA_DONE) {
        c_core = lv_color_hex(0x22C55E);
        c_rim  = lv_color_hex(0x38BDF8);
        c_hi   = lv_color_hex(0xFFFFFF);
    } else if (state == NEXA_ALPHA_SLEEP) {
        c_core = lv_color_hex(0x334155);
        c_rim  = lv_color_hex(0x1E293B);
        c_hi   = lv_color_hex(0x64748B);
    }

    int px_size = 16 * scale;
    int cx = px_size / 2;
    int cy = px_size / 2;
    int base_r = (px_size * 34) / 100 + ((BREATHE[ph] * scale) / 3);
    int halo_r = base_r + (px_size * 13) / 100;
    if (state == NEXA_ALPHA_SLEEP) {
        base_r = (px_size * 22) / 100;
        halo_r = base_r + 2;
    }

    /* Specular offset (upper-left quadrant of sphere) */
    int hx = cx - (base_r * 32) / 100;
    int hy = cy - (base_r * 32) / 100;

    /* Orbiting satellite coordinates for active thinking/listening */
    int orb_r = base_r + (px_size * 9) / 100;
    int ox1 = cx + (orb_r * COS8[ph]) / 100;
    int oy1 = cy + (orb_r * SIN8[ph]) / 100;
    int ox2 = cx - (orb_r * COS8[ph]) / 100;
    int oy2 = cy - (orb_r * SIN8[ph]) / 100;
    int dot_r2 = (scale >= 4) ? 10 : 6;

    int base_r2 = base_r * base_r;
    int halo_r2 = halo_r * halo_r;
    int ring_in2 = (base_r - 2) * (base_r - 2);
    int spec_r2 = (base_r * 55) / 100;
    spec_r2 = spec_r2 * spec_r2;

    uint16_t u_bg = lv_color_to_u16(c_bg);
    uint16_t *pixels = (uint16_t *)dbuf->data;
    uint32_t stride_px = dbuf->header.stride / 2;

    for (int y = 0; y < px_size; y++) {
        int dy = y - cy;
        for (int x = 0; x < px_size; x++) {
            int dx = x - cx;
            int d2 = dx * dx + dy * dy;
            uint16_t col = u_bg;

            if (d2 <= base_r2) {
                /* Inside orb sphere: blend core -> rim near edge, plus upper-left specular */
                int edge_t = (d2 * 180) / (base_r2 + 1);
                if (edge_t > 220) edge_t = 220;
                int sdx = x - hx;
                int sdy = y - hy;
                int sd2 = sdx * sdx + sdy * sdy;
                if (sd2 < spec_r2 && state != NEXA_ALPHA_SLEEP) {
                    uint8_t ht = (uint8_t)(210 - (sd2 * 170) / (spec_r2 + 1));
                    col = blend_rgb565(c_core, c_hi, ht);
                } else if (d2 > ring_in2) {
                    col = blend_rgb565(c_core, c_rim, (uint8_t)edge_t);
                } else {
                    col = blend_rgb565(c_core, c_rim, (uint8_t)(edge_t / 2));
                }
            } else if (d2 <= halo_r2) {
                int span = halo_r2 - base_r2;
                int fall = halo_r2 - d2;
                uint8_t alpha = (uint8_t)((fall * 155) / (span + 1));
                col = blend_rgb565(c_bg, c_rim, alpha);
            }

            if (state == NEXA_ALPHA_SCANNING) {
                int adx1 = x - ox1, ady1 = y - oy1;
                int adx2 = x - ox2, ady2 = y - oy2;
                if (adx1 * adx1 + ady1 * ady1 <= dot_r2 ||
                    adx2 * adx2 + ady2 * ady2 <= dot_r2) {
                    col = lv_color_to_u16(c_hi);
                }
            }
            pixels[(uint32_t)y * stride_px + (uint32_t)x] = col;
        }
    }
    lv_obj_set_user_data(canvas, cache_tag);
    lv_obj_invalidate(canvas);
}

void nexa_avatar_draw(const nexa_ui_app_t *app, lv_obj_t *canvas,
                      nexa_alpha_state_t state, const nexa_palette_t *pal,
                      uint32_t anim_frame, int scale) {
    if (nexa_ui_use_orb(app)) {
        nexa_orb_draw(canvas, state, pal, anim_frame, scale);
    } else {
        nexa_alpha_draw(canvas, state, pal, anim_frame, scale);
    }
}