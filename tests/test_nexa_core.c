#include "nexa/ai_actions.h"
#include "nexa/app_types.h"
#include "nexa/calc_engine.h"
#include "nexa/clock_alarm.h"
#include "nexa/companion.h"
#include "nexa/file_browser.h"
#include "nexa/focus_timer.h"
#include "nexa/games_engine.h"
#include "nexa/gps_nmea.h"
#include "nexa/hal.h"
#include "nexa/iot_rules.h"
#include "nexa/osm_tiles.h"
#include "nexa/power_mgr.h"
#include "nexa/power_mgr.h"
#include "nexa/recorder_ctrl.h"
#include "nexa/radxa_proto.h"
#include "nexa/settings_store.h"
#include "nexa/wifi_ctrl.h"
#include "nexa/vietnam_map.h"
#include <stdlib.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* ---------------- Fake HAL for deterministic unit testing ---------------- */
typedef struct {
    char key[24];
    int32_t val;
    bool used;
} fake_kv_t;

typedef struct {
    char key[24];
    char val[96];
    bool used;
} fake_str_kv_t;

typedef struct {
    char path[NEXA_MAX_PATH];
    bool is_dir;
    char content[256];
    size_t content_len;
    bool used;
} fake_file_t;

typedef struct {
    uint64_t now_ms;
    fake_kv_t kv[16];
    fake_str_kv_t str_kv[24];
    bool sd_mounted;
    nexa_err_t sd_mount_err;
    uint32_t sd_free_mb;
    fake_file_t files[16];
    bool audio_ok;
    nexa_err_t record_start_err;
    bool recording;
    char rec_path[NEXA_MAX_PATH];
} fake_hal_ctx_t;

static uint64_t fake_mono(void *ctx) {
    return ((fake_hal_ctx_t *)ctx)->now_ms;
}

static nexa_err_t fake_nvs_get(void *ctx, const char *key, int32_t *out) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    for (size_t i = 0; i < 16; i++) {
        if (f->kv[i].used && strcmp(f->kv[i].key, key) == 0) {
            *out = f->kv[i].val;
            return NEXA_OK;
        }
    }
    return NEXA_ERR_NOT_FOUND;
}

static nexa_err_t fake_nvs_set(void *ctx, const char *key, int32_t val) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    for (size_t i = 0; i < 16; i++) {
        if (f->kv[i].used && strcmp(f->kv[i].key, key) == 0) {
            f->kv[i].val = val;
            return NEXA_OK;
        }
    }
    for (size_t i = 0; i < 16; i++) {
        if (!f->kv[i].used) {
            f->kv[i].used = true;
            snprintf(f->kv[i].key, sizeof(f->kv[i].key), "%s", key);
            f->kv[i].val = val;
            return NEXA_OK;
        }
    }
    return NEXA_ERR_FULL;
}

static nexa_err_t fake_nvs_get_str(void *ctx, const char *key, char *out, size_t max_len) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    for (size_t i = 0; i < 24; i++) {
        if (f->str_kv[i].used && strcmp(f->str_kv[i].key, key) == 0) {
            snprintf(out, max_len, "%s", f->str_kv[i].val);
            return NEXA_OK;
        }
    }
    return NEXA_ERR_NOT_FOUND;
}

static nexa_err_t fake_nvs_set_str(void *ctx, const char *key, const char *val) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    for (size_t i = 0; i < 24; i++) {
        if (f->str_kv[i].used && strcmp(f->str_kv[i].key, key) == 0) {
            snprintf(f->str_kv[i].val, sizeof(f->str_kv[i].val), "%s", val ? val : "");
            return NEXA_OK;
        }
    }
    for (size_t i = 0; i < 24; i++) {
        if (!f->str_kv[i].used) {
            f->str_kv[i].used = true;
            snprintf(f->str_kv[i].key, sizeof(f->str_kv[i].key), "%s", key);
            snprintf(f->str_kv[i].val, sizeof(f->str_kv[i].val), "%s", val ? val : "");
            return NEXA_OK;
        }
    }
    return NEXA_ERR_FULL;
}

static nexa_err_t fake_nvs_commit(void *ctx) {
    (void)ctx;
    return NEXA_OK;
}

static bool fake_sd_mounted(void *ctx) {
    return ((fake_hal_ctx_t *)ctx)->sd_mounted;
}

static nexa_err_t fake_sd_retry(void *ctx) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    if (f->sd_mount_err != NEXA_OK) {
        f->sd_mounted = false;
        return f->sd_mount_err;
    }
    f->sd_mounted = true;
    return NEXA_OK;
}

static nexa_err_t fake_sd_stat(void *ctx, nexa_sd_info_t *out) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    if (!f->sd_mounted) return NEXA_ERR_NO_SD;
    out->mounted = true;
    out->total_mb = 1024;
    out->free_mb = f->sd_free_mb;
    return NEXA_OK;
}

static nexa_err_t fake_sd_list(void *ctx, const char *path,
                               nexa_dir_entry_t *entries, size_t max_entries,
                               size_t *out_count) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    if (!f->sd_mounted) return NEXA_ERR_NO_SD;
    size_t n = 0;
    size_t plen = strlen(path);
    for (size_t i = 0; i < 16 && n < max_entries; i++) {
        if (!f->files[i].used) continue;
        const char *fp = f->files[i].path;
        if (strcmp(path, "/") == 0) {
            if (fp[0] == '/' && strchr(fp + 1, '/') == NULL) {
                snprintf(entries[n].name, sizeof(entries[n].name), "%s", fp + 1);
                entries[n].is_dir = f->files[i].is_dir;
                entries[n].size_bytes = (uint32_t)f->files[i].content_len;
                n++;
            }
        } else if (strncmp(fp, path, plen) == 0 && fp[plen] == '/') {
            const char *rest = fp + plen + 1;
            if (rest[0] != '\0' && strchr(rest, '/') == NULL) {
                snprintf(entries[n].name, sizeof(entries[n].name), "%s", rest);
                entries[n].is_dir = f->files[i].is_dir;
                entries[n].size_bytes = (uint32_t)f->files[i].content_len;
                n++;
            }
        }
    }
    *out_count = n;
    return NEXA_OK;
}

static nexa_err_t fake_sd_read(void *ctx, const char *path, size_t offset,
                               uint8_t *buf, size_t len, size_t *out_read,
                               uint32_t *out_total) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    if (!f->sd_mounted) return NEXA_ERR_NO_SD;
    for (size_t i = 0; i < 16; i++) {
        if (f->files[i].used && !f->files[i].is_dir && strcmp(f->files[i].path, path) == 0) {
            if (out_total) *out_total = (uint32_t)f->files[i].content_len;
            size_t avail = (offset < f->files[i].content_len) ? (f->files[i].content_len - offset) : 0;
            size_t to_copy = avail < len ? avail : len;
            if (to_copy > 0) memcpy(buf, f->files[i].content + offset, to_copy);
            *out_read = to_copy;
            return NEXA_OK;
        }
    }
    return NEXA_ERR_NOT_FOUND;
}

static bool fake_sd_exists(void *ctx, const char *path) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    for (size_t i = 0; i < 16; i++) {
        if (f->files[i].used && strcmp(f->files[i].path, path) == 0) return true;
    }
    return false;
}

static nexa_err_t fake_sd_mkdir(void *ctx, const char *path) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    if (!f->sd_mounted) return NEXA_ERR_NO_SD;
    if (fake_sd_exists(ctx, path)) return NEXA_OK;
    for (size_t i = 0; i < 16; i++) {
        if (!f->files[i].used) {
            f->files[i].used = true;
            f->files[i].is_dir = true;
            snprintf(f->files[i].path, sizeof(f->files[i].path), "%s", path);
            return NEXA_OK;
        }
    }
    return NEXA_ERR_FULL;
}

static nexa_err_t fake_sd_delete(void *ctx, const char *path) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    if (!f->sd_mounted) return NEXA_ERR_NO_SD;
    size_t plen = strlen(path);
    bool removed = false;
    for (size_t i = 0; i < 16; i++) {
        if (!f->files[i].used) continue;
        if (strcmp(f->files[i].path, path) == 0 ||
            (strncmp(f->files[i].path, path, plen) == 0 && f->files[i].path[plen] == '/')) {
            f->files[i].used = false;
            removed = true;
        }
    }
    return removed ? NEXA_OK : NEXA_ERR_NOT_FOUND;
}

static nexa_err_t fake_sd_clean_all(void *ctx, uint32_t *out_deleted_count) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    if (out_deleted_count) *out_deleted_count = 0;
    if (!f->sd_mounted) return NEXA_ERR_NO_SD;
    uint32_t cnt = 0;
    for (size_t i = 0; i < 16; i++) {
        if (f->files[i].used) {
            f->files[i].used = false;
            cnt++;
        }
    }
    if (out_deleted_count) *out_deleted_count = cnt;
    return NEXA_OK;
}

static bool fake_audio_avail(void *ctx, char *reason, size_t len) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    if (!f->audio_ok) {
        if (reason) snprintf(reason, len, "ES8311 codec not detected");
        return false;
    }
    return true;
}

static nexa_err_t fake_rec_start(void *ctx, const char *path) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    if (f->record_start_err != NEXA_OK) return f->record_start_err;
    f->recording = true;
    snprintf(f->rec_path, sizeof(f->rec_path), "%s", path);
    return NEXA_OK;
}

static nexa_err_t fake_rec_stop(void *ctx, uint32_t *out_bytes) {
    fake_hal_ctx_t *f = (fake_hal_ctx_t *)ctx;
    f->recording = false;
    if (out_bytes) *out_bytes = 32044;
    return NEXA_OK;
}

static void init_fake_hal(fake_hal_ctx_t *fctx, nexa_hal_t *hal) {
    memset(fctx, 0, sizeof(*fctx));
    memset(hal, 0, sizeof(*hal));
    fctx->now_ms = 1000;
    fctx->sd_mounted = true;
    fctx->sd_free_mb = 512;
    fctx->audio_ok = true;

    hal->ctx = fctx;
    hal->monotonic_ms = fake_mono;
    hal->nvs_get_i32 = fake_nvs_get;
    hal->nvs_set_i32 = fake_nvs_set;
    hal->nvs_get_str = fake_nvs_get_str;
    hal->nvs_set_str = fake_nvs_set_str;
    hal->nvs_commit = fake_nvs_commit;
    hal->sd_is_mounted = fake_sd_mounted;
    hal->sd_retry_mount = fake_sd_retry;
    hal->sd_stat_info = fake_sd_stat;
    hal->sd_list_dir = fake_sd_list;
    hal->sd_read_file_chunk = fake_sd_read;
    hal->sd_file_exists = fake_sd_exists;
    hal->sd_mkdir = fake_sd_mkdir;
    hal->sd_delete = fake_sd_delete;
    hal->sd_clean_all = fake_sd_clean_all;
    hal->audio_is_available = fake_audio_avail;
    hal->audio_start_record = fake_rec_start;
    hal->audio_stop_record = fake_rec_stop;
    nexa_backend_init_disconnected(&hal->backend);
}

/* ---------------- Unit Tests ---------------- */
static void test_calculator(void) {
    nexa_calc_t c;
    nexa_calc_init(&c);
    assert(strcmp(c.display, "0") == 0);

    /* 12.5 + 3.25 = 15.75 */
    nexa_calc_input_digit(&c, '1');
    nexa_calc_input_digit(&c, '2');
    nexa_calc_input_dot(&c);
    nexa_calc_input_digit(&c, '5');
    nexa_calc_set_op(&c, NEXA_CALC_OP_ADD);
    nexa_calc_input_digit(&c, '3');
    nexa_calc_input_dot(&c);
    nexa_calc_input_digit(&c, '2');
    nexa_calc_input_digit(&c, '5');
    nexa_calc_equals(&c);
    assert(!c.error);
    assert(strcmp(c.display, "15.75") == 0);

    /* Backspace & sign toggle */
    nexa_calc_clear(&c);
    nexa_calc_input_digit(&c, '4');
    nexa_calc_input_digit(&c, '2');
    nexa_calc_backspace(&c);
    assert(strcmp(c.display, "4") == 0);
    nexa_calc_toggle_sign(&c);
    assert(strcmp(c.display, "-4") == 0);

    /* Division by zero -> explicit error & recovery */
    nexa_calc_set_op(&c, NEXA_CALC_OP_DIV);
    nexa_calc_input_digit(&c, '0');
    nexa_calc_equals(&c);
    assert(c.error);
    assert(strcmp(c.display, "ERR: DIV/0") == 0);

    /* Next digit clears error cleanly */
    nexa_calc_input_digit(&c, '9');
    assert(!c.error);
    assert(strcmp(c.display, "9") == 0);
    printf("[PASS] test_calculator\n");
}

static void test_focus_timer_and_nav_persistence(void) {
    nexa_focus_timer_t t;
    nexa_focus_init(&t);
    assert(t.work_duration_sec == 25 * 60);
    assert(t.break_duration_sec == 5 * 60);
    assert(t.state == NEXA_TIMER_IDLE);

    /* Use test interval (10s work / 5s break) with fake monotonic clock */
    nexa_focus_set_test_mode(&t, true);
    assert(nexa_focus_remaining_sec(&t) == 10);

    uint64_t clock_ms = 5000;
    nexa_focus_start_or_resume(&t, clock_ms);
    assert(t.state == NEXA_TIMER_RUNNING);

    /* Simulate navigating to Calculator / Files / Settings while ticking */
    nexa_screen_id_t active_screen = NEXA_SCREEN_CALC;
    clock_ms += 4000;
    assert(nexa_focus_tick(&t, clock_ms) == false);
    assert(nexa_focus_remaining_sec(&t) == 6);
    assert(active_screen == NEXA_SCREEN_CALC);

    /* Pause for 10 seconds -> remaining must stay 6 */
    nexa_focus_pause(&t, clock_ms);
    assert(t.state == NEXA_TIMER_PAUSED);
    clock_ms += 10000;
    assert(nexa_focus_tick(&t, clock_ms) == false);
    assert(nexa_focus_remaining_sec(&t) == 6);

    /* Resume and finish */
    nexa_focus_start_or_resume(&t, clock_ms);
    clock_ms += 6000;
    assert(nexa_focus_tick(&t, clock_ms) == true);
    assert(t.state == NEXA_TIMER_COMPLETED);
    assert(t.completed_sessions == 1);
    assert(nexa_focus_consume_completed(&t) == true);
    assert(nexa_focus_consume_completed(&t) == false);

    /* Switch to break and reset */
    nexa_focus_set_phase(&t, NEXA_FOCUS_BREAK);
    assert(nexa_focus_remaining_sec(&t) == 5);
    nexa_focus_reset(&t);
    assert(t.state == NEXA_TIMER_IDLE);
    printf("[PASS] test_focus_timer_and_nav_persistence\n");
}

static void test_settings_and_wake_guard(void) {
    fake_hal_ctx_t fctx;
    nexa_hal_t hal;
    init_fake_hal(&fctx, &hal);

    nexa_settings_t s;
    nexa_settings_load(&hal, &s);
    assert(s.theme == NEXA_THEME_SLATE_CYAN);
    assert(s.screen_timeout_sec == 60);
    assert(s.brightness_pct == 85);
    assert(!s.flip_screen);
    s.flip_screen = true;

    s.theme = NEXA_THEME_TACTICAL_AMBER;
    s.screen_timeout_sec = 30;
    s.brightness_pct = 50;
    s.volume_pct = 40;
    s.audio_muted = true;
    s.avatar_style = NEXA_AVATAR_ORB;
    assert(nexa_settings_save(&hal, &s) == NEXA_OK);

    nexa_settings_t reloaded;
    nexa_settings_load(&hal, &reloaded);
    assert(reloaded.theme == NEXA_THEME_TACTICAL_AMBER);
    assert(reloaded.screen_timeout_sec == 30);
    assert(reloaded.brightness_pct == 50);
    assert(reloaded.volume_pct == 40);
    assert(reloaded.audio_muted == true);
    assert(reloaded.flip_screen);
    assert(reloaded.avatar_style == NEXA_AVATAR_ORB);

    /* Out-of-range NVS values must sanitize safely */
    fake_nvs_set(&fctx, "bright_pct", 5);
    fake_nvs_set(&fctx, "timeout_s", 999);
    fake_nvs_set(&fctx, "avatar", 99);
    fake_nvs_set(&fctx, "flip_screen", -1);
    nexa_settings_load(&hal, &reloaded);
    assert(reloaded.brightness_pct == 20);
    assert(!reloaded.flip_screen);
    assert(reloaded.screen_timeout_sec == 60);
    assert(reloaded.avatar_style == NEXA_AVATAR_AUTO);

    /* Touch wake guard: sleep after timeout, wake on touch WITHOUT clicking button */
    nexa_wake_guard_t guard;
    nexa_wake_guard_init(&guard, 1000);
    bool changed = false, pass = false;

    nexa_wake_guard_process(&guard, 31500, 30, false, &changed, &pass);
    assert(changed == true && guard.asleep == true && pass == false);

    /* Finger presses while asleep -> wakes screen, swallows press */
    nexa_wake_guard_process(&guard, 32000, 30, true, &changed, &pass);
    assert(changed == true && guard.asleep == false && pass == false);

    /* Finger still held -> still swallowed */
    nexa_wake_guard_process(&guard, 32050, 30, true, &changed, &pass);
    assert(changed == false && pass == false);

    /* Finger released -> clears swallow; next press goes to UI */
    nexa_wake_guard_process(&guard, 32100, 30, false, &changed, &pass);
    assert(pass == false);
    nexa_wake_guard_process(&guard, 32200, 30, true, &changed, &pass);
    assert(pass == true);
    printf("[PASS] test_settings_and_wake_guard\n");
}

static void test_file_browser_and_sd_errors(void) {
    fake_hal_ctx_t fctx;
    nexa_hal_t hal;
    init_fake_hal(&fctx, &hal);

    fctx.files[0] = (fake_file_t){"/notes", true, "", 0, true};
    fctx.files[1] = (fake_file_t){"/readme.txt", false, "Hello NEXA", 10, true};
    fctx.files[2] = (fake_file_t){"/notes/pinout.txt", false, "ST77922 QSPI", 12, true};

    nexa_file_browser_t fb;
    nexa_fb_init(&fb);

    /* Missing SD card */
    fctx.sd_mounted = false;
    assert(nexa_fb_refresh(&fb, &hal) == NEXA_ERR_NO_SD);

    /* Mount failure */
    fctx.sd_mount_err = NEXA_ERR_IO;
    assert(hal.sd_retry_mount(hal.ctx) == NEXA_ERR_IO);
    assert(!hal.sd_is_mounted(hal.ctx));

    /* Successful mount + dirs-first sorting */
    fctx.sd_mount_err = NEXA_OK;
    assert(hal.sd_retry_mount(hal.ctx) == NEXA_OK);
    assert(nexa_fb_refresh(&fb, &hal) == NEXA_OK);
    assert(fb.entry_count == 2);
    assert(fb.entries[0].is_dir && strcmp(fb.entries[0].name, "notes") == 0);
    assert(!fb.entries[1].is_dir && strcmp(fb.entries[1].name, "readme.txt") == 0);

    /* Enter dir, preview file, go parent */
    assert(nexa_fb_enter_dir(&fb, &hal, "notes") == NEXA_OK);
    assert(strcmp(fb.cwd, "/notes") == 0);
    assert(nexa_fb_open_preview(&fb, &hal, "pinout.txt") == NEXA_OK);
    assert(fb.preview_open && strcmp(fb.preview_text, "ST77922 QSPI") == 0);
    assert(nexa_fb_go_parent(&fb, &hal) == NEXA_OK);
    assert(strcmp(fb.cwd, "/") == 0);

    /* Invalid/unsafe delete names */
    assert(nexa_fb_delete_entry(&fb, &hal, "") == NEXA_ERR_INVALID_ARG);
    assert(nexa_fb_delete_entry(&fb, &hal, ".") == NEXA_ERR_INVALID_ARG);
    assert(nexa_fb_delete_entry(&fb, &hal, "..") == NEXA_ERR_INVALID_ARG);
    assert(nexa_fb_delete_entry(&fb, &hal, "a/b") == NEXA_ERR_INVALID_ARG);

    /* Delete file while preview is open -> closes preview and refreshes */
    assert(nexa_fb_open_preview(&fb, &hal, "readme.txt") == NEXA_OK);
    assert(fb.preview_open);
    assert(nexa_fb_delete_entry(&fb, &hal, "readme.txt") == NEXA_OK);
    assert(!fb.preview_open);
    assert(fb.entry_count == 1 && strcmp(fb.entries[0].name, "notes") == 0);

    /* Add another file inside /notes, delete non-empty folder recursively */
    assert(hal.sd_mkdir(hal.ctx, "/extra") == NEXA_OK);
    assert(nexa_fb_refresh(&fb, &hal) == NEXA_OK);
    assert(fb.entry_count == 2);
    assert(nexa_fb_delete_entry(&fb, &hal, "notes") == NEXA_OK);
    assert(fb.entry_count == 1 && strcmp(fb.entries[0].name, "extra") == 0);
    assert(!hal.sd_file_exists(hal.ctx, "/notes/pinout.txt"));

    /* Enter dir, then Clean SD -> resets cwd to / and empties card */
    assert(nexa_fb_enter_dir(&fb, &hal, "extra") == NEXA_OK);
    assert(strcmp(fb.cwd, "/extra") == 0);
    uint32_t cleaned = 0;
    assert(nexa_fb_clean_sd(&fb, &hal, &cleaned) == NEXA_OK);
    assert(cleaned == 1);
    assert(strcmp(fb.cwd, "/") == 0);
    assert(fb.entry_count == 0);

    /* Card removal mid-browse */
    fctx.sd_mounted = false;
    assert(nexa_fb_open_preview(&fb, &hal, "readme.txt") == NEXA_ERR_NO_SD);
    assert(nexa_fb_delete_entry(&fb, &hal, "extra") == NEXA_ERR_NO_SD);
    assert(nexa_fb_clean_sd(&fb, &hal, &cleaned) == NEXA_ERR_NO_SD);
    printf("[PASS] test_file_browser_and_sd_errors\n");
}

static void test_recorder_and_backend_stub(void) {
    fake_hal_ctx_t fctx;
    nexa_hal_t hal;
    init_fake_hal(&fctx, &hal);

    /* WAV header encode/decode check */
    uint8_t hdr[NEXA_WAV_HEADER_SIZE];
    nexa_wav_encode_header(hdr, 16000, 1, 16, 32000);
    nexa_wav_info_t info;
    assert(nexa_wav_parse_header(hdr, &info));
    assert(info.sample_rate_hz == 16000);
    assert(info.channels == 1);
    assert(info.bits_per_sample == 16);
    assert(info.data_bytes == 32000);

    /* Unique filename generation when REC_0001.WAV exists */
    fctx.files[0] = (fake_file_t){"/recordings", true, "", 0, true};
    fctx.files[1] = (fake_file_t){"/recordings/REC_0001.WAV", false, "RIFF", 4, true};
    char path[NEXA_MAX_PATH] = {0};
    char err[64] = {0};
    assert(nexa_rec_start(&hal, path, sizeof(path), err, sizeof(err)) == NEXA_OK);
    assert(strcmp(path, "/recordings/REC_0002.WAV") == 0);
    uint32_t bytes = 0;
    assert(nexa_rec_stop(&hal, &bytes) == NEXA_OK);
    assert(bytes == 32044);

    /* Audio unavailable -> explicit error, never fakes recording */
    fctx.audio_ok = false;
    err[0] = '\0';
    assert(nexa_rec_start(&hal, path, sizeof(path), err, sizeof(err)) == NEXA_ERR_UNAVAILABLE);
    assert(strstr(err, "ES8311") != NULL);

    /* Failed write (storage full) */
    fctx.audio_ok = true;
    fctx.record_start_err = NEXA_ERR_FULL;
    assert(nexa_rec_start(&hal, path, sizeof(path), err, sizeof(err)) == NEXA_ERR_FULL);

    /* Missing SD */
    fctx.record_start_err = NEXA_OK;
    fctx.sd_mounted = false;
    assert(nexa_rec_start(&hal, path, sizeof(path), err, sizeof(err)) == NEXA_ERR_NO_SD);

    /* Disconnected Full Mode backend interface */
    assert(hal.backend.get_state(hal.ctx) == NEXA_BACKEND_DISCONNECTED);
    assert(strcmp(hal.backend.get_status_label(hal.ctx), "Full Mode - Disconnected") == 0);
    hal.backend.poll_nonblocking(hal.ctx);
    printf("[PASS] test_recorder_and_backend_stub\n");
}

static void test_wifi_ctrl(void) {
    char err[64] = {0};
    assert(!nexa_wifi_validate_ap_config("", "nexa1234", err, sizeof(err)));
    assert(!nexa_wifi_validate_ap_config("NEXA-ONE", "1234567", err, sizeof(err)));
    assert(nexa_wifi_validate_ap_config("NEXA-ONE", "", err, sizeof(err)));
    assert(nexa_wifi_validate_ap_config("NEXA-ONE-1234", "nexa1234", err, sizeof(err)));

    assert(nexa_wifi_rssi_bars(-45) == 4);
    assert(nexa_wifi_rssi_bars(-62) == 3);
    assert(nexa_wifi_rssi_bars(-74) == 2);
    assert(nexa_wifi_rssi_bars(-85) == 1);
    assert(nexa_wifi_rssi_bars(-95) == 0);

    nexa_wifi_ap_record_t aps[6] = {
        { "", {0xAA, 0xBB, 0xCC, 0x00, 0x00, 0x01}, -40, 1, false, false, "" },
        { "CafeNet", {0x11, 0, 0, 0, 0, 1}, -72, 6, true, false, "WPA2" },
        { "Home5G_24", {0x11, 0, 0, 0, 0, 2}, -51, 1, true, false, "WPA2" },
        { "CafeNet", {0x11, 0, 0, 0, 0, 3}, -58, 11, true, false, "WPA2" },
        { "Guest", {0x11, 0, 0, 0, 0, 4}, -80, 6, false, false, "OPEN" },
        { "", {0xAA, 0xBB, 0xCC, 0x00, 0x00, 0x01}, -45, 1, false, false, "" }
    };
    size_t n = nexa_wifi_sort_and_dedup(aps, 6);
    assert(n == 4);
    assert(strcmp(aps[0].ssid, "Home5G_24") == 0 && aps[0].rssi == -51);
    assert(strcmp(aps[1].ssid, "CafeNet") == 0 && aps[1].rssi == -58);
    assert(strcmp(aps[2].ssid, "Guest") == 0 && aps[2].rssi == -80);
    assert(aps[3].hidden && strcmp(aps[3].ssid, "<Hidden CH1>") == 0);

    nexa_wifi_channel_stats_t chs;
    nexa_wifi_analyze_channels(aps, n, &chs);
    assert(chs.count[1] == 2);
    assert(chs.count[6] == 1);
    assert(chs.count[11] == 1);
    assert(chs.best_channel == 6 || chs.best_channel == 11);

    /* Saved Wi-Fi LRU + NVS persistence */
    fake_hal_ctx_t fctx;
    nexa_hal_t hal;
    init_fake_hal(&fctx, &hal);
    nexa_wifi_saved_list_t saved;
    nexa_wifi_saved_load(&hal, &saved);
    assert(saved.count == 0);

    nexa_wifi_saved_upsert(&hal, &saved, "Net1", "pass1");
    nexa_wifi_saved_upsert(&hal, &saved, "Net2", "pass2");
    nexa_wifi_saved_upsert(&hal, &saved, "Net3", "pass3");
    nexa_wifi_saved_upsert(&hal, &saved, "Net4", "pass4");
    assert(saved.count == 4);
    assert(strcmp(saved.entries[0].ssid, "Net4") == 0);

    /* Update existing Net1 -> moves to slot 0, evicts nothing */
    nexa_wifi_saved_upsert(&hal, &saved, "Net1", "newpass1");
    assert(saved.count == 4);
    assert(strcmp(saved.entries[0].ssid, "Net1") == 0);
    assert(strcmp(saved.entries[0].pass, "newpass1") == 0);

    /* Adding 5th distinct network evicts oldest (Net2) */
    nexa_wifi_saved_upsert(&hal, &saved, "Net5", "pass5");
    assert(saved.count == 4);
    char pw[65] = {0};
    assert(!nexa_wifi_saved_find(&saved, "Net2", pw, sizeof(pw)));
    assert(nexa_wifi_saved_find(&saved, "Net1", pw, sizeof(pw)) && strcmp(pw, "newpass1") == 0);

    /* Reload from NVS and remove Net5 */
    nexa_wifi_saved_list_t reloaded;
    nexa_wifi_saved_load(&hal, &reloaded);
    assert(reloaded.count == 4);
    assert(nexa_wifi_saved_find(&reloaded, "Net5", pw, sizeof(pw)) && strcmp(pw, "pass5") == 0);
    nexa_wifi_saved_remove(&hal, &reloaded, "Net5");
    assert(reloaded.count == 3);
    nexa_wifi_saved_load(&hal, &saved);
    assert(saved.count == 3);
    assert(!nexa_wifi_saved_find(&saved, "Net5", pw, sizeof(pw)));
    printf("[PASS] test_wifi_ctrl\n");
}

static void test_radxa_proto_and_op_mode(void) {
    char req[160] = {0};
    size_t rlen = nexa_radxa_build_status_req(7, req, sizeof(req));
    assert(rlen > 0);
    assert(strstr(req, "\"version\":1") != NULL);
    assert(strstr(req, "\"id\":\"007\"") != NULL);
    assert(strstr(req, "\"method\":\"system.status\"") != NULL);

    char sum[64] = {0};
    assert(nexa_radxa_parse_hello_or_status(
        "{\"version\":1,\"id\":\"007\",\"type\":\"response\",\"result\":{\"cpu_usage\":12.3}}",
        sum, sizeof(sum)));
    assert(strstr(sum, "system.status") != NULL);
    assert(!nexa_radxa_parse_hello_or_status("{\"bad\":true}", sum, sizeof(sum)));

    /* Full NEXA wire protocol v1 builders, parser, error reset, and 3.5s timeout */
    char hello_req[180] = {0};
    assert(nexa_radxa_build_hello_req(1, hello_req, sizeof(hello_req)) > 0);
    assert(strstr(hello_req, "\"method\":\"hello\"") != NULL);
    assert(strstr(hello_req, "\"device\":\"nexa-ui\"") != NULL);

    char pwr_req[180] = {0};
    assert(nexa_radxa_build_power_req(9, "restart", pwr_req, sizeof(pwr_req)) > 0);
    assert(strstr(pwr_req, "\"method\":\"system.power.request\"") != NULL);
    assert(strstr(pwr_req, "\"action\":\"restart\"") != NULL);

    nexa_radxa_telemetry_t rt = {0};
    assert(nexa_radxa_parse_response(
        "{\"version\":1,\"type\":\"response\",\"id\":\"1\",\"result\":{\"device\":\"nexa-linux\",\"selected\":1,\"methods\":[\"system.status\"]}}",
        1000, &rt));
    assert(rt.link_ready && !rt.connected);

    assert(nexa_radxa_parse_response(
        "{\"version\":1,\"type\":\"response\",\"id\":\"2\",\"result\":{\"cpu\":24.5,\"ram\":38.2,\"temp\":52.5,\"disk\":49,\"network\":\"wlan0\"}}",
        2000, &rt));
    assert(rt.connected && rt.link_ready && rt.has_temp);
    assert(rt.cpu_pct > 24.4f && rt.cpu_pct < 24.6f);
    assert(rt.ram_pct > 38.1f && rt.ram_pct < 38.3f);
    assert(rt.temp_c > 52.4f && rt.temp_c < 52.6f);
    assert(rt.disk_pct > 48.9f && rt.disk_pct < 49.1f);
    assert(strcmp(rt.network, "wlan0") == 0);
    assert(rt.rx_packets == 1);

    /* Null SoC temp clears has_temp gracefully */
    assert(nexa_radxa_parse_response(
        "{\"version\":1,\"type\":\"event\",\"event\":\"system.status\",\"data\":{\"cpu\":12,\"ram\":25,\"temp\":null,\"disk\":50,\"network\":\"end0\"}}",
        2500, &rt));
    assert(rt.connected && !rt.has_temp && strcmp(rt.network, "end0") == 0);

    /* hello_required clears link_ready */
    assert(nexa_radxa_parse_response(
        "{\"version\":1,\"type\":\"response\",\"id\":\"3\",\"error\":\"hello_required\"}",
        2600, &rt));
    assert(!rt.link_ready && !rt.connected);

    /* Restore link then test 3500ms timeout clearing stale data */
    assert(nexa_radxa_parse_response(
        "{\"version\":1,\"type\":\"response\",\"id\":\"4\",\"result\":{\"cpu\":30,\"ram\":40,\"temp\":55,\"disk\":51,\"network\":\"wlan0\"}}",
        3000, &rt));
    nexa_radxa_check_timeout(&rt, 6400, 3500);
    assert(rt.connected);
    nexa_radxa_check_timeout(&rt, 6600, 3500);
    assert(!rt.connected && !rt.link_ready && !rt.has_temp);
    assert(rt.cpu_pct == 0.0f && rt.network[0] == '\0');

    fake_hal_ctx_t fctx;
    nexa_hal_t hal;
    init_fake_hal(&fctx, &hal);
    nexa_settings_t s;
    nexa_settings_load(&hal, &s);
    assert(s.op_mode == NEXA_MODE_STANDALONE);
    s.op_mode = NEXA_MODE_FULL_RADXA;
    s.radxa_transport = 1;
    assert(nexa_settings_save(&hal, &s) == NEXA_OK);
    nexa_settings_t s2;
    nexa_settings_load(&hal, &s2);
    assert(s2.op_mode == NEXA_MODE_FULL_RADXA && s2.radxa_transport == 1);

    /* Full Mode JSON escape, multiline, bool, and Full Mode message roundtrip */
    char esc[128] = {0};
    nexa_json_escape("echo \"hi\"\npwd", esc, sizeof(esc));
    assert(strcmp(esc, "echo \\\"hi\\\"\\npwd") == 0);

    char ml[64] = {0};
    assert(nexa_json_find_string_ml("{\"term_out\":\"line1\\nline2\"}", "term_out", ml, sizeof(ml)));
    assert(strcmp(ml, "line1\nline2") == 0);

    bool bv = false;
    assert(nexa_json_find_bool("{\"ai_busy\":true}", "ai_busy", &bv) && bv == true);

    char ai_req[256] = {0};
    assert(nexa_radxa_build_ai_req(10, "check\n\"temp\"", true, ai_req, sizeof(ai_req)) > 0);
    assert(strstr(ai_req, "\"method\":\"ai.ask\"") != NULL);
    assert(strstr(ai_req, "\"new\":true") != NULL);

    char term_req[256] = {0};
    assert(nexa_radxa_build_term_req(11, "ls -la", term_req, sizeof(term_req)) > 0);
    assert(strstr(term_req, "\"method\":\"term.exec\"") != NULL);

    char ti_req[256] = {0};
    assert(nexa_radxa_build_term_input_req(14, "cd \t", ti_req, sizeof(ti_req)) > 0);
    assert(strstr(ti_req, "\"method\":\"term.input\"") != NULL);
    assert(strstr(ti_req, "\\t") != NULL);

    char tc_req[128] = {0};
    assert(nexa_radxa_build_term_clear_req(15, tc_req, sizeof(tc_req)) > 0);
    assert(strstr(tc_req, "\"method\":\"term.clear\"") != NULL);

    char fl_req[256] = {0};
    assert(nexa_radxa_build_files_list_req(12, "/home/radxa", fl_req, sizeof(fl_req)) > 0);
    assert(strstr(fl_req, "\"method\":\"files.list\"") != NULL);

    nexa_radxa_telemetry_t ft = {0};
    nexa_radxa_full_t full = {0};
    assert(nexa_radxa_parse_message(
        "{\"version\":1,\"type\":\"response\",\"id\":\"1\",\"result\":{\"selected\":1,\"methods\":[\"ai.ask\",\"term.exec\"]}}",
        7000, &ft, &full));
    assert(ft.link_ready && ft.full_caps);

    assert(nexa_radxa_parse_message(
        "{\"version\":1,\"type\":\"response\",\"id\":\"2\",\"result\":{\"cpu\":10,\"ram\":20,\"temp\":50,\"disk\":30,\"network\":\"wlan0\",\"ip\":\"192.168.1.215\",\"uptime_s\":7420,\"ai_busy\":false}}",
        7100, &ft, &full));
    assert(ft.connected && strcmp(ft.ip_addr, "192.168.1.215") == 0 && ft.uptime_s == 7420U);

    assert(nexa_radxa_parse_message(
        "{\"version\":1,\"type\":\"event\",\"event\":\"ai.reply\",\"data\":{\"prompt\":\"hi\",\"ai_text\":\"Line A\\nLine B\",\"ai_err\":\"\",\"ok\":true}}",
        7200, &ft, &full));
    assert(full.ai_ready && full.ai_seq == 1 && strcmp(full.ai_reply, "Line A\nLine B") == 0);

    assert(nexa_radxa_parse_message(
        "{\"version\":1,\"type\":\"event\",\"event\":\"term.out\",\"data\":{\"cmd\":\"pwd\",\"cwd\":\"/home/radxa\",\"rc\":0,\"term_out\":\"/home/radxa\"}}",
        7300, &ft, &full));
    assert(full.term_seq == 1 && full.term_rc == 0 && strcmp(full.term_cwd, "/home/radxa") == 0);

    assert(nexa_radxa_parse_message(
        "{\"version\":1,\"type\":\"response\",\"id\":\"3\",\"result\":{\"path\":\"/home/radxa\",\"parent\":\"/home\",\"entries\":\"D|projects|0\\nF|a.txt|10\"}}",
        7400, &ft, &full));
    assert(full.files_seq == 1 && strstr(full.files_entries, "D|projects|0") != NULL);

    assert(nexa_radxa_parse_message(
        "{\"version\":1,\"type\":\"response\",\"id\":\"4\",\"result\":{\"path\":\"/home/radxa/a.txt\",\"file_text\":\"hello\\nworld\"}}",
        7500, &ft, &full));
    assert(full.preview_seq == 1 && strcmp(full.preview_text, "hello\nworld") == 0);

    printf("[PASS] test_radxa_proto_and_op_mode\n");
}

static void test_clock_alarm_and_stopwatch(void) {
    nexa_clock_t clk;
    uint64_t now_ms = 10000;
    nexa_clock_init(&clk, now_ms);
    assert(clk.tz_offset_hr == 7);

    /* 2024-01-01 00:00:00 UTC -> 07:00:00 ICT (UTC+7) */
    nexa_clock_set_epoch(&clk, 1704067200LL, now_ms, true);
    uint8_t h = 0, m = 0, s = 0;
    nexa_clock_get_hm_s(&clk, now_ms + 3000ULL, &h, &m, &s);
    assert(h == 7 && m == 0 && s == 3);

    /* Alarm trigger & snooze */
    clk.alarm_enabled = true;
    clk.alarm_hour = 7;
    clk.alarm_min = 0;
    assert(nexa_clock_check_alarm(&clk, now_ms + 1000ULL) == true);
    assert(clk.alarm_ringing);
    nexa_clock_stop_alarm(&clk);
    assert(nexa_clock_check_alarm(&clk, now_ms + 2000ULL) == false);
    nexa_clock_snooze_alarm(&clk, now_ms + 2000ULL, 5);
    assert(clk.alarm_hour == 7 && clk.alarm_min == 5);

    /* Manual offset + Stopwatch */
    nexa_clock_adjust_manual(&clk, 65, now_ms + 3000ULL);
    nexa_clock_get_hm_s(&clk, now_ms + 3000ULL, &h, &m, &s);
    assert(h == 7 && m == 1 && s == 8);

    nexa_sw_toggle(&clk, now_ms);
    nexa_sw_lap(&clk, now_ms + 1250ULL);
    assert(clk.sw_lap_count == 1 && clk.sw_laps[0] == 1250U);
    nexa_sw_toggle(&clk, now_ms + 2500ULL);
    assert(nexa_sw_elapsed_ms(&clk, now_ms + 9000ULL) == 2500U);
    nexa_sw_reset(&clk, now_ms + 9000ULL);
    assert(nexa_sw_elapsed_ms(&clk, now_ms + 9000ULL) == 0U);
    printf("[PASS] test_clock_alarm_and_stopwatch\n");
}

static void test_games_snake_and_2048(void) {
    nexa_snake_t sk;
    nexa_snake_init(&sk, 12345U, 0);
    assert(sk.len == 3 && !sk.game_over);
    nexa_snake_set_dir(&sk, NEXA_DIR_LEFT);
    assert(sk.pending_dir == NEXA_DIR_RIGHT);
    sk.food_x = (uint8_t)(sk.x[0] + 1);
    sk.food_y = sk.y[0];
    assert(nexa_snake_step(&sk) == true);
    assert(sk.len == 4 && sk.score == 10 && sk.best_score == 10);

    nexa_2048_t g;
    nexa_2048_init(&g, 42U, 0);
    memset(g.grid, 0, sizeof(g.grid));
    g.grid[0][0] = 4;
    g.grid[0][1] = 4;
    g.grid[0][2] = 2;
    assert(nexa_2048_move(&g, NEXA_DIR_LEFT) == true);
    assert(g.grid[0][0] == 8 && g.grid[0][1] == 2);
    assert(g.score == 8 && g.best_score == 8);
    printf("[PASS] test_games_snake_and_2048\n");
}

static void test_iot_rules_and_json_parser(void) {
    const char *om_json = "{\"current\":{\"temperature_2m\":31.4,\"relative_humidity_2m\":68,\"wind_speed_10m\":12.5,\"weather_code\":2}}";
    double temp = 0.0, hum = 0.0, code = -1.0;
    assert(nexa_json_find_number(om_json, "temperature_2m", &temp));
    assert(temp > 31.3 && temp < 31.5);
    assert(nexa_json_find_number(om_json, "relative_humidity_2m", &hum) && (int)hum == 68);
    assert(nexa_json_find_number(om_json, "weather_code", &code) && (int)code == 2);
    assert(strcmp(nexa_weather_code_desc((int)code), "Partly Cloudy") == 0);

    const char *om_units_json =
        "{\"latitude\":10.875,\"current_units\":{\"time\":\"iso8601\",\"interval\":\"seconds\","
        "\"temperature_2m\":\"C\",\"relative_humidity_2m\":\"%\",\"wind_speed_10m\":\"km/h\","
        "\"weather_code\":\"wmo code\"},\"current\":{\"time\":\"2026-12-16T11:45\","
        "\"interval\":900,\"temperature_2m\":31.2,\"relative_humidity_2m\":64,"
        "\"wind_speed_10m\":11.4,\"weather_code\":2}}";
    double t2 = 0.0, h2 = 0.0, w2 = 0.0, c2 = -1.0;
    assert(nexa_json_find_number(om_units_json, "temperature_2m", &t2) && t2 > 31.1 && t2 < 31.3);
    assert(nexa_json_find_number(om_units_json, "relative_humidity_2m", &h2) && (int)h2 == 64);
    assert(nexa_json_find_number(om_units_json, "wind_speed_10m", &w2) && w2 > 11.3 && w2 < 11.5);
    assert(nexa_json_find_number(om_units_json, "weather_code", &c2) && (int)c2 == 2);

    const char *ai_json = "{\"choices\":[{\"message\":{\"content\":null},\"alt\":{\"content\":\"Hello from Alpha Cloud!\"}}]}";
    char reply[64] = {0};
    assert(nexa_json_find_string(ai_json, "content", reply, sizeof(reply)));
    assert(strcmp(reply, "Hello from Alpha Cloud!") == 0);
    printf("[PASS] test_iot_rules_and_json_parser\n");
}

static void test_ble_ctrl_and_radxa_net(void) {
    assert(nexa_ble_rssi_bars(-50) == 4);
    assert(nexa_ble_rssi_bars(-65) == 3);
    assert(nexa_ble_rssi_bars(-78) == 2);
    assert(nexa_ble_rssi_bars(-90) == 1);
    assert(nexa_ble_rssi_bars(-99) == 0);

    uint8_t mac[6] = { 0x38, 0x7A, 0xCC, 0x49, 0x70, 0x46 };
    char mac_str[18];
    nexa_ble_format_mac(mac, mac_str);
    assert(strcmp(mac_str, "38:7A:CC:49:70:46") == 0);

    nexa_ble_device_t list[4];
    size_t cnt = 0;
    nexa_ble_device_t d1 = { .name = "Tag", .addr = "AA:BB:CC:11:22:33", .rssi = -74, .connectable = true };
    nexa_ble_device_t d2 = { .name = "", .addr = "11:22:33:44:55:66", .rssi = -60, .connectable = false };
    nexa_ble_device_t d1_upd = { .name = "", .addr = "AA:BB:CC:11:22:33", .rssi = -52, .connectable = false };
    cnt = nexa_ble_upsert_device(list, cnt, 4, &d1);
    cnt = nexa_ble_upsert_device(list, cnt, 4, &d2);
    cnt = nexa_ble_upsert_device(list, cnt, 4, &d1_upd);
    assert(cnt == 2);
    assert(strcmp(list[0].addr, "AA:BB:CC:11:22:33") == 0);
    assert(strcmp(list[0].name, "Tag") == 0); /* preserved existing name */
    assert(list[0].rssi == -52);
    assert(list[0].connectable == true);

    char req[256];
    assert(nexa_radxa_build_term_sync_req(10, req, sizeof(req)) > 0);
    assert(strstr(req, "\"term.sync\"") != NULL);
    assert(nexa_radxa_build_net_wifi_connect_req(11, "MySSID", "secret", req, sizeof(req)) > 0);
    assert(strstr(req, "\"net.wifi.connect\"") != NULL);
    assert(strstr(req, "MySSID") != NULL);
    assert(nexa_radxa_build_net_bt_action_req(12, "pair", "AA:BB:CC:11:22:33", req, sizeof(req)) > 0);
    assert(strstr(req, "\"net.bt.action\"") != NULL);

    nexa_radxa_telemetry_t rt = {0};
    nexa_radxa_full_t rf = {0};
    const char *wifi_ev =
        "{\"version\":1,\"type\":\"event\",\"event\":\"net.wifi\",\"data\":"
        "{\"wifi_radio\":true,\"wifi_busy\":false,\"connected_ssid\":\"KhanhMap\","
        "\"wifi_ip\":\"192.168.1.215\",\"wifi_status\":\"Connected: KhanhMap\","
        "\"rwifi_items\":\"*|KhanhMap|80|WPA2\\n|Guest|55|OPEN\"}}";
    assert(nexa_radxa_parse_message(wifi_ev, 1000, &rt, &rf));
    assert(rf.rwifi_radio == true);
    assert(strcmp(rf.rwifi_ssid, "KhanhMap") == 0);
    assert(strcmp(rf.rwifi_ip, "192.168.1.215") == 0);
    assert(strstr(rf.rwifi_items, "Guest") != NULL);

    const char *bt_ev =
        "{\"version\":1,\"type\":\"event\",\"event\":\"net.bt\",\"data\":"
        "{\"bt_powered\":true,\"bt_scanning\":false,\"bt_name\":\"radxa-zero3\","
        "\"bt_status\":\"BT ON (1 conn)\",\"rbt_items\":\"C|AA:BB:CC:11:22:33|Speaker\"}}";
    assert(nexa_radxa_parse_message(bt_ev, 1100, &rt, &rf));
    assert(rf.rbt_powered == true);
    assert(strcmp(rf.rbt_name, "radxa-zero3") == 0);
    assert(strstr(rf.rbt_items, "Speaker") != NULL);

    /* v0.7.0 base64 + AI voice + progress + cancel + rw mode */
    const uint8_t raw_bytes[5] = { 'N', 'E', 'X', 'A', '!' };
    char b64[16] = {0};
    assert(nexa_base64_encode(raw_bytes, sizeof(raw_bytes), b64, sizeof(b64)) == 8);
    assert(strcmp(b64, "TkVYQSE=") == 0);

    assert(nexa_radxa_build_ai_req_ex(20, "fix bug", false, true, req, sizeof(req)) > 0);
    assert(strstr(req, "\"mode\":\"rw\"") != NULL);
    assert(nexa_radxa_build_ai_cancel_req(21, req, sizeof(req)) > 0);
    assert(strstr(req, "\"ai.cancel\"") != NULL);
    assert(nexa_radxa_build_ai_voice_begin_req(22, 16000, 32000, "vi", true, req, sizeof(req)) > 0);
    assert(strstr(req, "\"ai.voice.begin\"") != NULL);
    assert(strstr(req, "\"lang\":\"vi\"") != NULL);
    assert(nexa_radxa_build_ai_voice_chunk_req(23, 0, b64, req, sizeof(req)) > 0);
    assert(strstr(req, "\"ai.voice.chunk\"") != NULL);
    assert(nexa_radxa_build_ai_voice_end_req(24, 1, req, sizeof(req)) > 0);
    assert(strstr(req, "\"ai.voice.end\"") != NULL);

    const char *prog_ev =
        "{\"version\":1,\"type\":\"event\",\"event\":\"ai.progress\",\"data\":"
        "{\"stage\":\"Transcribing (VI)...\",\"prompt\":\"Xem nhiet do CPU\"}}";
    assert(nexa_radxa_parse_message(prog_ev, 1200, &rt, &rf));
    assert(rt.ai_busy && rf.ai_busy);
    assert(strcmp(rf.ai_stage, "Transcribing (VI)...") == 0);
    assert(strcmp(rf.ai_prompt, "Xem nhiet do CPU") == 0);

    const char *can_rep =
        "{\"version\":1,\"id\":\"21\",\"type\":\"response\",\"result\":{\"ai_cancelled\":true}}";
    assert(nexa_radxa_parse_message(can_rep, 1300, &rt, &rf));
    assert(!rt.ai_busy && !rf.ai_busy);
    assert(strcmp(rf.ai_stage, "Cancelled") == 0);

    printf("[PASS] test_ble_ctrl_and_radxa_net\n");
}

static void test_vietnam_map(void) {
    assert(nexa_map_place_count() == 75);
    assert(!nexa_map_place(nexa_map_place_count()));
    for (int portrait = 0; portrait <= 1; ++portrait) {
        nexa_map_t v = {.width = portrait ? 320 : 480, .height = portrait ? 432 : 272};
        nexa_map_fit(&v);
        const int count = v.width * v.height;
        uint16_t *pixels = malloc((count + 2) * sizeof(*pixels));
        assert(pixels);
        pixels[0] = pixels[count+1] = 0xFFFF;
        nexa_map_render(&v, pixels+1, 0, 1, 2, 3);
        nexa_pixel_t inland = nexa_map_project(&v, (nexa_geo_t){21025, 105841});
        assert(pixels[1 + inland.y * v.width + inland.x] == 2);
        assert(pixels[1] <= 1);
        for (size_t i = 0; i < nexa_map_place_count(); ++i) {
            const nexa_place_t *place = nexa_map_place(i);
            if (i) assert(strcmp(nexa_map_place(i-1)->name, place->name) < 0);
            nexa_pixel_t pt = nexa_map_project(&v, place->point);
            assert(pt.x >= 0 && pt.x < v.width && pt.y >= 0 && pt.y < v.height);
            nexa_geo_t back = nexa_map_unproject(&v, pt);
            assert(abs(back.lat - place->point.lat) < 70 && abs(back.lon - place->point.lon) < 70);
        }
        nexa_map_focus(&v, nexa_map_place(0)->point);
        nexa_pixel_t pt = nexa_map_project(&v, nexa_map_place(0)->point);
        assert(pt.x == v.width/2 && pt.y == v.height/2);
        nexa_map_pan(&v, 32, -16);
        nexa_pixel_t moved = nexa_map_project(&v, nexa_map_place(0)->point);
        assert(abs(moved.x - pt.x - 32) <= 1 && abs(moved.y - pt.y + 16) <= 1);
        nexa_map_zoom(&v, 20);
        assert(v.zoom == NEXA_MAP_MAX_ZOOM);
        for (int i = 0; i < 4; ++i) {
            nexa_map_pan(&v, i & 1 ? 10000 : -10000, i & 2 ? 10000 : -10000);
            assert(v.center.lon == (i & 1 ? 102000 : 114000));
            assert(v.center.lat == (i & 2 ? 23500 : 8500));
            nexa_map_render(&v, pixels+1, 0, 1, 2, 3);
            assert(pixels[0] == 0xFFFF && pixels[count+1] == 0xFFFF);
        }
        nexa_map_zoom(&v, -20);
        assert(v.zoom == 0 && v.center.lat == 15950 && v.center.lon == 108000);
        free(pixels);
    }
    puts("[PASS] test_vietnam_map");
}

static void test_power_mgr_and_led_policy(void) {
    assert(nexa_lipo_mv_to_pct(3200) == 0);
    assert(nexa_lipo_mv_to_pct(3780) == 50);
    assert(nexa_lipo_mv_to_pct(4200) == 100);

    nexa_power_status_t st = { .vbat_mv = 4180, .usb_connected = true };
    nexa_power_eval(&st);
    assert(st.vbat_valid && st.battery_full && !st.low_battery);
    assert(!st.charging_hw_available);
    uint8_t r = 0, g = 0, b = 0;
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_GREEN_BAT_FULL);
    assert(r == 0 && g > 0 && b == 0);

    /* Data link active (not full battery) -> Blue */
    st.vbat_mv = 3850;
    st.usb_data_active = true;
    nexa_power_eval(&st);
    assert(!st.battery_full);
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_BLUE_DATA_LINK);
    assert(r == 0 && g == 0 && b > 0);

    /* USB debug/power connected without full battery or data link -> Red */
    st.usb_data_active = false;
    st.usb_connected = true;
    nexa_power_eval(&st);
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_RED_USB_POWER);
    assert(r > 0 && g == 0 && b == 0);

    /* Battery-only normal -> Off; low battery -> Red */
    st.usb_connected = false;
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_OFF);
    st.vbat_mv = 3420;
    nexa_power_eval(&st);
    assert(st.low_battery);
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_RED_LOW_BAT_WARN);
    assert(r > 0 && g == 0 && b == 0);
    puts("[PASS] test_power_mgr_and_led_policy");
}

static void test_gps_nmea_parser(void) {
    nexa_gps_status_t gps;
    nexa_gps_init(&gps, 38400U);
    gps.uart_open = true;
    assert(!gps.connected && !gps.has_fix);

    /* Compute valid checksum for GGA no-fix sentence */
    const char *no_fix = "$GNGGA,051200.00,,,,,0,03,99.99,,M,,M,,*";
    uint8_t csum = 0;
    for (const char *p = no_fix + 1; *p != '*'; p++) csum ^= (uint8_t)(*p);
    char frame1[128];
    snprintf(frame1, sizeof(frame1), "%s%02X\r\n", no_fix, (unsigned)csum);
    nexa_gps_feed_bytes(&gps, (const uint8_t *)frame1, strlen(frame1), 1000ULL);
    assert(gps.connected);
    assert(!gps.has_fix);
    assert(gps.satellites == 3);

    /* Valid GGA fix sentence (Ho Chi Minh ~10.8231N, 106.6297E) */
    const char *fix_body = "$GNGGA,051230.00,1049.3860,N,10637.7820,E,1,08,1.05,12.4,M,0.0,M,,*";
    csum = 0;
    for (const char *p = fix_body + 1; *p != '*'; p++) csum ^= (uint8_t)(*p);
    char frame2[128];
    snprintf(frame2, sizeof(frame2), "%s%02X\r\n", fix_body, (unsigned)csum);
    nexa_gps_feed_bytes(&gps, (const uint8_t *)frame2, strlen(frame2), 2000ULL);
    assert(gps.connected && gps.has_fix && gps.satellites == 8);
    assert(gps.latitude > 10.82 && gps.latitude < 10.83);
    assert(gps.longitude > 106.62 && gps.longitude < 106.64);

    /* Bad checksum rejected */
    const char *bad_frame = "$GNGGA,051231.00,0000.0000,N,00000.0000,E,0,00,0.0,0.0,M,0.0,M,,*FF\r\n";
    uint32_t prev_err = gps.checksum_err;
    nexa_gps_feed_bytes(&gps, (const uint8_t *)bad_frame, strlen(bad_frame), 2500ULL);
    assert(gps.checksum_err == prev_err + 1U);

    /* Timeout marks disconnected */
    nexa_gps_update_timeout(&gps, 6000ULL);
    assert(!gps.connected && !gps.has_fix);
    puts("[PASS] test_gps_nmea_parser");
}

static void test_power_filter_stability(void) {
    nexa_power_filter_t f = {0};
    nexa_power_status_t st = { .vbat_mv = 3878, .adc_calibrated = true, .usb_connected = true };
    nexa_power_filter_apply(&f, &st);
    uint8_t initial_pct = st.est_pct;
    assert(initial_pct >= 66 && initial_pct <= 68);

    /* Simulate +/-6mV jitter across readings; est_pct must remain rock-steady */
    for (int i = 0; i < 20; i++) {
        st.vbat_mv = (i % 2 == 0) ? 3884 : 3872;
        nexa_power_filter_apply(&f, &st);
        assert(st.est_pct == initial_pct);
    }

    /* Real drop of 100mV converges smoothly and updates percentage */
    for (int i = 0; i < 24; i++) {
        st.vbat_mv = 3760;
        nexa_power_filter_apply(&f, &st);
    }
    assert(st.est_pct < initial_pct && st.est_pct >= 40 && st.est_pct <= 52);
    puts("[PASS] test_power_filter_stability");
}

static void test_osm_tiles_and_poi(void) {
    int32_t wx = 0, wy = 0;
    nexa_osm_latlon_to_world_px(10.7725, 106.6980, 14, &wx, &wy);
    assert((wx >> 8) == 13047);
    assert((wy >> 8) >= 7690 && (wy >> 8) <= 7710);

    double lat = 0.0, lon = 0.0;
    nexa_osm_world_px_to_latlon(wx, wy, 14, &lat, &lon);
    assert(lat > 10.77 && lat < 10.78);
    assert(lon > 106.69 && lon < 106.71);

    float d_hcm_cangio = nexa_geo_distance_km(10.7725, 106.6980, 10.4114, 106.9547);
    assert(d_hcm_cangio > 40.0f && d_hcm_cangio < 60.0f);
    const char *dir = nexa_geo_compass(nexa_geo_bearing_deg(10.7725, 106.6980, 10.4114, 106.9547));
    assert(strcmp(dir, "SE") == 0);

    nexa_poi_t poi = {0};
    assert(nexa_osm_find_poi("Cần Giờ", &poi) && poi.lat > 10.3 && poi.lat < 10.5);
    assert(nexa_osm_find_poi("Khánh Hòa", &poi) && poi.lat > 12.1 && poi.lat < 12.4);
    assert(nexa_osm_find_poi("long an", &poi) && poi.lat > 10.4 && poi.lat < 10.7);
    assert(nexa_osm_find_poi("bien hoa dong nai", &poi) && poi.lat > 10.8 && poi.lat < 11.1);
    puts("[PASS] test_osm_tiles_and_poi");
}

static void test_ai_actions_and_providers(void) {
    assert(strcmp(nexa_ai_provider_name(NEXA_AI_DEEPSEEK), "DeepSeek") == 0);
    assert(strstr(nexa_ai_provider_default_url(NEXA_AI_QWEN_DASHSCOPE), "dashscope") != NULL);

    nexa_ai_action_t act = {0};
    char clean[256];
    assert(nexa_ai_extract_action(
        "Can Gio is ~50km SE of HCM City. [[MAP:Can Gio]]",
        clean, sizeof(clean), &act));
    assert(act.type == NEXA_ACT_OPEN_MAP_POI);
    assert(strcmp(act.arg, "Can Gio") == 0);
    assert(strstr(clean, "[[MAP") == NULL);

    char msg[128];
    assert(nexa_ai_parse_local_intent("chi duong nha trang", &act, msg, sizeof(msg)));
    assert(act.type == NEXA_ACT_OPEN_MAP_POI);
    assert(act.lat > 12.0);
    assert(nexa_ai_parse_local_intent("mo gps", &act, msg, sizeof(msg)));
    assert(act.type == NEXA_ACT_OPEN_SCREEN && act.screen == NEXA_SCREEN_GPS);
    assert(nexa_ai_parse_local_intent("timer 15", &act, msg, sizeof(msg)));
    assert(act.type == NEXA_ACT_START_FOCUS_MIN && act.minutes == 15);
    puts("[PASS] test_ai_actions_and_providers");
}

static void test_ext_power_and_lock_debounce(void) {
    uint8_t r = 0, g = 0, b = 0;

    /* 1. LiPo voltage rebound on battery (+40mV / +30mV when usb_connected=false) must NOT latch false Red LED */
    nexa_power_filter_t f = {0};
    nexa_power_status_t st = { .vbat_mv = 3800, .usb_connected = false };
    nexa_power_filter_apply(&f, &st);
    assert(!st.ext_power_inferred);
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_OFF);

    st.vbat_mv = 3840;
    nexa_power_filter_apply(&f, &st);
    assert(!st.ext_power_inferred);
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_OFF);

    for (int i = 0; i < 20; i++) {
        st.vbat_mv = 3870;
        nexa_power_filter_apply(&f, &st);
        assert(!st.ext_power_inferred);
        assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_OFF);
    }

    /* Hardware USB SOF connected -> Red LED */
    st.usb_connected = true;
    nexa_power_filter_apply(&f, &st);
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_RED_USB_POWER);

    /* Unplugging USB -> LED immediately OFF */
    st.usb_connected = false;
    nexa_power_filter_apply(&f, &st);
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_OFF);

    /* Full battery >= 4150mV overrides Red with Green */
    for (int i = 0; i < 40; i++) {
        st.vbat_mv = 4190;
        nexa_power_filter_apply(&f, &st);
    }
    assert(st.battery_full);
    assert(nexa_power_compute_led(&st, &r, &g, &b) == NEXA_LED_POLICY_GREEN_BAT_FULL);

    /* 2. bat_cal_mv NVS round-trip + clamping */
    fake_hal_ctx_t fctx;
    nexa_hal_t hal;
    init_fake_hal(&fctx, &hal);
    nexa_settings_t s;
    nexa_settings_load(&hal, &s);
    assert(s.bat_cal_mv == 0);
    s.bat_cal_mv = -40;
    assert(nexa_settings_save(&hal, &s) == NEXA_OK);
    nexa_settings_load(&hal, &s);
    assert(s.bat_cal_mv == -40);
    s.bat_cal_mv = 999;
    nexa_settings_sanitize(&s);
    assert(s.bat_cal_mv == 300);
    s.bat_cal_mv = -999;
    nexa_settings_sanitize(&s);
    assert(s.bat_cal_mv == -300);

    /* 3. Lock screen 350ms bounce guard */
    nexa_wake_guard_t guard;
    nexa_wake_guard_init(&guard, 500);
    nexa_wake_guard_force_sleep_at(&guard, 1000);
    bool changed = false, pass = false;
    nexa_wake_guard_process(&guard, 1200, 60, true, &changed, &pass);
    assert(!changed && guard.asleep && !pass);
    nexa_wake_guard_process(&guard, 1400, 60, true, &changed, &pass);
    assert(changed && !guard.asleep && !pass);
    puts("[PASS] test_ext_power_and_lock_debounce");
}

static void test_standby_and_voltage(void) {
    nexa_power_filter_t f = {0};
    nexa_power_status_t p = {.vbat_mv = 3970, .adc_calibrated = true};
    nexa_power_filter_apply(&f, &p);
    p.vbat_mv = 3940;
    nexa_power_filter_apply(&f, &p);
    assert(p.vbat_mv == 3940); /* don't hide current voltage behind EMA */
    p.vbat_mv = 3350;
    nexa_power_filter_apply(&f, &p);
    assert(p.critical_battery && p.low_battery && p.est_pct == nexa_lipo_mv_to_pct(3350));
    int codes[16] = {1,2,4094,4093};
    for(int i=4;i<16;i++) codes[i]=2300;
    assert(nexa_adc_trimmed(codes)==2300);
    codes[5]=4095;
    assert(nexa_adc_trimmed(codes)==-1);
    codes[5]=0;
    assert(nexa_adc_trimmed(codes)==-1);
    assert(nexa_aod_mode(NEXA_AOD_ALWAYS, true) == NEXA_AOD_ALWAYS);
    assert(nexa_aod_mode(NEXA_AOD_SMART, true) == NEXA_AOD_ECO);
    assert(nexa_aod_mode(NEXA_AOD_SMART, false) == NEXA_AOD_ECO);
    assert(nexa_aod_mode(99, true) == NEXA_AOD_OFF);
    assert(nexa_aod_allowed(NEXA_AOD_ECO, 14999, 3800, 3800));
    assert(!nexa_aod_allowed(NEXA_AOD_ECO, 15000, 4100, 4100));
    assert(nexa_aod_allowed(NEXA_AOD_ALWAYS, 86400000ULL, 3960, 3900));
    assert(!nexa_aod_allowed(NEXA_AOD_OFF, 0, 4100, 4100));
    assert(!nexa_aod_allowed(NEXA_AOD_ALWAYS, 0, 3650, 3750));
    assert(!nexa_aod_allowed(NEXA_AOD_ALWAYS, 0, 3750, 3650));
    assert(!nexa_aod_allowed(NEXA_AOD_ALWAYS, 0, 4301, 4201));
    assert(!nexa_aod_allowed(NEXA_AOD_ALWAYS, 0, 4020, -1));
    nexa_standby_key_t key = {0};
    assert(!nexa_standby_press(&key, true, 20));  /* held across start */
    assert(!nexa_standby_press(&key, false, 30));
    assert(!nexa_standby_press(&key, false, 100));
    assert(!nexa_standby_press(&key, true, 250));
    assert(!nexa_standby_press(&key, false, 260)); /* bounce */
    assert(!nexa_standby_press(&key, true, 290));
    assert(!nexa_standby_press(&key, true, 380));
    assert(!nexa_standby_press(&key, false, 390));
    assert(nexa_standby_press(&key, false, 430));
    assert(!nexa_standby_press(&key, false, 470));
    assert(!nexa_standby_press(&key, true, 510));
    assert(!nexa_standby_press(&key, true, 545));
    assert(!nexa_standby_press(&key, false, 2010));
    assert(!nexa_standby_press(&key, false, 2070)); /* hold ignored */
    nexa_settings_t saved;
    nexa_settings_defaults(&saved);
    assert(saved.aod_mode == NEXA_AOD_SMART);
    saved.aod_mode = 246;
    nexa_settings_sanitize(&saved);
    assert(saved.aod_mode == NEXA_AOD_OFF);
    assert(nexa_meter_offset(4120, 4130) == 10);
    assert(nexa_meter_offset(3800, 3921) == NEXA_BAD_OFFSET);
    assert(nexa_meter_offset(-1, 3800) == NEXA_BAD_OFFSET);
    puts("[PASS] test_standby_and_voltage");
}

static void test_wall_voltage_led(void) {
    /* Near-flat first 90 s cannot prove a charge. A longer, distributed rise can be shown. */
    for (unsigned step = 1000; step <= 15100; step += 14100) {
        nexa_power_filter_t slow = {0};
        nexa_power_status_t st = {.adc_calibrated = true};
        for (unsigned ms = 0; ms <= 255000; ms += step) {
            st.sample_ms = ms;
            st.vbat_mv = st.before_trim_mv = 4090 + (int)(ms / 45000) * 2;
            nexa_power_filter_apply(&slow, &st);
            if (ms < 195000) assert(!st.voltage_rising);
        }
        assert(st.voltage_rising && !st.ext_power_inferred && !st.charging_hw_available);
        for (unsigned i = 0; i < 16; ++i) {
            st.sample_ms += 15100;
            nexa_power_filter_apply(&slow, &st);
        }
        assert(!st.voltage_rising);
    }
    const unsigned cadence[] = {1000, 15100};
    for (unsigned j = 0; j < 2; ++j) {
        nexa_power_filter_t f = {0};
        nexa_power_status_t p = {.adc_calibrated = true};
        uint8_t r, g, b;
        unsigned t;
        for (t = 0; t <= 180000; t += cadence[j]) {
            p.sample_ms = t;
            p.vbat_mv = p.before_trim_mv = 3850 + (int)(t / 3000);
            nexa_power_filter_apply(&f, &p);
            assert(!p.usb_connected && !p.charging_hw_available && !p.ext_power_inferred);
            if (t < 75000) assert(nexa_power_compute_led(&p, 0, 0, 0) == NEXA_LED_POLICY_OFF);
        }
        assert(nexa_power_compute_led(&p, &r, &g, &b) == NEXA_LED_POLICY_RED_RISE);
        assert(r > 0 && g == 0 && b == 0);
        assert(strstr(nexa_led_policy_label(NEXA_LED_POLICY_RED_RISE), "rising"));
        nexa_power_filter_t active = f;
        nexa_power_status_t rising = p;
        for (unsigned k = 0; k < 8; ++k) {
            p = rising; f = active; p.sample_ms = t;
            if (k == 0) p.usb_connected = true;
            if (k == 1) p.vbat_mv = p.before_trim_mv = 3830;
            if (k == 2) p.vbat_mv = -1;
            if (k == 3) p.adc_calibrated = false;
            if (k == 4) p.sample_ms += 90000;
            if (k == 5) p.sample_ms = 1;
            if (k == 6) p.vbat_mv = p.before_trim_mv = 3490;
            if (k == 7) p.vbat_mv = p.before_trim_mv = 4180;
            nexa_power_filter_apply(&f, &p);
            const nexa_led_policy_state_t expected[] = {
                NEXA_LED_POLICY_RED_USB_POWER, NEXA_LED_POLICY_OFF, NEXA_LED_POLICY_OFF,
                NEXA_LED_POLICY_OFF, NEXA_LED_POLICY_OFF, NEXA_LED_POLICY_OFF,
                NEXA_LED_POLICY_RED_LOW_BAT_WARN, NEXA_LED_POLICY_GREEN_BAT_FULL};
            assert(nexa_power_compute_led(&p, 0, 0, 0) == expected[k]);
        }
        f = active; p = rising;
        for (; t <= 320000; t += cadence[j]) {
            p.sample_ms = t;
            nexa_power_filter_apply(&f, &p);
        }
        assert(nexa_power_compute_led(&p, 0, 0, 0) == NEXA_LED_POLICY_OFF);
        f = (nexa_power_filter_t){0};
        for (t = 0; t < 300000; t += cadence[j]) {
            p.sample_ms = t;
            /* Two-step load rebound then a flat battery, with small noise. */
            p.vbat_mv = p.before_trim_mv = (t < 30000 ? 3800 : t < 60000 ? 3840 : 3870)
                                          + ((t / cadence[j]) % 2 ? 1 : -1);
            nexa_power_filter_apply(&f, &p);
            assert(nexa_power_compute_led(&p, 0, 0, 0) == NEXA_LED_POLICY_OFF);
        }
    }
    /* Two 5 mV steps straddling window boundaries are not a steady rise. */
    nexa_power_filter_t steps = {0};
    nexa_power_status_t q = {.adc_calibrated = true};
    for (int sec = 0; sec < 180; ++sec) {
        q.vbat_mv = q.before_trim_mv = 3800 + (sec >= 17 ? 5 : 0) + (sec >= 42 ? 5 : 0);
        q.sample_ms = sec * 1000ULL;
        nexa_power_filter_apply(&steps, &q);
        assert(nexa_power_compute_led(&q, 0, 0, 0) == NEXA_LED_POLICY_OFF);
    }
    puts("[PASS] test_wall_voltage_led");
}

int main(void) {
    test_wall_voltage_led();
    test_standby_and_voltage();
    test_vietnam_map();
    test_power_mgr_and_led_policy();
    test_power_filter_stability();
    test_ext_power_and_lock_debounce();
    test_gps_nmea_parser();
    test_osm_tiles_and_poi();
    test_ai_actions_and_providers();
    test_calculator();
    test_focus_timer_and_nav_persistence();
    test_settings_and_wake_guard();
    test_file_browser_and_sd_errors();
    test_recorder_and_backend_stub();
    test_wifi_ctrl();
    test_radxa_proto_and_op_mode();
    test_clock_alarm_and_stopwatch();
    test_games_snake_and_2048();
    test_iot_rules_and_json_parser();
    test_ble_ctrl_and_radxa_net();
    printf("ALL 20 TEST SUITES PASSED\n");
    return 0;
}