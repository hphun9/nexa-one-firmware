#include "nexa_ui/ui_app.h"
#include "nexa/games_engine.h"
#include <stdio.h>
#include <stdlib.h>

#define SNAKE_CELL 14

typedef struct {
    int game_id; /* 0 = Snake, 1 = 2048 */
    nexa_snake_t snake;
    nexa_2048_t g2048;

    lv_obj_t *btn_tabs[2];
    lv_obj_t *snake_canvas;
    lv_obj_t *g2048_box;
    lv_obj_t *tiles[4][4];
    lv_obj_t *tile_lbls[4][4];
    lv_obj_t *lbl_score;
    lv_obj_t *lbl_best;
    lv_obj_t *lbl_over;
    lv_timer_t *timer;
} games_ctx_t;

static void draw_snake_canvas(games_ctx_t *ctx, const nexa_palette_t *pal) {
    lv_draw_buf_t *db = lv_canvas_get_draw_buf(ctx->snake_canvas);
    if (!db || !db->data) return;
    uint16_t *px = (uint16_t *)db->data;
    uint32_t stride = db->header.stride / 2U;
    uint16_t c_bg = lv_color_to_u16(pal->surface_alt);
    uint16_t c_grid = lv_color_to_u16(pal->surface);
    uint16_t c_head = lv_color_to_u16(pal->accent);
    uint16_t c_body = lv_color_to_u16(pal->ok);
    uint16_t c_food = lv_color_to_u16(pal->warn);

    for (int y = 0; y < NEXA_SNAKE_H; y++) {
        for (int x = 0; x < NEXA_SNAKE_W; x++) {
            uint16_t col = c_bg;
            if (x == ctx->snake.food_x && y == ctx->snake.food_y) {
                col = c_food;
            } else {
                for (uint16_t i = 0; i < ctx->snake.len; i++) {
                    if (ctx->snake.x[i] == x && ctx->snake.y[i] == y) {
                        col = (i == 0) ? c_head : c_body;
                        break;
                    }
                }
            }
            for (int sy = 0; sy < SNAKE_CELL; sy++) {
                for (int sx = 0; sx < SNAKE_CELL; sx++) {
                    uint16_t pcol = (sx == 0 || sy == 0) ? c_grid : col;
                    px[(uint32_t)(y * SNAKE_CELL + sy) * stride + (uint32_t)(x * SNAKE_CELL + sx)] = pcol;
                }
            }
        }
    }
    lv_obj_invalidate(ctx->snake_canvas);
}

static lv_color_t color_for_2048(uint16_t v, const nexa_palette_t *pal) {
    switch (v) {
        case 0:    return pal->surface_alt;
        case 2:    return lv_color_hex(0x1E293B);
        case 4:    return lv_color_hex(0x1E3A5F);
        case 8:    return lv_color_hex(0x0E7490);
        case 16:   return lv_color_hex(0x0284C7);
        case 32:   return lv_color_hex(0xD97706);
        case 64:   return lv_color_hex(0xEA580C);
        case 128:  return lv_color_hex(0x059669);
        default:   return pal->accent;
    }
}

static void refresh_games_ui(nexa_ui_app_t *app) {
    games_ctx_t *ctx = (games_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    for (int i = 0; i < 2; i++) {
        bool act = (ctx->game_id == i);
        nexa_theme_apply_btn(ctx->btn_tabs[i], pal,
                             act ? pal->accent_dim : pal->surface_alt,
                             act ? pal->accent : pal->text_muted);
    }

    char b[48];
    if (ctx->game_id == 0) {
        lv_obj_clear_flag(ctx->snake_canvas, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(ctx->g2048_box, LV_OBJ_FLAG_HIDDEN);
        draw_snake_canvas(ctx, pal);
        snprintf(b, sizeof(b), "Score: %u", (unsigned)ctx->snake.score);
        lv_label_set_text(ctx->lbl_score, b);
        snprintf(b, sizeof(b), "Best: %u", (unsigned)ctx->snake.best_score);
        lv_label_set_text(ctx->lbl_best, b);
        lv_label_set_text(ctx->lbl_over, ctx->snake.game_over ? "GAME OVER" : "Playing");
        lv_obj_set_style_text_color(ctx->lbl_over, ctx->snake.game_over ? pal->danger : pal->ok, 0);
    } else {
        lv_obj_add_flag(ctx->snake_canvas, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(ctx->g2048_box, LV_OBJ_FLAG_HIDDEN);
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                uint16_t v = ctx->g2048.grid[r][c];
                lv_obj_set_style_bg_color(ctx->tiles[r][c], color_for_2048(v, pal), 0);
                if (v == 0) {
                    lv_label_set_text(ctx->tile_lbls[r][c], "");
                } else {
                    char tb[8];
                    snprintf(tb, sizeof(tb), "%u", (unsigned)v);
                    lv_label_set_text(ctx->tile_lbls[r][c], tb);
                }
            }
        }
        snprintf(b, sizeof(b), "Score: %u", (unsigned)ctx->g2048.score);
        lv_label_set_text(ctx->lbl_score, b);
        snprintf(b, sizeof(b), "Best: %u", (unsigned)ctx->g2048.best_score);
        lv_label_set_text(ctx->lbl_best, b);
        lv_label_set_text(ctx->lbl_over, ctx->g2048.game_over ? "NO MOVES" : "Playing");
        lv_obj_set_style_text_color(ctx->lbl_over, ctx->g2048.game_over ? pal->danger : pal->ok, 0);
    }
}

static void save_best_scores(nexa_ui_app_t *app, games_ctx_t *ctx) {
    if (!app->hal->nvs_set_i32) return;
    (void)app->hal->nvs_set_i32(app->hal->ctx, "snk_best", (int32_t)ctx->snake.best_score);
    (void)app->hal->nvs_set_i32(app->hal->ctx, "g2048_best", (int32_t)ctx->g2048.best_score);
    if (app->hal->nvs_commit) (void)app->hal->nvs_commit(app->hal->ctx);
}

static void on_game_tab(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    games_ctx_t *ctx = (games_ctx_t *)app->screen_ctx;
    ctx->game_id = (int)(uintptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    refresh_games_ui(app);
}

static void on_dpad(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    games_ctx_t *ctx = (games_ctx_t *)app->screen_ctx;
    nexa_dir_t d = (nexa_dir_t)(uintptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    if (ctx->game_id == 0) {
        nexa_snake_set_dir(&ctx->snake, d);
    } else {
        if (nexa_2048_move(&ctx->g2048, d)) {
            save_best_scores(app, ctx);
        }
    }
    refresh_games_ui(app);
}

static void on_restart_game(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    games_ctx_t *ctx = (games_ctx_t *)app->screen_ctx;
    uint32_t seed = (uint32_t)(app->hal->monotonic_ms(app->hal->ctx) ^ 0xA5A5U);
    if (ctx->game_id == 0) {
        nexa_snake_init(&ctx->snake, seed, ctx->snake.best_score);
    } else {
        nexa_2048_init(&ctx->g2048, seed, ctx->g2048.best_score);
    }
    refresh_games_ui(app);
}

static void on_games_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_GAMES) {
        lv_timer_delete(t);
        return;
    }
    games_ctx_t *ctx = (games_ctx_t *)app->screen_ctx;
    if (ctx && ctx->game_id == 0 && !ctx->snake.game_over) {
        uint32_t prev_b = ctx->snake.best_score;
        nexa_snake_step(&ctx->snake);
        if (ctx->snake.best_score > prev_b) save_best_scores(app, ctx);
        refresh_games_ui(app);
    }
}

static lv_obj_t *g_btn(lv_obj_t *p, int x, int y, int w, int h, const char *txt,
                        const nexa_palette_t *pal, lv_color_t bg, lv_color_t fg,
                        lv_event_cb_t cb, nexa_ui_app_t *app, uintptr_t udata) {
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

static void on_canvas_delete(lv_event_t *e) {
    void *buf = lv_event_get_user_data(e);
    free(buf);
}

void nexa_screen_games_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    games_ctx_t *ctx = (games_ctx_t *)calloc(1, sizeof(games_ctx_t));
    app->screen_ctx = ctx;

    int32_t s_best = 0, g_best = 0;
    if (app->hal->nvs_get_i32) {
        (void)app->hal->nvs_get_i32(app->hal->ctx, "snk_best", &s_best);
        (void)app->hal->nvs_get_i32(app->hal->ctx, "g2048_best", &g_best);
    }
    uint32_t seed = (uint32_t)(app->hal->monotonic_ms(app->hal->ctx) + 123U);
    nexa_snake_init(&ctx->snake, seed, (uint32_t)(s_best > 0 ? s_best : 0));
    nexa_2048_init(&ctx->g2048, seed ^ 0x55AAU, (uint32_t)(g_best > 0 ? g_best : 0));

    lv_obj_t *root = app->content_area;

    /* Left Board Area */
    lv_obj_t *board = lv_obj_create(root);
    lv_obj_set_pos(board, 8, 8);
    lv_obj_set_size(board, 250, 268);
    nexa_theme_apply_card(board, pal, true);
    lv_obj_remove_flag(board, LV_OBJ_FLAG_SCROLLABLE);

    ctx->btn_tabs[0] = g_btn(board, 2, 0, 110, 28, "Snake", pal, pal->accent_dim, pal->accent, on_game_tab, app, 0);
    ctx->btn_tabs[1] = g_btn(board, 118, 0, 110, 28, "2048", pal, pal->surface_alt, pal->text, on_game_tab, app, 1);

    ctx->snake_canvas = lv_canvas_create(board);
    uint16_t *snake_fb = (uint16_t *)calloc(
        (size_t)(NEXA_SNAKE_W * SNAKE_CELL) * (size_t)(NEXA_SNAKE_H * SNAKE_CELL),
        sizeof(uint16_t));
    if (snake_fb) {
        lv_canvas_set_buffer(ctx->snake_canvas, snake_fb,
                             NEXA_SNAKE_W * SNAKE_CELL, NEXA_SNAKE_H * SNAKE_CELL,
                             LV_COLOR_FORMAT_RGB565);
        lv_obj_add_event_cb(ctx->snake_canvas, on_canvas_delete, LV_EVENT_DELETE, snake_fb);
    }
    lv_obj_set_size(ctx->snake_canvas, NEXA_SNAKE_W * SNAKE_CELL, NEXA_SNAKE_H * SNAKE_CELL);
    lv_obj_set_pos(ctx->snake_canvas, 3, 42);

    ctx->g2048_box = lv_obj_create(board);
    lv_obj_remove_style_all(ctx->g2048_box);
    lv_obj_set_pos(ctx->g2048_box, 12, 38);
    lv_obj_set_size(ctx->g2048_box, 204, 204);
    lv_obj_remove_flag(ctx->g2048_box, LV_OBJ_FLAG_SCROLLABLE);

    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            lv_obj_t *t = lv_obj_create(ctx->g2048_box);
            lv_obj_remove_style_all(t);
            lv_obj_set_pos(t, c * 51, r * 51);
            lv_obj_set_size(t, 47, 47);
            lv_obj_set_style_radius(t, 6, 0);
            lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
            ctx->tiles[r][c] = t;

            lv_obj_t *tl = lv_label_create(t);
            lv_obj_set_style_text_font(tl, &lv_font_montserrat_16, 0);
            lv_obj_set_style_text_color(tl, lv_color_hex(0xFFFFFF), 0);
            lv_obj_center(tl);
            ctx->tile_lbls[r][c] = tl;
        }
    }

    /* Right Controls */
    lv_obj_t *ctrl = lv_obj_create(root);
    lv_obj_set_pos(ctrl, 266, 8);
    lv_obj_set_size(ctrl, 206, 268);
    nexa_theme_apply_card(ctrl, pal, false);
    lv_obj_remove_flag(ctrl, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_score = lv_label_create(ctrl);
    lv_obj_set_pos(ctx->lbl_score, 4, 2);
    lv_obj_set_style_text_font(ctx->lbl_score, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ctx->lbl_score, pal->accent, 0);

    ctx->lbl_best = lv_label_create(ctrl);
    lv_obj_set_pos(ctx->lbl_best, 4, 24);
    lv_obj_set_style_text_font(ctx->lbl_best, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_best, pal->text_muted, 0);

    ctx->lbl_over = lv_label_create(ctrl);
    lv_obj_set_pos(ctx->lbl_over, 4, 42);
    lv_obj_set_style_text_font(ctx->lbl_over, &lv_font_montserrat_12, 0);

    g_btn(ctrl, 64, 66, 58, 44, LV_SYMBOL_UP, pal, pal->surface_alt, pal->accent, on_dpad, app, NEXA_DIR_UP);
    g_btn(ctrl, 4, 114, 58, 44, LV_SYMBOL_LEFT, pal, pal->surface_alt, pal->accent, on_dpad, app, NEXA_DIR_LEFT);
    g_btn(ctrl, 124, 114, 58, 44, LV_SYMBOL_RIGHT, pal, pal->surface_alt, pal->accent, on_dpad, app, NEXA_DIR_RIGHT);
    g_btn(ctrl, 64, 162, 58, 44, LV_SYMBOL_DOWN, pal, pal->surface_alt, pal->accent, on_dpad, app, NEXA_DIR_DOWN);
    g_btn(ctrl, 4, 214, 178, 32, "Restart", pal, pal->accent_dim, pal->accent, on_restart_game, app, 0);

    refresh_games_ui(app);
    ctx->timer = lv_timer_create(on_games_timer, 240, app);
}
