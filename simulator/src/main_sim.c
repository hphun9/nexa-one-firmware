#include "lvgl.h"
#include "nexa_ui/ui_app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern void nexa_sim_hal_init(nexa_hal_t *hal, const char *sd_root, const char *nvs_path,
                              bool sd_enabled, bool audio_enabled);
extern int nexa_write_png_rgb565(const char *path, const uint16_t *rgb565, int width, int height);

static uint16_t g_fb[NEXA_SCREEN_WIDTH * NEXA_SCREEN_HEIGHT];

static uint32_t sim_tick_cb(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL);
}

static void headless_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    int width = lv_display_get_horizontal_resolution(disp);
    const uint16_t *src = (const uint16_t *)px_map;
    for (int32_t y = area->y1; y <= area->y2; y++) {
        for (int32_t x = area->x1; x <= area->x2; x++) {
            g_fb[(size_t)y * width + (size_t)x] = *src++;
        }
    }
    lv_display_flush_ready(disp);
}

static void pump_lvgl(uint32_t ms) {
    uint32_t elapsed = 0;
    while (elapsed < ms) {
        lv_timer_handler();
        usleep(16000);
        elapsed += 16;
    }
}

static lv_obj_t *find_btn_with_label(lv_obj_t *root, const char *txt) {
    uint32_t cnt = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < cnt; i++) {
        lv_obj_t *ch = lv_obj_get_child(root, (int32_t)i);
        if (lv_obj_check_type(ch, &lv_label_class)) {
            if (strcmp(lv_label_get_text(ch), txt) == 0) {
                return lv_obj_get_parent(ch);
            }
        }
        lv_obj_t *sub = find_btn_with_label(ch, txt);
        if (sub) return sub;
    }
    return NULL;
}

/* Exercise the portrait sensor the way the ES3C35P driver reports it. */
static lv_indev_data_t touch;

static void read_pointer(lv_indev_t *indev, lv_indev_data_t *data) {
    (void)indev;
    data->point = touch.point;
    data->state = touch.state;
}

static void pointer(lv_indev_t *mouse, int x, int y, bool down) {
    switch (lv_display_get_rotation(NULL)) {
        case LV_DISPLAY_ROTATION_0:   touch.point = (lv_point_t){x, y}; break;
        case LV_DISPLAY_ROTATION_90:  touch.point = (lv_point_t){y, 479-x}; break;
        case LV_DISPLAY_ROTATION_180: touch.point = (lv_point_t){319-x, 479-y}; break;
        case LV_DISPLAY_ROTATION_270: touch.point = (lv_point_t){319-y, x}; break;
    }
    touch.state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    lv_indev_read(mouse);
    lv_refr_now(NULL);
}

static void tap(lv_indev_t *mouse, int x, int y) {
    pointer(mouse, x, y, true);
    pointer(mouse, x, y, false);
}

static int save_view(const char *dir, const char *name) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.png", dir, name);
    return nexa_write_png_rgb565(path, g_fb, lv_display_get_horizontal_resolution(NULL),
                                 lv_display_get_vertical_resolution(NULL));
}

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Map test failed at %d: %s\n", __LINE__, #expr); return 1; } } while (0)

static int test_map(nexa_hal_t *hal, const char *dir) {
    lv_display_t *disp = lv_display_create(320, 480);
    static uint16_t buf[480 * 20];
    lv_display_set_buffers(disp, buf, NULL, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, headless_flush_cb);
    lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_270);
    lv_indev_t *mouse = lv_indev_create();
    lv_indev_set_type(mouse, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(mouse, read_pointer);
    lv_indev_set_mode(mouse, LV_INDEV_MODE_EVENT);
    nexa_ui_app_t app;
    nexa_ui_init(&app, hal);
    nexa_ui_navigate(&app, NEXA_SCREEN_LAUNCHER);
    lv_refr_now(NULL);
    CHECK(save_view(dir, "launcher") == 0);
    tap(mouse, 300, 180);
    CHECK(app.current_screen == NEXA_SCREEN_MAP);
    CHECK(save_view(dir, "map") == 0);
    tap(mouse, 233, 104);
    CHECK(find_btn_with_label(app.content_area, "Ha Noi   21.025 N   105.841 E"));
    tap(mouse, 390, 25);
    tap(mouse, 335, 25);
    CHECK(save_view(dir, "map_places") == 0);
    tap(mouse, 378, 24);
    CHECK(find_btn_with_label(app.content_area, "Places   2 / 8"));
    tap(mouse, 110, 74);
    CHECK(find_btn_with_label(app.content_area, "Offline 4x"));
    CHECK(save_view(dir, "map_detail") == 0);
    tap(mouse, 449, 160);
    CHECK(find_btn_with_label(app.content_area, "Offline 8x"));
    static uint16_t before[480*320];
    memcpy(before, g_fb, sizeof(before));
    pointer(mouse, 200, 170, true);
    pointer(mouse, 260, 140, true);
    pointer(mouse, 260, 140, false);
    CHECK(memcmp(before, g_fb, sizeof(before)) != 0);
    tap(mouse, 447, 212);
    CHECK(find_btn_with_label(app.content_area, "Offline 4x"));
    tap(mouse, 390, 25);
    CHECK(find_btn_with_label(app.content_area, "Offline 1x"));
    for (int k = 0; k < 5; ++k) {
        tap(mouse, lv_display_get_horizontal_resolution(NULL)-25, 24);
        CHECK(lv_display_get_rotation(NULL) == (lv_display_rotation_t)(k % 4));
        CHECK(lv_display_get_horizontal_resolution(NULL) == (k%2 ? 480 : 320));
        if (k == 0) CHECK(save_view(dir, "map_portrait") == 0);
    }
    tap(mouse, 174, 24);
    tap(mouse, 25, 23);
    CHECK(find_btn_with_label(app.content_area, "Places   1 / 8"));
    tap(mouse, 25, 23);
    CHECK(find_btn_with_label(app.content_area, "Places   8 / 8"));
    tap(mouse, 282, 24);
    tap(mouse, 24, 24);
    CHECK(app.current_screen == NEXA_SCREEN_LAUNCHER);
    CHECK(lv_display_get_rotation(NULL) == LV_DISPLAY_ROTATION_270);
    nexa_ui_navigate(&app, NEXA_SCREEN_SETTINGS);
    lv_refr_now(NULL);
    CHECK(save_view(dir, "settings") == 0);
    tap(mouse, 380, 210);
    CHECK(lv_display_get_rotation(NULL) == LV_DISPLAY_ROTATION_90);
    nexa_settings_t stored;
    nexa_settings_load(hal, &stored);
    CHECK(stored.flip_screen);
    tap(mouse, 32, 18);
    CHECK(app.current_screen == NEXA_SCREEN_LAUNCHER);
    tap(mouse, 300, 180);
    CHECK(app.current_screen == NEXA_SCREEN_MAP);
    tap(mouse, 455, 24);
    CHECK(lv_display_get_rotation(NULL) == LV_DISPLAY_ROTATION_180);
    tap(mouse, 24, 24);
    CHECK(lv_display_get_rotation(NULL) == LV_DISPLAY_ROTATION_90);
    CHECK(app.current_screen == NEXA_SCREEN_LAUNCHER);
    puts("[PASS] Offline map, place picker, zoom, pan, portrait, flip, NVS and raw touch");
    return 0;
}

static void capture_screen(nexa_ui_app_t *app, nexa_screen_id_t scr,
                           const char *dir, const char *filename) {
    nexa_ui_navigate(app, scr);
    pump_lvgl(350);
    lv_refr_now(NULL);

    char out_path[512];
    snprintf(out_path, sizeof(out_path), "%s/%s", dir, filename);
    if (nexa_write_png_rgb565(out_path, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
        printf("[SCREENSHOT] Saved %s\n", out_path);
    } else {
        fprintf(stderr, "[ERROR] Failed to write %s\n", out_path);
    }
}

static int run_headless_screenshots(nexa_hal_t *hal, const char *out_dir) {
    lv_display_t *disp = lv_display_create(NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT);
    static uint16_t draw_buf[NEXA_SCREEN_WIDTH * NEXA_SCREEN_HEIGHT];
    lv_display_set_buffers(disp, draw_buf, NULL, sizeof(draw_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, headless_flush_cb);

    nexa_ui_app_t app;
    nexa_ui_init(&app, hal);

    /* Capture Launcher, Focus (running test interval), Device, Calculator, Files, Recorder, Settings */
    capture_screen(&app, NEXA_SCREEN_LAUNCHER, out_dir, "launcher.png");

    capture_screen(&app, NEXA_SCREEN_MAP, out_dir, "map.png");

    nexa_focus_set_test_mode(&app.focus, true);
    nexa_focus_start_or_resume(&app.focus, hal->monotonic_ms(hal->ctx));
    capture_screen(&app, NEXA_SCREEN_FOCUS, out_dir, "focus.png");

    capture_screen(&app, NEXA_SCREEN_DEVICE, out_dir, "device.png");

    nexa_calc_input_digit(&app.calc, '4');
    nexa_calc_input_digit(&app.calc, '2');
    nexa_calc_input_dot(&app.calc);
    nexa_calc_input_digit(&app.calc, '5');
    nexa_calc_set_op(&app.calc, NEXA_CALC_OP_MUL);
    nexa_calc_input_digit(&app.calc, '2');
    nexa_calc_equals(&app.calc);
    capture_screen(&app, NEXA_SCREEN_CALC, out_dir, "calculator.png");

    capture_screen(&app, NEXA_SCREEN_FILES, out_dir, "files.png");
    {
        lv_obj_t *cbtn = find_btn_with_label(app.content_area, LV_SYMBOL_TRASH " Clean");
        if (cbtn) {
            lv_obj_send_event(cbtn, LV_EVENT_CLICKED, NULL);
            pump_lvgl(200);
            lv_refr_now(NULL);
            char fp[512];
            snprintf(fp, sizeof(fp), "%s/files_confirm.png", out_dir);
            if (nexa_write_png_rgb565(fp, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
                printf("[SCREENSHOT] Saved %s\n", fp);
            }
            lv_obj_t *can = find_btn_with_label(app.content_area, "Cancel");
            if (can) {
                lv_obj_send_event(can, LV_EVENT_CLICKED, NULL);
                pump_lvgl(100);
            }
        }
    }
    capture_screen(&app, NEXA_SCREEN_RECORDER, out_dir, "recorder.png");
    capture_screen(&app, NEXA_SCREEN_SETTINGS, out_dir, "settings.png");

    if (hal->nvs_set_str) {
        (void)hal->nvs_set_str(hal->ctx, "wf_s0", "NEXA_Lab_24G");
        (void)hal->nvs_set_str(hal->ctx, "wf_p0", "nexa123456");
    }
    if (hal->wifi_start_scan) (void)hal->wifi_start_scan(hal->ctx);
    capture_screen(&app, NEXA_SCREEN_WIFI, out_dir, "wifi.png");

    /* Verify + Join modal + keyboard alignment via actual button click */
    {
        lv_obj_t *jbtn = find_btn_with_label(app.content_area, "+ Join");
        if (jbtn) {
            lv_obj_send_event(jbtn, LV_EVENT_CLICKED, NULL);
            pump_lvgl(200);
            lv_refr_now(NULL);
            char jp[512];
            snprintf(jp, sizeof(jp), "%s/wifi_join.png", out_dir);
            if (nexa_write_png_rgb565(jp, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
                printf("[SCREENSHOT] Saved %s\n", jp);
            }
        }
    }

    /* Verify Alpha Bot loading card without progress bar overlap */
    nexa_ui_navigate(&app, NEXA_SCREEN_WIFI);
    pump_lvgl(150);
    nexa_loading_box_t lbox;
    nexa_ui_loading_create(&lbox, app.content_area,
                           nexa_theme_palette(app.settings.theme), 286, 146);
    nexa_ui_loading_set(&lbox, true, "Scanning 2.4 GHz CH 1-13...");
    pump_lvgl(240);
    lv_refr_now(NULL);
    {
        char lp[512];
        snprintf(lp, sizeof(lp), "%s/wifi_loading.png", out_dir);
        if (nexa_write_png_rgb565(lp, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
            printf("[SCREENSHOT] Saved %s\n", lp);
        }
    }

    if (hal->net_sync_ntp) (void)hal->net_sync_ntp(hal->ctx);
    capture_screen(&app, NEXA_SCREEN_CLOCK, out_dir, "clock.png");
    capture_screen(&app, NEXA_SCREEN_MUSIC, out_dir, "music.png");
    if (hal->net_weather_start) (void)hal->net_weather_start(hal->ctx, "10.8231", "106.6297", "Ho Chi Minh");
    capture_screen(&app, NEXA_SCREEN_WEATHER, out_dir, "weather.png");
    capture_screen(&app, NEXA_SCREEN_VOICE, out_dir, "voice.png");
    {
        lv_obj_t *abtn = find_btn_with_label(app.content_area, "Ask Text");
        if (abtn) {
            lv_obj_send_event(abtn, LV_EVENT_CLICKED, NULL);
            pump_lvgl(200);
            lv_refr_now(NULL);
            char vp[512];
            snprintf(vp, sizeof(vp), "%s/voice_ask.png", out_dir);
            if (nexa_write_png_rgb565(vp, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
                printf("[SCREENSHOT] Saved %s\n", vp);
            }
            if (app.back_override_cb) {
                (void)app.back_override_cb(&app);
                pump_lvgl(100);
            }
        }
    }
    capture_screen(&app, NEXA_SCREEN_IOT, out_dir, "iot.png");
    if (hal->uart_open) (void)hal->uart_open(hal->ctx, 115200);
    capture_screen(&app, NEXA_SCREEN_SERIAL, out_dir, "serial.png");
    capture_screen(&app, NEXA_SCREEN_GPIO, out_dir, "gpio.png");
    capture_screen(&app, NEXA_SCREEN_GAMES, out_dir, "games.png");
    capture_screen(&app, NEXA_SCREEN_TORCH, out_dir, "torch.png");
    if (hal->radxa_probe_nonblocking) {
        char msg[64];
        (void)hal->radxa_probe_nonblocking(hal->ctx, 0, msg, sizeof(msg));
    }
    capture_screen(&app, NEXA_SCREEN_LAUNCHER, out_dir, "launcher_orb.png");

    app.radxa_tab = 0;
    capture_screen(&app, NEXA_SCREEN_RADXA, out_dir, "radxa.png");

    if (hal->radxa_ai_ask) (void)hal->radxa_ai_ask(hal->ctx, "Check Radxa health", false);
    app.radxa_tab = 1;
    capture_screen(&app, NEXA_SCREEN_RADXA, out_dir, "radxa_ai.png");

    if (hal->radxa_term_exec) (void)hal->radxa_term_exec(hal->ctx, "ip -br a && df -h /");
    app.radxa_tab = 2;
    capture_screen(&app, NEXA_SCREEN_RADXA, out_dir, "radxa_term.png");
    {
        lv_obj_t *tbtn = find_btn_with_label(app.content_area, "$ Tap here to type command...");
        if (tbtn) {
            lv_obj_send_event(tbtn, LV_EVENT_CLICKED, NULL);
            pump_lvgl(200);
            lv_refr_now(NULL);
            char kp[512];
            snprintf(kp, sizeof(kp), "%s/radxa_term_kb.png", out_dir);
            if (nexa_write_png_rgb565(kp, g_fb, NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT) == 0) {
                printf("[SCREENSHOT] Saved %s\n", kp);
            }
            if (app.back_override_cb) {
                (void)app.back_override_cb(&app);
                pump_lvgl(100);
            }
        }
    }

    if (hal->radxa_tasks_fetch) (void)hal->radxa_tasks_fetch(hal->ctx, "projects");
    if (hal->ble_start_scan) (void)hal->ble_start_scan(hal->ctx);
    capture_screen(&app, NEXA_SCREEN_BT, out_dir, "bt.png");

    app.radxa_net_subtab = 0;
    app.radxa_tab = 3;
    capture_screen(&app, NEXA_SCREEN_RADXA, out_dir, "radxa_net.png");

    app.radxa_net_subtab = 1;
    capture_screen(&app, NEXA_SCREEN_RADXA, out_dir, "radxa_net_bt.png");

    app.radxa_tab = 4;
    capture_screen(&app, NEXA_SCREEN_RADXA, out_dir, "radxa_tasks.png");

    if (hal->radxa_files_list) (void)hal->radxa_files_list(hal->ctx, "/home/radxa");
    app.radxa_tab = 5;
    capture_screen(&app, NEXA_SCREEN_RADXA, out_dir, "radxa_files.png");

    return 0;
}

int main(int argc, char **argv) {
    const char *test_dir = NULL;
    const char *screenshot_dir = NULL;
    const char *sd_root = "simulator/mock_sdcard";
    const char *nvs_path = ".toolchain/sim_nvs.ini";
    bool sd_enabled = true;
    bool audio_enabled = true;
    bool smoke_gui = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--screenshots") == 0 && i + 1 < argc) {
            screenshot_dir = argv[++i];
        } else if (strcmp(argv[i], "--test-map") == 0 && i + 1 < argc) {
            test_dir = argv[++i];
        } else if (strcmp(argv[i], "--sd-root") == 0 && i + 1 < argc) {
            sd_root = argv[++i];
        } else if (strcmp(argv[i], "--nvs") == 0 && i + 1 < argc) {
            nvs_path = argv[++i];
        } else if (strcmp(argv[i], "--no-sd") == 0) {
            sd_enabled = false;
        } else if (strcmp(argv[i], "--no-audio") == 0) {
            audio_enabled = false;
        } else if (strcmp(argv[i], "--smoke-gui") == 0) {
            smoke_gui = true;
        }
    }

    lv_init();
    lv_tick_set_cb(sim_tick_cb);

    nexa_hal_t hal;
    if (test_dir) {
        char test_nvs[] = "/tmp/nexa-map-XXXXXX";
        int fd = mkstemp(test_nvs);
        if (fd < 0) return 1;
        close(fd);
        nexa_sim_hal_init(&hal, sd_root, test_nvs, false, false);
        int result = test_map(&hal, test_dir);
        unlink(test_nvs);
        return result;
    }
    nexa_sim_hal_init(&hal, sd_root, nvs_path, sd_enabled, audio_enabled);

    if (screenshot_dir != NULL) {
        return run_headless_screenshots(&hal, screenshot_dir);
    }

#ifdef NEXA_HEADLESS
    (void)smoke_gui;
    fprintf(stderr, "Headless build requires --screenshots DIR or --test-map DIR\n");
    return 2;
#else
    /* Interactive SDL2 window */
    lv_display_t *disp = lv_sdl_window_create(NEXA_SCREEN_WIDTH, NEXA_SCREEN_HEIGHT);
    lv_sdl_window_set_title(disp, "NEXA ONE Standard v" NEXA_FW_VERSION " (ES3C35P Simulator 480x320)");
    lv_sdl_window_set_zoom(disp, 2);

    lv_indev_t *mouse = lv_sdl_mouse_create();
    (void)mouse;

    nexa_ui_app_t app;
    nexa_ui_init(&app, &hal);

    if (smoke_gui) {
        for (int i = 0; i < 15; i++) {
            lv_timer_handler();
            usleep(16000);
        }
        nexa_ui_navigate(&app, NEXA_SCREEN_LAUNCHER);
        for (int i = 0; i < 15; i++) {
            lv_timer_handler();
            usleep(16000);
        }
        printf("[SMOKE GUI] SDL2 window rendered cleanly\n");
        return 0;
    }

    while (1) {
        uint32_t delay_ms = lv_timer_handler();
        if (delay_ms > 16) delay_ms = 16;
        usleep(delay_ms * 1000U);
    }
    return 0;
#endif
}
