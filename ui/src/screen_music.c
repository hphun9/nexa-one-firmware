#include "nexa_ui/ui_app.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TRACKS 24

typedef struct {
    char paths[MAX_TRACKS][NEXA_MAX_PATH];
    char names[MAX_TRACKS][NEXA_MAX_NAME];
    size_t count;
    int selected;

    lv_obj_t *list;
    lv_obj_t *lbl_now;
    lv_obj_t *lbl_state;
    lv_obj_t *lbl_play;
    lv_obj_t *lbl_vol;
    lv_timer_t *timer;
} music_ctx_t;

typedef struct {
    nexa_ui_app_t *app;
    int index;
} track_bind_t;

static track_bind_t g_track_binds[MAX_TRACKS];

static bool ends_with_wav(const char *s) {
    size_t n = strlen(s);
    if (n < 4) return false;
    const char *e = s + n - 4;
    return (tolower((unsigned char)e[0]) == '.' &&
            tolower((unsigned char)e[1]) == 'w' &&
            tolower((unsigned char)e[2]) == 'a' &&
            tolower((unsigned char)e[3]) == 'v');
}

static void refresh_music_ui(nexa_ui_app_t *app);

static void scan_dir_tracks(nexa_ui_app_t *app, music_ctx_t *ctx, const char *dir) {
    if (!app->hal || !app->hal->sd_list_dir) return;
    nexa_dir_entry_t entries[NEXA_FB_MAX_ENTRIES];
    size_t cnt = 0;
    if (app->hal->sd_list_dir(app->hal->ctx, dir, entries, NEXA_FB_MAX_ENTRIES, &cnt) != NEXA_OK) {
        return;
    }
    for (size_t i = 0; i < cnt && ctx->count < MAX_TRACKS; i++) {
        if (!entries[i].is_dir && ends_with_wav(entries[i].name)) {
            snprintf(ctx->paths[ctx->count], NEXA_MAX_PATH, "%s/%s", dir, entries[i].name);
            snprintf(ctx->names[ctx->count], NEXA_MAX_NAME, "%s", entries[i].name);
            ctx->count++;
        }
    }
}

static void on_track_clicked(lv_event_t *e) {
    track_bind_t *b = (track_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->app || !b->app->screen_ctx) return;
    music_ctx_t *ctx = (music_ctx_t *)b->app->screen_ctx;
    ctx->selected = b->index;
    if (b->app->hal->audio_start_play) {
        (void)b->app->hal->audio_start_play(b->app->hal->ctx, ctx->paths[ctx->selected]);
    }
    refresh_music_ui(b->app);
}

static void on_play_stop(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    music_ctx_t *ctx = (music_ctx_t *)app->screen_ctx;
    if (!ctx || ctx->count == 0 || !app->hal) return;
    bool playing = app->hal->audio_is_playing && app->hal->audio_is_playing(app->hal->ctx);
    if (playing) {
        if (app->hal->audio_stop_play) app->hal->audio_stop_play(app->hal->ctx);
    } else if (app->hal->audio_start_play) {
        (void)app->hal->audio_start_play(app->hal->ctx, ctx->paths[ctx->selected]);
    }
    refresh_music_ui(app);
}

static void on_prev_next(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    music_ctx_t *ctx = (music_ctx_t *)app->screen_ctx;
    int delta = (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)lv_event_get_target(e));
    if (!ctx || ctx->count == 0) return;
    ctx->selected = (ctx->selected + delta + (int)ctx->count) % (int)ctx->count;
    if (app->hal->audio_start_play) {
        (void)app->hal->audio_start_play(app->hal->ctx, ctx->paths[ctx->selected]);
    }
    refresh_music_ui(app);
}

static void on_rescan(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    music_ctx_t *ctx = (music_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->count = 0;
    ctx->selected = 0;
    scan_dir_tracks(app, ctx, "/music");
    scan_dir_tracks(app, ctx, "/recordings");
    refresh_music_ui(app);
}

static void on_vol_slider(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    lv_obj_t *sl = (lv_obj_t *)lv_event_get_target(e);
    app->settings.volume_pct = (uint8_t)lv_slider_get_value(sl);
    if (app->hal->audio_set_volume) {
        app->hal->audio_set_volume(app->hal->ctx, app->settings.volume_pct, app->settings.audio_muted);
    }
    (void)nexa_settings_save(app->hal, &app->settings);
    refresh_music_ui(app);
}

static void refresh_music_ui(nexa_ui_app_t *app) {
    music_ctx_t *ctx = (music_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    lv_obj_clean(ctx->list);
    if (ctx->count == 0) {
        lv_obj_t *l = lv_label_create(ctx->list);
        bool sd = app->hal->sd_is_mounted && app->hal->sd_is_mounted(app->hal->ctx);
        lv_label_set_text(l, sd
            ? "No .WAV files found in\n/music or /recordings."
            : "Insert microSD card with\n/music/*.wav files.");
        lv_obj_set_width(l, 200);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(l, pal->text_muted, 0);
    } else {
        for (size_t i = 0; i < ctx->count; i++) {
            bool sel = ((int)i == ctx->selected);
            lv_obj_t *r = lv_button_create(ctx->list);
            lv_obj_set_width(r, lv_pct(100));
            lv_obj_set_height(r, 32);
            nexa_theme_apply_btn(r, pal, sel ? pal->accent_dim : pal->surface_alt,
                                 sel ? pal->accent : pal->text);
            g_track_binds[i].app = app;
            g_track_binds[i].index = (int)i;
            lv_obj_add_event_cb(r, on_track_clicked, LV_EVENT_CLICKED, &g_track_binds[i]);
            lv_obj_t *tl = lv_label_create(r);
            lv_label_set_text(tl, ctx->names[i]);
            lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
            lv_obj_set_width(tl, 194);
            lv_obj_set_style_text_font(tl, &lv_font_montserrat_12, 0);
            lv_obj_align(tl, LV_ALIGN_LEFT_MID, 0, 0);
        }
    }

    if (ctx->count > 0) {
        lv_label_set_text(ctx->lbl_now, ctx->names[ctx->selected]);
    } else {
        lv_label_set_text(ctx->lbl_now, "-- No Track --");
    }
    bool playing = app->hal->audio_is_playing && app->hal->audio_is_playing(app->hal->ctx);
    lv_label_set_text(ctx->lbl_state, playing ? "PLAYING (ES8311)" : "READY");
    lv_obj_set_style_text_color(ctx->lbl_state, playing ? pal->ok : pal->text_muted, 0);
    lv_label_set_text(ctx->lbl_play, playing ? "Stop" : "Play");

    char vb[24];
    snprintf(vb, sizeof(vb), "Volume: %u%%", (unsigned)app->settings.volume_pct);
    lv_label_set_text(ctx->lbl_vol, vb);
}

static void on_music_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_MUSIC) {
        lv_timer_delete(t);
        return;
    }
    music_ctx_t *ctx = (music_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    bool playing = app->hal->audio_is_playing && app->hal->audio_is_playing(app->hal->ctx);
    lv_label_set_text(ctx->lbl_state, playing ? "PLAYING (ES8311)" : "READY");
    lv_obj_set_style_text_color(ctx->lbl_state, playing ? pal->ok : pal->text_muted, 0);
    lv_label_set_text(ctx->lbl_play, playing ? "Stop" : "Play");
}

void nexa_screen_music_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    music_ctx_t *ctx = (music_ctx_t *)calloc(1, sizeof(music_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Playlist */
    lv_obj_t *left = lv_obj_create(root);
    lv_obj_set_pos(left, 8, 8);
    lv_obj_set_size(left, app->portrait ? 304 : 232, app->portrait ? 158 : 268);
    nexa_theme_apply_card(left, pal, false);
    lv_obj_remove_flag(left, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lh = lv_label_create(left);
    lv_label_set_text(lh, "WAV PLAYLIST");
    lv_obj_set_style_text_font(lh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lh, pal->accent, 0);
    lv_obj_set_pos(lh, 2, 2);

    lv_obj_t *brs = lv_button_create(left);
    lv_obj_set_size(brs, 66, 24);
    lv_obj_align(brs, LV_ALIGN_TOP_RIGHT, 0, -2);
    nexa_theme_apply_btn(brs, pal, pal->surface_alt, pal->accent);
    lv_obj_add_event_cb(brs, on_rescan, LV_EVENT_CLICKED, app);
    lv_obj_t *lbr = lv_label_create(brs);
    lv_label_set_text(lbr, "Scan");
    lv_obj_set_style_text_font(lbr, &lv_font_montserrat_12, 0);
    lv_obj_center(lbr);

    ctx->list = lv_obj_create(left);
    lv_obj_remove_style_all(ctx->list);
    lv_obj_set_pos(ctx->list, 0, 30);
    lv_obj_set_size(ctx->list, app->portrait ? 282 : 214, app->portrait ? 102 : 216);
    lv_obj_set_flex_flow(ctx->list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ctx->list, 4, 0);

    /* Right Player Deck */
    lv_obj_t *right = lv_obj_create(root);
    lv_obj_set_pos(right, app->portrait ? 8 : 248, app->portrait ? 174 : 8);
    lv_obj_set_size(right, app->portrait ? 304 : 224, app->portrait ? 260 : 268);
    nexa_theme_apply_card(right, pal, true);
    lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_state = lv_label_create(right);
    lv_obj_set_pos(ctx->lbl_state, 2, 2);
    lv_obj_set_style_text_font(ctx->lbl_state, &lv_font_montserrat_12, 0);

    ctx->lbl_now = lv_label_create(right);
    lv_obj_set_pos(ctx->lbl_now, 2, 30);
    lv_obj_set_width(ctx->lbl_now, app->portrait ? 280 : 200);
    lv_label_set_long_mode(ctx->lbl_now, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_now, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ctx->lbl_now, pal->text, 0);

    lv_obj_t *bprev = lv_button_create(right);
    lv_obj_set_pos(bprev, app->portrait ? 40 : 2, 108);
    lv_obj_set_size(bprev, 58, 46);
    lv_obj_set_user_data(bprev, (void *)(intptr_t)-1);
    nexa_theme_apply_btn(bprev, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(bprev, on_prev_next, LV_EVENT_CLICKED, app);
    lv_obj_t *lpv = lv_label_create(bprev);
    lv_label_set_text(lpv, LV_SYMBOL_PREV);
    lv_obj_center(lpv);

    lv_obj_t *bplay = lv_button_create(right);
    lv_obj_set_pos(bplay, app->portrait ? 104 : 66, 108);
    lv_obj_set_size(bplay, 74, 46);
    nexa_theme_apply_btn(bplay, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(bplay, on_play_stop, LV_EVENT_CLICKED, app);
    ctx->lbl_play = lv_label_create(bplay);
    lv_obj_set_style_text_font(ctx->lbl_play, &lv_font_montserrat_14, 0);
    lv_obj_center(ctx->lbl_play);

    lv_obj_t *bnxt = lv_button_create(right);
    lv_obj_set_pos(bnxt, app->portrait ? 184 : 146, 108);
    lv_obj_set_size(bnxt, 58, 46);
    lv_obj_set_user_data(bnxt, (void *)(intptr_t)1);
    nexa_theme_apply_btn(bnxt, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(bnxt, on_prev_next, LV_EVENT_CLICKED, app);
    lv_obj_t *lnx = lv_label_create(bnxt);
    lv_label_set_text(lnx, LV_SYMBOL_NEXT);
    lv_obj_center(lnx);

    ctx->lbl_vol = lv_label_create(right);
    lv_obj_set_pos(ctx->lbl_vol, 2, 174);
    lv_obj_set_style_text_font(ctx->lbl_vol, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_vol, pal->text, 0);

    lv_obj_t *sl = lv_slider_create(right);
    lv_obj_set_pos(sl, 8, 200);
    lv_obj_set_size(sl, app->portrait ? 264 : 188, 12);
    lv_slider_set_range(sl, 0, 100);
    lv_slider_set_value(sl, app->settings.volume_pct, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl, pal->surface_alt, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, pal->accent, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, pal->text, LV_PART_KNOB);
    lv_obj_add_event_cb(sl, on_vol_slider, LV_EVENT_VALUE_CHANGED, app);

    scan_dir_tracks(app, ctx, "/music");
    scan_dir_tracks(app, ctx, "/recordings");
    refresh_music_ui(app);
    ctx->timer = lv_timer_create(on_music_timer, 350, app);
}
