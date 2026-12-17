#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    lv_obj_t *arc;
    lv_obj_t *lbl_time;
    lv_obj_t *lbl_phase;
    lv_obj_t *lbl_start;
    lv_obj_t *btn_start;
    lv_obj_t *btn_work;
    lv_obj_t *btn_break;
    lv_obj_t *btn_test;
    lv_obj_t *lbl_sessions;
    lv_obj_t *lbl_banner;
    lv_timer_t *timer;
} focus_ctx_t;

static void refresh_focus_view(nexa_ui_app_t *app) {
    focus_ctx_t *ctx = (focus_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    uint32_t rem = nexa_focus_remaining_sec(&app->focus);
    char tbuf[16];
    snprintf(tbuf, sizeof(tbuf), "%02u:%02u", (unsigned)(rem / 60U), (unsigned)(rem % 60U));
    lv_label_set_text(ctx->lbl_time, tbuf);

    lv_arc_set_value(ctx->arc, nexa_focus_progress_pct(&app->focus));

    if (app->focus.phase == NEXA_FOCUS_WORK) {
        lv_label_set_text(ctx->lbl_phase, app->focus.test_interval_active ? "WORK (10s TEST)" : "WORK - 25m");
        nexa_theme_apply_btn(ctx->btn_work, pal, pal->accent_dim, pal->accent);
        nexa_theme_apply_btn(ctx->btn_break, pal, pal->surface_alt, pal->text_muted);
    } else {
        lv_label_set_text(ctx->lbl_phase, app->focus.test_interval_active ? "BREAK (5s TEST)" : "BREAK - 5m");
        nexa_theme_apply_btn(ctx->btn_work, pal, pal->surface_alt, pal->text_muted);
        nexa_theme_apply_btn(ctx->btn_break, pal, pal->accent_dim, pal->accent);
    }

    if (app->focus.state == NEXA_TIMER_RUNNING) {
        lv_label_set_text(ctx->lbl_start, "Pause");
        nexa_theme_apply_btn(ctx->btn_start, pal, pal->warn, lv_color_hex(0x0B1220));
    } else if (app->focus.state == NEXA_TIMER_PAUSED) {
        lv_label_set_text(ctx->lbl_start, "Resume");
        nexa_theme_apply_btn(ctx->btn_start, pal, pal->accent, lv_color_hex(0x0B1220));
    } else {
        lv_label_set_text(ctx->lbl_start, "Start");
        nexa_theme_apply_btn(ctx->btn_start, pal, pal->accent, lv_color_hex(0x0B1220));
    }

    char sbuf[32];
    snprintf(sbuf, sizeof(sbuf), "Completed: %u", (unsigned)app->focus.completed_sessions);
    lv_label_set_text(ctx->lbl_sessions, sbuf);

    if (app->focus.state == NEXA_TIMER_COMPLETED) {
        lv_label_set_text(ctx->lbl_banner, "Session complete!");
        lv_obj_set_style_text_color(ctx->lbl_banner, pal->ok, 0);
        lv_obj_set_style_arc_color(ctx->arc, pal->ok, LV_PART_INDICATOR);
    } else {
        lv_label_set_text(ctx->lbl_banner,
                          app->focus.state == NEXA_TIMER_RUNNING ? "Running across screens" :
                          app->focus.state == NEXA_TIMER_PAUSED  ? "Paused" : "Ready");
        lv_obj_set_style_text_color(ctx->lbl_banner, pal->text_muted, 0);
        lv_obj_set_style_arc_color(ctx->arc, pal->accent, LV_PART_INDICATOR);
    }

    if (ctx->btn_test) {
        nexa_theme_apply_btn(ctx->btn_test, pal,
                             app->focus.test_interval_active ? pal->accent_dim : pal->surface_alt,
                             app->focus.test_interval_active ? pal->accent : pal->text_muted);
    }
}

static void on_start_pause(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->hal || !app->hal->monotonic_ms) return;
    uint64_t now = app->hal->monotonic_ms(app->hal->ctx);
    if (app->focus.state == NEXA_TIMER_RUNNING) {
        nexa_focus_pause(&app->focus, now);
    } else {
        nexa_focus_start_or_resume(&app->focus, now);
    }
    refresh_focus_view(app);
}

static void on_reset(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    nexa_focus_reset(&app->focus);
    refresh_focus_view(app);
}

static void on_phase_work(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    nexa_focus_set_phase(&app->focus, NEXA_FOCUS_WORK);
    refresh_focus_view(app);
}

static void on_phase_break(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    nexa_focus_set_phase(&app->focus, NEXA_FOCUS_BREAK);
    refresh_focus_view(app);
}

static void on_toggle_test(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    nexa_focus_set_test_mode(&app->focus, !app->focus.test_interval_active);
    refresh_focus_view(app);
}

static void on_focus_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_FOCUS) {
        lv_timer_delete(t);
        return;
    }
    refresh_focus_view(app);
}

void nexa_screen_focus_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    focus_ctx_t *ctx = (focus_ctx_t *)calloc(1, sizeof(focus_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left Dial Card */
    lv_obj_t *dial_card = lv_obj_create(root);
    lv_obj_set_pos(dial_card, 10, 8);
    lv_obj_set_size(dial_card, 232, 266);
    nexa_theme_apply_card(dial_card, pal, true);
    lv_obj_remove_flag(dial_card, LV_OBJ_FLAG_SCROLLABLE);

    ctx->arc = lv_arc_create(dial_card);
    lv_obj_set_size(ctx->arc, 186, 186);
    lv_obj_align(ctx->arc, LV_ALIGN_CENTER, 0, -6);
    lv_arc_set_rotation(ctx->arc, 270);
    lv_arc_set_bg_angles(ctx->arc, 0, 360);
    lv_arc_set_range(ctx->arc, 0, 100);
    lv_obj_remove_style(ctx->arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(ctx->arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_color(ctx->arc, pal->surface_alt, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ctx->arc, 12, LV_PART_MAIN);
    lv_obj_set_style_arc_color(ctx->arc, pal->accent, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(ctx->arc, 12, LV_PART_INDICATOR);

    ctx->lbl_time = lv_label_create(dial_card);
    lv_obj_set_style_text_font(ctx->lbl_time, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(ctx->lbl_time, pal->text, 0);
    lv_obj_align(ctx->lbl_time, LV_ALIGN_CENTER, 0, -14);

    ctx->lbl_phase = lv_label_create(dial_card);
    lv_obj_set_style_text_font(ctx->lbl_phase, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_phase, pal->accent, 0);
    lv_obj_align(ctx->lbl_phase, LV_ALIGN_CENTER, 0, 20);

    ctx->lbl_banner = lv_label_create(dial_card);
    lv_obj_set_style_text_font(ctx->lbl_banner, &lv_font_montserrat_14, 0);
    lv_obj_align(ctx->lbl_banner, LV_ALIGN_BOTTOM_MID, 0, -4);

    /* Right Control Panel */
    lv_obj_t *ctrl_card = lv_obj_create(root);
    lv_obj_set_pos(ctrl_card, 252, 8);
    lv_obj_set_size(ctrl_card, 218, 266);
    nexa_theme_apply_card(ctrl_card, pal, false);
    lv_obj_remove_flag(ctrl_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lbl_hdr = lv_label_create(ctrl_card);
    lv_label_set_text(lbl_hdr, "POMODORO");
    lv_obj_set_style_text_font(lbl_hdr, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(lbl_hdr, pal->text_muted, 0);
    lv_obj_set_pos(lbl_hdr, 4, 2);

    ctx->btn_work = lv_button_create(ctrl_card);
    lv_obj_set_pos(ctx->btn_work, 4, 30);
    lv_obj_set_size(ctx->btn_work, 92, 42);
    lv_obj_add_event_cb(ctx->btn_work, on_phase_work, LV_EVENT_CLICKED, app);
    lv_obj_t *lw = lv_label_create(ctx->btn_work);
    lv_label_set_text(lw, "Work 25m");
    lv_obj_set_style_text_font(lw, &lv_font_montserrat_14, 0);
    lv_obj_center(lw);

    ctx->btn_break = lv_button_create(ctrl_card);
    lv_obj_set_pos(ctx->btn_break, 104, 30);
    lv_obj_set_size(ctx->btn_break, 92, 42);
    lv_obj_add_event_cb(ctx->btn_break, on_phase_break, LV_EVENT_CLICKED, app);
    lv_obj_t *lb = lv_label_create(ctx->btn_break);
    lv_label_set_text(lb, "Break 5m");
    lv_obj_set_style_text_font(lb, &lv_font_montserrat_14, 0);
    lv_obj_center(lb);

    ctx->btn_start = lv_button_create(ctrl_card);
    lv_obj_set_pos(ctx->btn_start, 4, 86);
    lv_obj_set_size(ctx->btn_start, 192, 52);
    lv_obj_add_event_cb(ctx->btn_start, on_start_pause, LV_EVENT_CLICKED, app);
    ctx->lbl_start = lv_label_create(ctx->btn_start);
    lv_obj_set_style_text_font(ctx->lbl_start, &lv_font_montserrat_20, 0);
    lv_obj_center(ctx->lbl_start);

    lv_obj_t *btn_reset = lv_button_create(ctrl_card);
    lv_obj_set_pos(btn_reset, 4, 148);
    lv_obj_set_size(btn_reset, 192, 42);
    nexa_theme_apply_btn(btn_reset, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_reset, on_reset, LV_EVENT_CLICKED, app);
    lv_obj_t *lr = lv_label_create(btn_reset);
    lv_label_set_text(lr, "Reset");
    lv_obj_set_style_text_font(lr, &lv_font_montserrat_16, 0);
    lv_obj_center(lr);

    nexa_device_info_t dinfo = {0};
    if (app->hal && app->hal->get_device_info) {
        app->hal->get_device_info(app->hal->ctx, &dinfo);
    }
    if (dinfo.is_simulator) {
        ctx->btn_test = lv_button_create(ctrl_card);
        lv_obj_set_pos(ctx->btn_test, 4, 198);
        lv_obj_set_size(ctx->btn_test, 192, 30);
        lv_obj_add_event_cb(ctx->btn_test, on_toggle_test, LV_EVENT_CLICKED, app);
        lv_obj_t *lt = lv_label_create(ctx->btn_test);
        lv_label_set_text(lt, "Sim: 10s/5s Test Interval");
        lv_obj_set_style_text_font(lt, &lv_font_montserrat_12, 0);
        lv_obj_center(lt);
    }

    ctx->lbl_sessions = lv_label_create(ctrl_card);
    lv_obj_set_style_text_font(ctx->lbl_sessions, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_sessions, pal->text_muted, 0);
    lv_obj_align(ctx->lbl_sessions, LV_ALIGN_BOTTOM_MID, 0, -2);

    refresh_focus_view(app);
    ctx->timer = lv_timer_create(on_focus_timer, 200, app);
}
