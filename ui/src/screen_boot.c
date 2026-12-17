#include "nexa_ui/ui_app.h"
#include <stdlib.h>

typedef struct {
    lv_obj_t *bar;
    lv_obj_t *alpha;
    uint32_t elapsed_ticks;
    lv_timer_t *timer;
} boot_ctx_t;

static void boot_finish(nexa_ui_app_t *app) {
    boot_ctx_t *ctx = (boot_ctx_t *)app->screen_ctx;
    if (ctx && ctx->timer) {
        lv_timer_delete(ctx->timer);
        ctx->timer = NULL;
    }
    nexa_ui_navigate(app, NEXA_SCREEN_LAUNCHER);
}

static void on_boot_skip(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->current_screen == NEXA_SCREEN_BOOT) boot_finish(app);
}

static void on_boot_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_BOOT) {
        lv_timer_delete(t);
        return;
    }
    boot_ctx_t *ctx = (boot_ctx_t *)app->screen_ctx;
    if (!ctx) {
        lv_timer_delete(t);
        return;
    }
    ctx->elapsed_ticks++;
    int pct = (int)(ctx->elapsed_ticks * 12);
    if (pct > 100) pct = 100;
    lv_bar_set_value(ctx->bar, pct, LV_ANIM_OFF);
    nexa_alpha_draw(ctx->alpha, NEXA_ALPHA_BOOT,
                    nexa_theme_palette(app->settings.theme),
                    ctx->elapsed_ticks, 4);
    if (ctx->elapsed_ticks >= 9) {
        boot_finish(app);
    }
}

void nexa_screen_boot_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    boot_ctx_t *ctx = (boot_ctx_t *)calloc(1, sizeof(boot_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;
    lv_obj_set_style_bg_color(root, pal->bg, 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(root, on_boot_skip, LV_EVENT_CLICKED, app);

    lv_obj_t *card = lv_obj_create(root);
    lv_obj_set_size(card, 380, 224);
    lv_obj_center(card);
    nexa_theme_apply_card(card, pal, true);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(card, LV_OBJ_FLAG_EVENT_BUBBLE);

    ctx->alpha = nexa_alpha_create(card, 4);
    lv_obj_align(ctx->alpha, LV_ALIGN_TOP_MID, 0, 8);
    nexa_alpha_draw(ctx->alpha, NEXA_ALPHA_BOOT, pal, 0, 4);
    lv_obj_add_flag(ctx->alpha, LV_OBJ_FLAG_EVENT_BUBBLE);

    lv_obj_t *lbl_brand = lv_label_create(card);
    lv_label_set_text(lbl_brand, "NEXA ONE");
    lv_obj_set_style_text_font(lbl_brand, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(lbl_brand, pal->text, 0);
    lv_obj_align(lbl_brand, LV_ALIGN_TOP_MID, 0, 82);

    lv_obj_t *lbl_sub = lv_label_create(card);
    lv_label_set_text(lbl_sub, "STANDARD EDITION  v" NEXA_FW_VERSION "  //  STANDALONE");
    lv_obj_set_style_text_font(lbl_sub, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl_sub, pal->accent, 0);
    lv_obj_align(lbl_sub, LV_ALIGN_TOP_MID, 0, 118);

    ctx->bar = lv_bar_create(card);
    lv_obj_set_size(ctx->bar, 280, 10);
    lv_obj_align(ctx->bar, LV_ALIGN_TOP_MID, 0, 148);
    lv_bar_set_range(ctx->bar, 0, 100);
    lv_bar_set_value(ctx->bar, 15, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(ctx->bar, pal->surface_alt, LV_PART_MAIN);
    lv_obj_set_style_bg_color(ctx->bar, pal->accent, LV_PART_INDICATOR);
    lv_obj_set_style_radius(ctx->bar, 5, LV_PART_MAIN);
    lv_obj_set_style_radius(ctx->bar, 5, LV_PART_INDICATOR);

    lv_obj_t *lbl_hint = lv_label_create(card);
    lv_label_set_text(lbl_hint, "Tap anywhere to skip");
    lv_obj_set_style_text_font(lbl_hint, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl_hint, pal->text_muted, 0);
    lv_obj_align(lbl_hint, LV_ALIGN_BOTTOM_MID, 0, -4);

    ctx->timer = lv_timer_create(on_boot_timer, 120, app);
}
