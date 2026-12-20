#include "nexa/recorder_ctrl.h"
#include "nexa_ui/ui_app.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    lv_obj_t *btn_rec;
    lv_obj_t *lbl_rec_btn;
    lv_obj_t *dot_rec;
    lv_obj_t *lbl_state;
    lv_obj_t *lbl_time;
    lv_obj_t *bar_lvl;
    lv_obj_t *lbl_msg;
    lv_obj_t *list;
    lv_timer_t *timer;
    char wav_paths[16][NEXA_MAX_PATH];
    size_t wav_count;
} rec_ctx_t;

typedef struct {
    nexa_ui_app_t *app;
    size_t index;
} wav_bind_t;

static wav_bind_t g_wav_binds[16];

static bool ends_with_wav(const char *s) {
    size_t n = strlen(s);
    if (n < 4) return false;
    const char *ext = s + n - 4;
    return (tolower((unsigned char)ext[0]) == '.' &&
            tolower((unsigned char)ext[1]) == 'w' &&
            tolower((unsigned char)ext[2]) == 'a' &&
            tolower((unsigned char)ext[3]) == 'v');
}

static void refresh_wav_list(nexa_ui_app_t *app) {
    rec_ctx_t *ctx = (rec_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    lv_obj_clean(ctx->list);
    ctx->wav_count = 0;

    if (!app->hal || !app->hal->sd_is_mounted || !app->hal->sd_is_mounted(app->hal->ctx)) {
        lv_obj_t *lbl = lv_label_create(ctx->list);
        lv_label_set_text(lbl, "microSD not mounted.\nInsert card to store & play WAVs.");
        lv_obj_set_width(lbl, 200);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_color(lbl, pal->warn, 0);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        return;
    }

    nexa_dir_entry_t entries[32];
    size_t count = 0;
    if (app->hal->sd_list_dir &&
        app->hal->sd_list_dir(app->hal->ctx, NEXA_REC_DIR, entries, 32, &count) == NEXA_OK) {
        for (size_t i = 0; i < count && ctx->wav_count < 16; i++) {
            if (!entries[i].is_dir && ends_with_wav(entries[i].name)) {
                size_t idx = ctx->wav_count++;
                snprintf(ctx->wav_paths[idx], sizeof(ctx->wav_paths[idx]),
                         "%s/%s", NEXA_REC_DIR, entries[i].name);

                lv_obj_t *row = lv_button_create(ctx->list);
                lv_obj_set_width(row, lv_pct(100));
                lv_obj_set_height(row, 34);
                nexa_theme_apply_btn(row, pal, pal->surface_alt, pal->text);
                lv_obj_set_style_pad_hor(row, 8, 0);
                lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
                lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

                g_wav_binds[idx].app = app;
                g_wav_binds[idx].index = idx;

                extern void nexa_on_wav_row_click(lv_event_t *e);
                lv_obj_add_event_cb(row, nexa_on_wav_row_click, LV_EVENT_CLICKED, &g_wav_binds[idx]);

                lv_obj_t *ico = lv_label_create(row);
                lv_label_set_text(ico, LV_SYMBOL_PLAY);
                lv_obj_set_style_text_color(ico, pal->accent, 0);
                lv_obj_set_style_text_font(ico, &lv_font_montserrat_12, 0);

                lv_obj_t *nm = lv_label_create(row);
                lv_label_set_text(nm, entries[i].name);
                lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
                lv_obj_set_flex_grow(nm, 1);
                lv_obj_set_style_text_font(nm, &lv_font_montserrat_12, 0);

                char sz[20];
                nexa_fb_format_size(entries[i].size_bytes, sz, sizeof(sz));
                lv_obj_t *lsz = lv_label_create(row);
                lv_label_set_text(lsz, sz);
                lv_obj_set_style_text_font(lsz, &lv_font_montserrat_12, 0);
                lv_obj_set_style_text_color(lsz, pal->text_muted, 0);
            }
        }
    }

    if (ctx->wav_count == 0) {
        lv_obj_t *lbl = lv_label_create(ctx->list);
        lv_label_set_text(lbl, "No recordings yet in /recordings");
        lv_obj_set_width(lbl, 200);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_color(lbl, pal->text_muted, 0);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
    }
}

static void refresh_rec_ui(nexa_ui_app_t *app) {
    rec_ctx_t *ctx = (rec_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    char reason[96] = {0};
    bool audio_ok = (app->hal && app->hal->audio_is_available &&
                     app->hal->audio_is_available(app->hal->ctx, reason, sizeof(reason)));
    bool sd_ok = (app->hal && app->hal->sd_is_mounted && app->hal->sd_is_mounted(app->hal->ctx));

    nexa_rec_status_t st = {0};
    if (app->hal && app->hal->audio_get_record_status) {
        app->hal->audio_get_record_status(app->hal->ctx, &st);
    }
    bool playing = (app->hal && app->hal->audio_is_playing && app->hal->audio_is_playing(app->hal->ctx));

    if (st.active) {
        lv_obj_set_style_bg_color(ctx->dot_rec, (app->anim_frame % 2) ? pal->danger : pal->surface_alt, 0);
        lv_label_set_text(ctx->lbl_state, "RECORDING");
        lv_obj_set_style_text_color(ctx->lbl_state, pal->danger, 0);
        lv_label_set_text(ctx->lbl_rec_btn, "STOP & SAVE");
        nexa_theme_apply_btn(ctx->btn_rec, pal, pal->danger, lv_color_hex(0xFFFFFF));

        uint32_t s = st.elapsed_ms / 1000U;
        char tb[24];
        snprintf(tb, sizeof(tb), "%02u:%02u", (unsigned)(s / 60U), (unsigned)(s % 60U));
        lv_label_set_text(ctx->lbl_time, tb);
        lv_bar_set_value(ctx->bar_lvl, st.level_pct, LV_ANIM_OFF);
    } else {
        lv_obj_set_style_bg_color(ctx->dot_rec, pal->surface_alt, 0);
        lv_label_set_text(ctx->lbl_state, !audio_ok ? "AUDIO UNAVAILABLE" :
                                          !sd_ok    ? "NO MICROSD" :
                                          playing   ? "PLAYING WAV" : "READY (16kHz PCM)");
        lv_obj_set_style_text_color(ctx->lbl_state,
                                    (!audio_ok || !sd_ok) ? pal->warn :
                                    playing ? pal->accent : pal->ok, 0);
        lv_label_set_text(ctx->lbl_rec_btn, "START REC");
        nexa_theme_apply_btn(ctx->btn_rec, pal,
                             (audio_ok && sd_ok) ? pal->accent : pal->surface_alt,
                             (audio_ok && sd_ok) ? lv_color_hex(0x0B1220) : pal->text_muted);
        lv_label_set_text(ctx->lbl_time, "00:00");
        lv_bar_set_value(ctx->bar_lvl, playing ? 55 : 0, LV_ANIM_OFF);
    }

    if (!audio_ok && reason[0] != '\0') {
        lv_label_set_text(ctx->lbl_msg, reason);
        lv_obj_set_style_text_color(ctx->lbl_msg, pal->warn, 0);
    }
}

void nexa_on_wav_row_click(lv_event_t *e) {
    wav_bind_t *bind = (wav_bind_t *)lv_event_get_user_data(e);
    if (!bind || !bind->app) return;
    nexa_ui_app_t *app = bind->app;
    rec_ctx_t *ctx = (rec_ctx_t *)app->screen_ctx;
    if (!ctx || bind->index >= ctx->wav_count) return;

    if (app->hal && app->hal->audio_is_playing && app->hal->audio_is_playing(app->hal->ctx)) {
        if (app->hal->audio_stop_play) app->hal->audio_stop_play(app->hal->ctx);
        lv_label_set_text(ctx->lbl_msg, "Playback stopped");
    } else {
        char err[80] = {0};
        if (nexa_rec_play(app->hal, ctx->wav_paths[bind->index], err, sizeof(err)) == NEXA_OK) {
            char msg[120];
            snprintf(msg, sizeof(msg), "Playing %.100s", ctx->wav_paths[bind->index]);
            lv_label_set_text(ctx->lbl_msg, msg);
        } else {
            lv_label_set_text(ctx->lbl_msg, err);
        }
    }
    refresh_rec_ui(app);
}

static void on_rec_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    rec_ctx_t *ctx = (rec_ctx_t *)app->screen_ctx;
    if (!app || !ctx) return;

    nexa_rec_status_t st = {0};
    if (app->hal && app->hal->audio_get_record_status) {
        app->hal->audio_get_record_status(app->hal->ctx, &st);
    }

    if (st.active) {
        uint32_t bytes = 0;
        nexa_err_t err = nexa_rec_stop(app->hal, &bytes);
        if (err == NEXA_OK) {
            char msg[96];
            snprintf(msg, sizeof(msg), "Saved WAV (%u bytes)", (unsigned)bytes);
            lv_label_set_text(ctx->lbl_msg, msg);
        } else {
            lv_label_set_text(ctx->lbl_msg, "Failed to finalize WAV");
        }
        refresh_wav_list(app);
    } else {
        char path[NEXA_MAX_PATH] = {0};
        char err_msg[96] = {0};
        if (nexa_rec_start(app->hal, path, sizeof(path), err_msg, sizeof(err_msg)) == NEXA_OK) {
            char msg[120];
            snprintf(msg, sizeof(msg), "Recording to %.96s", path);
            lv_label_set_text(ctx->lbl_msg, msg);
        } else {
            lv_label_set_text(ctx->lbl_msg, err_msg);
        }
    }
    refresh_rec_ui(app);
}

static void on_rec_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_RECORDER) {
        lv_timer_delete(t);
        return;
    }
    refresh_rec_ui(app);
}

void nexa_screen_recorder_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    rec_ctx_t *ctx = (rec_ctx_t *)calloc(1, sizeof(rec_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Recorder Deck */
    lv_obj_t *left = lv_obj_create(root);
    lv_obj_set_pos(left, 8, 8);
    lv_obj_set_size(left, app->portrait ? 304 : 224, 268);
    nexa_theme_apply_card(left, pal, true);
    lv_obj_remove_flag(left, LV_OBJ_FLAG_SCROLLABLE);

    ctx->dot_rec = lv_obj_create(left);
    lv_obj_remove_style_all(ctx->dot_rec);
    lv_obj_set_size(ctx->dot_rec, 12, 12);
    lv_obj_set_pos(ctx->dot_rec, 4, 4);
    lv_obj_set_style_radius(ctx->dot_rec, 6, 0);
    lv_obj_set_style_bg_opa(ctx->dot_rec, LV_OPA_COVER, 0);

    ctx->lbl_state = lv_label_create(left);
    lv_obj_set_pos(ctx->lbl_state, 24, 2);
    lv_obj_set_style_text_font(ctx->lbl_state, &lv_font_montserrat_12, 0);

    ctx->lbl_time = lv_label_create(left);
    lv_obj_set_style_text_font(ctx->lbl_time, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(ctx->lbl_time, pal->text, 0);
    lv_obj_align(ctx->lbl_time, LV_ALIGN_TOP_MID, 0, 34);

    ctx->bar_lvl = lv_bar_create(left);
    lv_obj_set_size(ctx->bar_lvl, 194, 12);
    lv_obj_align(ctx->bar_lvl, LV_ALIGN_TOP_MID, 0, 92);
    lv_bar_set_range(ctx->bar_lvl, 0, 100);
    lv_obj_set_style_bg_color(ctx->bar_lvl, pal->surface_alt, LV_PART_MAIN);
    lv_obj_set_style_bg_color(ctx->bar_lvl, pal->accent, LV_PART_INDICATOR);
    lv_obj_set_style_radius(ctx->bar_lvl, 6, LV_PART_MAIN);

    ctx->btn_rec = lv_button_create(left);
    lv_obj_set_size(ctx->btn_rec, 194, 52);
    lv_obj_align(ctx->btn_rec, LV_ALIGN_TOP_MID, 0, 122);
    lv_obj_add_event_cb(ctx->btn_rec, on_rec_btn, LV_EVENT_CLICKED, app);
    ctx->lbl_rec_btn = lv_label_create(ctx->btn_rec);
    lv_obj_set_style_text_font(ctx->lbl_rec_btn, &lv_font_montserrat_16, 0);
    lv_obj_center(ctx->lbl_rec_btn);

    ctx->lbl_msg = lv_label_create(left);
    lv_label_set_text(ctx->lbl_msg, "Explicit user-started local capture");
    lv_obj_set_width(ctx->lbl_msg, app->portrait ? 276 : 196);
    lv_label_set_long_mode(ctx->lbl_msg, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_msg, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_msg, pal->text_muted, 0);
    lv_obj_align(ctx->lbl_msg, LV_ALIGN_BOTTOM_LEFT, 2, -2);

    /* Right Saved WAVs Panel */
    lv_obj_t *right = lv_obj_create(root);
    lv_obj_set_pos(right, app->portrait ? 8 : 240, app->portrait ? 284 : 8);
    lv_obj_set_size(right, app->portrait ? 304 : 232, app->portrait ? 152 : 268);
    nexa_theme_apply_card(right, pal, false);
    lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lbl_rh = lv_label_create(right);
    lv_label_set_text(lbl_rh, "RECORDINGS (TAP TO PLAY)");
    lv_obj_set_style_text_font(lbl_rh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl_rh, pal->accent, 0);
    lv_obj_set_pos(lbl_rh, 2, 0);

    ctx->list = lv_obj_create(right);
    lv_obj_remove_style_all(ctx->list);
    lv_obj_set_pos(ctx->list, 0, 22);
    lv_obj_set_size(ctx->list, app->portrait ? 282 : 214, app->portrait ? 106 : 226);
    lv_obj_set_flex_flow(ctx->list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ctx->list, 5, 0);

    refresh_wav_list(app);
    refresh_rec_ui(app);
    ctx->timer = lv_timer_create(on_rec_timer, 250, app);
}
