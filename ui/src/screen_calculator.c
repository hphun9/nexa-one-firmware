#include "nexa_ui/ui_app.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    lv_obj_t *lbl_expr;
    lv_obj_t *lbl_disp;
    lv_obj_t *disp_card;
} calc_ctx_t;

static const char *CALC_KEYS[20] = {
    "C",   "BKSP", "+/-", "/",
    "7",   "8",    "9",   "*",
    "4",   "5",    "6",   "-",
    "1",   "2",    "3",   "+",
    "0",   ".",    "=",   NULL
};

typedef struct {
    nexa_ui_app_t *app;
    int idx;
} calc_key_bind_t;

static calc_key_bind_t g_calc_binds[20];

static void refresh_calc(nexa_ui_app_t *app) {
    calc_ctx_t *ctx = (calc_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    lv_label_set_text(ctx->lbl_expr, app->calc.expr);
    lv_label_set_text(ctx->lbl_disp, app->calc.display);

    if (app->calc.error) {
        lv_obj_set_style_text_color(ctx->lbl_disp, pal->warn, 0);
        lv_obj_set_style_border_color(ctx->disp_card, pal->warn, 0);
    } else {
        lv_obj_set_style_text_color(ctx->lbl_disp, pal->text, 0);
        lv_obj_set_style_border_color(ctx->disp_card, pal->border, 0);
    }
}

static void on_calc_key(lv_event_t *e) {
    calc_key_bind_t *bind = (calc_key_bind_t *)lv_event_get_user_data(e);
    if (!bind || !bind->app) return;
    nexa_ui_app_t *app = bind->app;
    const char *k = CALC_KEYS[bind->idx];
    if (!k) return;

    if (strcmp(k, "C") == 0)         nexa_calc_clear(&app->calc);
    else if (strcmp(k, "BKSP") == 0) nexa_calc_backspace(&app->calc);
    else if (strcmp(k, "+/-") == 0)  nexa_calc_toggle_sign(&app->calc);
    else if (strcmp(k, "/") == 0)    nexa_calc_set_op(&app->calc, NEXA_CALC_OP_DIV);
    else if (strcmp(k, "*") == 0)    nexa_calc_set_op(&app->calc, NEXA_CALC_OP_MUL);
    else if (strcmp(k, "-") == 0)    nexa_calc_set_op(&app->calc, NEXA_CALC_OP_SUB);
    else if (strcmp(k, "+") == 0)    nexa_calc_set_op(&app->calc, NEXA_CALC_OP_ADD);
    else if (strcmp(k, ".") == 0)    nexa_calc_input_dot(&app->calc);
    else if (strcmp(k, "=") == 0)    nexa_calc_equals(&app->calc);
    else if (k[0] >= '0' && k[0] <= '9') nexa_calc_input_digit(&app->calc, k[0]);

    refresh_calc(app);
}

void nexa_screen_calc_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    calc_ctx_t *ctx = (calc_ctx_t *)calloc(1, sizeof(calc_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Display Panel (w=172, h=268) */
    ctx->disp_card = lv_obj_create(root);
    lv_obj_set_pos(ctx->disp_card, 8, 8);
    lv_obj_set_size(ctx->disp_card, 172, 268);
    nexa_theme_apply_card(ctx->disp_card, pal, false);
    lv_obj_remove_flag(ctx->disp_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lbl_tag = lv_label_create(ctx->disp_card);
    lv_label_set_text(lbl_tag, "DECIMAL CALC");
    lv_obj_set_style_text_font(lbl_tag, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl_tag, pal->accent, 0);
    lv_obj_align(lbl_tag, LV_ALIGN_TOP_LEFT, 0, 2);

    ctx->lbl_expr = lv_label_create(ctx->disp_card);
    lv_obj_set_width(ctx->lbl_expr, 152);
    lv_label_set_long_mode(ctx->lbl_expr, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(ctx->lbl_expr, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(ctx->lbl_expr, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_expr, pal->text_muted, 0);
    lv_obj_align(ctx->lbl_expr, LV_ALIGN_TOP_RIGHT, 0, 44);

    ctx->lbl_disp = lv_label_create(ctx->disp_card);
    lv_obj_set_width(ctx->lbl_disp, 152);
    lv_label_set_long_mode(ctx->lbl_disp, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(ctx->lbl_disp, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(ctx->lbl_disp, &lv_font_montserrat_28, 0);
    lv_obj_align(ctx->lbl_disp, LV_ALIGN_BOTTOM_RIGHT, 0, -24);

    lv_obj_t *lbl_hint = lv_label_create(ctx->disp_card);
    lv_label_set_text(lbl_hint, "Precision float64");
    lv_obj_set_style_text_font(lbl_hint, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl_hint, pal->text_muted, 0);
    lv_obj_align(lbl_hint, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    /* Right Keypad Grid (4 cols x 5 rows, x=188..472) */
    const int base_x = 188;
    const int base_y = 8;
    const int kw = 66;
    const int kh = 49;
    const int gap = 5;

    for (int r = 0; r < 5; r++) {
        for (int c = 0; c < 4; c++) {
            int idx = r * 4 + c;
            const char *k = CALC_KEYS[idx];
            if (!k) continue;

            int w = kw;
            if (r == 4 && c == 2) {
                w = kw * 2 + gap; /* Wide '=' button */
            }

            lv_obj_t *btn = lv_button_create(root);
            lv_obj_set_pos(btn, base_x + c * (kw + gap), base_y + r * (kh + gap));
            lv_obj_set_size(btn, w, kh);

            bool is_op = (c == 3);
            bool is_eq = (strcmp(k, "=") == 0);
            bool is_clr = (strcmp(k, "C") == 0 || strcmp(k, "BKSP") == 0);

            if (is_eq) {
                nexa_theme_apply_btn(btn, pal, pal->accent, lv_color_hex(0x0B1220));
            } else if (is_op) {
                nexa_theme_apply_btn(btn, pal, pal->accent_dim, pal->accent);
            } else if (is_clr) {
                nexa_theme_apply_btn(btn, pal, pal->surface_alt, pal->warn);
            } else {
                nexa_theme_apply_btn(btn, pal, pal->surface, pal->text);
            }

            g_calc_binds[idx].app = app;
            g_calc_binds[idx].idx = idx;
            lv_obj_add_event_cb(btn, on_calc_key, LV_EVENT_CLICKED, &g_calc_binds[idx]);

            lv_obj_t *lbl = lv_label_create(btn);
            lv_label_set_text(lbl, k);
            lv_obj_set_style_text_font(lbl, strlen(k) > 2 ? &lv_font_montserrat_14 : &lv_font_montserrat_20, 0);
            lv_obj_center(lbl);
        }
    }

    refresh_calc(app);
}
