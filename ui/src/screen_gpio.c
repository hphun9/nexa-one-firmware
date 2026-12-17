#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int pin;
    const char *label;
    bool is_out;
    bool out_high;
    lv_obj_t *lbl_dir;
    lv_obj_t *lbl_lvl;
    lv_obj_t *lbl_read;
} gpio_row_t;

typedef struct {
    gpio_row_t rows[4];
    lv_obj_t *lbl_adc;
    lv_obj_t *lbl_boot;
    lv_timer_t *timer;
} gpio_ctx_t;

typedef struct {
    nexa_ui_app_t *app;
    int idx;
} gpio_bind_t;

static gpio_bind_t g_gpio_binds[4];

static void refresh_gpio_ui(nexa_ui_app_t *app) {
    gpio_ctx_t *ctx = (gpio_ctx_t *)app->screen_ctx;
    if (!ctx || !app->hal) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    bool uart_busy = app->hal->uart_is_open && app->hal->uart_is_open(app->hal->ctx);
    for (int i = 0; i < 4; i++) {
        gpio_row_t *r = &ctx->rows[i];
        lv_label_set_text(r->lbl_dir, r->is_out ? "OUT" : "IN");
        lv_label_set_text(r->lbl_lvl, r->out_high ? "HIGH" : "LOW");

        if (uart_busy && (r->pin == 43 || r->pin == 44)) {
            lv_label_set_text(r->lbl_read, "UART");
            lv_obj_set_style_text_color(r->lbl_read, pal->warn, 0);
        } else {
            int val = app->hal->gpio_read ? app->hal->gpio_read(app->hal->ctx, r->pin) : -1;
            if (val < 0) {
                lv_label_set_text(r->lbl_read, "--");
                lv_obj_set_style_text_color(r->lbl_read, pal->text_muted, 0);
            } else {
                lv_label_set_text(r->lbl_read, val ? "1 (HI)" : "0 (LO)");
                lv_obj_set_style_text_color(r->lbl_read, val ? pal->ok : pal->text, 0);
            }
        }
    }

    int mv = app->hal->adc_read_bat_mv ? app->hal->adc_read_bat_mv(app->hal->ctx) : -1;
    char ab[48];
    if (mv >= 0) snprintf(ab, sizeof(ab), "BAT_ADC (IO8): %d mV", mv);
    else         snprintf(ab, sizeof(ab), "BAT_ADC (IO8): -- mV");
    lv_label_set_text(ctx->lbl_adc, ab);

    int boot_v = app->hal->gpio_read ? app->hal->gpio_read(app->hal->ctx, 0) : -1;
    snprintf(ab, sizeof(ab), "BOOT BTN (IO0): %s", boot_v == 0 ? "PRESSED" : (boot_v == 1 ? "HIGH" : "--"));
    lv_label_set_text(ctx->lbl_boot, ab);
}

static void on_gpio_dir(lv_event_t *e) {
    gpio_bind_t *b = (gpio_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->app || !b->app->screen_ctx) return;
    gpio_ctx_t *ctx = (gpio_ctx_t *)b->app->screen_ctx;
    gpio_row_t *r = &ctx->rows[b->idx];
    r->is_out = !r->is_out;
    if (b->app->hal->gpio_set_dir) {
        (void)b->app->hal->gpio_set_dir(b->app->hal->ctx, r->pin, r->is_out);
    }
    refresh_gpio_ui(b->app);
}

static void on_gpio_lvl(lv_event_t *e) {
    gpio_bind_t *b = (gpio_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->app || !b->app->screen_ctx) return;
    gpio_ctx_t *ctx = (gpio_ctx_t *)b->app->screen_ctx;
    gpio_row_t *r = &ctx->rows[b->idx];
    r->is_out = true;
    r->out_high = !r->out_high;
    if (b->app->hal->gpio_set_dir) (void)b->app->hal->gpio_set_dir(b->app->hal->ctx, r->pin, true);
    if (b->app->hal->gpio_write)   (void)b->app->hal->gpio_write(b->app->hal->ctx, r->pin, r->out_high);
    refresh_gpio_ui(b->app);
}

static void on_gpio_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_GPIO) {
        lv_timer_delete(t);
        return;
    }
    refresh_gpio_ui(app);
}

void nexa_screen_gpio_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    gpio_ctx_t *ctx = (gpio_ctx_t *)calloc(1, sizeof(gpio_ctx_t));
    ctx->rows[0] = (gpio_row_t){ .pin = 45, .label = "GPIO45 (P3 Strapping*)" };
    ctx->rows[1] = (gpio_row_t){ .pin = 46, .label = "GPIO46 (P3 Input/Out)" };
    ctx->rows[2] = (gpio_row_t){ .pin = 43, .label = "GPIO43 (P2 TX0 / IO)" };
    ctx->rows[3] = (gpio_row_t){ .pin = 44, .label = "GPIO44 (P2 RX0 / IO)" };
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;
    lv_obj_t *card = lv_obj_create(root);
    lv_obj_set_pos(card, 8, 8);
    lv_obj_set_size(card, 464, 198);
    nexa_theme_apply_card(card, pal, false);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 4; i++) {
        int y = 4 + i * 44;
        g_gpio_binds[i].app = app;
        g_gpio_binds[i].idx = i;

        lv_obj_t *ln = lv_label_create(card);
        lv_label_set_text(ln, ctx->rows[i].label);
        lv_obj_set_pos(ln, 2, y + 8);
        lv_obj_set_style_text_font(ln, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(ln, pal->text, 0);

        lv_obj_t *bd = lv_button_create(card);
        lv_obj_set_pos(bd, 210, y + 2);
        lv_obj_set_size(bd, 62, 32);
        nexa_theme_apply_btn(bd, pal, pal->surface_alt, pal->accent);
        lv_obj_add_event_cb(bd, on_gpio_dir, LV_EVENT_CLICKED, &g_gpio_binds[i]);
        ctx->rows[i].lbl_dir = lv_label_create(bd);
        lv_obj_set_style_text_font(ctx->rows[i].lbl_dir, &lv_font_montserrat_12, 0);
        lv_obj_center(ctx->rows[i].lbl_dir);

        lv_obj_t *bl = lv_button_create(card);
        lv_obj_set_pos(bl, 280, y + 2);
        lv_obj_set_size(bl, 80, 32);
        nexa_theme_apply_btn(bl, pal, pal->accent_dim, pal->accent);
        lv_obj_add_event_cb(bl, on_gpio_lvl, LV_EVENT_CLICKED, &g_gpio_binds[i]);
        ctx->rows[i].lbl_lvl = lv_label_create(bl);
        lv_obj_set_style_text_font(ctx->rows[i].lbl_lvl, &lv_font_montserrat_12, 0);
        lv_obj_center(ctx->rows[i].lbl_lvl);

        ctx->rows[i].lbl_read = lv_label_create(card);
        lv_obj_set_pos(ctx->rows[i].lbl_read, 372, y + 8);
        lv_obj_set_style_text_font(ctx->rows[i].lbl_read, &lv_font_montserrat_14, 0);
    }

    lv_obj_t *bot = lv_obj_create(root);
    lv_obj_set_pos(bot, 8, 212);
    lv_obj_set_size(bot, 464, 64);
    nexa_theme_apply_card(bot, pal, true);
    lv_obj_remove_flag(bot, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_adc = lv_label_create(bot);
    lv_obj_set_pos(ctx->lbl_adc, 2, 0);
    lv_obj_set_style_text_font(ctx->lbl_adc, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_adc, pal->accent, 0);

    ctx->lbl_boot = lv_label_create(bot);
    lv_obj_set_pos(ctx->lbl_boot, 232, 0);
    lv_obj_set_style_text_font(ctx->lbl_boot, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_boot, pal->text, 0);

    lv_obj_t *lnote = lv_label_create(bot);
    lv_label_set_text(lnote, "System pins locked. NFC/IR require external module.");
    lv_obj_set_pos(lnote, 2, 22);
    lv_obj_set_style_text_font(lnote, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lnote, pal->text_muted, 0);

    refresh_gpio_ui(app);
    ctx->timer = lv_timer_create(on_gpio_timer, 350, app);
}
