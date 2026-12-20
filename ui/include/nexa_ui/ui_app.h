#pragma once

#include "lvgl.h"
#include "nexa/app_types.h"
#include "nexa/calc_engine.h"
#include "nexa/clock_alarm.h"
#include "nexa/companion.h"
#include "nexa/file_browser.h"
#include "nexa/focus_timer.h"
#include "nexa/gps_nmea.h"
#include "nexa/hal.h"
#include "nexa/power_mgr.h"
#include "nexa/settings_store.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_STATUS_BAR_H 36
#define NEXA_CONTENT_H    (NEXA_SCREEN_HEIGHT - NEXA_STATUS_BAR_H) /* 284 */

typedef struct {
    lv_color_t bg;
    lv_color_t surface;
    lv_color_t surface_alt;
    lv_color_t border;
    lv_color_t accent;
    lv_color_t accent_dim;
    lv_color_t warn;
    lv_color_t danger;
    lv_color_t ok;
    lv_color_t text;
    lv_color_t text_muted;
} nexa_palette_t;

typedef struct {
    lv_obj_t *card;
    lv_obj_t *alpha;
    lv_obj_t *lbl_brand;
    lv_obj_t *lbl_msg;
    uint32_t anim_step;
    bool active;
    const nexa_palette_t *pal;
} nexa_loading_box_t;

typedef struct {
    const nexa_hal_t *hal;
    nexa_settings_t settings;
    nexa_focus_timer_t focus;
    nexa_calc_t calc;
    nexa_file_browser_t fb;
    nexa_companion_t companion;
    nexa_wake_guard_t wake_guard;
    nexa_clock_t clock;
    uint32_t auto_rules_mask;
    bool auto_ntp_done;
    bool prev_focus_completed;

    nexa_screen_id_t current_screen;
    nexa_screen_id_t prev_screen;
    lv_display_rotation_t base_rotation;

    /* Shared persistent chrome */
    lv_obj_t *root_scr;
    lv_obj_t *status_bar;
    lv_obj_t *btn_home;
    lv_obj_t *lbl_home_ico;
    lv_obj_t *lbl_title;
    lv_obj_t *pill_focus;
    lv_obj_t *lbl_focus_pill;
    lv_obj_t *pill_rec;
    lv_obj_t *pill_wifi;
    lv_obj_t *lbl_wifi_pill;
    lv_obj_t *pill_sd;
    lv_obj_t *lbl_sd;
    lv_obj_t *pill_rx;
    lv_obj_t *lbl_rx;
    lv_obj_t *pill_bat;
    lv_obj_t *lbl_bat_pill;
    lv_obj_t *lbl_sim;
    lv_obj_t *lbl_uptime;
    lv_obj_t *btn_lock;
    lv_obj_t *lbl_lock;
    lv_obj_t *content_area;
    lv_obj_t *sleep_overlay;
    bool touch_down, wait_touch_up;
    uint32_t mirror_session;
    bool portrait, pocket_portrait;
    uint64_t tap_start, tap_release, tap_until;
    nexa_aod_t idle_mode;
    struct {
        lv_obj_t *face, *date, *pct, *volts, *fill, *outline, *cap;
        int last_minute;
    } aod;

    /* Status-bar dirty cache to skip redundant LVGL redraws */
    bool sb_inited;
    nexa_screen_id_t sb_screen;
    bool sb_back_mode;
    nexa_theme_id_t sb_theme;
    bool sb_rec;
    int8_t sb_wifi_kind;
    bool sb_sd_ok;
    bool sb_radxa_conn;
    int8_t sb_bat_kind;
    char sb_bat_txt[16];
    bool sb_focus_vis;
    bool sb_focus_run;
    char sb_focus_txt[20];
    char sb_time_txt[16];

    /* Power Manager & Status LED runtime state */
    bool led_manual_override;
    nexa_power_status_t last_power;
    uint64_t last_power_poll_ms;
    nexa_led_policy_state_t led_policy_state;
    uint32_t light_seconds; /* wall time around successful sleep calls this boot */
    bool power_saving_applied;
    uint8_t last_applied_bl;

    /* Screen-local state pointer cleaned up on switch */
    uint8_t radxa_tab; /* 0=Mon, 1=AI, 2=Term, 3=Net, 4=Tasks, 5=Files */
    uint8_t radxa_net_subtab; /* 0=Wi-Fi, 1=BT */
    bool ai_agent_mode; /* false=Read-Only, true=Agent workspace-write */
    bool ai_lang_en; /* false=Vietnamese STT, true=English STT */
    void *screen_ctx;
    bool (*back_override_cb)(void *app_ptr);
    lv_timer_t *tick_timer;
    uint32_t anim_frame;
    uint8_t last_rgb_r;
    uint8_t last_rgb_g;
    uint8_t last_rgb_b;

    /* Pending Map target handoff from Voice AI / Search */
    bool map_pending_target;
    char map_target_name[48];
    double map_target_lat;
    double map_target_lon;
} nexa_ui_app_t;

const nexa_palette_t *nexa_theme_palette(nexa_theme_id_t theme);
void nexa_theme_apply_card(lv_obj_t *obj, const nexa_palette_t *pal, bool highlighted);
void nexa_theme_apply_btn(lv_obj_t *btn, const nexa_palette_t *pal, lv_color_t bg_col, lv_color_t fg_col);

/* Alpha / ChatGPT Orb companion widget */
lv_obj_t *nexa_alpha_create(lv_obj_t *parent, int scale);
void nexa_alpha_draw(lv_obj_t *canvas, nexa_alpha_state_t state,
                     const nexa_palette_t *pal, uint32_t anim_frame, int scale);
void nexa_orb_draw(lv_obj_t *canvas, nexa_alpha_state_t state,
                   const nexa_palette_t *pal, uint32_t anim_frame, int scale);
bool nexa_ui_use_orb(const nexa_ui_app_t *app);
const char *nexa_avatar_mode_label(uint8_t style);
void nexa_avatar_draw(const nexa_ui_app_t *app, lv_obj_t *canvas,
                      nexa_alpha_state_t state, const nexa_palette_t *pal,
                      uint32_t anim_frame, int scale);

/* Reusable Alpha + NEXA ONE loading overlay */
void nexa_ui_loading_create(nexa_loading_box_t *box, lv_obj_t *parent,
                            const nexa_palette_t *pal, int w, int h);
void nexa_ui_loading_set(nexa_loading_box_t *box, bool show, const char *msg);
void nexa_ui_loading_tick(nexa_loading_box_t *box);

/* App lifecycle & navigation */
void nexa_ui_init(nexa_ui_app_t *app, const nexa_hal_t *hal);
void nexa_ui_navigate(nexa_ui_app_t *app, nexa_screen_id_t screen);
void nexa_ui_navigate_map_target(nexa_ui_app_t *app, const char *name, double lat, double lon);
void nexa_ui_navigate_radxa(nexa_ui_app_t *app, uint8_t tab);
void nexa_ui_navigate_radxa_net_bt(nexa_ui_app_t *app);
void nexa_ui_set_back_override(nexa_ui_app_t *app, bool (*cb)(void *app_ptr));
void nexa_ui_save_rules(nexa_ui_app_t *app);
void nexa_ui_rotate(nexa_ui_app_t *app, unsigned quarter_turns);
void nexa_ui_refresh_theme(nexa_ui_app_t *app);
void nexa_ui_set_label_if_changed(lv_obj_t *lbl, const char *txt);
LV_FONT_DECLARE(nexa_vi_14)
LV_FONT_DECLARE(nexa_vi_16)
void nexa_settings_power_labels(nexa_ui_app_t *app);
bool nexa_settings_lamp_tick(nexa_ui_app_t *app, uint64_t now);
void nexa_settings_stop_lamp(nexa_ui_app_t *app);
void nexa_aod_build(nexa_ui_app_t *app);
void nexa_aod_enter(nexa_ui_app_t *app, uint64_t now, bool manual);
void nexa_aod_tick(nexa_ui_app_t *app, uint64_t now);
void nexa_ui_sample_power(nexa_ui_app_t *app, uint64_t now);
bool nexa_ui_on_touch_activity(nexa_ui_app_t *app, bool pressed);
void nexa_ui_tick(nexa_ui_app_t *app);
uint16_t nexa_ui_effective_timeout_sec(const nexa_settings_t *s);
uint8_t nexa_ui_effective_brightness(const nexa_settings_t *s);
void nexa_ui_apply_backlight_setting(nexa_ui_app_t *app);
void nexa_ui_enter_screen_off(nexa_ui_app_t *app);
void nexa_ui_wake_screen(nexa_ui_app_t *app);
void nexa_ui_toggle_screen_off(nexa_ui_app_t *app);

/* Individual screens (built inside app->content_area) */
void nexa_screen_map_build(nexa_ui_app_t *app);
void nexa_screen_boot_build(nexa_ui_app_t *app);
void nexa_screen_launcher_build(nexa_ui_app_t *app);
void nexa_screen_focus_build(nexa_ui_app_t *app);
void nexa_screen_calc_build(nexa_ui_app_t *app);
void nexa_screen_files_build(nexa_ui_app_t *app);
void nexa_screen_recorder_build(nexa_ui_app_t *app);
void nexa_screen_device_build(nexa_ui_app_t *app);
typedef struct {
    uint64_t at;
    int16_t x, y, to_x, to_y;
    char kind;
} nexa_gesture_t;
bool nexa_mirror_pop(nexa_ui_app_t *app, uint32_t session, nexa_gesture_t *out);
bool nexa_mirror_boot(nexa_ui_app_t *app, uint64_t held_ms);
void nexa_mirror_build(nexa_ui_app_t *app);
void nexa_mirror_tick(nexa_ui_app_t *app, uint64_t now);
uint32_t nexa_mirror_get(nexa_ui_app_t *app, uint32_t *last);
bool nexa_mirror_present(nexa_ui_app_t *app, uint32_t session, uint32_t frame,
                         const void *pixels, size_t size);
void nexa_screen_touch_test_build(nexa_ui_app_t *app);
void nexa_screen_settings_build(nexa_ui_app_t *app);
void nexa_screen_about_build(nexa_ui_app_t *app);
void nexa_screen_wifi_build(nexa_ui_app_t *app);
void nexa_screen_torch_build(nexa_ui_app_t *app);
void nexa_screen_radxa_build(nexa_ui_app_t *app);
void nexa_screen_clock_build(nexa_ui_app_t *app);
void nexa_screen_music_build(nexa_ui_app_t *app);
void nexa_screen_weather_build(nexa_ui_app_t *app);
void nexa_screen_i2c_build(nexa_ui_app_t *app);
bool nexa_bot_usb_ready(nexa_ui_app_t *app);
bool nexa_bot_usb_saved(nexa_ui_app_t *app);
bool nexa_bot_import(nexa_ui_app_t *app,const char *key);
void nexa_bot_cancel(nexa_ui_app_t *app, bool leaving);
void nexa_bot_tick(nexa_ui_app_t *app, uint64_t now);
void nexa_screen_voice_build(nexa_ui_app_t *app);
void nexa_screen_iot_build(nexa_ui_app_t *app);
void nexa_screen_serial_build(nexa_ui_app_t *app);
void nexa_screen_gpio_build(nexa_ui_app_t *app);
void nexa_screen_games_build(nexa_ui_app_t *app);
void nexa_screen_bt_build(nexa_ui_app_t *app);
void nexa_screen_gps_build(nexa_ui_app_t *app);
void nexa_screen_diag_build(nexa_ui_app_t *app);

#ifdef __cplusplus
}
#endif