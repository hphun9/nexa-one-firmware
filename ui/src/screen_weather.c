#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int city_idx;
    int last_city_idx;
    int last_st_kind;
    lv_obj_t *city_btns[5];
    lv_obj_t *lbl_city;
    lv_obj_t *lbl_temp;
    lv_obj_t *lbl_desc;
    lv_obj_t *lbl_meta;
    lv_obj_t *lbl_status;
    nexa_loading_box_t loader;
    lv_timer_t *timer;
} weather_ctx_t;

static const struct { const char *name; const char *lat; const char *lon; } CITIES[5] = {
    { "Ho Chi Minh", "10.8231", "106.6297" },
    { "Hanoi",       "21.0285", "105.8542" },
    { "Da Nang",     "16.0544", "108.2022" },
    { "Singapore",   "1.3521",  "103.8198" },
    { "Tokyo",       "35.6762", "139.6503" }
};

static void refresh_weather_ui(nexa_ui_app_t *app) {
    weather_ctx_t *ctx = (weather_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    if (ctx->last_city_idx != ctx->city_idx) {
        ctx->last_city_idx = ctx->city_idx;
        for (int i = 0; i < 5; i++) {
            bool sel = (ctx->city_idx == i);
            nexa_theme_apply_btn(ctx->city_btns[i], pal,
                                 sel ? pal->accent_dim : pal->surface_alt,
                                 sel ? pal->accent : pal->text_muted);
        }
    }

    nexa_weather_state_t w = {0};
    if (app->hal && app->hal->net_weather_get) {
        app->hal->net_weather_get(app->hal->ctx, &w);
    }

    nexa_ui_set_label_if_changed(ctx->lbl_city, CITIES[ctx->city_idx].name);
    if (w.valid) {
        char b[96];
        snprintf(b, sizeof(b), "%.1f C", w.temp_c);
        nexa_ui_set_label_if_changed(ctx->lbl_temp, b);
        nexa_ui_set_label_if_changed(ctx->lbl_desc, w.desc[0] ? w.desc : "Clear");
        snprintf(b, sizeof(b), "Humidity: %d%%\nWind: %.1f km/h\nCity: %.20s",
                 w.humidity_pct, w.wind_kmh, w.city);
        nexa_ui_set_label_if_changed(ctx->lbl_meta, b);
        nexa_ui_set_label_if_changed(ctx->lbl_status, "Open-Meteo Live Forecast");
        if (ctx->last_st_kind != 1) {
            lv_obj_set_style_text_color(ctx->lbl_status, pal->ok, 0);
            ctx->last_st_kind = 1;
        }
    } else {
        nexa_ui_set_label_if_changed(ctx->lbl_temp, "--.- C");
        nexa_ui_set_label_if_changed(ctx->lbl_desc, "No Data Yet");
        nexa_ui_set_label_if_changed(ctx->lbl_meta, "1. Connect Wi-Fi in Wi-Fi Tools\n2. Select city & tap Fetch");
        if (w.error[0] != '\0') {
            nexa_ui_set_label_if_changed(ctx->lbl_status, w.error);
            if (ctx->last_st_kind != 2) {
                lv_obj_set_style_text_color(ctx->lbl_status, pal->warn, 0);
                ctx->last_st_kind = 2;
            }
        } else {
            nexa_ui_set_label_if_changed(ctx->lbl_status, "Requires Wi-Fi STA connection");
            if (ctx->last_st_kind != 3) {
                lv_obj_set_style_text_color(ctx->lbl_status, pal->text_muted, 0);
                ctx->last_st_kind = 3;
            }
        }
    }

    if (w.loading != ctx->loader.active) {
        nexa_ui_loading_set(&ctx->loader, w.loading, w.loading ? "Fetching Open-Meteo..." : NULL);
    }
}

static void on_city_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    weather_ctx_t *ctx = (weather_ctx_t *)app->screen_ctx;
    int idx = (int)(uintptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    if (ctx && idx >= 0 && idx < 5) {
        ctx->city_idx = idx;
        if (app->hal && app->hal->nvs_set_i32) {
            (void)app->hal->nvs_set_i32(app->hal->ctx, "w_city", idx);
            if (app->hal->nvs_commit) (void)app->hal->nvs_commit(app->hal->ctx);
        }
        refresh_weather_ui(app);
    }
}

static void on_fetch_weather(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    weather_ctx_t *ctx = (weather_ctx_t *)app->screen_ctx;
    if (!ctx || !app->hal || !app->hal->net_weather_start) return;
    (void)app->hal->net_weather_start(app->hal->ctx,
                                      CITIES[ctx->city_idx].lat,
                                      CITIES[ctx->city_idx].lon,
                                      CITIES[ctx->city_idx].name);
    refresh_weather_ui(app);
}

static void on_weather_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_WEATHER) {
        lv_timer_delete(t);
        return;
    }
    weather_ctx_t *ctx = (weather_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    if (ctx->loader.active) nexa_ui_loading_tick(&ctx->loader);
    refresh_weather_ui(app);
}

void nexa_screen_weather_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    weather_ctx_t *ctx = (weather_ctx_t *)calloc(1, sizeof(weather_ctx_t));
    ctx->last_city_idx = -1;
    if (app->hal && app->hal->nvs_get_i32) {
        int32_t saved_city = 0;
        if (app->hal->nvs_get_i32(app->hal->ctx, "w_city", &saved_city) == NEXA_OK &&
            saved_city >= 0 && saved_city < 5) {
            ctx->city_idx = (int)saved_city;
        }
    }
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* City Row */
    const char *short_n[5] = { "HCM", "Hanoi", "DaNang", "SG", "Tokyo" };
    int bx = 8;
    for (int i = 0; i < 5; i++) {
        ctx->city_btns[i] = lv_button_create(root);
        lv_obj_set_pos(ctx->city_btns[i], bx, 6);
        lv_obj_set_size(ctx->city_btns[i], 68, 30);
        lv_obj_set_user_data(ctx->city_btns[i], (void *)(uintptr_t)i);
        lv_obj_add_event_cb(ctx->city_btns[i], on_city_btn, LV_EVENT_CLICKED, app);
        lv_obj_t *l = lv_label_create(ctx->city_btns[i]);
        lv_label_set_text(l, short_n[i]);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
        lv_obj_center(l);
        bx += 72;
    }

    lv_obj_t *bf = lv_button_create(root);
    lv_obj_set_pos(bf, 376, 6);
    lv_obj_set_size(bf, 96, 30);
    nexa_theme_apply_btn(bf, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(bf, on_fetch_weather, LV_EVENT_CLICKED, app);
    lv_obj_t *lf = lv_label_create(bf);
    lv_label_set_text(lf, "Fetch");
    lv_obj_set_style_text_font(lf, &lv_font_montserrat_12, 0);
    lv_obj_center(lf);

    lv_obj_t *left = lv_obj_create(root);
    lv_obj_set_pos(left, 8, 44);
    lv_obj_set_size(left, 224, 232);
    nexa_theme_apply_card(left, pal, true);
    lv_obj_remove_flag(left, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_city = lv_label_create(left);
    lv_obj_set_pos(ctx->lbl_city, 2, 2);
    lv_obj_set_style_text_font(ctx->lbl_city, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ctx->lbl_city, pal->accent, 0);

    ctx->lbl_temp = lv_label_create(left);
    lv_obj_set_pos(ctx->lbl_temp, 2, 42);
    lv_obj_set_style_text_font(ctx->lbl_temp, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(ctx->lbl_temp, pal->text, 0);

    ctx->lbl_desc = lv_label_create(left);
    lv_obj_set_pos(ctx->lbl_desc, 2, 108);
    lv_obj_set_style_text_font(ctx->lbl_desc, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ctx->lbl_desc, pal->ok, 0);

    ctx->lbl_status = lv_label_create(left);
    lv_obj_set_pos(ctx->lbl_status, 2, 168);
    lv_obj_set_width(ctx->lbl_status, 200);
    lv_label_set_long_mode(ctx->lbl_status, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_status, &lv_font_montserrat_12, 0);

    lv_obj_t *right = lv_obj_create(root);
    lv_obj_set_pos(right, 240, 44);
    lv_obj_set_size(right, 232, 232);
    nexa_theme_apply_card(right, pal, false);
    lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *rh = lv_label_create(right);
    lv_label_set_text(rh, "CONDITIONS (OPEN-METEO)");
    lv_obj_set_style_text_font(rh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(rh, pal->accent, 0);
    lv_obj_set_pos(rh, 2, 2);

    ctx->lbl_meta = lv_label_create(right);
    lv_obj_set_pos(ctx->lbl_meta, 2, 34);
    lv_obj_set_width(ctx->lbl_meta, 210);
    lv_label_set_long_mode(ctx->lbl_meta, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_meta, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_meta, pal->text, 0);

    nexa_ui_loading_create(&ctx->loader, root, pal, 286, 146);
    if (app->hal && app->hal->wifi_get_status && app->hal->net_weather_get && app->hal->net_weather_start) {
        nexa_wifi_status_t wst = {0};
        nexa_weather_state_t w = {0};
        app->hal->wifi_get_status(app->hal->ctx, &wst);
        app->hal->net_weather_get(app->hal->ctx, &w);
        if (wst.sta_connected && !w.valid && !w.loading) {
            (void)app->hal->net_weather_start(app->hal->ctx,
                                              CITIES[ctx->city_idx].lat,
                                              CITIES[ctx->city_idx].lon,
                                              CITIES[ctx->city_idx].name);
        }
    }
    refresh_weather_ui(app);
    ctx->timer = lv_timer_create(on_weather_timer, 350, app);
}
