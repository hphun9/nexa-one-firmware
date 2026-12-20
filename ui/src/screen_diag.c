#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    lv_obj_t *lbl_fw;
    lv_obj_t *lbl_cpu;
    lv_obj_t *lbl_heap;
    lv_obj_t *lbl_psram;
    lv_obj_t *lbl_flash;
    lv_obj_t *lbl_uptime;
    lv_obj_t *lbl_reset;
    lv_obj_t *lbl_cal_mv;

    lv_obj_t *lbl_bat;
    lv_obj_t *lbl_pwr_chrg;
    lv_obj_t *lbl_usb_led;
    lv_obj_t *lbl_bus;
    lv_obj_t *lbl_sd;
    lv_obj_t *lbl_touch;
    lv_obj_t *lbl_audio;
    lv_timer_t *timer;
} diag_ctx_t;

static void refresh_diag(nexa_ui_app_t *app) {
    diag_ctx_t *ctx = (diag_ctx_t *)app->screen_ctx;
    if (!ctx || !app->hal) return;

    nexa_device_info_t info = {0};
    if (app->hal->get_device_info) {
        app->hal->get_device_info(app->hal->ctx, &info);
    }

    char buf[72];
    snprintf(buf, sizeof(buf), "v%s (ES3C35P)", info.fw_version ? info.fw_version : NEXA_FW_VERSION);
    nexa_ui_set_label_if_changed(ctx->lbl_fw, buf);

    snprintf(buf, sizeof(buf), "%u MHz", (unsigned)info.cpu_freq_mhz);
    nexa_ui_set_label_if_changed(ctx->lbl_cpu, buf);

    snprintf(buf, sizeof(buf), "%u/%uK (DMA %uK)",
             (unsigned)(info.heap_free_bytes / 1024U),
             (unsigned)(info.heap_total_bytes / 1024U),
             (unsigned)(info.heap_largest_dma_bytes / 1024U));
    nexa_ui_set_label_if_changed(ctx->lbl_heap, buf);

    if (info.psram_total_bytes > 0) {
        uint32_t used_kb = (info.psram_total_bytes >= info.psram_free_bytes)
                               ? (info.psram_total_bytes - info.psram_free_bytes) / 1024U
                               : 0U;
        snprintf(buf, sizeof(buf), "%u/%u KB used",
                 (unsigned)used_kb,
                 (unsigned)(info.psram_total_bytes / 1024U));
    } else {
        snprintf(buf, sizeof(buf), "Not detected");
    }
    nexa_ui_set_label_if_changed(ctx->lbl_psram, buf);

    snprintf(buf, sizeof(buf), "%u MB QSPI (DIO)", (unsigned)(info.flash_size_bytes / (1024U * 1024U)));
    nexa_ui_set_label_if_changed(ctx->lbl_flash, buf);

    uint32_t s = (uint32_t)(info.uptime_ms / 1000ULL);
    snprintf(buf, sizeof(buf), "%02u:%02u:%02u",
             (unsigned)(s / 3600U), (unsigned)((s % 3600U) / 60U), (unsigned)(s % 60U));
    nexa_ui_set_label_if_changed(ctx->lbl_uptime, buf);

    nexa_ui_set_label_if_changed(ctx->lbl_reset, info.reset_reason ? info.reset_reason : "Unknown");

    const nexa_power_status_t *pst = &app->last_power;
    if (pst->vbat_valid) {
        snprintf(buf, sizeof(buf), "%ldmV (~%u%% est) [%s]",
                 (long)pst->vbat_mv, (unsigned)pst->est_pct,
                 pst->adc_calibrated ? "Cal" : "Raw");
    } else if (pst->vbat_mv >= 0) {
        snprintf(buf, sizeof(buf), "%ldmV (out of range)", (long)pst->vbat_mv);
    } else {
        snprintf(buf, sizeof(buf), "ADC unavailable");
    }
    nexa_ui_set_label_if_changed(ctx->lbl_bat, buf);

    const char *bstate = "OK";
    if (!pst->vbat_valid) bstate = "Unk";
    else if (pst->critical_battery) bstate = "CRIT!";
    else if (pst->low_battery) bstate = "LOW!";
    else if (pst->battery_full) bstate = "FULL";
    if (app->light_seconds && (app->anim_frame / 15U) % 2U)
        snprintf(buf, sizeof(buf), "Light: %lus", (unsigned long)app->light_seconds);
    else snprintf(buf, sizeof(buf), "%s | CHRG: N/A", bstate);
    nexa_ui_set_label_if_changed(ctx->lbl_pwr_chrg, buf);

    const char *led_tag = app->led_manual_override
                              ? "Manual"
                              : nexa_led_policy_label(app->led_policy_state);
    if (!app->led_manual_override && app->led_policy_state == NEXA_LED_POLICY_RED_RISE) {
        snprintf(buf, sizeof(buf), "%s", led_tag);
    } else {
        const char *pwr_src = pst->usb_connected ? "USB Host" : "No host";
        snprintf(buf, sizeof(buf), "%s | %s", pwr_src, led_tag);
    }
    nexa_ui_set_label_if_changed(ctx->lbl_usb_led, buf);

    if (ctx->lbl_cal_mv) {
        snprintf(buf, sizeof(buf), "Cal: %+dmV", (int)app->settings.bat_cal_mv);
        nexa_ui_set_label_if_changed(ctx->lbl_cal_mv, buf);
    }

    nexa_ui_set_label_if_changed(ctx->lbl_bus, "P4 / SDA38 SCL39");

    if (info.sd_mounted) {
        snprintf(buf, sizeof(buf), "%u / %u MB free",
                 (unsigned)info.sd_free_mb, (unsigned)info.sd_total_mb);
    } else {
        snprintf(buf, sizeof(buf), "Not mounted");
    }
    nexa_ui_set_label_if_changed(ctx->lbl_sd, buf);

    nexa_ui_set_label_if_changed(ctx->lbl_touch, info.touch_available ? "ST7123 @0x55 OK" : "Unavailable");
    nexa_ui_set_label_if_changed(ctx->lbl_audio, info.audio_available ? "ES8311 Ready" : "Unavailable");
}

static void on_diag_touch(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate(app, NEXA_SCREEN_TOUCH_TEST);
}

static void on_diag_bus(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (app) nexa_ui_navigate(app, NEXA_SCREEN_I2C);
}

static void on_diag_auto_led(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    app->led_manual_override = false;
    uint8_t r = 0, g = 0, b = 0;
    app->led_policy_state = nexa_power_compute_led(&app->last_power, &r, &g, &b);
    app->last_rgb_r = r;
    app->last_rgb_g = g;
    app->last_rgb_b = b;
    if (app->hal && app->hal->set_rgb) {
        app->hal->set_rgb(app->hal->ctx, r, g, b);
    }
    refresh_diag(app);
}

static void adjust_bat_cal(nexa_ui_app_t *app, int16_t delta_mv) {
    if (!app) return;
    int32_t next = (int32_t)app->settings.bat_cal_mv + delta_mv;
    if (next < -300) next = -300;
    if (next > 300) next = 300;
    app->settings.bat_cal_mv = (int16_t)next;
    (void)nexa_settings_save(app->hal, &app->settings);
    if (app->hal && app->hal->power_set_cal_mv) {
        app->hal->power_set_cal_mv(app->hal->ctx, app->settings.bat_cal_mv);
    }
    if (app->hal && app->hal->power_get_status) {
        (void)app->hal->power_get_status(app->hal->ctx, &app->last_power);
    }
    refresh_diag(app);
}

static void on_diag_cal_minus(lv_event_t *e) {
    adjust_bat_cal((nexa_ui_app_t *)lv_event_get_user_data(e), -10);
}

static void on_diag_cal_plus(lv_event_t *e) {
    adjust_bat_cal((nexa_ui_app_t *)lv_event_get_user_data(e), 10);
}

static void on_diag_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_DIAG) {
        lv_timer_delete(t);
        return;
    }
    refresh_diag(app);
}

static lv_obj_t *add_diag_row(lv_obj_t *parent, int y, const char *k, int val_x, int val_w,
                              const nexa_palette_t *pal) {
    if (lv_display_get_horizontal_resolution(NULL) == 320) {
        y = 20 + (y - 22) * (val_x == 76 ? 19 : 20) / (val_x == 76 ? 24 : 27);
        val_w = 276 - val_x;
    }
    lv_obj_t *lk = lv_label_create(parent);
    lv_label_set_text(lk, k);
    lv_obj_set_pos(lk, 2, y);
    lv_obj_set_style_text_font(lk, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lk, pal->text_muted, 0);

    lv_obj_t *lv = lv_label_create(parent);
    lv_label_set_text(lv, "--");
    lv_obj_set_pos(lv, val_x, y);
    lv_obj_set_width(lv, val_w);
    lv_label_set_long_mode(lv, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(lv, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lv, pal->text, 0);
    return lv;
}

void nexa_screen_diag_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    diag_ctx_t *ctx = (diag_ctx_t *)calloc(1, sizeof(diag_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Left System & Memory Card */
    lv_obj_t *left = lv_obj_create(root);
    lv_obj_set_pos(left, 8, 8);
    lv_obj_set_size(left, app->portrait ? 304 : 228, app->portrait ? 214 : 268);
    nexa_theme_apply_card(left, pal, false);
    lv_obj_remove_flag(left, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *lh = lv_label_create(left);
    lv_label_set_text(lh, "SYSTEM & MEMORY");
    lv_obj_set_style_text_font(lh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lh, pal->accent, 0);
    lv_obj_set_pos(lh, 2, 0);

    ctx->lbl_fw     = add_diag_row(left, 22,  "Firmware", 76, 134, pal);
    ctx->lbl_cpu    = add_diag_row(left, 46,  "CPU Freq", 76, 134, pal);
    ctx->lbl_heap   = add_diag_row(left, 70,  "Int Heap", 76, 134, pal);
    ctx->lbl_psram  = add_diag_row(left, 94,  "PSRAM",    76, 134, pal);
    ctx->lbl_flash  = add_diag_row(left, 118, "Flash",    76, 134, pal);
    ctx->lbl_uptime = add_diag_row(left, 142, "Uptime",   76, 134, pal);
    ctx->lbl_reset  = add_diag_row(left, 166, "Reset",    76, 134, pal);

    lv_obj_t *lnote = lv_label_create(left);
    lv_label_set_text(lnote, "Display: ST77922 480x320 QSPI");
    lv_obj_set_pos(lnote, 2, 190);
    if (app->portrait) lv_obj_add_flag(lnote,LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_font(lnote, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lnote, pal->text_muted, 0);

    ctx->lbl_cal_mv = lv_label_create(left);
    lv_label_set_text(ctx->lbl_cal_mv, "Cal: +0mV");
    lv_obj_set_pos(ctx->lbl_cal_mv, 2, app->portrait ? 168 : 221);
    lv_obj_set_style_text_font(ctx->lbl_cal_mv, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_cal_mv, pal->accent, 0);

    lv_obj_t *btn_cm = lv_button_create(left);
    lv_obj_set_pos(btn_cm, 108, app->portrait ? 158 : 214);
    lv_obj_set_size(btn_cm, 48, 30);
    nexa_theme_apply_btn(btn_cm, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_cm, on_diag_cal_minus, LV_EVENT_CLICKED, app);
    lv_obj_t *lcm = lv_label_create(btn_cm);
    lv_label_set_text(lcm, "-10");
    lv_obj_set_style_text_font(lcm, &lv_font_montserrat_12, 0);
    lv_obj_center(lcm);

    lv_obj_t *btn_cp = lv_button_create(left);
    lv_obj_set_pos(btn_cp, 160, app->portrait ? 158 : 214);
    lv_obj_set_size(btn_cp, 48, 30);
    nexa_theme_apply_btn(btn_cp, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_cp, on_diag_cal_plus, LV_EVENT_CLICKED, app);
    lv_obj_t *lcp = lv_label_create(btn_cp);
    lv_label_set_text(lcp, "+10");
    lv_obj_set_style_text_font(lcp, &lv_font_montserrat_12, 0);
    lv_obj_center(lcp);

    /* Right Power & Peripherals Card */
    lv_obj_t *right = lv_obj_create(root);
    lv_obj_set_pos(right, app->portrait ? 8 : 244, app->portrait ? 226 : 8);
    lv_obj_set_size(right, app->portrait ? 304 : 228, app->portrait ? 214 : 268);
    nexa_theme_apply_card(right, pal, true);
    lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *rh = lv_label_create(right);
    lv_label_set_text(rh, "POWER & PERIPHERALS");
    lv_obj_set_style_text_font(rh, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(rh, pal->accent, 0);
    lv_obj_set_pos(rh, 2, 0);

    ctx->lbl_bat      = add_diag_row(right, 24,  "Battery",  68, 142, pal);
    ctx->lbl_pwr_chrg = add_diag_row(right, 51,  "State",    68, 142, pal);
    ctx->lbl_usb_led  = add_diag_row(right, 78,  "USB/LED",  68, 142, pal);
    ctx->lbl_bus      = add_diag_row(right, 105, "I2C",      68, 142, pal);
    ctx->lbl_sd       = add_diag_row(right, 132, "microSD",  68, 142, pal);
    ctx->lbl_touch    = add_diag_row(right, 159, "Touch",    68, 142, pal);
    ctx->lbl_audio    = add_diag_row(right, 186, "Audio",    68, 142, pal);

    lv_obj_t *btn_touch = lv_button_create(right);
    lv_obj_set_pos(btn_touch, 0, app->portrait ? 158 : 214);
    lv_obj_set_size(btn_touch, app->portrait ? 88 : 66, 34);
    nexa_theme_apply_btn(btn_touch, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_touch, on_diag_touch, LV_EVENT_CLICKED, app);
    lv_obj_t *lt = lv_label_create(btn_touch);
    lv_label_set_text(lt, "Touch");
    lv_obj_set_style_text_font(lt, &lv_font_montserrat_12, 0);
    lv_obj_center(lt);

    lv_obj_t *btn_bus = lv_button_create(right);
    lv_obj_set_pos(btn_bus, app->portrait ? 94 : 72, app->portrait ? 158 : 214);
    lv_obj_set_size(btn_bus, app->portrait ? 88 : 62, 34);
    nexa_theme_apply_btn(btn_bus, pal, pal->accent_dim, pal->accent);
    lv_obj_add_event_cb(btn_bus, on_diag_bus, LV_EVENT_CLICKED, app);
    lv_obj_t *lg = lv_label_create(btn_bus);
    lv_label_set_text(lg, "I2C");
    lv_obj_set_style_text_font(lg, &lv_font_montserrat_12, 0);
    lv_obj_center(lg);

    lv_obj_t *btn_led = lv_button_create(right);
    lv_obj_set_pos(btn_led, app->portrait ? 188 : 140, app->portrait ? 158 : 214);
    lv_obj_set_size(btn_led, app->portrait ? 88 : 70, 34);
    nexa_theme_apply_btn(btn_led, pal, pal->surface_alt, pal->ok);
    lv_obj_add_event_cb(btn_led, on_diag_auto_led, LV_EVENT_CLICKED, app);
    lv_obj_t *ll = lv_label_create(btn_led);
    lv_label_set_text(ll, "AutoLED");
    lv_obj_set_style_text_font(ll, &lv_font_montserrat_12, 0);
    lv_obj_center(ll);

    refresh_diag(app);
    ctx->timer = lv_timer_create(on_diag_timer, 500, app);
}