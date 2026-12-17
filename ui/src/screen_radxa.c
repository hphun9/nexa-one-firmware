#include "nexa/radxa_proto.h"
#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RADXA_TAB_COUNT 6
#define MAX_LIST_ROWS 16

typedef struct {
    void *ctx_void;
    int idx;
} row_bind_t;

typedef struct {
    nexa_ui_app_t *app;

    lv_obj_t *tab_btns[RADXA_TAB_COUNT];
    lv_obj_t *tab_lbls[RADXA_TAB_COUNT];
    lv_obj_t *body;

    /* Tab 0: Monitor */
    lv_obj_t *lbl_status;
    lv_obj_t *lbl_mode;
    lv_obj_t *lbl_proto;
    lv_obj_t *val_lbls[4];
    lv_obj_t *val_bars[4];
    int last_online;

    /* Tab 1: Codex AI */
    lv_obj_t *ai_avatar;
    lv_obj_t *lbl_ai_status;
    lv_obj_t *btn_ai_mic;
    lv_obj_t *lbl_ai_mic;
    lv_obj_t *btn_ai_stop;
    lv_obj_t *lbl_ai_stop;
    lv_obj_t *btn_ai_mode;
    lv_obj_t *lbl_ai_mode;
    lv_obj_t *btn_ai_lang;
    lv_obj_t *lbl_ai_lang;
    lv_obj_t *ai_box;
    lv_obj_t *lbl_ai_body;
    uint32_t last_ai_seq;

    /* Tab 2: Terminal (Termius UI) */
    lv_obj_t *lbl_term_cwd;
    lv_obj_t *term_con;
    lv_obj_t *lbl_term_out;
    bool term_cleared;
    uint32_t last_term_seq;

    /* Shared row callback table (safe static memory inside ctx) */
    nexa_radxa_full_t rf;
    char scratch[1600];
    row_bind_t chip_binds[8];
    row_bind_t keybar_binds[10];
    char term_hist[10][96];
    int term_hist_cnt;
    int term_hist_pos;

    /* Tab 3: Net (Radxa Wi-Fi & BT) */
    lv_obj_t *net_sub_btns[2];
    lv_obj_t *btn_net_pwr;
    lv_obj_t *lbl_net_pwr;
    lv_obj_t *lbl_net_status;
    lv_obj_t *net_box;
    uint32_t last_net_seq;
    bool net_requested;

    /* Tab 4: Tasks */
    uint8_t tasks_subtab; /* 0=overview, 1=procs, 2=services, 3=projects */
    lv_obj_t *tasks_sub_btns[4];
    lv_obj_t *tasks_box;
    uint32_t last_tasks_seq;
    bool tasks_requested;

    /* Tab 5: Files */
    lv_obj_t *lbl_files_path;
    lv_obj_t *files_box;
    uint32_t last_files_seq;
    uint32_t last_prev_seq;
    bool files_requested;

    /* Shared row callback table (safe static memory inside ctx) */
    char row_names[MAX_LIST_ROWS][96];
    char row_meta[MAX_LIST_ROWS][48];
    bool row_is_dir[MAX_LIST_ROWS];
    row_bind_t row_binds[MAX_LIST_ROWS];
    int row_count;
    char cur_files_path[160];
    char cur_files_parent[160];
    char pending_wifi_ssid[48];

    /* Shared Compact Input Modal (1=AI Ask, 2=Term Cmd, 3=Radxa Wi-Fi Pass) */
    lv_obj_t *modal;
    lv_obj_t *ta_input;
    lv_obj_t *lbl_send;
    lv_obj_t *kb;
    uint8_t modal_kind;

    /* Termius Split-Screen Terminal Dock */
    lv_obj_t *term_kb_overlay;
    lv_obj_t *term_mini_con;
    lv_obj_t *lbl_term_mini;
    lv_obj_t *ta_term;
    lv_obj_t *kb_term;

    /* File Preview Overlay */
    lv_obj_t *preview_modal;
    lv_obj_t *lbl_prev_path;
    lv_obj_t *lbl_prev_body;

    /* Power Confirmation Modal */
    lv_obj_t *confirm_backdrop;
    lv_obj_t *lbl_conf_title;
    lv_obj_t *lbl_conf_body;
    char pending_action[16];

    nexa_loading_box_t loader;
    uint8_t probe_ticks;
    lv_timer_t *timer;
} radxa_ctx_t;

static void refresh_radxa_ui(nexa_ui_app_t *app);
static void build_active_tab(nexa_ui_app_t *app);

static void fmt_uptime_short(uint32_t sec, char *out, size_t len) {
    uint32_t d = sec / 86400U;
    uint32_t h = (sec % 86400U) / 3600U;
    uint32_t m = (sec % 3600U) / 60U;
    if (d > 0U) snprintf(out, len, "%ud %uh", (unsigned)d, (unsigned)h);
    else snprintf(out, len, "%uh %02um", (unsigned)h, (unsigned)m);
}

static void set_bar_color_val(lv_obj_t *bar, int val, int warn_thr, int crit_thr, const nexa_palette_t *pal) {
    if (!bar) return;
    if (val < 0) val = 0;
    if (lv_bar_get_value(bar) != val) {
        lv_bar_set_value(bar, val, LV_ANIM_OFF);
    }
    lv_color_t col = (val >= crit_thr) ? pal->danger :
                     (val >= warn_thr) ? pal->warn : pal->accent;
    lv_obj_set_style_bg_color(bar, col, LV_PART_INDICATOR);
}

static bool radxa_back_override(void *app_ptr) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)app_ptr;
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return false;
    if (ctx->term_kb_overlay && !lv_obj_has_flag(ctx->term_kb_overlay, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(ctx->term_kb_overlay, LV_OBJ_FLAG_HIDDEN);
        nexa_ui_set_back_override(app, NULL);
        return true;
    }
    if (ctx->modal && !lv_obj_has_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);
        nexa_ui_set_back_override(app, NULL);
        return true;
    }
    if (ctx->preview_modal && !lv_obj_has_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN);
        nexa_ui_set_back_override(app, NULL);
        return true;
    }
    if (ctx->confirm_backdrop && !lv_obj_has_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN)) {
        ctx->pending_action[0] = '\0';
        lv_obj_add_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN);
        nexa_ui_set_back_override(app, NULL);
        return true;
    }
    return false;
}

static void open_input_modal(nexa_ui_app_t *app, uint8_t kind) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->modal_kind = kind;
    lv_textarea_set_text(ctx->ta_input, "");
    if (kind == 1) {
        lv_textarea_set_placeholder_text(ctx->ta_input, "Ask Codex on Radxa...");
        lv_label_set_text(ctx->lbl_send, "Ask");
    } else if (kind == 3) {
        char ph[72];
        snprintf(ph, sizeof(ph), "Password for %.36s (blank=open/saved)...", ctx->pending_wifi_ssid);
        lv_textarea_set_placeholder_text(ctx->ta_input, ph);
        lv_label_set_text(ctx->lbl_send, "Join");
    } else {
        lv_textarea_set_placeholder_text(ctx->ta_input, "Enter bash command...");
        lv_label_set_text(ctx->lbl_send, "Run");
    }
    lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(ctx->kb, ctx->ta_input);
    lv_obj_clear_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(ctx->modal);
    nexa_ui_set_back_override(app, radxa_back_override);
}

static void submit_input_modal(nexa_ui_app_t *app) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const char *txt = lv_textarea_get_text(ctx->ta_input);
    if (app->hal) {
        if (ctx->modal_kind == 3 && ctx->pending_wifi_ssid[0] != '\0' && app->hal->radxa_wifi_connect) {
            (void)app->hal->radxa_wifi_connect(app->hal->ctx, ctx->pending_wifi_ssid, txt ? txt : "");
            ctx->pending_wifi_ssid[0] = '\0';
        } else if (txt && txt[0] != '\0') {
            if (ctx->modal_kind == 1) {
                if (app->hal->radxa_ai_ask_mode) {
                    (void)app->hal->radxa_ai_ask_mode(app->hal->ctx, txt, false, app->ai_agent_mode);
                } else if (app->hal->radxa_ai_ask) {
                    (void)app->hal->radxa_ai_ask(app->hal->ctx, txt, false);
                }
            } else if (ctx->modal_kind == 2 && app->hal->radxa_term_exec) {
                ctx->term_cleared = false;
                (void)app->hal->radxa_term_exec(app->hal->ctx, txt);
            }
        }
    }
    lv_obj_add_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, NULL);
    refresh_radxa_ui(app);
}

static void on_modal_send(lv_event_t *e) { submit_input_modal((nexa_ui_app_t *)lv_event_get_user_data(e)); }

static void on_modal_kb(lv_event_t *e) {
    lv_event_code_t c = lv_event_get_code(e);
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (c == LV_EVENT_READY) submit_input_modal(app);
    else if (c == LV_EVENT_CANCEL) (void)radxa_back_override(app);
}

static void on_close_preview(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    lv_obj_add_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, NULL);
}

static void update_tab_styles(nexa_ui_app_t *app) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    for (int i = 0; i < RADXA_TAB_COUNT; i++) {
        bool active = (app->radxa_tab == (uint8_t)i);
        lv_obj_set_style_bg_color(ctx->tab_btns[i], active ? pal->accent : pal->surface_alt, 0);
        lv_obj_set_style_border_color(ctx->tab_btns[i], active ? pal->accent : pal->border, 0);
        lv_obj_set_style_text_color(ctx->tab_lbls[i], active ? lv_color_hex(0x0B1220) : pal->text, 0);
    }
}

static void switch_tab(nexa_ui_app_t *app, uint8_t tab) {
    if (!app || tab >= RADXA_TAB_COUNT) return;
    app->radxa_tab = tab;
    update_tab_styles(app);
    build_active_tab(app);
    refresh_radxa_ui(app);
}

static void on_tab_clicked(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (b && b->ctx_void) switch_tab((nexa_ui_app_t *)b->ctx_void, (uint8_t)b->idx);
}

/* ---- Tab 0 Callbacks ---- */
static void on_cycle_mode(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    app->settings.op_mode = (nexa_op_mode_t)(((int)app->settings.op_mode + 1) % NEXA_MODE_COUNT);
    (void)nexa_settings_save(app->hal, &app->settings);
    refresh_radxa_ui(app);
}

static void on_probe_radxa(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    if (app->hal && app->hal->radxa_probe_nonblocking) {
        char tmp[64];
        (void)app->hal->radxa_probe_nonblocking(app->hal->ctx, 0, tmp, sizeof(tmp));
    }
    ctx->probe_ticks = 3;
    nexa_ui_loading_set(&ctx->loader, true, "Probing Radxa Zero 3W (USB v1)...");
}

static void open_power_confirm(nexa_ui_app_t *app, const char *action) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    snprintf(ctx->pending_action, sizeof(ctx->pending_action), "%s", action);
    bool is_reboot = (strcmp(action, "restart") == 0);
    lv_label_set_text(ctx->lbl_conf_title, is_reboot ? "Reboot Radxa Zero 3W?" : "Shutdown Radxa Zero 3W?");
    lv_label_set_text(ctx->lbl_conf_body,
                      is_reboot
                          ? "Send system.power.request (restart)? Confirm on Radxa terminal if prompted."
                          : "Send system.power.request (shutdown)? Confirm on Radxa terminal if prompted.");
    lv_obj_clear_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(ctx->confirm_backdrop);
    nexa_ui_set_back_override(app, radxa_back_override);
}

static void on_reboot_btn(lv_event_t *e) { open_power_confirm((nexa_ui_app_t *)lv_event_get_user_data(e), "restart"); }
static void on_shutdown_btn(lv_event_t *e) { open_power_confirm((nexa_ui_app_t *)lv_event_get_user_data(e), "shutdown"); }
static void on_conf_cancel(lv_event_t *e) { (void)radxa_back_override((nexa_ui_app_t *)lv_event_get_user_data(e)); }

static void on_conf_ok(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    char act[16];
    snprintf(act, sizeof(act), "%s", ctx->pending_action);
    ctx->pending_action[0] = '\0';
    lv_obj_add_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN);
    nexa_ui_set_back_override(app, NULL);
    if (act[0] && app->hal && app->hal->radxa_request_power) {
        (void)app->hal->radxa_request_power(app->hal->ctx, act);
    }
    refresh_radxa_ui(app);
}

/* ---- Tab 1 (AI Codex + Onboard Mic STT) Callbacks ---- */
static void on_ai_ask_open(lv_event_t *e) { open_input_modal((nexa_ui_app_t *)lv_event_get_user_data(e), 1); }

static void on_ai_mic_btn(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->hal) return;
    bool rec_active = false;
    if (app->hal->audio_voice_status) {
        app->hal->audio_voice_status(app->hal->ctx, &rec_active, NULL, NULL, NULL);
    }
    if (rec_active) {
        if (app->hal->radxa_ai_send_voice) {
            (void)app->hal->radxa_ai_send_voice(
                app->hal->ctx, app->ai_lang_en ? "en" : "vi", app->ai_agent_mode);
        }
    } else if (app->hal->audio_voice_start) {
        (void)app->hal->audio_voice_start(app->hal->ctx);
    }
    refresh_radxa_ui(app);
}

static void on_ai_stop_or_new(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!app || !app->hal) return;
    if (ctx && ctx->rf.ai_busy) {
        if (app->hal->radxa_ai_cancel) (void)app->hal->radxa_ai_cancel(app->hal->ctx);
    } else {
        if (app->hal->radxa_ai_ask_mode) {
            (void)app->hal->radxa_ai_ask_mode(app->hal->ctx, "New session started. Reply OK.", true, app->ai_agent_mode);
        } else if (app->hal->radxa_ai_ask) {
            (void)app->hal->radxa_ai_ask(app->hal->ctx, "New session started. Reply OK.", true);
        }
    }
    refresh_radxa_ui(app);
}

static void on_ai_toggle_mode(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    app->ai_agent_mode = !app->ai_agent_mode;
    refresh_radxa_ui(app);
}

static void on_ai_toggle_lang(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    app->ai_lang_en = !app->ai_lang_en;
    refresh_radxa_ui(app);
}

static void on_ai_cycle_style(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    app->settings.avatar_style = (uint8_t)((app->settings.avatar_style + 1U) % NEXA_AVATAR_COUNT);
    (void)nexa_settings_save(app->hal, &app->settings);
    refresh_radxa_ui(app);
}

static const char *AI_CHIP_LABELS[5] = { "Health", "Disk", "Procs", "Net", "Projects" };
static const char *AI_CHIP_PROMPTS[5] = {
    "Check Radxa system health, load, temperature, and memory usage.",
    "Summarize disk usage and largest directories on this Radxa.",
    "Which processes are consuming the most CPU and memory right now?",
    "Check network interfaces, IP address, and connectivity status.",
    "List directories inside ~/projects and report any git status."
};

static void on_ai_chip(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    nexa_ui_app_t *app = (nexa_ui_app_t *)b->ctx_void;
    if (app->hal && b->idx >= 0 && b->idx < 5) {
        if (app->hal->radxa_ai_ask_mode) {
            (void)app->hal->radxa_ai_ask_mode(app->hal->ctx, AI_CHIP_PROMPTS[b->idx], false, app->ai_agent_mode);
        } else if (app->hal->radxa_ai_ask) {
            (void)app->hal->radxa_ai_ask(app->hal->ctx, AI_CHIP_PROMPTS[b->idx], false);
        }
    }
    refresh_radxa_ui(app);
}

/* ---- Tab 2 (Termius-Style Mobile Terminal) Callbacks ---- */
static void push_term_hist(radxa_ctx_t *ctx, const char *cmd) {
    if (!ctx || !cmd || cmd[0] == '\0') return;
    if (ctx->term_hist_cnt > 0 && strcmp(ctx->term_hist[ctx->term_hist_cnt - 1], cmd) == 0) {
        ctx->term_hist_pos = ctx->term_hist_cnt;
        return;
    }
    if (ctx->term_hist_cnt < 10) {
        snprintf(ctx->term_hist[ctx->term_hist_cnt++], 96, "%s", cmd);
    } else {
        memmove(ctx->term_hist[0], ctx->term_hist[1], 9U * sizeof(ctx->term_hist[0]));
        snprintf(ctx->term_hist[9], 96, "%s", cmd);
    }
    ctx->term_hist_pos = ctx->term_hist_cnt;
}

static void open_term_kb(nexa_ui_app_t *app) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx || !ctx->term_kb_overlay) return;
    lv_obj_align(ctx->kb_term, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(ctx->kb_term, ctx->ta_term);
    lv_obj_clear_flag(ctx->term_kb_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(ctx->term_kb_overlay);
    nexa_ui_set_back_override(app, radxa_back_override);
    refresh_radxa_ui(app);
    if (ctx->term_mini_con) {
        lv_obj_scroll_to_y(ctx->term_mini_con, LV_COORD_MAX, LV_ANIM_OFF);
    }
}

static void on_term_cmd_open(lv_event_t *e) { open_term_kb((nexa_ui_app_t *)lv_event_get_user_data(e)); }

static void submit_term_kb(nexa_ui_app_t *app) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx || !ctx->ta_term) return;
    const char *txt = lv_textarea_get_text(ctx->ta_term);
    ctx->term_cleared = false;
    if (app->hal) {
        if (txt && txt[0] != '\0') {
            push_term_hist(ctx, txt);
            if (app->hal->radxa_term_exec) {
                (void)app->hal->radxa_term_exec(app->hal->ctx, txt);
            }
            lv_textarea_set_text(ctx->ta_term, "");
        } else if (app->hal->radxa_term_input) {
            (void)app->hal->radxa_term_input(app->hal->ctx, "\n");
        }
    }
    refresh_radxa_ui(app);
}

static void on_term_run_btn(lv_event_t *e) { submit_term_kb((nexa_ui_app_t *)lv_event_get_user_data(e)); }

static void on_term_kb_evt(lv_event_t *e) {
    lv_event_code_t c = lv_event_get_code(e);
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (c == LV_EVENT_READY) submit_term_kb(app);
    else if (c == LV_EVENT_CANCEL) (void)radxa_back_override(app);
}

static const char *EXTRA_KEY_LABELS[9] = { "^C", "Tab", "Up", "Dn", "/", "-", "~", "|", "Hide" };

static void on_term_extra_key(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    nexa_ui_app_t *app = (nexa_ui_app_t *)b->ctx_void;
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;

    switch (b->idx) {
        case 0: /* ^C */
            if (app->hal && app->hal->radxa_term_interrupt) {
                (void)app->hal->radxa_term_interrupt(app->hal->ctx);
            }
            break;
        case 1: /* Tab */
            if (app->hal && app->hal->radxa_term_input) {
                const char *cur = ctx->ta_term ? lv_textarea_get_text(ctx->ta_term) : "";
                if (cur && cur[0] != '\0') {
                    char buf[192];
                    snprintf(buf, sizeof(buf), "%s\t", cur);
                    (void)app->hal->radxa_term_input(app->hal->ctx, buf);
                    lv_textarea_set_text(ctx->ta_term, "");
                } else {
                    (void)app->hal->radxa_term_input(app->hal->ctx, "\t");
                }
            }
            break;
        case 2: /* Up */
            if (ctx->term_hist_cnt > 0 && ctx->ta_term) {
                if (ctx->term_hist_pos > 0) ctx->term_hist_pos--;
                lv_textarea_set_text(ctx->ta_term, ctx->term_hist[ctx->term_hist_pos]);
            }
            break;
        case 3: /* Dn */
            if (ctx->ta_term) {
                if (ctx->term_hist_pos + 1 < ctx->term_hist_cnt) {
                    ctx->term_hist_pos++;
                    lv_textarea_set_text(ctx->ta_term, ctx->term_hist[ctx->term_hist_pos]);
                } else {
                    ctx->term_hist_pos = ctx->term_hist_cnt;
                    lv_textarea_set_text(ctx->ta_term, "");
                }
            }
            break;
        case 4: if (ctx->ta_term) lv_textarea_add_text(ctx->ta_term, "/"); break;
        case 5: if (ctx->ta_term) lv_textarea_add_text(ctx->ta_term, "-"); break;
        case 6: if (ctx->ta_term) lv_textarea_add_text(ctx->ta_term, "~"); break;
        case 7: if (ctx->ta_term) lv_textarea_add_text(ctx->ta_term, "|"); break;
        case 8: (void)radxa_back_override(app); break;
        default: break;
    }
}

static void on_term_stop(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app && app->hal && app->hal->radxa_term_interrupt) {
        (void)app->hal->radxa_term_interrupt(app->hal->ctx);
    }
}

static void on_term_clear(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    if (app->hal && app->hal->radxa_term_clear) {
        ctx->term_cleared = false;
        (void)app->hal->radxa_term_clear(app->hal->ctx);
    } else {
        ctx->term_cleared = true;
    }
    refresh_radxa_ui(app);
}

static const char *TERM_CHIPS[5] = { "ls", "ip", "df", "ps", "git" };
static const char *TERM_CMDS[5] = {
    "ls -la",
    "ip -br a",
    "df -h /",
    "ps aux --sort=-%cpu | head -n 8",
    "git status -sb"
};

static void on_term_chip(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    nexa_ui_app_t *app = (nexa_ui_app_t *)b->ctx_void;
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (ctx) ctx->term_cleared = false;
    if (app->hal && app->hal->radxa_term_exec && b->idx >= 0 && b->idx < 5) {
        if (ctx) push_term_hist(ctx, TERM_CMDS[b->idx]);
        (void)app->hal->radxa_term_exec(app->hal->ctx, TERM_CMDS[b->idx]);
    }
    refresh_radxa_ui(app);
}

/* ---- Tab 3 (Net: Radxa Wi-Fi & Bluetooth Manager) Callbacks ---- */
static void fetch_net_view(nexa_ui_app_t *app, uint8_t sub, bool active_scan) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    app->radxa_net_subtab = (sub < 2U) ? sub : 0U;
    ctx->net_requested = true;
    ctx->last_net_seq = 0xFFFFFFFFU;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    for (int i = 0; i < 2; i++) {
        if (!ctx->net_sub_btns[i]) continue;
        bool act = (app->radxa_net_subtab == (uint8_t)i);
        lv_obj_set_style_bg_color(ctx->net_sub_btns[i], act ? pal->accent : pal->surface_alt, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(ctx->net_sub_btns[i], 0),
                                    act ? lv_color_hex(0x0B1220) : pal->text, 0);
    }
    if (app->hal) {
        if (app->radxa_net_subtab == 0 && app->hal->radxa_wifi_scan) {
            (void)app->hal->radxa_wifi_scan(app->hal->ctx);
        } else if (app->radxa_net_subtab == 1) {
            if (active_scan && app->hal->radxa_bt_scan) {
                (void)app->hal->radxa_bt_scan(app->hal->ctx);
            } else if (app->hal->radxa_bt_status) {
                (void)app->hal->radxa_bt_status(app->hal->ctx);
            }
        }
    }
    refresh_radxa_ui(app);
}

static void on_net_sub(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (b && b->ctx_void) fetch_net_view((nexa_ui_app_t *)b->ctx_void, (uint8_t)b->idx, false);
}

static void on_net_scan(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) fetch_net_view(app, app->radxa_net_subtab, true);
}

static void on_net_pwr(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx || !app->hal) return;
    if (app->radxa_net_subtab == 0 && app->hal->radxa_wifi_power) {
        (void)app->hal->radxa_wifi_power(app->hal->ctx, !ctx->rf.rwifi_radio);
    } else if (app->radxa_net_subtab == 1 && app->hal->radxa_bt_action) {
        (void)app->hal->radxa_bt_action(app->hal->ctx, ctx->rf.rbt_powered ? "power_off" : "power_on", "");
    }
}

static void on_rwifi_join(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    radxa_ctx_t *ctx = (radxa_ctx_t *)b->ctx_void;
    if (b->idx < 0 || b->idx >= ctx->row_count || !ctx->app) return;
    snprintf(ctx->pending_wifi_ssid, sizeof(ctx->pending_wifi_ssid), "%.47s", ctx->row_names[b->idx]);
    open_input_modal(ctx->app, 3);
}

static void on_rwifi_disc(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    radxa_ctx_t *ctx = (radxa_ctx_t *)b->ctx_void;
    if (ctx->app && ctx->app->hal && ctx->app->hal->radxa_wifi_disconnect) {
        (void)ctx->app->hal->radxa_wifi_disconnect(ctx->app->hal->ctx);
    }
}

static void on_rbt_conn(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    radxa_ctx_t *ctx = (radxa_ctx_t *)b->ctx_void;
    if (b->idx < 0 || b->idx >= ctx->row_count || !ctx->app || !ctx->app->hal || !ctx->app->hal->radxa_bt_action) return;
    const char *act = (strcmp(ctx->row_meta[b->idx], "C") == 0) ? "disconnect" : "connect";
    (void)ctx->app->hal->radxa_bt_action(ctx->app->hal->ctx, act, ctx->row_names[b->idx]);
}

static void on_rbt_pair(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    radxa_ctx_t *ctx = (radxa_ctx_t *)b->ctx_void;
    if (b->idx < 0 || b->idx >= ctx->row_count || !ctx->app || !ctx->app->hal || !ctx->app->hal->radxa_bt_action) return;
    const char *act = (strcmp(ctx->row_meta[b->idx], "P") == 0 || strcmp(ctx->row_meta[b->idx], "C") == 0)
                          ? "remove"
                          : "pair";
    (void)ctx->app->hal->radxa_bt_action(ctx->app->hal->ctx, act, ctx->row_names[b->idx]);
}

/* ---- Tab 4 (Tasks) Callbacks ---- */
static const char *TASK_VIEWS[4] = { "overview", "procs", "services", "projects" };

static void fetch_tasks_view(nexa_ui_app_t *app, uint8_t sub) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    ctx->tasks_subtab = (sub < 4U) ? sub : 0U;
    ctx->tasks_requested = true;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    for (int i = 0; i < 4; i++) {
        if (!ctx->tasks_sub_btns[i]) continue;
        bool act = (ctx->tasks_subtab == (uint8_t)i);
        lv_obj_set_style_bg_color(ctx->tasks_sub_btns[i], act ? pal->accent : pal->surface_alt, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(ctx->tasks_sub_btns[i], 0),
                                    act ? lv_color_hex(0x0B1220) : pal->text, 0);
    }
    if (app->hal && app->hal->radxa_tasks_fetch) {
        (void)app->hal->radxa_tasks_fetch(app->hal->ctx, TASK_VIEWS[ctx->tasks_subtab]);
    }
}

static void on_tasks_sub(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (b && b->ctx_void) fetch_tasks_view((nexa_ui_app_t *)b->ctx_void, (uint8_t)b->idx);
}

static void on_tasks_refresh(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (ctx) fetch_tasks_view(app, ctx->tasks_subtab);
}

static void on_svc_restart(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    radxa_ctx_t *ctx = (radxa_ctx_t *)b->ctx_void;
    if (b->idx >= 0 && b->idx < ctx->row_count && ctx->app && ctx->app->hal && ctx->app->hal->radxa_tasks_action) {
        (void)ctx->app->hal->radxa_tasks_action(ctx->app->hal->ctx, "restart_svc", ctx->row_names[b->idx]);
    }
}

static void on_proj_term(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    radxa_ctx_t *ctx = (radxa_ctx_t *)b->ctx_void;
    if (b->idx < 0 || b->idx >= ctx->row_count || !ctx->app) return;
    char cmd[160];
    snprintf(cmd, sizeof(cmd), "cd ~/projects/%s && git status -sb", ctx->row_names[b->idx]);
    ctx->term_cleared = false;
    if (ctx->app->hal && ctx->app->hal->radxa_term_exec) {
        (void)ctx->app->hal->radxa_term_exec(ctx->app->hal->ctx, cmd);
    }
    switch_tab(ctx->app, 2);
}

static void on_proj_files(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    radxa_ctx_t *ctx = (radxa_ctx_t *)b->ctx_void;
    if (b->idx < 0 || b->idx >= ctx->row_count || !ctx->app) return;
    char path[160];
    snprintf(path, sizeof(path), "/home/radxa/projects/%s", ctx->row_names[b->idx]);
    ctx->files_requested = true;
    if (ctx->app->hal && ctx->app->hal->radxa_files_list) {
        (void)ctx->app->hal->radxa_files_list(ctx->app->hal->ctx, path);
    }
    switch_tab(ctx->app, 5);
}

/* ---- Tab 5 (Files) Callbacks ---- */
static void on_files_up(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (ctx && app->hal && app->hal->radxa_files_list) {
        ctx->files_requested = true;
        (void)app->hal->radxa_files_list(app->hal->ctx,
                                         ctx->cur_files_parent[0] ? ctx->cur_files_parent : "/home/radxa");
    }
}

static void on_files_home(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (ctx && app->hal && app->hal->radxa_files_list) {
        ctx->files_requested = true;
        (void)app->hal->radxa_files_list(app->hal->ctx, "/home/radxa");
    }
}

static void on_files_proj(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (ctx && app->hal && app->hal->radxa_files_list) {
        ctx->files_requested = true;
        (void)app->hal->radxa_files_list(app->hal->ctx, "/home/radxa/projects");
    }
}

static void on_file_row_clicked(lv_event_t *e) {
    row_bind_t *b = (row_bind_t *)lv_event_get_user_data(e);
    if (!b || !b->ctx_void) return;
    radxa_ctx_t *ctx = (radxa_ctx_t *)b->ctx_void;
    if (!ctx->app || !ctx->app->hal || b->idx < 0 || b->idx >= ctx->row_count) return;
    char fullpath[260];
    const char *base = ctx->cur_files_path[0] ? ctx->cur_files_path : "/home/radxa";
    if (strcmp(base, "/") == 0) {
        snprintf(fullpath, sizeof(fullpath), "/%s", ctx->row_names[b->idx]);
    } else {
        snprintf(fullpath, sizeof(fullpath), "%s/%s", base, ctx->row_names[b->idx]);
    }
    if (ctx->row_is_dir[b->idx]) {
        if (ctx->app->hal->radxa_files_list) {
            ctx->files_requested = true;
            (void)ctx->app->hal->radxa_files_list(ctx->app->hal->ctx, fullpath);
        }
    } else if (ctx->app->hal->radxa_files_read) {
        lv_label_set_text(ctx->lbl_prev_path, fullpath);
        lv_label_set_text(ctx->lbl_prev_body, "Loading file from Radxa...");
        lv_obj_clear_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(ctx->preview_modal);
        nexa_ui_set_back_override(ctx->app, radxa_back_override);
        (void)ctx->app->hal->radxa_files_read(ctx->app->hal->ctx, fullpath);
    }
}

static void rebuild_net_list(nexa_ui_app_t *app, radxa_ctx_t *ctx, const nexa_radxa_full_t *rf, const nexa_palette_t *pal) {
    if (!ctx->net_box) return;
    lv_obj_clean(ctx->net_box);
    ctx->row_count = 0;

    bool wifi_tab = (app->radxa_net_subtab == 0);
    const char *raw = wifi_tab ? rf->rwifi_items : rf->rbt_items;
    if (raw[0] == '\0') {
        lv_obj_t *l = lv_label_create(ctx->net_box);
        lv_obj_set_width(l, 434);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(l, pal->text_muted, 0);
        if (wifi_tab) {
            lv_label_set_text(l, rf->rwifi_radio
                                     ? "No Wi-Fi APs listed yet. Tap Scan."
                                     : "Radxa Wi-Fi radio is OFF. Tap Radio ON.");
        } else {
            lv_label_set_text(l, rf->rbt_powered
                                     ? "No Bluetooth devices cached yet. Tap Scan."
                                     : "Radxa Bluetooth is OFF. Tap BT ON.");
        }
        return;
    }

    snprintf(ctx->scratch, sizeof(ctx->scratch), "%s", raw);
    char *save = NULL;
    for (char *ln = strtok_r(ctx->scratch, "\n", &save);
         ln && ctx->row_count < MAX_LIST_ROWS;
         ln = strtok_r(NULL, "\n", &save)) {
        char *p1 = strchr(ln, '|');
        if (!p1) continue;
        *p1++ = '\0';
        char *p2 = strchr(p1, '|');
        if (!p2) continue;
        *p2++ = '\0';

        int idx = ctx->row_count++;
        ctx->row_binds[idx].ctx_void = ctx;
        ctx->row_binds[idx].idx = idx;

        lv_obj_t *row = lv_obj_create(ctx->net_box);
        lv_obj_set_size(row, 434, 36);
        lv_obj_set_style_bg_color(row, pal->surface_alt, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(row, pal->border, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_radius(row, 6, 0);
        lv_obj_set_style_pad_all(row, 4, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 6, 0);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        if (wifi_tab) {
            char *p3 = strchr(p2, '|');
            if (p3) *p3++ = '\0';
            bool connected = (ln[0] == '*');
            snprintf(ctx->row_names[idx], sizeof(ctx->row_names[idx]), "%s", p1);

            lv_obj_t *ltag = lv_label_create(row);
            lv_label_set_text(ltag, connected ? LV_SYMBOL_OK : LV_SYMBOL_WIFI);
            lv_obj_set_style_text_font(ltag, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(ltag, connected ? pal->ok : pal->accent, 0);

            lv_obj_t *lssid = lv_label_create(row);
            lv_label_set_text(lssid, p1);
            lv_label_set_long_mode(lssid, LV_LABEL_LONG_DOT);
            lv_obj_set_flex_grow(lssid, 1);
            lv_obj_set_style_text_font(lssid, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(lssid, pal->text, 0);

            char meta[28];
            snprintf(meta, sizeof(meta), "%s%% %s", p2, p3 ? p3 : "");
            lv_obj_t *lm = lv_label_create(row);
            lv_label_set_text(lm, meta);
            lv_obj_set_style_text_font(lm, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(lm, pal->text_muted, 0);

            lv_obj_t *b = lv_button_create(row);
            lv_obj_set_size(b, 58, 26);
            nexa_theme_apply_btn(b, pal, connected ? lv_color_hex(0x3A1219) : pal->accent,
                                 connected ? pal->danger : lv_color_hex(0x0B1220));
            lv_obj_add_event_cb(b, connected ? on_rwifi_disc : on_rwifi_join, LV_EVENT_CLICKED, &ctx->row_binds[idx]);
            lv_obj_t *bl = lv_label_create(b);
            lv_label_set_text(bl, connected ? "Disc" : "Join");
            lv_obj_set_style_text_font(bl, &lv_font_montserrat_12, 0);
            lv_obj_center(bl);
        } else {
            snprintf(ctx->row_names[idx], sizeof(ctx->row_names[idx]), "%s", p1);
            snprintf(ctx->row_meta[idx], sizeof(ctx->row_meta[idx]), "%s", ln);
            bool is_conn = (ln[0] == 'C');
            bool is_pair = (ln[0] == 'P');

            lv_obj_t *ltag = lv_label_create(row);
            lv_label_set_text(ltag, is_conn ? "CON" : (is_pair ? "PRD" : "NEW"));
            lv_obj_set_style_text_font(ltag, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(ltag, is_conn ? pal->ok : (is_pair ? pal->accent : pal->text_muted), 0);

            lv_obj_t *lname = lv_label_create(row);
            lv_label_set_text(lname, p2[0] ? p2 : p1);
            lv_label_set_long_mode(lname, LV_LABEL_LONG_DOT);
            lv_obj_set_flex_grow(lname, 1);
            lv_obj_set_style_text_font(lname, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(lname, pal->text, 0);

            lv_obj_t *bc = lv_button_create(row);
            lv_obj_set_size(bc, 54, 26);
            nexa_theme_apply_btn(bc, pal, is_conn ? lv_color_hex(0x3A1219) : pal->accent,
                                 is_conn ? pal->danger : lv_color_hex(0x0B1220));
            lv_obj_add_event_cb(bc, on_rbt_conn, LV_EVENT_CLICKED, &ctx->row_binds[idx]);
            lv_obj_t *bcl = lv_label_create(bc);
            lv_label_set_text(bcl, is_conn ? "Disc" : "Conn");
            lv_obj_set_style_text_font(bcl, &lv_font_montserrat_12, 0);
            lv_obj_center(bcl);

            lv_obj_t *bp = lv_button_create(row);
            lv_obj_set_size(bp, 48, 26);
            nexa_theme_apply_btn(bp, pal, pal->surface, (is_conn || is_pair) ? pal->warn : pal->text);
            lv_obj_add_event_cb(bp, on_rbt_pair, LV_EVENT_CLICKED, &ctx->row_binds[idx]);
            lv_obj_t *bpl = lv_label_create(bp);
            lv_label_set_text(bpl, (is_conn || is_pair) ? "Del" : "Pair");
            lv_obj_set_style_text_font(bpl, &lv_font_montserrat_12, 0);
            lv_obj_center(bpl);
        }
    }
}

/* ---- Dynamic List Builders ---- */
static void rebuild_tasks_list(nexa_ui_app_t *app, radxa_ctx_t *ctx, const nexa_radxa_full_t *rf, const nexa_palette_t *pal) {
    if (!ctx->tasks_box) return;
    lv_obj_clean(ctx->tasks_box);
    ctx->row_count = 0;

    if (rf->tasks_items[0] != '\0' && (ctx->tasks_subtab == 2 || ctx->tasks_subtab == 3)) {
        lv_obj_set_flex_flow(ctx->tasks_box, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(ctx->tasks_box, 5, 0);

        snprintf(ctx->scratch, sizeof(ctx->scratch), "%s", rf->tasks_items);
        char *save = NULL;
        for (char *ln = strtok_r(ctx->scratch, "\n", &save);
             ln && ctx->row_count < MAX_LIST_ROWS;
             ln = strtok_r(NULL, "\n", &save)) {
            char *p1 = strchr(ln, '|');
            if (!p1) continue;
            *p1++ = '\0';
            char *p2 = strchr(p1, '|');
            if (p2) *p2++ = '\0';

            int idx = ctx->row_count++;
            snprintf(ctx->row_names[idx], sizeof(ctx->row_names[idx]), "%s", ln);
            ctx->row_binds[idx].ctx_void = ctx;
            ctx->row_binds[idx].idx = idx;

            lv_obj_t *row = lv_obj_create(ctx->tasks_box);
            lv_obj_set_size(row, 434, 38);
            lv_obj_set_style_bg_color(row, pal->surface_alt, 0);
            lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
            lv_obj_set_style_border_color(row, pal->border, 0);
            lv_obj_set_style_border_width(row, 1, 0);
            lv_obj_set_style_radius(row, 6, 0);
            lv_obj_set_style_pad_all(row, 5, 0);
            lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_column(row, 6, 0);
            lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);

            lv_obj_t *lname = lv_label_create(row);
            lv_label_set_text(lname, ln);
            lv_label_set_long_mode(lname, LV_LABEL_LONG_DOT);
            lv_obj_set_flex_grow(lname, 1);
            lv_obj_set_style_text_font(lname, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(lname, pal->text, 0);

            if (ctx->tasks_subtab == 2) {
                const char *st = p2 ? p2 : "unknown";
                bool act = (strcmp(st, "active") == 0);
                lv_obj_t *lst = lv_label_create(row);
                lv_label_set_text(lst, st);
                lv_obj_set_style_text_font(lst, &lv_font_montserrat_12, 0);
                lv_obj_set_style_text_color(lst, act ? pal->ok : pal->warn, 0);

                if (strcmp(p1, "user") == 0) {
                    lv_obj_t *br = lv_button_create(row);
                    lv_obj_set_size(br, 68, 26);
                    nexa_theme_apply_btn(br, pal, pal->surface, pal->accent);
                    lv_obj_add_event_cb(br, on_svc_restart, LV_EVENT_CLICKED, &ctx->row_binds[idx]);
                    lv_obj_t *lr = lv_label_create(br);
                    lv_label_set_text(lr, "Restart");
                    lv_obj_set_style_text_font(lr, &lv_font_montserrat_12, 0);
                    lv_obj_center(lr);
                }
            } else {
                lv_obj_t *lbr = lv_label_create(row);
                lv_label_set_text(lbr, p1);
                lv_obj_set_style_text_font(lbr, &lv_font_montserrat_12, 0);
                lv_obj_set_style_text_color(lbr, pal->accent, 0);

                if (app->hal->radxa_term_exec) {
                    lv_obj_t *bt = lv_button_create(row);
                    lv_obj_set_size(bt, 54, 26);
                    nexa_theme_apply_btn(bt, pal, pal->surface, pal->text);
                    lv_obj_add_event_cb(bt, on_proj_term, LV_EVENT_CLICKED, &ctx->row_binds[idx]);
                    lv_obj_t *lt = lv_label_create(bt);
                    lv_label_set_text(lt, "Term");
                    lv_obj_set_style_text_font(lt, &lv_font_montserrat_12, 0);
                    lv_obj_center(lt);
                }

                lv_obj_t *bf = lv_button_create(row);
                lv_obj_set_size(bf, 54, 26);
                nexa_theme_apply_btn(bf, pal, pal->accent_dim, pal->accent);
                lv_obj_add_event_cb(bf, on_proj_files, LV_EVENT_CLICKED, &ctx->row_binds[idx]);
                lv_obj_t *lf = lv_label_create(bf);
                lv_label_set_text(lf, "Files");
                lv_obj_set_style_text_font(lf, &lv_font_montserrat_12, 0);
                lv_obj_center(lf);
            }
        }
        return;
    }

    lv_obj_set_flex_flow(ctx->tasks_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_t *lbl = lv_label_create(ctx->tasks_box);
    lv_obj_set_width(lbl, 434);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lbl, pal->text, 0);
    lv_label_set_text(lbl, rf->tasks_text[0] ? rf->tasks_text : "Tap Info / Procs / Svcs / Proj to query Radxa.");
}

static void rebuild_files_list(nexa_ui_app_t *app, radxa_ctx_t *ctx, const nexa_radxa_full_t *rf, const nexa_palette_t *pal) {
    (void)app;
    if (!ctx->files_box) return;
    lv_obj_clean(ctx->files_box);
    ctx->row_count = 0;

    snprintf(ctx->cur_files_path, sizeof(ctx->cur_files_path), "%s",
             rf->files_path[0] ? rf->files_path : "/home/radxa");
    snprintf(ctx->cur_files_parent, sizeof(ctx->cur_files_parent), "%s",
             rf->files_parent[0] ? rf->files_parent : "/home");
    if (ctx->lbl_files_path) {
        nexa_ui_set_label_if_changed(ctx->lbl_files_path, ctx->cur_files_path);
    }

    if (rf->files_entries[0] == '\0') {
        lv_obj_t *lbl = lv_label_create(ctx->files_box);
        lv_label_set_text(lbl, "Loading directory from Radxa...");
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lbl, pal->text_muted, 0);
        return;
    }

    snprintf(ctx->scratch, sizeof(ctx->scratch), "%s", rf->files_entries);
    char *save = NULL;
    for (char *ln = strtok_r(ctx->scratch, "\n", &save);
         ln && ctx->row_count < MAX_LIST_ROWS;
         ln = strtok_r(NULL, "\n", &save)) {
        char *p1 = strchr(ln, '|');
        if (!p1) continue;
        *p1++ = '\0';
        char *p2 = strchr(p1, '|');
        if (p2) *p2++ = '\0';

        int idx = ctx->row_count++;
        ctx->row_is_dir[idx] = (ln[0] == 'D');
        snprintf(ctx->row_names[idx], sizeof(ctx->row_names[idx]), "%s", p1);
        ctx->row_binds[idx].ctx_void = ctx;
        ctx->row_binds[idx].idx = idx;

        lv_obj_t *row = lv_button_create(ctx->files_box);
        lv_obj_set_size(row, 434, 34);
        nexa_theme_apply_btn(row, pal, pal->surface_alt, pal->text);
        lv_obj_set_style_pad_hor(row, 8, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 8, 0);
        lv_obj_add_event_cb(row, on_file_row_clicked, LV_EVENT_CLICKED, &ctx->row_binds[idx]);

        lv_obj_t *ltag = lv_label_create(row);
        lv_label_set_text(ltag, ctx->row_is_dir[idx] ? LV_SYMBOL_DIRECTORY : LV_SYMBOL_FILE);
        lv_obj_set_style_text_font(ltag, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(ltag, ctx->row_is_dir[idx] ? pal->accent : pal->text_muted, 0);

        lv_obj_t *lname = lv_label_create(row);
        lv_label_set_text(lname, p1);
        lv_label_set_long_mode(lname, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(lname, 1);
        lv_obj_set_style_text_font(lname, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lname, pal->text, 0);

        lv_obj_t *lsz = lv_label_create(row);
        if (ctx->row_is_dir[idx]) {
            lv_label_set_text(lsz, "DIR");
        } else {
            char sb[20];
            snprintf(sb, sizeof(sb), "%s B", p2 ? p2 : "0");
            lv_label_set_text(lsz, sb);
        }
        lv_obj_set_style_text_font(lsz, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lsz, pal->text_muted, 0);
    }
}

/* ---- Build Active Tab Inside ctx->body (480x248) ---- */
static void clear_tab_ptrs(radxa_ctx_t *ctx) {
    ctx->lbl_status = NULL;
    ctx->lbl_mode = NULL;
    ctx->lbl_proto = NULL;
    for (int i = 0; i < 4; i++) {
        ctx->val_lbls[i] = NULL;
        ctx->val_bars[i] = NULL;
        ctx->tasks_sub_btns[i] = NULL;
    }
    ctx->ai_avatar = NULL;
    ctx->lbl_ai_status = NULL;
    ctx->btn_ai_mic = NULL;
    ctx->lbl_ai_mic = NULL;
    ctx->btn_ai_stop = NULL;
    ctx->lbl_ai_stop = NULL;
    ctx->btn_ai_mode = NULL;
    ctx->lbl_ai_mode = NULL;
    ctx->btn_ai_lang = NULL;
    ctx->lbl_ai_lang = NULL;
    ctx->ai_box = NULL;
    ctx->lbl_ai_body = NULL;
    ctx->lbl_term_cwd = NULL;
    ctx->term_con = NULL;
    ctx->lbl_term_out = NULL;
    ctx->net_sub_btns[0] = NULL;
    ctx->net_sub_btns[1] = NULL;
    ctx->btn_net_pwr = NULL;
    ctx->lbl_net_pwr = NULL;
    ctx->lbl_net_status = NULL;
    ctx->net_box = NULL;
    ctx->tasks_box = NULL;
    ctx->lbl_files_path = NULL;
    ctx->files_box = NULL;
    ctx->last_online = -1;
    ctx->last_ai_seq = 0xFFFFFFFFU;
    ctx->last_term_seq = 0xFFFFFFFFU;
    ctx->last_net_seq = 0xFFFFFFFFU;
    ctx->last_tasks_seq = 0xFFFFFFFFU;
    ctx->last_files_seq = 0xFFFFFFFFU;
}

static lv_obj_t *make_chip_btn(lv_obj_t *p, const char *txt, const nexa_palette_t *pal,
                               lv_color_t bg, lv_color_t fg, int h, lv_event_cb_t cb, void *ud) {
    lv_obj_t *b = lv_button_create(p);
    lv_obj_set_height(b, h);
    lv_obj_set_flex_grow(b, 1);
    nexa_theme_apply_btn(b, pal, bg, fg);
    lv_obj_set_style_pad_all(b, 2, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
    lv_obj_center(l);
    return b;
}

static void build_active_tab(nexa_ui_app_t *app) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    clear_tab_ptrs(ctx);
    lv_obj_clean(ctx->body);

    if (app->radxa_tab == 0) {
        /* Tab 0: System Monitor + Power */
        lv_obj_t *bar = lv_obj_create(ctx->body);
        lv_obj_set_pos(bar, 8, 2);
        lv_obj_set_size(bar, 464, 34);
        nexa_theme_apply_card(bar, pal, false);
        lv_obj_set_style_pad_all(bar, 4, 0);
        lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(bar, 6, 0);
        lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

        ctx->lbl_status = lv_label_create(bar);
        lv_label_set_long_mode(ctx->lbl_status, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(ctx->lbl_status, 1);
        lv_obj_set_style_text_font(ctx->lbl_status, &lv_font_montserrat_12, 0);

        lv_obj_t *btn_mode = lv_button_create(bar);
        lv_obj_set_size(btn_mode, 96, 24);
        nexa_theme_apply_btn(btn_mode, pal, pal->surface_alt, pal->accent);
        lv_obj_add_event_cb(btn_mode, on_cycle_mode, LV_EVENT_CLICKED, app);
        ctx->lbl_mode = lv_label_create(btn_mode);
        lv_obj_set_style_text_font(ctx->lbl_mode, &lv_font_montserrat_12, 0);
        lv_obj_center(ctx->lbl_mode);

        lv_obj_t *btn_probe = lv_button_create(bar);
        lv_obj_set_size(btn_probe, 64, 24);
        nexa_theme_apply_btn(btn_probe, pal, pal->accent, lv_color_hex(0x0B1220));
        lv_obj_add_event_cb(btn_probe, on_probe_radxa, LV_EVENT_CLICKED, app);
        lv_obj_t *lp = lv_label_create(btn_probe);
        lv_label_set_text(lp, "Probe");
        lv_obj_set_style_text_font(lp, &lv_font_montserrat_12, 0);
        lv_obj_center(lp);

        const char *titles[4] = { "CPU LOAD", "MEMORY", "SOC TEMP", "ROOT DISK" };
        const int max_vals[4] = { 100, 100, 90, 100 };
        for (int i = 0; i < 4; i++) {
            int col = i % 2;
            int row = i / 2;
            lv_obj_t *c = lv_obj_create(ctx->body);
            lv_obj_set_pos(c, 8 + col * 236, 40 + row * 74);
            lv_obj_set_size(c, 228, 70);
            nexa_theme_apply_card(c, pal, i == 0);
            lv_obj_set_style_pad_all(c, 8, 0);
            lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);

            lv_obj_t *th = lv_label_create(c);
            lv_label_set_text(th, titles[i]);
            lv_obj_set_pos(th, 2, -2);
            lv_obj_set_style_text_font(th, &lv_font_montserrat_12, 0);
            lv_obj_set_style_text_color(th, pal->accent, 0);

            ctx->val_lbls[i] = lv_label_create(c);
            lv_label_set_text(ctx->val_lbls[i], "--");
            lv_obj_set_pos(ctx->val_lbls[i], 2, 12);
            lv_obj_set_style_text_font(ctx->val_lbls[i], &lv_font_montserrat_24, 0);
            lv_obj_set_style_text_color(ctx->val_lbls[i], pal->text, 0);

            ctx->val_bars[i] = lv_bar_create(c);
            lv_obj_set_pos(ctx->val_bars[i], 2, 42);
            lv_obj_set_size(ctx->val_bars[i], 208, 10);
            lv_bar_set_range(ctx->val_bars[i], 0, max_vals[i]);
            lv_obj_set_style_bg_color(ctx->val_bars[i], pal->surface_alt, LV_PART_MAIN);
            lv_obj_set_style_radius(ctx->val_bars[i], 4, LV_PART_MAIN);
            lv_obj_set_style_radius(ctx->val_bars[i], 4, LV_PART_INDICATOR);
        }

        lv_obj_t *bot = lv_obj_create(ctx->body);
        lv_obj_set_pos(bot, 8, 188);
        lv_obj_set_size(bot, 464, 46);
        nexa_theme_apply_card(bot, pal, false);
        lv_obj_set_style_pad_all(bot, 6, 0);
        lv_obj_set_flex_flow(bot, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(bot, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(bot, 6, 0);
        lv_obj_remove_flag(bot, LV_OBJ_FLAG_SCROLLABLE);

        ctx->lbl_proto = lv_label_create(bot);
        lv_label_set_long_mode(ctx->lbl_proto, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(ctx->lbl_proto, 1);
        lv_obj_set_style_text_font(ctx->lbl_proto, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(ctx->lbl_proto, pal->text_muted, 0);

        lv_obj_t *btn_reb = lv_button_create(bot);
        lv_obj_set_size(btn_reb, 82, 32);
        nexa_theme_apply_btn(btn_reb, pal, pal->surface_alt, pal->warn);
        lv_obj_set_style_border_color(btn_reb, pal->warn, 0);
        lv_obj_add_event_cb(btn_reb, on_reboot_btn, LV_EVENT_CLICKED, app);
        lv_obj_t *lr = lv_label_create(btn_reb);
        lv_label_set_text(lr, "Reboot");
        lv_obj_set_style_text_font(lr, &lv_font_montserrat_12, 0);
        lv_obj_center(lr);

        lv_obj_t *btn_off = lv_button_create(bot);
        lv_obj_set_size(btn_off, 92, 32);
        nexa_theme_apply_btn(btn_off, pal, lv_color_hex(0x3A1219), pal->danger);
        lv_obj_set_style_border_color(btn_off, pal->danger, 0);
        lv_obj_add_event_cb(btn_off, on_shutdown_btn, LV_EVENT_CLICKED, app);
        lv_obj_t *lo = lv_label_create(btn_off);
        lv_label_set_text(lo, "Power Off");
        lv_obj_set_style_text_font(lo, &lv_font_montserrat_12, 0);
        lv_obj_center(lo);
    } else if (app->radxa_tab == 1) {
        /* Tab 1: Alpha/Orb Codex AI + Onboard Mic STT */
        lv_obj_t *hdr = lv_obj_create(ctx->body);
        lv_obj_set_pos(hdr, 8, 2);
        lv_obj_set_size(hdr, 464, 68);
        nexa_theme_apply_card(hdr, pal, true);
        lv_obj_set_style_pad_all(hdr, 6, 0);
        lv_obj_remove_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

        ctx->ai_avatar = nexa_alpha_create(hdr, 3);
        lv_obj_set_pos(ctx->ai_avatar, 2, 2);
        lv_obj_add_flag(ctx->ai_avatar, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(ctx->ai_avatar, on_ai_cycle_style, LV_EVENT_CLICKED, app);

        ctx->lbl_ai_status = lv_label_create(hdr);
        lv_obj_set_pos(ctx->lbl_ai_status, 56, 2);
        lv_obj_set_width(ctx->lbl_ai_status, 394);
        lv_label_set_long_mode(ctx->lbl_ai_status, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(ctx->lbl_ai_status, &lv_font_montserrat_12, 0);

        lv_obj_t *brow = lv_obj_create(hdr);
        lv_obj_remove_style_all(brow);
        lv_obj_set_pos(brow, 56, 22);
        lv_obj_set_size(brow, 394, 28);
        lv_obj_set_flex_flow(brow, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(brow, 4, 0);

        ctx->btn_ai_mic = lv_button_create(brow);
        lv_obj_set_size(ctx->btn_ai_mic, 92, 28);
        nexa_theme_apply_btn(ctx->btn_ai_mic, pal, pal->accent, lv_color_hex(0x0B1220));
        lv_obj_add_event_cb(ctx->btn_ai_mic, on_ai_mic_btn, LV_EVENT_CLICKED, app);
        ctx->lbl_ai_mic = lv_label_create(ctx->btn_ai_mic);
        lv_label_set_text(ctx->lbl_ai_mic, LV_SYMBOL_AUDIO " Mic");
        lv_obj_set_style_text_font(ctx->lbl_ai_mic, &lv_font_montserrat_12, 0);
        lv_obj_center(ctx->lbl_ai_mic);

        lv_obj_t *bask = lv_button_create(brow);
        lv_obj_set_size(bask, 84, 28);
        nexa_theme_apply_btn(bask, pal, pal->surface_alt, pal->accent);
        lv_obj_add_event_cb(bask, on_ai_ask_open, LV_EVENT_CLICKED, app);
        lv_obj_t *la = lv_label_create(bask);
        lv_label_set_text(la, LV_SYMBOL_KEYBOARD " Type");
        lv_obj_set_style_text_font(la, &lv_font_montserrat_12, 0);
        lv_obj_center(la);

        ctx->btn_ai_stop = lv_button_create(brow);
        lv_obj_set_size(ctx->btn_ai_stop, 66, 28);
        nexa_theme_apply_btn(ctx->btn_ai_stop, pal, pal->surface_alt, pal->text);
        lv_obj_add_event_cb(ctx->btn_ai_stop, on_ai_stop_or_new, LV_EVENT_CLICKED, app);
        ctx->lbl_ai_stop = lv_label_create(ctx->btn_ai_stop);
        lv_label_set_text(ctx->lbl_ai_stop, "New");
        lv_obj_set_style_text_font(ctx->lbl_ai_stop, &lv_font_montserrat_12, 0);
        lv_obj_center(ctx->lbl_ai_stop);

        ctx->btn_ai_mode = lv_button_create(brow);
        lv_obj_set_size(ctx->btn_ai_mode, 76, 28);
        nexa_theme_apply_btn(ctx->btn_ai_mode, pal, pal->accent_dim, pal->accent);
        lv_obj_add_event_cb(ctx->btn_ai_mode, on_ai_toggle_mode, LV_EVENT_CLICKED, app);
        ctx->lbl_ai_mode = lv_label_create(ctx->btn_ai_mode);
        lv_label_set_text(ctx->lbl_ai_mode, "RO");
        lv_obj_set_style_text_font(ctx->lbl_ai_mode, &lv_font_montserrat_12, 0);
        lv_obj_center(ctx->lbl_ai_mode);

        ctx->btn_ai_lang = lv_button_create(brow);
        lv_obj_set_size(ctx->btn_ai_lang, 60, 28);
        nexa_theme_apply_btn(ctx->btn_ai_lang, pal, pal->surface_alt, pal->text);
        lv_obj_add_event_cb(ctx->btn_ai_lang, on_ai_toggle_lang, LV_EVENT_CLICKED, app);
        ctx->lbl_ai_lang = lv_label_create(ctx->btn_ai_lang);
        lv_label_set_text(ctx->lbl_ai_lang, "VI");
        lv_obj_set_style_text_font(ctx->lbl_ai_lang, &lv_font_montserrat_12, 0);
        lv_obj_center(ctx->lbl_ai_lang);

        lv_obj_t *chips = lv_obj_create(ctx->body);
        lv_obj_remove_style_all(chips);
        lv_obj_set_pos(chips, 8, 74);
        lv_obj_set_size(chips, 464, 26);
        lv_obj_set_flex_flow(chips, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(chips, 4, 0);
        for (int i = 0; i < 5; i++) {
            ctx->chip_binds[i].ctx_void = app;
            ctx->chip_binds[i].idx = i;
            make_chip_btn(chips, AI_CHIP_LABELS[i], pal, pal->surface_alt, pal->text, 24, on_ai_chip, &ctx->chip_binds[i]);
        }

        ctx->ai_box = lv_obj_create(ctx->body);
        lv_obj_set_pos(ctx->ai_box, 8, 104);
        lv_obj_set_size(ctx->ai_box, 464, 134);
        nexa_theme_apply_card(ctx->ai_box, pal, false);
        ctx->lbl_ai_body = lv_label_create(ctx->ai_box);
        lv_obj_set_width(ctx->lbl_ai_body, 434);
        lv_label_set_long_mode(ctx->lbl_ai_body, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(ctx->lbl_ai_body, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(ctx->lbl_ai_body, pal->text, 0);
    } else if (app->radxa_tab == 2) {
        /* Tab 2: Termius-Style Radxa Bash Terminal */
        lv_obj_t *tbar = lv_obj_create(ctx->body);
        lv_obj_set_pos(tbar, 8, 2);
        lv_obj_set_size(tbar, 464, 30);
        nexa_theme_apply_card(tbar, pal, false);
        lv_obj_set_style_pad_all(tbar, 3, 0);
        lv_obj_set_flex_flow(tbar, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(tbar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(tbar, 3, 0);
        lv_obj_remove_flag(tbar, LV_OBJ_FLAG_SCROLLABLE);

        ctx->lbl_term_cwd = lv_label_create(tbar);
        lv_label_set_long_mode(ctx->lbl_term_cwd, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(ctx->lbl_term_cwd, 1);
        lv_obj_set_style_text_font(ctx->lbl_term_cwd, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(ctx->lbl_term_cwd, pal->ok, 0);

        for (int i = 0; i < 5; i++) {
            ctx->chip_binds[i].ctx_void = app;
            ctx->chip_binds[i].idx = i;
            lv_obj_t *cb = lv_button_create(tbar);
            lv_obj_set_size(cb, 32, 22);
            nexa_theme_apply_btn(cb, pal, pal->surface_alt, pal->accent);
            lv_obj_set_style_pad_all(cb, 0, 0);
            lv_obj_add_event_cb(cb, on_term_chip, LV_EVENT_CLICKED, &ctx->chip_binds[i]);
            lv_obj_t *cl = lv_label_create(cb);
            lv_label_set_text(cl, TERM_CHIPS[i]);
            lv_obj_set_style_text_font(cl, &lv_font_montserrat_12, 0);
            lv_obj_center(cl);
        }

        lv_obj_t *bstp = lv_button_create(tbar);
        lv_obj_set_size(bstp, 34, 22);
        nexa_theme_apply_btn(bstp, pal, lv_color_hex(0x3A1219), pal->danger);
        lv_obj_set_style_pad_all(bstp, 0, 0);
        lv_obj_add_event_cb(bstp, on_term_stop, LV_EVENT_CLICKED, app);
        lv_obj_t *ls = lv_label_create(bstp);
        lv_label_set_text(ls, "^C");
        lv_obj_set_style_text_font(ls, &lv_font_montserrat_12, 0);
        lv_obj_center(ls);

        lv_obj_t *bclr = lv_button_create(tbar);
        lv_obj_set_size(bclr, 36, 22);
        nexa_theme_apply_btn(bclr, pal, pal->surface_alt, pal->text);
        lv_obj_set_style_pad_all(bclr, 0, 0);
        lv_obj_add_event_cb(bclr, on_term_clear, LV_EVENT_CLICKED, app);
        lv_obj_t *lcl = lv_label_create(bclr);
        lv_label_set_text(lcl, "Clr");
        lv_obj_set_style_text_font(lcl, &lv_font_montserrat_12, 0);
        lv_obj_center(lcl);

        ctx->term_con = lv_obj_create(ctx->body);
        lv_obj_set_pos(ctx->term_con, 8, 35);
        lv_obj_set_size(ctx->term_con, 464, 166);
        nexa_theme_apply_card(ctx->term_con, pal, false);
        lv_obj_set_style_bg_color(ctx->term_con, lv_color_hex(0x060A10), 0);
        lv_obj_set_style_pad_all(ctx->term_con, 8, 0);
        lv_obj_add_flag(ctx->term_con, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(ctx->term_con, on_term_cmd_open, LV_EVENT_CLICKED, app);
        ctx->lbl_term_out = lv_label_create(ctx->term_con);
        lv_obj_set_width(ctx->lbl_term_out, 436);
        lv_label_set_long_mode(ctx->lbl_term_out, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(ctx->lbl_term_out, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(ctx->lbl_term_out, lv_color_hex(0xE2E8F0), 0);
        lv_obj_add_flag(ctx->lbl_term_out, LV_OBJ_FLAG_EVENT_BUBBLE);

        /* Bottom Tap-to-Type Prompt Bar (like Termius input bar) */
        lv_obj_t *pbar = lv_button_create(ctx->body);
        lv_obj_set_pos(pbar, 8, 204);
        lv_obj_set_size(pbar, 464, 34);
        nexa_theme_apply_btn(pbar, pal, lv_color_hex(0x0D1524), pal->text);
        lv_obj_set_style_border_color(pbar, pal->accent, 0);
        lv_obj_set_style_border_width(pbar, 1, 0);
        lv_obj_set_style_pad_hor(pbar, 10, 0);
        lv_obj_set_flex_flow(pbar, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(pbar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(pbar, 8, 0);
        lv_obj_add_event_cb(pbar, on_term_cmd_open, LV_EVENT_CLICKED, app);

        lv_obj_t *lhint = lv_label_create(pbar);
        lv_label_set_text(lhint, "$ Tap here to type command...");
        lv_obj_set_flex_grow(lhint, 1);
        lv_obj_set_style_text_font(lhint, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(lhint, pal->text_muted, 0);

        lv_obj_t *liko = lv_label_create(pbar);
        lv_label_set_text(liko, LV_SYMBOL_KEYBOARD " Type");
        lv_obj_set_style_text_font(liko, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(liko, pal->accent, 0);

        if (app->hal && app->hal->radxa_term_sync) {
            (void)app->hal->radxa_term_sync(app->hal->ctx);
        }
    } else if (app->radxa_tab == 3) {
        /* Tab 3: Radxa Wi-Fi & Bluetooth Manager (nmcli + bluetoothctl) */
        lv_obj_t *nbar = lv_obj_create(ctx->body);
        lv_obj_remove_style_all(nbar);
        lv_obj_set_pos(nbar, 8, 2);
        lv_obj_set_size(nbar, 464, 30);
        lv_obj_set_flex_flow(nbar, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(nbar, 6, 0);

        static const char *NET_TITS[2] = { LV_SYMBOL_WIFI " Wi-Fi", LV_SYMBOL_BLUETOOTH " BT" };
        for (int i = 0; i < 2; i++) {
            ctx->chip_binds[i].ctx_void = app;
            ctx->chip_binds[i].idx = i;
            bool act = (app->radxa_net_subtab == (uint8_t)i);
            ctx->net_sub_btns[i] = make_chip_btn(nbar, NET_TITS[i], pal,
                                                 act ? pal->accent : pal->surface_alt,
                                                 act ? lv_color_hex(0x0B1220) : pal->text,
                                                 28, on_net_sub, &ctx->chip_binds[i]);
        }

        ctx->btn_net_pwr = lv_button_create(nbar);
        lv_obj_set_size(ctx->btn_net_pwr, 92, 28);
        nexa_theme_apply_btn(ctx->btn_net_pwr, pal, pal->surface_alt, pal->text);
        lv_obj_add_event_cb(ctx->btn_net_pwr, on_net_pwr, LV_EVENT_CLICKED, app);
        ctx->lbl_net_pwr = lv_label_create(ctx->btn_net_pwr);
        lv_label_set_text(ctx->lbl_net_pwr, "Radio");
        lv_obj_set_style_text_font(ctx->lbl_net_pwr, &lv_font_montserrat_12, 0);
        lv_obj_center(ctx->lbl_net_pwr);

        lv_obj_t *bscan = lv_button_create(nbar);
        lv_obj_set_size(bscan, 86, 28);
        nexa_theme_apply_btn(bscan, pal, pal->accent_dim, pal->accent);
        lv_obj_add_event_cb(bscan, on_net_scan, LV_EVENT_CLICKED, app);
        lv_obj_t *lsc = lv_label_create(bscan);
        lv_label_set_text(lsc, LV_SYMBOL_REFRESH " Scan");
        lv_obj_set_style_text_font(lsc, &lv_font_montserrat_12, 0);
        lv_obj_center(lsc);

        lv_obj_t *sbar = lv_obj_create(ctx->body);
        lv_obj_set_pos(sbar, 8, 36);
        lv_obj_set_size(sbar, 464, 28);
        nexa_theme_apply_card(sbar, pal, false);
        lv_obj_set_style_pad_hor(sbar, 8, 0);
        lv_obj_set_style_pad_ver(sbar, 4, 0);
        lv_obj_remove_flag(sbar, LV_OBJ_FLAG_SCROLLABLE);

        ctx->lbl_net_status = lv_label_create(sbar);
        lv_obj_set_width(ctx->lbl_net_status, 444);
        lv_label_set_long_mode(ctx->lbl_net_status, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(ctx->lbl_net_status, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(ctx->lbl_net_status, pal->text, 0);

        ctx->net_box = lv_obj_create(ctx->body);
        lv_obj_set_pos(ctx->net_box, 8, 68);
        lv_obj_set_size(ctx->net_box, 464, 170);
        nexa_theme_apply_card(ctx->net_box, pal, false);
        lv_obj_set_style_pad_all(ctx->net_box, 6, 0);
        lv_obj_set_flex_flow(ctx->net_box, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(ctx->net_box, 5, 0);

        if (!ctx->net_requested) {
            fetch_net_view(app, app->radxa_net_subtab, false);
        }
    } else if (app->radxa_tab == 4) {
        /* Tab 4: Tasks, Services & Projects */
        lv_obj_t *fbar = lv_obj_create(ctx->body);
        lv_obj_remove_style_all(fbar);
        lv_obj_set_pos(fbar, 8, 2);
        lv_obj_set_size(fbar, 464, 30);
        lv_obj_set_flex_flow(fbar, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(fbar, 4, 0);
        const char *stits[4] = { "Info", "Procs", "Svcs", "Proj" };
        for (int i = 0; i < 4; i++) {
            ctx->chip_binds[i].ctx_void = app;
            ctx->chip_binds[i].idx = i;
            bool act = (ctx->tasks_subtab == (uint8_t)i);
            ctx->tasks_sub_btns[i] = make_chip_btn(fbar, stits[i], pal,
                                                   act ? pal->accent : pal->surface_alt,
                                                   act ? lv_color_hex(0x0B1220) : pal->text,
                                                   28, on_tasks_sub, &ctx->chip_binds[i]);
        }
        make_chip_btn(fbar, "Ref", pal, pal->accent_dim, pal->accent, 28, on_tasks_refresh, app);

        ctx->tasks_box = lv_obj_create(ctx->body);
        lv_obj_set_pos(ctx->tasks_box, 8, 36);
        lv_obj_set_size(ctx->tasks_box, 464, 202);
        nexa_theme_apply_card(ctx->tasks_box, pal, false);
        lv_obj_set_style_pad_all(ctx->tasks_box, 8, 0);

        if (!ctx->tasks_requested) {
            fetch_tasks_view(app, ctx->tasks_subtab);
        }
    } else {
        /* Tab 4: Radxa File Browser */
        lv_obj_t *pbar = lv_obj_create(ctx->body);
        lv_obj_set_pos(pbar, 8, 2);
        lv_obj_set_size(pbar, 464, 32);
        nexa_theme_apply_card(pbar, pal, false);
        lv_obj_set_style_pad_all(pbar, 4, 0);
        lv_obj_set_flex_flow(pbar, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(pbar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(pbar, 4, 0);
        lv_obj_remove_flag(pbar, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *bup = lv_button_create(pbar);
        lv_obj_set_size(bup, 42, 24);
        nexa_theme_apply_btn(bup, pal, pal->surface_alt, pal->accent);
        lv_obj_add_event_cb(bup, on_files_up, LV_EVENT_CLICKED, app);
        lv_obj_t *lu = lv_label_create(bup);
        lv_label_set_text(lu, "Up");
        lv_obj_set_style_text_font(lu, &lv_font_montserrat_12, 0);
        lv_obj_center(lu);

        lv_obj_t *bhm = lv_button_create(pbar);
        lv_obj_set_size(bhm, 56, 24);
        nexa_theme_apply_btn(bhm, pal, pal->surface_alt, pal->text);
        lv_obj_add_event_cb(bhm, on_files_home, LV_EVENT_CLICKED, app);
        lv_obj_t *lhm = lv_label_create(bhm);
        lv_label_set_text(lhm, "Home");
        lv_obj_set_style_text_font(lhm, &lv_font_montserrat_12, 0);
        lv_obj_center(lhm);

        lv_obj_t *bpr = lv_button_create(pbar);
        lv_obj_set_size(bpr, 50, 24);
        nexa_theme_apply_btn(bpr, pal, pal->accent_dim, pal->accent);
        lv_obj_add_event_cb(bpr, on_files_proj, LV_EVENT_CLICKED, app);
        lv_obj_t *lpr = lv_label_create(bpr);
        lv_label_set_text(lpr, "Proj");
        lv_obj_set_style_text_font(lpr, &lv_font_montserrat_12, 0);
        lv_obj_center(lpr);

        ctx->lbl_files_path = lv_label_create(pbar);
        lv_label_set_long_mode(ctx->lbl_files_path, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(ctx->lbl_files_path, 1);
        lv_obj_set_style_text_font(ctx->lbl_files_path, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(ctx->lbl_files_path, pal->text, 0);

        ctx->files_box = lv_obj_create(ctx->body);
        lv_obj_set_pos(ctx->files_box, 8, 38);
        lv_obj_set_size(ctx->files_box, 464, 200);
        nexa_theme_apply_card(ctx->files_box, pal, false);
        lv_obj_set_style_pad_all(ctx->files_box, 6, 0);
        lv_obj_set_flex_flow(ctx->files_box, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(ctx->files_box, 4, 0);

        if (!ctx->files_requested && app->hal && app->hal->radxa_files_list) {
            ctx->files_requested = true;
            (void)app->hal->radxa_files_list(app->hal->ctx,
                                             ctx->cur_files_path[0] ? ctx->cur_files_path : "/home/radxa");
        }
    }
}

/* ---- Periodic Refresh ---- */
static void refresh_radxa_ui(nexa_ui_app_t *app) {
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    nexa_radxa_telemetry_t rt = {0};
    if (app->hal && app->hal->radxa_get_telemetry) {
        app->hal->radxa_get_telemetry(app->hal->ctx, &rt);
    }
    memset(&ctx->rf, 0, sizeof(ctx->rf));
    if (app->hal && app->hal->radxa_get_full) {
        app->hal->radxa_get_full(app->hal->ctx, &ctx->rf);
    }

    if (app->radxa_tab == 0) {
        const char *mstr = "Mode: Std";
        if (app->settings.op_mode == NEXA_MODE_FULL_RADXA) mstr = "Mode: Full";
        else if (app->settings.op_mode == NEXA_MODE_DESKTOP_HDMI) mstr = "Mode: Desk";
        nexa_ui_set_label_if_changed(ctx->lbl_mode, mstr);

        int online = rt.connected ? 1 : 0;
        if (online != ctx->last_online) {
            ctx->last_online = online;
            lv_obj_set_style_text_color(ctx->lbl_status, rt.connected ? pal->ok : pal->warn, 0);
        }

        if (rt.connected) {
            char sbuf[64];
            if (rt.ip_addr[0] != '\0') {
                snprintf(sbuf, sizeof(sbuf), "ONLINE (%s %s)",
                         rt.network[0] ? rt.network : "net", rt.ip_addr);
            } else {
                snprintf(sbuf, sizeof(sbuf), "RADXA ONLINE (%s)",
                         rt.network[0] ? rt.network : "net");
            }
            nexa_ui_set_label_if_changed(ctx->lbl_status, sbuf);

            char vbuf[24];
            snprintf(vbuf, sizeof(vbuf), "%.1f%%", (double)rt.cpu_pct);
            nexa_ui_set_label_if_changed(ctx->val_lbls[0], vbuf);
            set_bar_color_val(ctx->val_bars[0], (int)(rt.cpu_pct + 0.5f), 65, 85, pal);

            snprintf(vbuf, sizeof(vbuf), "%.1f%%", (double)rt.ram_pct);
            nexa_ui_set_label_if_changed(ctx->val_lbls[1], vbuf);
            set_bar_color_val(ctx->val_bars[1], (int)(rt.ram_pct + 0.5f), 70, 90, pal);

            if (rt.has_temp) {
                snprintf(vbuf, sizeof(vbuf), "%.1f C", (double)rt.temp_c);
                nexa_ui_set_label_if_changed(ctx->val_lbls[2], vbuf);
                int tval = (int)(rt.temp_c + 0.5f);
                if (tval > 90) tval = 90;
                set_bar_color_val(ctx->val_bars[2], tval, 65, 80, pal);
            } else {
                nexa_ui_set_label_if_changed(ctx->val_lbls[2], "N/A");
                set_bar_color_val(ctx->val_bars[2], 0, 65, 80, pal);
            }

            snprintf(vbuf, sizeof(vbuf), "%.1f%%", (double)rt.disk_pct);
            nexa_ui_set_label_if_changed(ctx->val_lbls[3], vbuf);
            set_bar_color_val(ctx->val_bars[3], (int)(rt.disk_pct + 0.5f), 75, 90, pal);

            char up[24], pbuf[72];
            fmt_uptime_short(rt.uptime_s, up, sizeof(up));
            snprintf(pbuf, sizeof(pbuf), "RX #%u | %s | up %s",
                     (unsigned)rt.rx_packets, rt.full_caps ? "Full v1" : "Std v1", up);
            nexa_ui_set_label_if_changed(ctx->lbl_proto, pbuf);
        } else {
            nexa_ui_set_label_if_changed(ctx->lbl_status,
                                         rt.link_ready ? "RADXA HANDSHAKE..." : "RADXA OFFLINE");
            for (int i = 0; i < 4; i++) {
                nexa_ui_set_label_if_changed(ctx->val_lbls[i], "--");
                set_bar_color_val(ctx->val_bars[i], 0, 70, 85, pal);
            }
            nexa_ui_set_label_if_changed(ctx->lbl_proto,
                                         rt.status_msg[0] ? rt.status_msg : "Waiting for Radxa USB link...");
        }
    } else if (app->radxa_tab == 1) {
        bool voice_rec = false;
        uint32_t v_el_ms = 0, v_bytes = 0;
        uint8_t v_lvl = 0;
        if (app->hal && app->hal->audio_voice_status) {
            app->hal->audio_voice_status(app->hal->ctx, &voice_rec, &v_el_ms, &v_lvl, &v_bytes);
        }

        nexa_alpha_state_t ast = voice_rec ? NEXA_ALPHA_RECORDING
                                 : (ctx->rf.ai_busy ? NEXA_ALPHA_SCANNING : NEXA_ALPHA_IDLE);
        nexa_avatar_draw(app, ctx->ai_avatar, ast, pal, app->anim_frame, 3);

        nexa_ui_set_label_if_changed(ctx->lbl_ai_mic, voice_rec ? LV_SYMBOL_OK " Send" : LV_SYMBOL_AUDIO " Mic");
        nexa_theme_apply_btn(ctx->btn_ai_mic, pal,
                             voice_rec ? lv_color_hex(0x3A1219) : pal->accent,
                             voice_rec ? pal->danger : lv_color_hex(0x0B1220));

        nexa_ui_set_label_if_changed(ctx->lbl_ai_stop, ctx->rf.ai_busy ? "Stop" : "New");
        nexa_theme_apply_btn(ctx->btn_ai_stop, pal,
                             ctx->rf.ai_busy ? lv_color_hex(0x3A1219) : pal->surface_alt,
                             ctx->rf.ai_busy ? pal->danger : pal->text);

        nexa_ui_set_label_if_changed(ctx->lbl_ai_mode, app->ai_agent_mode ? "Agent" : "RO");
        nexa_theme_apply_btn(ctx->btn_ai_mode, pal,
                             app->ai_agent_mode ? pal->warn : pal->accent_dim,
                             app->ai_agent_mode ? lv_color_hex(0x0B1220) : pal->accent);

        nexa_ui_set_label_if_changed(ctx->lbl_ai_lang, app->ai_lang_en ? "EN" : "VI");

        if (voice_rec) {
            snprintf(ctx->scratch, sizeof(ctx->scratch), "Mic %.1fs | VU %u%% - Tap Send!",
                     (double)v_el_ms / 1000.0, (unsigned)v_lvl);
            nexa_ui_set_label_if_changed(ctx->lbl_ai_status, ctx->scratch);
            lv_obj_set_style_text_color(ctx->lbl_ai_status, pal->danger, 0);
        } else if (!rt.connected) {
            nexa_ui_set_label_if_changed(ctx->lbl_ai_status, "Radxa offline - connect USB OTG");
            lv_obj_set_style_text_color(ctx->lbl_ai_status, pal->warn, 0);
        } else if (ctx->rf.ai_busy) {
            nexa_ui_set_label_if_changed(ctx->lbl_ai_status,
                                         ctx->rf.ai_stage[0] ? ctx->rf.ai_stage : "Codex thinking...");
            lv_obj_set_style_text_color(ctx->lbl_ai_status, pal->accent, 0);
        } else if (ctx->rf.ai_error[0] != '\0') {
            nexa_ui_set_label_if_changed(ctx->lbl_ai_status, ctx->rf.ai_error);
            lv_obj_set_style_text_color(ctx->lbl_ai_status, pal->danger, 0);
        } else {
            snprintf(ctx->scratch, sizeof(ctx->scratch), "Codex [%s|%s|%s] Ready",
                     app->ai_agent_mode ? "Agent" : "RO",
                     app->ai_lang_en ? "EN" : "VI",
                     nexa_avatar_mode_label(app->settings.avatar_style));
            nexa_ui_set_label_if_changed(ctx->lbl_ai_status, ctx->scratch);
            lv_obj_set_style_text_color(ctx->lbl_ai_status, pal->ok, 0);
        }

        if (ctx->rf.ai_busy) {
            snprintf(ctx->scratch, sizeof(ctx->scratch), "You: %s\n\nCodex: %s",
                     ctx->rf.ai_prompt[0] ? ctx->rf.ai_prompt : "...",
                     ctx->rf.ai_stage[0] ? ctx->rf.ai_stage : "Thinking...");
            nexa_ui_set_label_if_changed(ctx->lbl_ai_body, ctx->scratch);
        } else if (ctx->rf.ai_ready && ctx->rf.ai_reply[0] != '\0') {
            if (strncmp(ctx->rf.ai_reply, "You: ", 5) == 0 || strncmp(ctx->rf.ai_reply, "...\n", 4) == 0) {
                nexa_ui_set_label_if_changed(ctx->lbl_ai_body, ctx->rf.ai_reply);
            } else {
                snprintf(ctx->scratch, sizeof(ctx->scratch), "You: %.160s\n\nCodex: %.1400s",
                         ctx->rf.ai_prompt, ctx->rf.ai_reply);
                nexa_ui_set_label_if_changed(ctx->lbl_ai_body, ctx->scratch);
            }
        } else {
            nexa_ui_set_label_if_changed(ctx->lbl_ai_body,
                                         "Mic STT + Codex AI (tap Orb to toggle Orb/Bot).\n"
                                         "Tap Mic (hold up to 10s -> Send), Type, or a quick chip.\n"
                                         "Toggle RO/Agent (workspace-write) and VI/EN voice above.");
        }
        if (ctx->rf.ai_seq != ctx->last_ai_seq) {
            ctx->last_ai_seq = ctx->rf.ai_seq;
            if (ctx->ai_box) lv_obj_scroll_to_y(ctx->ai_box, LV_COORD_MAX, LV_ANIM_OFF);
        }
    } else if (app->radxa_tab == 2) {
        snprintf(ctx->scratch, sizeof(ctx->scratch), "%s%s",
                 ctx->rf.term_cwd[0] ? ctx->rf.term_cwd : "~",
                 ctx->rf.term_busy ? " [running]" : "");
        nexa_ui_set_label_if_changed(ctx->lbl_term_cwd, ctx->scratch);

        const char *display_txt = NULL;
        if (!rt.connected) {
            display_txt = "Radxa offline. Connect USB OTG to run bash commands.";
        } else if (ctx->term_cleared) {
            display_txt = "Terminal cleared. Tap below to type.";
        } else if (ctx->rf.term_out[0] != '\0') {
            if (ctx->rf.term_last_cmd[0] != '\0' && strchr(ctx->rf.term_out, '$') == NULL) {
                snprintf(ctx->scratch, sizeof(ctx->scratch), "$ %s\n%s",
                         ctx->rf.term_last_cmd, ctx->rf.term_out);
                display_txt = ctx->scratch;
            } else {
                display_txt = ctx->rf.term_out;
            }
        } else if (ctx->rf.term_busy) {
            snprintf(ctx->scratch, sizeof(ctx->scratch), "$ %s\nRunning on Radxa...",
                     ctx->rf.term_last_cmd[0] ? ctx->rf.term_last_cmd : "");
            display_txt = ctx->scratch;
        } else {
            display_txt = "radxa@radxa-zero3:~$ \nTap screen or bottom bar to open Termius keyboard.";
        }

        nexa_ui_set_label_if_changed(ctx->lbl_term_out, display_txt);
        if (ctx->lbl_term_mini) {
            nexa_ui_set_label_if_changed(ctx->lbl_term_mini, display_txt);
        }
        if (ctx->rf.term_seq != ctx->last_term_seq) {
            ctx->last_term_seq = ctx->rf.term_seq;
            if (ctx->term_con) lv_obj_scroll_to_y(ctx->term_con, LV_COORD_MAX, LV_ANIM_OFF);
            if (ctx->term_mini_con) lv_obj_scroll_to_y(ctx->term_mini_con, LV_COORD_MAX, LV_ANIM_OFF);
        }
    } else if (app->radxa_tab == 3) {
        if (!rt.connected) {
            nexa_ui_set_label_if_changed(ctx->lbl_net_status, "Radxa offline - connect USB OTG");
            lv_obj_set_style_text_color(ctx->lbl_net_status, pal->warn, 0);
            if (ctx->last_net_seq != 0xFFFFFFFEU) {
                ctx->last_net_seq = 0xFFFFFFFEU;
                lv_obj_clean(ctx->net_box);
                lv_obj_t *l = lv_label_create(ctx->net_box);
                lv_label_set_text(l, "Radxa offline. Connect USB OTG to manage Radxa Wi-Fi & Bluetooth.");
                lv_obj_set_width(l, 434);
                lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
                lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
                lv_obj_set_style_text_color(l, pal->warn, 0);
            }
        } else if (app->radxa_net_subtab == 0) {
            nexa_ui_set_label_if_changed(ctx->lbl_net_pwr, ctx->rf.rwifi_radio ? "Wi-Fi: ON" : "Wi-Fi: OFF");
            nexa_theme_apply_btn(ctx->btn_net_pwr, pal,
                                 ctx->rf.rwifi_radio ? pal->ok : pal->surface_alt,
                                 ctx->rf.rwifi_radio ? lv_color_hex(0x0B1220) : pal->warn);
            snprintf(ctx->scratch, sizeof(ctx->scratch), "%s%s%s",
                     ctx->rf.rwifi_status[0] ? ctx->rf.rwifi_status : "Radxa Wi-Fi",
                     ctx->rf.rwifi_ip[0] ? " (" : "",
                     ctx->rf.rwifi_ip[0] ? ctx->rf.rwifi_ip : "");
            if (ctx->rf.rwifi_ip[0]) {
                size_t sl = strlen(ctx->scratch);
                if (sl + 2 < sizeof(ctx->scratch)) {
                    ctx->scratch[sl] = ')';
                    ctx->scratch[sl + 1] = '\0';
                }
            }
            nexa_ui_set_label_if_changed(ctx->lbl_net_status, ctx->scratch);
            lv_obj_set_style_text_color(ctx->lbl_net_status,
                                        ctx->rf.rwifi_busy ? pal->accent : (ctx->rf.rwifi_ssid[0] ? pal->ok : pal->text), 0);
            if (ctx->rf.rwifi_seq != ctx->last_net_seq) {
                ctx->last_net_seq = ctx->rf.rwifi_seq;
                rebuild_net_list(app, ctx, &ctx->rf, pal);
            }
        } else {
            nexa_ui_set_label_if_changed(ctx->lbl_net_pwr, ctx->rf.rbt_powered ? "BT: ON" : "BT: OFF");
            nexa_theme_apply_btn(ctx->btn_net_pwr, pal,
                                 ctx->rf.rbt_powered ? pal->ok : pal->surface_alt,
                                 ctx->rf.rbt_powered ? lv_color_hex(0x0B1220) : pal->warn);
            snprintf(ctx->scratch, sizeof(ctx->scratch), "%s | %s",
                     ctx->rf.rbt_name[0] ? ctx->rf.rbt_name : "radxa-bt",
                     ctx->rf.rbt_status[0] ? ctx->rf.rbt_status : "Ready");
            nexa_ui_set_label_if_changed(ctx->lbl_net_status, ctx->scratch);
            lv_obj_set_style_text_color(ctx->lbl_net_status,
                                        ctx->rf.rbt_scanning ? pal->accent : (ctx->rf.rbt_powered ? pal->ok : pal->warn), 0);
            if (ctx->rf.rbt_seq != ctx->last_net_seq) {
                ctx->last_net_seq = ctx->rf.rbt_seq;
                rebuild_net_list(app, ctx, &ctx->rf, pal);
            }
        }
    } else if (app->radxa_tab == 4) {
        if (!rt.connected) {
            if (ctx->last_tasks_seq != 0xFFFFFFFEU) {
                ctx->last_tasks_seq = 0xFFFFFFFEU;
                lv_obj_clean(ctx->tasks_box);
                lv_obj_t *l = lv_label_create(ctx->tasks_box);
                lv_label_set_text(l, "Radxa offline. Connect USB OTG to inspect Tasks/Services/Projects.");
                lv_obj_set_width(l, 434);
                lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
                lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
                lv_obj_set_style_text_color(l, pal->warn, 0);
            }
        } else if (ctx->rf.tasks_seq != ctx->last_tasks_seq) {
            ctx->last_tasks_seq = ctx->rf.tasks_seq;
            rebuild_tasks_list(app, ctx, &ctx->rf, pal);
        }
    } else {
        if (!rt.connected) {
            if (ctx->last_files_seq != 0xFFFFFFFEU) {
                ctx->last_files_seq = 0xFFFFFFFEU;
                lv_obj_clean(ctx->files_box);
                lv_obj_t *l = lv_label_create(ctx->files_box);
                lv_label_set_text(l, "Radxa offline. Connect USB OTG to browse Radxa files.");
                lv_obj_set_width(l, 434);
                lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
                lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
                lv_obj_set_style_text_color(l, pal->warn, 0);
            }
        } else if (ctx->rf.files_seq != ctx->last_files_seq) {
            ctx->last_files_seq = ctx->rf.files_seq;
            rebuild_files_list(app, ctx, &ctx->rf, pal);
        }
    }

    if (ctx->preview_modal && !lv_obj_has_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN) &&
        ctx->rf.preview_seq != ctx->last_prev_seq) {
        ctx->last_prev_seq = ctx->rf.preview_seq;
        if (ctx->rf.preview_path[0]) nexa_ui_set_label_if_changed(ctx->lbl_prev_path, ctx->rf.preview_path);
        if (ctx->rf.preview_text[0]) nexa_ui_set_label_if_changed(ctx->lbl_prev_body, ctx->rf.preview_text);
    }
}

static void on_radxa_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_RADXA) {
        lv_timer_delete(t);
        return;
    }
    radxa_ctx_t *ctx = (radxa_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    if ((ctx->modal && !lv_obj_has_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN)) ||
        (ctx->confirm_backdrop && !lv_obj_has_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN))) {
        return;
    }
    if (ctx->probe_ticks > 0) {
        nexa_ui_loading_tick(&ctx->loader);
        ctx->probe_ticks--;
        if (ctx->probe_ticks == 0) {
            nexa_ui_loading_set(&ctx->loader, false, NULL);
        }
    }
    refresh_radxa_ui(app);
}

void nexa_screen_radxa_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    radxa_ctx_t *ctx = (radxa_ctx_t *)calloc(1, sizeof(radxa_ctx_t));
    ctx->app = app;
    ctx->last_online = -1;
    /* The mock HAL still exercises the historical terminal UI offline. */
    if (app->radxa_tab >= RADXA_TAB_COUNT || (app->radxa_tab == 2 && !app->hal->radxa_term_exec))
        app->radxa_tab = 0;
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* 5-Tab Navigation Bar (x=8, y=4, w=464, h=30) */
    lv_obj_t *tbar = lv_obj_create(root);
    lv_obj_set_pos(tbar, 8, 4);
    lv_obj_set_size(tbar, 464, 30);
    nexa_theme_apply_card(tbar, pal, false);
    lv_obj_set_style_pad_all(tbar, 3, 0);
    lv_obj_set_flex_flow(tbar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(tbar, 4, 0);
    lv_obj_remove_flag(tbar, LV_OBJ_FLAG_SCROLLABLE);

    static const char *TAB_NAMES[RADXA_TAB_COUNT] = { "Mon", "AI", "Term", "Net", "Task", "File" };
    static row_bind_t g_tab_binds[RADXA_TAB_COUNT];
    for (int i = 0; i < RADXA_TAB_COUNT; i++) {
        g_tab_binds[i].ctx_void = app;
        g_tab_binds[i].idx = i;
        lv_obj_t *tb = lv_button_create(tbar);
        lv_obj_set_height(tb, 22);
        lv_obj_set_flex_grow(tb, 1);
        nexa_theme_apply_btn(tb, pal, pal->surface_alt, pal->text);
        lv_obj_set_style_radius(tb, 5, 0);
        lv_obj_set_style_pad_all(tb, 0, 0);
        lv_obj_add_event_cb(tb, on_tab_clicked, LV_EVENT_CLICKED, &g_tab_binds[i]);
        lv_obj_t *tl = lv_label_create(tb);
        lv_label_set_text(tl, TAB_NAMES[i]);
        lv_obj_set_style_text_font(tl, &lv_font_montserrat_12, 0);
        lv_obj_center(tl);
        if (i == 2 && !app->hal->radxa_term_exec) lv_obj_add_flag(tb, LV_OBJ_FLAG_HIDDEN);
        ctx->tab_btns[i] = tb;
        ctx->tab_lbls[i] = tl;
    }

    ctx->body = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->body);
    lv_obj_set_pos(ctx->body, 0, 36);
    lv_obj_set_size(ctx->body, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H - 36);
    lv_obj_remove_flag(ctx->body, LV_OBJ_FLAG_SCROLLABLE);

    /* Shared Compact Input Modal (AI Ask / Terminal Cmd) */
    ctx->modal = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->modal);
    lv_obj_set_pos(ctx->modal, 0, 0);
    lv_obj_set_size(ctx->modal, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_style_bg_color(ctx->modal, pal->bg, 0);
    lv_obj_set_style_bg_opa(ctx->modal, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ctx->modal, LV_OBJ_FLAG_SCROLLABLE);

    ctx->ta_input = lv_textarea_create(ctx->modal);
    lv_obj_set_pos(ctx->ta_input, 8, 6);
    lv_obj_set_size(ctx->ta_input, 372, 42);
    lv_textarea_set_one_line(ctx->ta_input, true);
    lv_obj_set_style_bg_color(ctx->ta_input, pal->surface, 0);
    lv_obj_set_style_text_color(ctx->ta_input, pal->text, 0);
    lv_obj_set_style_border_color(ctx->ta_input, pal->accent, 0);

    lv_obj_t *bsend = lv_button_create(ctx->modal);
    lv_obj_set_pos(bsend, 386, 6);
    lv_obj_set_size(bsend, 86, 42);
    nexa_theme_apply_btn(bsend, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(bsend, on_modal_send, LV_EVENT_CLICKED, app);
    ctx->lbl_send = lv_label_create(bsend);
    lv_label_set_text(ctx->lbl_send, "Send");
    lv_obj_set_style_text_font(ctx->lbl_send, &lv_font_montserrat_14, 0);
    lv_obj_center(ctx->lbl_send);

    ctx->kb = lv_keyboard_create(ctx->modal);
    lv_obj_set_size(ctx->kb, NEXA_SCREEN_WIDTH, 228);
    lv_obj_align(ctx->kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(ctx->ta_input, on_modal_kb, LV_EVENT_READY, app);
    lv_obj_add_event_cb(ctx->kb, on_modal_kb, LV_EVENT_CANCEL, app);
    lv_obj_add_flag(ctx->modal, LV_OBJ_FLAG_HIDDEN);

    /* Termius Split-Screen Terminal Dock Overlay (480x284) */
    ctx->term_kb_overlay = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->term_kb_overlay);
    lv_obj_set_pos(ctx->term_kb_overlay, 0, 0);
    lv_obj_set_size(ctx->term_kb_overlay, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_style_bg_color(ctx->term_kb_overlay, pal->bg, 0);
    lv_obj_set_style_bg_opa(ctx->term_kb_overlay, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ctx->term_kb_overlay, LV_OBJ_FLAG_SCROLLABLE);

    ctx->term_mini_con = lv_obj_create(ctx->term_kb_overlay);
    lv_obj_set_pos(ctx->term_mini_con, 4, 2);
    lv_obj_set_size(ctx->term_mini_con, 472, 82);
    nexa_theme_apply_card(ctx->term_mini_con, pal, false);
    lv_obj_set_style_bg_color(ctx->term_mini_con, lv_color_hex(0x060A10), 0);
    lv_obj_set_style_pad_all(ctx->term_mini_con, 5, 0);
    ctx->lbl_term_mini = lv_label_create(ctx->term_mini_con);
    lv_obj_set_width(ctx->lbl_term_mini, 448);
    lv_label_set_long_mode(ctx->lbl_term_mini, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_term_mini, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_term_mini, lv_color_hex(0xE2E8F0), 0);

    lv_obj_t *tprompt = lv_label_create(ctx->term_kb_overlay);
    lv_label_set_text(tprompt, "$");
    lv_obj_set_pos(tprompt, 6, 92);
    lv_obj_set_style_text_font(tprompt, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(tprompt, pal->ok, 0);

    ctx->ta_term = lv_textarea_create(ctx->term_kb_overlay);
    lv_obj_set_pos(ctx->ta_term, 20, 86);
    lv_obj_set_size(ctx->ta_term, 386, 30);
    lv_textarea_set_one_line(ctx->ta_term, true);
    lv_textarea_set_placeholder_text(ctx->ta_term, "Command (Enter or Run sends)...");
    lv_obj_set_style_pad_ver(ctx->ta_term, 4, 0);
    lv_obj_set_style_bg_color(ctx->ta_term, lv_color_hex(0x0D1524), 0);
    lv_obj_set_style_text_color(ctx->ta_term, pal->text, 0);
    lv_obj_set_style_border_color(ctx->ta_term, pal->accent, 0);
    lv_obj_add_event_cb(ctx->ta_term, on_term_kb_evt, LV_EVENT_READY, app);

    lv_obj_t *trun = lv_button_create(ctx->term_kb_overlay);
    lv_obj_set_pos(trun, 410, 86);
    lv_obj_set_size(trun, 66, 30);
    nexa_theme_apply_btn(trun, pal, pal->accent, lv_color_hex(0x0B1220));
    lv_obj_add_event_cb(trun, on_term_run_btn, LV_EVENT_CLICKED, app);
    lv_obj_t *lrun = lv_label_create(trun);
    lv_label_set_text(lrun, "Run");
    lv_obj_set_style_text_font(lrun, &lv_font_montserrat_12, 0);
    lv_obj_center(lrun);

    /* Termius Extra-Key Toolbar (^C, Tab, Up, Dn, /, -, ~, |, Hide) */
    lv_obj_t *ekbar = lv_obj_create(ctx->term_kb_overlay);
    lv_obj_remove_style_all(ekbar);
    lv_obj_set_pos(ekbar, 4, 118);
    lv_obj_set_size(ekbar, 472, 24);
    lv_obj_set_flex_flow(ekbar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(ekbar, 3, 0);
    for (int i = 0; i < 9; i++) {
        ctx->keybar_binds[i].ctx_void = app;
        ctx->keybar_binds[i].idx = i;
        lv_color_t bg = (i == 0) ? lv_color_hex(0x3A1219) : pal->surface_alt;
        lv_color_t fg = (i == 0) ? pal->danger : ((i == 8) ? pal->warn : pal->accent);
        make_chip_btn(ekbar, EXTRA_KEY_LABELS[i], pal, bg, fg, 22, on_term_extra_key, &ctx->keybar_binds[i]);
    }

    ctx->kb_term = lv_keyboard_create(ctx->term_kb_overlay);
    lv_obj_set_size(ctx->kb_term, NEXA_SCREEN_WIDTH, 140);
    lv_obj_align(ctx->kb_term, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(ctx->kb_term, on_term_kb_evt, LV_EVENT_CANCEL, app);
    lv_obj_add_flag(ctx->term_kb_overlay, LV_OBJ_FLAG_HIDDEN);

    /* File Preview Overlay */
    ctx->preview_modal = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->preview_modal);
    lv_obj_set_pos(ctx->preview_modal, 0, 0);
    lv_obj_set_size(ctx->preview_modal, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_style_bg_color(ctx->preview_modal, pal->bg, 0);
    lv_obj_set_style_bg_opa(ctx->preview_modal, LV_OPA_COVER, 0);
    lv_obj_remove_flag(ctx->preview_modal, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *phdr = lv_obj_create(ctx->preview_modal);
    lv_obj_set_pos(phdr, 8, 6);
    lv_obj_set_size(phdr, 464, 34);
    nexa_theme_apply_card(phdr, pal, false);
    lv_obj_set_style_pad_all(phdr, 4, 0);
    lv_obj_set_flex_flow(phdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(phdr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(phdr, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_prev_path = lv_label_create(phdr);
    lv_label_set_long_mode(ctx->lbl_prev_path, LV_LABEL_LONG_DOT);
    lv_obj_set_flex_grow(ctx->lbl_prev_path, 1);
    lv_obj_set_style_text_font(ctx->lbl_prev_path, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_prev_path, pal->accent, 0);

    lv_obj_t *bpcl = lv_button_create(phdr);
    lv_obj_set_size(bpcl, 68, 24);
    nexa_theme_apply_btn(bpcl, pal, pal->surface_alt, pal->warn);
    lv_obj_add_event_cb(bpcl, on_close_preview, LV_EVENT_CLICKED, app);
    lv_obj_t *lpc = lv_label_create(bpcl);
    lv_label_set_text(lpc, "Close");
    lv_obj_set_style_text_font(lpc, &lv_font_montserrat_12, 0);
    lv_obj_center(lpc);

    lv_obj_t *pbody = lv_obj_create(ctx->preview_modal);
    lv_obj_set_pos(pbody, 8, 44);
    lv_obj_set_size(pbody, 464, 232);
    nexa_theme_apply_card(pbody, pal, false);
    lv_obj_set_style_bg_color(pbody, lv_color_hex(0x070B12), 0);
    ctx->lbl_prev_body = lv_label_create(pbody);
    lv_obj_set_width(ctx->lbl_prev_body, 434);
    lv_label_set_long_mode(ctx->lbl_prev_body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_prev_body, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_prev_body, lv_color_hex(0xE2E8F0), 0);
    lv_obj_add_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN);

    /* Power Confirmation Backdrop + Modal */
    ctx->confirm_backdrop = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->confirm_backdrop);
    lv_obj_set_pos(ctx->confirm_backdrop, 0, 0);
    lv_obj_set_size(ctx->confirm_backdrop, NEXA_SCREEN_WIDTH, NEXA_CONTENT_H);
    lv_obj_set_style_bg_color(ctx->confirm_backdrop, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(ctx->confirm_backdrop, LV_OPA_60, 0);
    lv_obj_add_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *conf_card = lv_obj_create(ctx->confirm_backdrop);
    lv_obj_set_size(conf_card, 380, 186);
    lv_obj_center(conf_card);
    nexa_theme_apply_card(conf_card, pal, false);
    lv_obj_set_style_border_color(conf_card, pal->danger, 0);
    lv_obj_set_style_border_width(conf_card, 2, 0);
    lv_obj_set_style_radius(conf_card, 12, 0);
    lv_obj_set_style_pad_all(conf_card, 14, 0);
    lv_obj_remove_flag(conf_card, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_conf_title = lv_label_create(conf_card);
    lv_obj_set_style_text_font(ctx->lbl_conf_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ctx->lbl_conf_title, pal->danger, 0);
    lv_obj_align(ctx->lbl_conf_title, LV_ALIGN_TOP_MID, 0, 2);

    ctx->lbl_conf_body = lv_label_create(conf_card);
    lv_obj_set_width(ctx->lbl_conf_body, 344);
    lv_label_set_long_mode(ctx->lbl_conf_body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(ctx->lbl_conf_body, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ctx->lbl_conf_body, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_conf_body, pal->text, 0);
    lv_obj_align(ctx->lbl_conf_body, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t *btn_cancel = lv_button_create(conf_card);
    lv_obj_set_size(btn_cancel, 162, 42);
    lv_obj_align(btn_cancel, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    nexa_theme_apply_btn(btn_cancel, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_cancel, on_conf_cancel, LV_EVENT_CLICKED, app);
    lv_obj_t *lcan = lv_label_create(btn_cancel);
    lv_label_set_text(lcan, "Cancel");
    lv_obj_set_style_text_font(lcan, &lv_font_montserrat_14, 0);
    lv_obj_center(lcan);

    lv_obj_t *btn_ok = lv_button_create(conf_card);
    lv_obj_set_size(btn_ok, 162, 42);
    lv_obj_align(btn_ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    nexa_theme_apply_btn(btn_ok, pal, pal->danger, lv_color_hex(0xFFFFFF));
    lv_obj_set_style_border_color(btn_ok, pal->danger, 0);
    lv_obj_add_event_cb(btn_ok, on_conf_ok, LV_EVENT_CLICKED, app);
    lv_obj_t *lok = lv_label_create(btn_ok);
    lv_label_set_text(lok, "Confirm");
    lv_obj_set_style_text_font(lok, &lv_font_montserrat_14, 0);
    lv_obj_center(lok);
    lv_obj_add_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN);

    nexa_ui_loading_create(&ctx->loader, root, pal, 286, 146);

    update_tab_styles(app);
    build_active_tab(app);
    refresh_radxa_ui(app);
    ctx->timer = lv_timer_create(on_radxa_timer, 180, app);
}
