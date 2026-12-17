#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char url[128];
    char key[96];

    lv_obj_t *alpha;
    lv_obj_t *lbl_status;
    lv_obj_t *body_card;
    lv_obj_t *lbl_transcript;
    lv_obj_t *btn_rec;
    lv_obj_t *lbl_rec;
    lv_obj_t *btn_cfg;
    lv_obj_t *lbl_cfg;
    lv_obj_t *btn_mode;
    lv_obj_t *lbl_mode;
    lv_obj_t *btn_lang;
    lv_obj_t *lbl_lang;

    lv_obj_t *modal;
    lv_obj_t *ta1;
    lv_obj_t *ta2;
    lv_obj_t *btn_mok;
    lv_obj_t *lbl_mok;
    lv_obj_t *kb;
    bool cfg_mode;
    int last_status_kind;
    uint32_t last_ai_seq;

    nexa_loading_box_t loader;
    lv_timer_t *timer;
    nexa_radxa_full_t rf;
    char scratch[1600];
} voice_ctx_t;

static void refresh_voice_ui(nexa_ui_app_t *app);

static void close_voice_modal(nexa_ui_app_t *app, voice_ctx_t *ctx) {
    if (!ctx) return;
    lv_obj_add_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, NULL);
}

static bool voice_back_override(void *app_ptr) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)app_ptr;
    voice_ctx_t *ctx = (voice_ctx_t *)app->screen_ctx;
    if (ctx && ctx->modal && !lv_obj_has_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN)) {
        close_voice_modal(app, ctx);
        return true;
    }
    return false;
}

static void open_voice_modal(nexa_ui_app_t *app, bool cfg) {
    voice_ctx_t *ctx = (voice_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->cfg_mode = cfg;
    if (cfg) {
        lv_textarea_set_placeholder_text(ctx->ta1, "Endpoint URL (https://api.openai.com/...)");
        lv_textarea_set_text(ctx->ta1, ctx->url);
        lv_textarea_set_text(ctx->ta2, ctx->key);
        lv_obj_set_pos(ctx->ta1, 8, 4);
        lv_obj_set_size(ctx->ta1, 372, 36);
        lv_obj_set_pos(ctx->ta2, 8, 44);
        lv_obj_set_size(ctx->ta2, 372, 36);
        lv_obj_clear_flag(ctx->ta2, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(ctx->btn_mok, 386, 4);
        lv_obj_set_size(ctx->btn_mok, 86, 76);
        lv_label_set_text(ctx->lbl_mok, "Save");
        lv_obj_set_size(ctx->kb, NEXA_SCREEN_WIDTH, 196);
        lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    } else {
        lv_textarea_set_placeholder_text(ctx->ta1, "Type your question...");
        lv_textarea_set_text(ctx->ta1, "");
        lv_obj_set_pos(ctx->ta1, 8, 6);
        lv_obj_set_size(ctx->ta1, 372, 42);
        lv_obj_add_flag(ctx->ta2, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(ctx->btn_mok, 386, 6);
        lv_obj_set_size(ctx->btn_mok, 86, 42);
        lv_label_set_text(ctx->lbl_mok, "Send");
        lv_obj_set_size(ctx->kb, NEXA_SCREEN_WIDTH, 228);
        lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    lv_keyboard_set_textarea(ctx->kb, ctx->ta1);
    lv_obj_clear_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, voice_back_override);
}

static void submit_voice_modal(nexa_ui_app_t *app) {
    voice_ctx_t *ctx = (voice_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    if (ctx->cfg_mode) {
        snprintf(ctx->url, sizeof(ctx->url), "%s", lv_textarea_get_text(ctx->ta1));
        snprintf(ctx->key, sizeof(ctx->key), "%s", lv_textarea_get_text(ctx->ta2));
        if (app->hal && app->hal->nvs_set_str) {
            (void)app->hal->nvs_set_str(app->hal->ctx, "ai_url", ctx->url);
            (void)app->hal->nvs_set_str(app->hal->ctx, "ai_key", ctx->key);
            if (app->hal->nvs_commit) (void)app->hal->nvs_commit(app->hal->ctx);
        }
    } else {
        const char *q = lv_textarea_get_text(ctx->ta1);
        if (q && q[0] != '\0') {
            nexa_radxa_telemetry_t rt = {0};
            if (app->hal && app->hal->radxa_get_telemetry) {
                app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
            }
            if (rt.connected && rt.full_caps) {
                if (app->hal && app->hal->radxa_ai_ask_mode) {
                    (void)app->hal->radxa_ai_ask_mode(app->hal->ctx, q, false, app->ai_agent_mode);
                } else if (app->hal && app->hal->radxa_ai_ask) {
                    (void)app->hal->radxa_ai_ask(app->hal->ctx, q, false);
                }
            } else if (app->hal && app->hal->net_voice_query) {
                (void)app->hal->net_voice_query(app->hal->ctx, ctx->url, ctx->key, q);
            }
        }
    }
    close_voice_modal(app, ctx);
    refresh_voice_ui(app);
}

static void on_ta_focus(lv_event_t *e) {
    voice_ctx_t *ctx = (voice_ctx_t *)lv_event_get_user_data(e);
    lv_keyboard_set_textarea(ctx->kb, (lv_obj_t *)lv_event_get_target(e));
}

static void on_ask_btn(lv_event_t *e) { open_voice_modal((nexa_ui_app_t *)lv_event_get_user_data(e), false); }
static void on_m_ok(lv_event_t *e) { submit_voice_modal((nexa_ui_app_t *)lv_event_get_user_data(e)); }

static void on_kb_evt(lv_event_t *e) {
    lv_event_code_t c = lv_event_get_code(e);
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (c == LV_EVENT_READY) submit_voice_modal(app);
    else if (c == LV_EVENT_CANCEL) close_voice_modal(app, (voice_ctx_t *)app->screen_ctx);
}

static void on_rec_wav(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->hal) return;

    nexa_radxa_telemetry_t rt = {0};
    if (app->hal->radxa_get_telemetry) app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
    bool use_radxa = (rt.connected && rt.full_caps && app->hal->audio_voice_start && app->hal->radxa_ai_send_voice);

    if (use_radxa) {
        bool v_act = false;
        if (app->hal->audio_voice_status) app->hal->audio_voice_status(app->hal->ctx, &v_act, NULL, NULL, NULL);
        if (v_act) {
            (void)app->hal->radxa_ai_send_voice(app->hal->ctx, app->ai_lang_en ? "en" : "vi", app->ai_agent_mode);
        } else {
            (void)app->hal->audio_voice_start(app->hal->ctx);
        }
    } else {
        nexa_rec_status_t rs = {0};
        if (app->hal->audio_get_record_status) app->hal->audio_get_record_status(app->hal->ctx, &rs);
        if (rs.active) {
            if (app->hal->audio_stop_record) (void)app->hal->audio_stop_record(app->hal->ctx, NULL);
        } else if (app->hal->audio_start_record) {
            if (app->hal->sd_mkdir) (void)app->hal->sd_mkdir(app->hal->ctx, "/recordings");
            (void)app->hal->audio_start_record(app->hal->ctx, "/recordings/VOICE_Q.WAV");
        }
    }
    refresh_voice_ui(app);
}

static void on_cfg_or_stop(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    voice_ctx_t *ctx = (voice_ctx_t *)app->screen_ctx;
    if (!app || !app->hal) return;
    nexa_radxa_telemetry_t rt = {0};
    if (app->hal->radxa_get_telemetry) app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
    if (rt.connected && rt.full_caps) {
        if (ctx && ctx->rf.ai_busy && app->hal->radxa_ai_cancel) {
            (void)app->hal->radxa_ai_cancel(app->hal->ctx);
        } else if (app->hal->radxa_ai_ask_mode) {
            (void)app->hal->radxa_ai_ask_mode(app->hal->ctx, "New session started. Reply OK.", true, app->ai_agent_mode);
        }
        refresh_voice_ui(app);
    } else {
        open_voice_modal(app, true);
    }
}

static void on_voice_mode_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) { app->ai_agent_mode = !app->ai_agent_mode; refresh_voice_ui(app); }
}

static void on_voice_lang_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) { app->ai_lang_en = !app->ai_lang_en; refresh_voice_ui(app); }
}

static void refresh_voice_ui(nexa_ui_app_t *app) {
    voice_ctx_t *ctx = (voice_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    nexa_radxa_telemetry_t rt = {0};
    if (app->hal && app->hal->radxa_get_telemetry) {
        app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
    }
    bool use_radxa = (rt.connected && rt.full_caps && app->hal && app->hal->radxa_get_full);

    nexa_rec_status_t rs = {0};
    if (app->hal && app->hal->audio_get_record_status) app->hal->audio_get_record_status(app->hal->ctx, &rs);

    bool voice_rec = false;
    uint32_t v_el_ms = 0;
    uint8_t v_lvl = 0;
    if (use_radxa && app->hal && app->hal->audio_voice_status) {
        app->hal->audio_voice_status(app->hal->ctx, &voice_rec, &v_el_ms, &v_lvl, NULL);
    }

    bool loading_now = false;
    int st_kind = 0;

    if (use_radxa) {
        memset(&ctx->rf, 0, sizeof(ctx->rf));
        app->hal->radxa_get_full(app->hal->ctx, &ctx->rf);
        lv_obj_clear_flag(ctx->btn_mode, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(ctx->btn_lang, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(ctx->btn_cfg, 66, 30);

        nexa_ui_set_label_if_changed(ctx->lbl_rec, voice_rec ? LV_SYMBOL_OK " Send" : LV_SYMBOL_AUDIO " Talk");
        nexa_theme_apply_btn(ctx->btn_rec, pal,
                             voice_rec ? lv_color_hex(0x3A1219) : pal->accent_dim,
                             voice_rec ? pal->danger : pal->accent);
        nexa_ui_set_label_if_changed(ctx->lbl_cfg, ctx->rf.ai_busy ? "Stop" : "New");
        nexa_theme_apply_btn(ctx->btn_cfg, pal,
                             ctx->rf.ai_busy ? lv_color_hex(0x3A1219) : pal->surface_alt,
                             ctx->rf.ai_busy ? pal->danger : pal->text);
        nexa_ui_set_label_if_changed(ctx->lbl_mode, app->ai_agent_mode ? "Agent" : "RO");
        nexa_theme_apply_btn(ctx->btn_mode, pal,
                             app->ai_agent_mode ? pal->warn : pal->accent_dim,
                             app->ai_agent_mode ? lv_color_hex(0x0B1220) : pal->accent);
        nexa_ui_set_label_if_changed(ctx->lbl_lang, app->ai_lang_en ? "EN" : "VI");

        if (voice_rec) {
            st_kind = 6;
            snprintf(ctx->scratch, sizeof(ctx->scratch), "Mic %.1fs | VU %u%% - Tap Send!",
                     (double)v_el_ms / 1000.0, (unsigned)v_lvl);
            nexa_ui_set_label_if_changed(ctx->lbl_status, ctx->scratch);
            if (ctx->last_status_kind != st_kind) lv_obj_set_style_text_color(ctx->lbl_status, pal->danger, 0);
        } else if (ctx->rf.ai_busy) {
            st_kind = 4;
            nexa_ui_set_label_if_changed(ctx->lbl_status,
                                         ctx->rf.ai_stage[0] ? ctx->rf.ai_stage : "Radxa Codex thinking...");
            if (ctx->last_status_kind != st_kind) lv_obj_set_style_text_color(ctx->lbl_status, pal->accent, 0);
        } else if (ctx->rf.ai_error[0] != '\0') {
            st_kind = 2;
            nexa_ui_set_label_if_changed(ctx->lbl_status, ctx->rf.ai_error);
            if (ctx->last_status_kind != st_kind) lv_obj_set_style_text_color(ctx->lbl_status, pal->warn, 0);
        } else {
            st_kind = 5;
            snprintf(ctx->scratch, sizeof(ctx->scratch), "Radxa Voice + Codex [%s|%s]",
                     app->ai_agent_mode ? "Agent" : "RO", app->ai_lang_en ? "EN" : "VI");
            nexa_ui_set_label_if_changed(ctx->lbl_status, ctx->scratch);
            if (ctx->last_status_kind != st_kind) lv_obj_set_style_text_color(ctx->lbl_status, pal->ok, 0);
        }
        ctx->last_status_kind = st_kind;

        if (ctx->rf.ai_busy) {
            snprintf(ctx->scratch, sizeof(ctx->scratch), "You: %s\n\nCodex: %s",
                     ctx->rf.ai_prompt[0] ? ctx->rf.ai_prompt : "...",
                     ctx->rf.ai_stage[0] ? ctx->rf.ai_stage : "Thinking...");
            nexa_ui_set_label_if_changed(ctx->lbl_transcript, ctx->scratch);
        } else if (ctx->rf.ai_ready && ctx->rf.ai_reply[0] != '\0') {
            if (strncmp(ctx->rf.ai_reply, "You: ", 5) == 0 || strncmp(ctx->rf.ai_reply, "...\n", 4) == 0) {
                nexa_ui_set_label_if_changed(ctx->lbl_transcript, ctx->rf.ai_reply);
            } else {
                snprintf(ctx->scratch, sizeof(ctx->scratch), "You: %.160s\n\nCodex: %.1400s",
                         ctx->rf.ai_prompt, ctx->rf.ai_reply);
                nexa_ui_set_label_if_changed(ctx->lbl_transcript, ctx->scratch);
            }
        } else {
            nexa_ui_set_label_if_changed(ctx->lbl_transcript,
                              "Radxa Voice + Codex Ready (no microSD required).\n"
                              "- Tap Talk to speak into onboard mic, then Send.\n"
                              "- Or tap Type to ask Codex; toggle RO/Agent and VI/EN.");
        }
        if (ctx->rf.ai_seq != ctx->last_ai_seq) {
            ctx->last_ai_seq = ctx->rf.ai_seq;
            if (ctx->body_card) lv_obj_scroll_to_y(ctx->body_card, LV_COORD_MAX, LV_ANIM_OFF);
        }
    } else {
        lv_obj_add_flag(ctx->btn_mode, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(ctx->btn_lang, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(ctx->btn_cfg, 114, 30);
        nexa_ui_set_label_if_changed(ctx->lbl_rec, rs.active ? "Stop Mic" : "Rec WAV");
        nexa_theme_apply_btn(ctx->btn_rec, pal, pal->accent_dim, pal->accent);
        nexa_ui_set_label_if_changed(ctx->lbl_cfg, "Config");
        nexa_theme_apply_btn(ctx->btn_cfg, pal, pal->surface_alt, pal->text);
        nexa_voice_state_t vs = {0};
        if (app->hal && app->hal->net_voice_get) app->hal->net_voice_get(app->hal->ctx, &vs);
        loading_now = vs.loading;

        if (vs.error[0] != '\0') {
            st_kind = 2;
            nexa_ui_set_label_if_changed(ctx->lbl_status, vs.error);
            if (ctx->last_status_kind != st_kind) lv_obj_set_style_text_color(ctx->lbl_status, pal->warn, 0);
        } else if (ctx->url[0] == '\0') {
            st_kind = 1;
            nexa_ui_set_label_if_changed(ctx->lbl_status, "Tap Config to set Cloud AI endpoint");
            if (ctx->last_status_kind != st_kind) lv_obj_set_style_text_color(ctx->lbl_status, pal->text_muted, 0);
        } else {
            st_kind = 3;
            nexa_ui_set_label_if_changed(ctx->lbl_status, "Cloud endpoint configured (Wi-Fi required)");
            if (ctx->last_status_kind != st_kind) lv_obj_set_style_text_color(ctx->lbl_status, pal->accent, 0);
        }
        ctx->last_status_kind = st_kind;

        if (vs.ready && vs.reply[0] != '\0') {
            char buf[384];
            snprintf(buf, sizeof(buf), "You: %s\n\nAlpha: %s", vs.last_prompt, vs.reply);
            nexa_ui_set_label_if_changed(ctx->lbl_transcript, buf);
        } else {
            nexa_ui_set_label_if_changed(ctx->lbl_transcript,
                              "Cloud Voice & Text Assistant.\n"
                              "- Rec WAV captures local ES8311 mic to /recordings/VOICE_Q.WAV.\n"
                              "- Ask Text sends prompt to your OpenAI endpoint (or Radxa Codex in Full Mode).");
        }
    }

    nexa_alpha_state_t ast = (loading_now || (use_radxa && ctx->rf.ai_busy)) ? NEXA_ALPHA_SCANNING :
                             ((rs.active || voice_rec) ? NEXA_ALPHA_RECORDING : NEXA_ALPHA_IDLE);
    nexa_avatar_draw(app, ctx->alpha, ast, pal, app->anim_frame, 3);
    if (loading_now != ctx->loader.active) {
        nexa_ui_loading_set(&ctx->loader, loading_now, "Querying Cloud AI...");
    }
}

static void on_voice_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_VOICE) {
        lv_timer_delete(t);
        return;
    }
    voice_ctx_t *ctx = (voice_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    if (ctx->modal && !lv_obj_has_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN) && !ctx->loader.active) {
        return;
    }
    if (ctx->loader.active) nexa_ui_loading_tick(&ctx->loader);
    refresh_voice_ui(app);
}

void nexa_screen_voice_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    voice_ctx_t *ctx = (voice_ctx_t *)calloc(1, sizeof(voice_ctx_t));
    app->screen_ctx = ctx;

    if (app->hal && app->hal->nvs_get_str) {
        (void)app->hal->nvs_get_str(app->hal->ctx, "ai_url", ctx->url, sizeof(ctx->url));
        (void)app->hal->nvs_get_str(app->hal->ctx, "ai_key", ctx->key, sizeof(ctx->key));
    }

    lv_obj_t *root = app->content_area;

    lv_obj_t *hdr = lv_obj_create(root);
    lv_obj_set_pos(hdr, 8, 8);
    lv_obj_set_size(hdr, 464, 72);
    nexa_theme_apply_card(hdr, pal, true);
    lv_obj_remove_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    ctx->alpha = nexa_alpha_create(hdr, 3); /* 48x48 */
    lv_obj_set_pos(ctx->alpha, 0, 0);

    ctx->lbl_status = lv_label_create(hdr);
    lv_obj_set_pos(ctx->lbl_status, 56, 2);
    lv_obj_set_width(ctx->lbl_status, 394);
    lv_label_set_long_mode(ctx->lbl_status, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(ctx->lbl_status, &lv_font_montserrat_12, 0);

    lv_obj_t *vrow = lv_obj_create(hdr);
    lv_obj_remove_style_all(vrow);
    lv_obj_set_pos(vrow, 56, 22);
    lv_obj_set_size(vrow, 394, 30);
    lv_obj_set_flex_flow(vrow, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(vrow, 4, 0);

    lv_obj_t *bask = lv_button_create(vrow);
    lv_obj_set_size(bask, 90, 30);
    nexa_theme_apply_btn(bask, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(bask, on_ask_btn, LV_EVENT_CLICKED, app);
    lv_obj_t *la = lv_label_create(bask);
    lv_label_set_text(la, "Ask Text");
    lv_obj_set_style_text_font(la, &lv_font_montserrat_12, 0);
    lv_obj_center(la);

    ctx->btn_rec = lv_button_create(vrow);
    lv_obj_set_size(ctx->btn_rec, 92, 30);
    nexa_theme_apply_btn(ctx->btn_rec, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(ctx->btn_rec, on_rec_wav, LV_EVENT_CLICKED, app);
    ctx->lbl_rec = lv_label_create(ctx->btn_rec);
    lv_obj_set_style_text_font(ctx->lbl_rec, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_rec);

    ctx->btn_cfg = lv_button_create(vrow);
    lv_obj_set_size(ctx->btn_cfg, 66, 30);
    nexa_theme_apply_btn(ctx->btn_cfg, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(ctx->btn_cfg, on_cfg_or_stop, LV_EVENT_CLICKED, app);
    ctx->lbl_cfg = lv_label_create(ctx->btn_cfg);
    lv_label_set_text(ctx->lbl_cfg, "Config");
    lv_obj_set_style_text_font(ctx->lbl_cfg, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_cfg);

    ctx->btn_mode = lv_button_create(vrow);
    lv_obj_set_size(ctx->btn_mode, 74, 30);
    nexa_theme_apply_btn(ctx->btn_mode, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(ctx->btn_mode, on_voice_mode_btn, LV_EVENT_CLICKED, app);
    ctx->lbl_mode = lv_label_create(ctx->btn_mode);
    lv_label_set_text(ctx->lbl_mode, "RO");
    lv_obj_set_style_text_font(ctx->lbl_mode, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_mode);

    ctx->btn_lang = lv_button_create(vrow);
    lv_obj_set_size(ctx->btn_lang, 56, 30);
    nexa_theme_apply_btn(ctx->btn_lang, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(ctx->btn_lang, on_voice_lang_btn, LV_EVENT_CLICKED, app);
    ctx->lbl_lang = lv_label_create(ctx->btn_lang);
    lv_label_set_text(ctx->lbl_lang, "VI");
    lv_obj_set_style_text_font(ctx->lbl_lang, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_lang);

    ctx->body_card = lv_obj_create(root);
    lv_obj_set_pos(ctx->body_card, 8, 86);
    lv_obj_set_size(ctx->body_card, 464, 190);
    nexa_theme_apply_card(ctx->body_card, pal, false);

    ctx->lbl_transcript = lv_label_create(ctx->body_card);
    lv_obj_set_width(ctx->lbl_transcript, 434);
    lv_label_set_long_mode(ctx->lbl_transcript, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_transcript, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_transcript, pal->text, 0);

    /* Compact 3.5" Modal (same-row input + action button, status bar '<' handles back) */
    ctx->modal = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->modal);
    lv_obj_set_pos(ctx->modal, 0, 0);
    lv_obj_set_size(ctx->modal, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_style_bg_color(ctx->modal, pal->bg, 0);
    lv_obj_set_style_bg_opa(ctx->modal, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ctx->modal, LV_OBJ_FLAG_SCROLLABLE);

    ctx->ta1 = lv_textarea_create(ctx->modal);
    lv_obj_set_pos(ctx->ta1, 8, 6);
    lv_obj_set_size(ctx->ta1, 372, 42);
    lv_textarea_set_one_line(ctx->ta1, true);
    lv_obj_set_style_bg_color(ctx->ta1, pal->surface, 0);
    lv_obj_set_style_text_color(ctx->ta1, pal->text, 0);
    lv_obj_set_style_border_color(ctx->ta1, pal->accent, 0);
    lv_obj_add_event_cb(ctx->ta1, on_ta_focus, LV_EVENT_FOCUSED, ctx);

    ctx->ta2 = lv_textarea_create(ctx->modal);
    lv_obj_set_pos(ctx->ta2, 8, 44);
    lv_obj_set_size(ctx->ta2, 372, 36);
    lv_textarea_set_one_line(ctx->ta2, true);
    lv_textarea_set_placeholder_text(ctx->ta2, "API Key (Bearer token)...");
    lv_obj_set_style_bg_color(ctx->ta2, pal->surface, 0);
    lv_obj_set_style_text_color(ctx->ta2, pal->text, 0);
    lv_obj_set_style_border_color(ctx->ta2, pal->accent, 0);
    lv_obj_add_event_cb(ctx->ta2, on_ta_focus, LV_EVENT_FOCUSED, ctx);

    ctx->btn_mok = lv_button_create(ctx->modal);
    lv_obj_set_pos(ctx->btn_mok, 386, 6);
    lv_obj_set_size(ctx->btn_mok, 86, 42);
    nexa_theme_apply_btn(ctx->btn_mok, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(ctx->btn_mok, on_m_ok, LV_EVENT_CLICKED, app);
    ctx->lbl_mok = lv_label_create(ctx->btn_mok);
    lv_label_set_text(ctx->lbl_mok, "Send");
    lv_obj_set_style_text_font(ctx->lbl_mok, &lv_font_montserrat_14, 0);
    lv_obj_center(ctx->lbl_mok);

    ctx->kb = lv_keyboard_create(ctx->modal);
    lv_obj_set_size(ctx->kb, NEXA_SCREEN_WIDTH, 228);
    lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(ctx->ta1, on_kb_evt, LV_EVENT_READY, app);
    lv_obj_add_event_cb(ctx->ta2, on_kb_evt, LV_EVENT_READY, app);
    lv_obj_add_event_cb(ctx->kb, on_kb_evt, LV_EVENT_CANCEL, app);
    lv_obj_add_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);

    nexa_ui_loading_create(&ctx->loader, root, pal, 286, 146);
    refresh_voice_ui(app);
    ctx->timer = lv_timer_create(on_voice_timer, 220, app);
}
