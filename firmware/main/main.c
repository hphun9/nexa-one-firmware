#include "es3c35p_board.h"
#include "mirror_rx.h"
#include "es3c35p_pins.h"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "esp_sleep.h"

extern bool nexa_esp_sd_try_idle(void);
extern void nexa_esp_sd_end_idle(void);
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nexa/hal.h"
#include "nexa/radxa_proto.h"
#include "nexa_ui/ui_app.h"
#include "nvs_flash.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "mbedtls/sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

extern void nexa_esp_hal_init(nexa_hal_t *hal);

static const char *TAG = "nexa_main";
static nexa_hal_t s_hal;
static nexa_ui_app_t s_app;
static volatile bool s_ui_ready = false;

static bool on_touch_activity_cb(bool pressed, void *user_ctx) {
    (void)user_ctx;
    if (!s_ui_ready) return true;
    return nexa_ui_on_touch_activity(&s_app, pressed);
}

typedef enum {
    RX_REQ_NONE = 0,
    RX_REQ_POWER,
    RX_REQ_AI,
    RX_REQ_AI_CANCEL,
    RX_REQ_WIFI_SCAN,
    RX_REQ_WIFI_CONNECT,
    RX_REQ_WIFI_DISC,
    RX_REQ_WIFI_POWER,
    RX_REQ_BT_STATUS,
    RX_REQ_BT_SCAN,
    RX_REQ_BT_ACTION,
    RX_REQ_TASKS,
    RX_REQ_TASKS_ACT,
    RX_REQ_FILES_LIST,
    RX_REQ_FILES_READ
} rx_req_type_t;

typedef struct {
    rx_req_type_t type;
    bool flag;
    char arg1[192];
    char arg2[128];
} rx_req_t;

#define RX_Q_CAP 12

static SemaphoreHandle_t s_rx_mux = NULL;
static nexa_radxa_telemetry_t s_rx_telem = {0};
static nexa_radxa_full_t *s_rx_full = NULL;
static bool s_rx_probe_now = false;
static uint64_t s_last_usb_data_ms = 0;
static rx_req_t s_rx_q[RX_Q_CAP] = {0};
static uint8_t s_rx_q_head = 0;
static uint8_t s_rx_q_count = 0;

static bool s_voice_tx_active = false;
static uint8_t s_voice_tx_stage = 0; /* 0=begin, 1=chunks, 2=end */
static const uint8_t *s_voice_tx_ptr = NULL;
static uint32_t s_voice_tx_total = 0;
static uint32_t s_voice_tx_off = 0;
static uint32_t s_voice_tx_chunk_seq = 0;
static char s_voice_tx_lang[8] = "vi";
static bool s_voice_tx_agent = false;

static nexa_err_t enqueue_rx_req(rx_req_type_t type, bool flag, const char *arg1, const char *arg2) {
    if (!s_rx_mux) return NEXA_ERR_UNAVAILABLE;
    xSemaphoreTake(s_rx_mux, portMAX_DELAY);
    bool ready = s_rx_telem.link_ready;
    if (!ready) {
        xSemaphoreGive(s_rx_mux);
        return NEXA_ERR_UNAVAILABLE;
    }
    if (s_rx_q_count >= RX_Q_CAP) {
        xSemaphoreGive(s_rx_mux);
        return NEXA_ERR_BUSY;
    }
    uint8_t idx = (uint8_t)((s_rx_q_head + s_rx_q_count) % RX_Q_CAP);
    s_rx_q[idx].type = type;
    s_rx_q[idx].flag = flag;
    snprintf(s_rx_q[idx].arg1, sizeof(s_rx_q[idx].arg1), "%s", arg1 ? arg1 : "");
    snprintf(s_rx_q[idx].arg2, sizeof(s_rx_q[idx].arg2), "%s", arg2 ? arg2 : "");
    s_rx_q_count++;
    xSemaphoreGive(s_rx_mux);
    return NEXA_OK;
}

void nexa_esp_radxa_get_telemetry(nexa_radxa_telemetry_t *out) {
    if (!out) return;
    if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
    *out = s_rx_telem;
    if (s_rx_mux) xSemaphoreGive(s_rx_mux);
}

void nexa_esp_radxa_get_full(nexa_radxa_full_t *out) {
    if (!out) return;
    if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
    if (s_rx_full) *out = *s_rx_full;
    else memset(out, 0, sizeof(*out));
    if (s_rx_mux) xSemaphoreGive(s_rx_mux);
}

void nexa_esp_radxa_trigger_probe(void) {
    if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
    s_rx_probe_now = true;
    if (s_rx_mux) xSemaphoreGive(s_rx_mux);
}

void nexa_esp_power_get_usb_activity(bool *out_usb_conn, bool *out_data_active) {
    bool usb_conn = usb_serial_jtag_is_connected();
    bool data_act = false;
    uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
    if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
    if (usb_conn) {
        if (s_rx_telem.connected ||
            (s_last_usb_data_ms > 0ULL && now_ms >= s_last_usb_data_ms && (now_ms - s_last_usb_data_ms) < 2500ULL)) {
            data_act = true;
        }
    }
    if (s_rx_mux) xSemaphoreGive(s_rx_mux);
    if (out_usb_conn) *out_usb_conn = usb_conn;
    if (out_data_active) *out_data_active = data_act;
}

nexa_err_t nexa_esp_radxa_request_power(const char *action) {
    if (!action || (strcmp(action, "restart") != 0 && strcmp(action, "shutdown") != 0)) {
        return NEXA_ERR_INVALID_ARG;
    }
    return enqueue_rx_req(RX_REQ_POWER, false, action, NULL);
}

nexa_err_t nexa_esp_radxa_ai_ask_mode(const char *prompt, bool new_chat, bool agent_mode) {
    if (!prompt || prompt[0] == '\0') return NEXA_ERR_INVALID_ARG;
    nexa_err_t err = enqueue_rx_req(RX_REQ_AI, new_chat, prompt, agent_mode ? "rw" : "ro");
    if (err == NEXA_OK && s_rx_mux) {
        xSemaphoreTake(s_rx_mux, portMAX_DELAY);
        s_rx_telem.ai_busy = true;
        if (s_rx_full) {
            s_rx_full->ai_busy = true;
            s_rx_full->ai_agent_mode = agent_mode;
            s_rx_full->ai_error[0] = '\0';
            snprintf(s_rx_full->ai_stage, sizeof(s_rx_full->ai_stage),
                     agent_mode ? "Codex (Agent)..." : "Codex (RO)...");
            snprintf(s_rx_full->ai_prompt, sizeof(s_rx_full->ai_prompt), "%.191s", prompt);
            s_rx_full->ai_seq++;
        }
        xSemaphoreGive(s_rx_mux);
    }
    return err;
}

nexa_err_t nexa_esp_radxa_ai_ask(const char *prompt, bool new_chat) {
    return nexa_esp_radxa_ai_ask_mode(prompt, new_chat, false);
}

nexa_err_t nexa_esp_radxa_ai_cancel(void) {
    if (s_rx_mux) {
        xSemaphoreTake(s_rx_mux, portMAX_DELAY);
        s_voice_tx_active = false;
        if (s_rx_full) {
            snprintf(s_rx_full->ai_stage, sizeof(s_rx_full->ai_stage), "Cancelling...");
            s_rx_full->ai_seq++;
        }
        xSemaphoreGive(s_rx_mux);
    }
    return enqueue_rx_req(RX_REQ_AI_CANCEL, false, NULL, NULL);
}

nexa_err_t nexa_esp_radxa_ai_send_voice(const char *lang, bool agent_mode) {
    (void)lang; (void)agent_mode;
    return NEXA_ERR_UNAVAILABLE;
}

nexa_err_t nexa_esp_radxa_wifi_scan(void) {
    return enqueue_rx_req(RX_REQ_WIFI_SCAN, false, NULL, NULL);
}

nexa_err_t nexa_esp_radxa_wifi_connect(const char *ssid, const char *password) {
    if (!ssid || ssid[0] == '\0') return NEXA_ERR_INVALID_ARG;
    return enqueue_rx_req(RX_REQ_WIFI_CONNECT, false, ssid, password ? password : "");
}

nexa_err_t nexa_esp_radxa_wifi_disconnect(void) {
    return enqueue_rx_req(RX_REQ_WIFI_DISC, false, NULL, NULL);
}

nexa_err_t nexa_esp_radxa_wifi_power(bool on) {
    return enqueue_rx_req(RX_REQ_WIFI_POWER, on, NULL, NULL);
}

nexa_err_t nexa_esp_radxa_bt_status(void) {
    return enqueue_rx_req(RX_REQ_BT_STATUS, false, NULL, NULL);
}

nexa_err_t nexa_esp_radxa_bt_scan(void) {
    return enqueue_rx_req(RX_REQ_BT_SCAN, false, NULL, NULL);
}

nexa_err_t nexa_esp_radxa_bt_action(const char *action, const char *mac) {
    if (!action || action[0] == '\0') return NEXA_ERR_INVALID_ARG;
    return enqueue_rx_req(RX_REQ_BT_ACTION, false, action, mac ? mac : "");
}

nexa_err_t nexa_esp_radxa_tasks_fetch(const char *view) {
    return enqueue_rx_req(RX_REQ_TASKS, false, view ? view : "overview", NULL);
}

nexa_err_t nexa_esp_radxa_tasks_action(const char *action, const char *target) {
    if (!action || action[0] == '\0') return NEXA_ERR_INVALID_ARG;
    return enqueue_rx_req(RX_REQ_TASKS_ACT, false, action, target);
}

nexa_err_t nexa_esp_radxa_files_list(const char *path) {
    return enqueue_rx_req(RX_REQ_FILES_LIST, false, (path && path[0]) ? path : "/home/radxa", NULL);
}

nexa_err_t nexa_esp_radxa_files_read(const char *path) {
    if (!path || path[0] == '\0') return NEXA_ERR_INVALID_ARG;
    return enqueue_rx_req(RX_REQ_FILES_READ, false, path, NULL);
}

static void usj_write_bytes(const void *data, size_t len) {
    if (!data || len == 0 || !usb_serial_jtag_is_connected()) return;
    (void)usb_serial_jtag_write_bytes(data, len, pdMS_TO_TICKS(100));
}

#define CITY_FILE ES3C35P_SD_MOUNT_POINT "/maps/HCM099.BIN"

/* A fixed, create-only target. Never truncate an earlier map, even on retry. */
static FILE *city_create(void) {
    int fd = open(CITY_FILE, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return NULL;
    FILE *file = fdopen(fd, "wb");
    if (!file) close(fd);
    return file;
}

/* Reopen the closed SD file, not a digest of the USB input stream. */
static bool city_hash(uint8_t *work, char *hex) {
    FILE *file = fopen(CITY_FILE, "rb");
    if (!file) return false;
    mbedtls_sha256_context state;
    mbedtls_sha256_init(&state);
    bool ok = mbedtls_sha256_starts(&state, 0) == 0;
    size_t total = 0;
    while (ok) {
        size_t n = fread(work, 1, 2800, file);
        if (!n) { ok = feof(file) && !ferror(file); break; }
        total += n;
        ok = total <= 36U * 1024U * 1024U && mbedtls_sha256_update(&state, work, n) == 0;
        if (total % (2800 * 32) == 0) vTaskDelay(1);
    }
    unsigned char digest[32];
    if (fclose(file)) ok = false;
    ok = ok && total && mbedtls_sha256_finish(&state, digest) == 0;
    mbedtls_sha256_free(&state);
    if (ok) for (int i = 0; i < 32; i++) snprintf(hex + 2*i, 3, "%02x", (unsigned)digest[i]);
    return ok;
}

static bool is_safe_maps_path(const char *p) {
    if (!p || strncmp(p, "/maps/", 6) != 0) return false;
    size_t len = strlen(p);
    if (len < 8 || len >= 96) return false;
    if (strstr(p, "..") != NULL || strchr(p, '\\') != NULL) return false;
    for (size_t i = 0; i < len; i++) {
        char c = p[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '/' || c == '.' || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

static void ensure_sd_parent_dirs(const char *full_path) {
    char tmp[160];
    snprintf(tmp, sizeof(tmp), "%s", full_path);
    size_t base_len = strlen(ES3C35P_SD_MOUNT_POINT);
    for (char *p = tmp + base_len + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            (void)mkdir(tmp, 0755);
            *p = '/';
        }
    }
}

static int b64_char_val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return 26 + (c - 'a');
    if (c >= '0' && c <= '9') return 52 + (c - '0');
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static int b64_decode_buf(const char *src, uint8_t *dst, size_t max_dst) {
    if (!src || !dst) return -1;
    size_t slen = strlen(src);
    if (slen == 0 || (slen % 4U) != 0) return -1;
    size_t out_n = 0;
    for (size_t i = 0; i < slen; i += 4U) {
        int v0 = b64_char_val(src[i]);
        int v1 = b64_char_val(src[i + 1U]);
        int v2 = (src[i + 2U] == '=') ? -2 : b64_char_val(src[i + 2U]);
        int v3 = (src[i + 3U] == '=') ? -2 : b64_char_val(src[i + 3U]);
        if (v0 < 0 || v1 < 0 || v2 == -1 || v3 == -1) return -1;
        uint32_t triple = ((uint32_t)v0 << 18) | ((uint32_t)v1 << 12) |
                          ((uint32_t)(v2 >= 0 ? v2 : 0) << 6) | (uint32_t)(v3 >= 0 ? v3 : 0);
        if (out_n >= max_dst) return -1;
        dst[out_n++] = (uint8_t)((triple >> 16) & 0xFFU);
        if (v2 >= 0) {
            if (out_n >= max_dst) return -1;
            dst[out_n++] = (uint8_t)((triple >> 8) & 0xFFU);
        }
        if (v3 >= 0) {
            if (out_n >= max_dst) return -1;
            dst[out_n++] = (uint8_t)(triple & 0xFFU);
        }
    }
    return (int)out_n;
}

/* A single synchronous writer in radxa_link_task owns this transaction. The
 * caller checks SHA-256 of the entire existing prefix before resuming. The
 * offset and CRC protect retries, not authentication. Use only trusted USB. */
static uint32_t city_word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t city_next(const char *msg, uint8_t *work) {
    uint32_t offset = 0, expected = 0;
    unsigned digits = 0;
    while (*msg >= '0' && *msg <= '9') {
        if (++digits > 8) return 0;
        offset = offset * 10 + (unsigned)(*msg++ - '0');
    }
    if (offset < 128 || *msg++ != ' ') return 0;
    for (int i = 0; i < 8; i++) {
        char ch = *msg++;
        unsigned v;
        if (ch >= '0' && ch <= '9') v = (unsigned)(ch - '0');
        else if (ch >= 'a' && ch <= 'f') v = (unsigned)(ch - 'a') + 10;
        else return 0;
        expected = (expected << 4) | v;
    }
    if (*msg++ != ' ') return 0;
    size_t len = strlen(msg);
    if (!len || len > 3600 || len % 4) return 0;
    for (size_t j = 0; j < len; j++) {
        if (msg[j] == '=' && (j + 2 < len || (j + 2 == len && msg[j+1] != '='))) return 0;
    }
    int n = b64_decode_buf(msg, work, 2700);
    if (n <= 0) return 0;
    uint32_t crc = ~0u;
    for (int i = 0; i < n; i++) {
        crc ^= work[i];
        for (int j = 0; j < 8; j++) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    if (~crc != expected) return 0;

    /* O_RDWR alone: no creation, no truncation. Never seek past EOF. */
    int fd = open(CITY_FILE, O_RDWR);
    if (fd < 0) return 0;
    uint8_t h[32];
    uint32_t next = 0;
    if (read(fd, h, sizeof(h)) == sizeof(h) && !memcmp(h, "NXCITY01", 8)) {
        uint32_t index = city_word(h+8), names = city_word(h+12), geometry = city_word(h+16);
        if (index && index <= 98304 && index % 16 == 0 && names && names <= 2097152 &&
            geometry && geometry <= 33554432 && city_word(h+28) <= 49152 &&
            offset + (uint32_t)n <= 128 + index + names + geometry &&
            lseek(fd, 0, SEEK_END) == (off_t)offset && write(fd, work, (size_t)n) == n) {
            next = offset + (uint32_t)n;
        }
    }
    return close(fd) == 0 ? next : 0;
}

static void mark_usb_data_now(void) {
    uint64_t rx_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
    if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
    s_last_usb_data_ms = rx_ms;
    if (s_rx_mux) xSemaphoreGive(s_rx_mux);
}

/* The link task owns the USB parser and SD upload. Only attempt one bounded
 * light-sleep slice after the disconnected path has closed any upload. */
extern bool bot_transport_idle(void);
static bool wake_ready, tick_retry, sleep_fault;
static uint64_t awake_until, sleep_ms;
static uint32_t slices, gpio_wakes, timer_wakes, sleep_errors;
static nexa_standby_key_t key;
static uint64_t mono_ms(void) { return (uint64_t)esp_timer_get_time() / 1000ULL; }

static bool night_ready(void) {
    return wake_ready && !sleep_fault && !tick_retry && s_app.wake_guard.asleep &&
        s_app.idle_mode == NEXA_AOD_OFF && !s_app.last_applied_bl &&
        !s_app.touch_down && !s_app.wait_touch_up && !key.down && !key.sample &&
        !s_app.clock.alarm_ringing && s_app.focus.state != NEXA_TIMER_RUNNING &&
        !s_app.led_manual_override && !(s_app.auto_rules_mask & NEXA_RULE_GPIO45_LED) &&
        !s_app.last_rgb_r && !s_app.last_rgb_g && !s_app.last_rgb_b &&
        s_app.current_screen != NEXA_SCREEN_MAP &&
        es3c35p_audio_quiet() && es3c35p_wifi_quiet() && es3c35p_ble_quiet() &&
        es3c35p_net_quiet() && bot_transport_idle() && !usb_serial_jtag_is_connected() &&
        gpio_get_level(GPIO_NUM_0) && gpio_get_level(ES3C35P_TOUCH_PIN_INT);
}

static bool resume_tick(void) {
    esp_err_t rc = lvgl_port_resume();
    /* If start_periodic reported an already-running timer, never attempt
     * another sleep this boot. Keep retrying until the tick advances. */
    if (rc != ESP_OK) {
        sleep_fault = true;
        uint32_t before = lv_tick_get();
        vTaskDelay(pdMS_TO_TICKS(12));
        if (lv_tick_get() == before) return false;
    }
    (void)lvgl_port_task_wake(LVGL_PORT_EVENT_USER, NULL);
    return true;
}

static void night_slice(void) {
    if (!es3c35p_display_park()) return;
    const int bl = ES3C35P_LCD_PIN_BL, pa = ES3C35P_AUDIO_PIN_PA_EN;
    if (gpio_input_enable(bl) != ESP_OK || gpio_input_enable(pa) != ESP_OK ||
        gpio_get_level(bl) || !gpio_get_level(pa)) return;
    bool timer = esp_sleep_enable_timer_wakeup(900000ULL) == ESP_OK;
    bool touch = timer && gpio_wakeup_enable(ES3C35P_TOUCH_PIN_INT, GPIO_INTR_LOW_LEVEL) == ESP_OK;
    bool boot = touch && gpio_wakeup_enable(GPIO_NUM_0, GPIO_INTR_LOW_LEVEL) == ESP_OK;
    bool armed = boot && esp_sleep_enable_gpio_wakeup() == ESP_OK;
    bool dark = armed && gpio_hold_en(bl) == ESP_OK;
    bool muted = dark && gpio_hold_en(pa) == ESP_OK;
    bool wake = false, failed = !muted;
    if (muted && night_ready()) {
        uint64_t begin = mono_ms();
        bool stopped = lvgl_port_stop() == ESP_OK;
        failed = !stopped;
        if (stopped && night_ready()) {
            esp_err_t rc = esp_light_sleep_start();
            if (rc == ESP_OK) {
                esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
                uint64_t elapsed = mono_ms() - begin;
                if (cause == ESP_SLEEP_WAKEUP_GPIO) { ++gpio_wakes; wake = true; }
                else if (cause == ESP_SLEEP_WAKEUP_TIMER) ++timer_wakes;
                else failed = true;
                if (!failed) {
                    ++slices;
                    sleep_ms += elapsed;
                    s_app.light_seconds = (uint32_t)(sleep_ms / 1000U);
                }
            } else failed = true;
        }
        if (stopped) lv_tick_inc((uint32_t)(mono_ms() - begin));
        tick_retry = !resume_tick();
    }
    if (muted && gpio_hold_dis(pa) != ESP_OK) sleep_fault = true;
    if (dark && gpio_hold_dis(bl) != ESP_OK) sleep_fault = true;
    if (armed && esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO) != ESP_OK) sleep_fault = true;
    if (boot && gpio_wakeup_disable(GPIO_NUM_0) != ESP_OK) sleep_fault = true;
    if (touch && gpio_wakeup_disable(ES3C35P_TOUCH_PIN_INT) != ESP_OK) sleep_fault = true;
    if (timer && esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER) != ESP_OK) sleep_fault = true;
    if (failed || sleep_fault) {
        ++sleep_errors;
        awake_until = mono_ms() + 5000;
    }
    /* GPIO is a request to sample the touch controller, not proof of a tap. */
    if (wake && !sleep_fault) awake_until = mono_ms() + 800;
}

static void try_night(uint64_t now) {
    if (now < awake_until || !lvgl_port_lock(5)) return;
    if (night_ready() && now > s_app.tap_until && now >= s_app.wake_guard.sleep_entered_ms &&
        now - s_app.wake_guard.sleep_entered_ms >= 1000 && nexa_esp_sd_try_idle()) {
        night_slice();
        nexa_esp_sd_end_idle();
    }
    lvgl_port_unlock();
}

static void poll_boot_button_lock(uint64_t now_ms) {
    bool short_press = nexa_standby_press(&key, gpio_get_level(GPIO_NUM_0) == 0, now_ms);
    bool held = key.down && key.sample && now_ms >= key.pressed && now_ms-key.pressed >= 3000;
    if ((short_press || held) && s_ui_ready && lvgl_port_lock(100)) {
        if (held) {
            (void)nexa_mirror_boot(&s_app, now_ms-key.pressed);
            key.down = key.armed = false; /* consume through release */
        } else if (s_app.current_screen != NEXA_SCREEN_MIRROR) {
            if (!s_app.wake_guard.asleep) nexa_ui_enter_screen_off(&s_app);
        }
        lvgl_port_unlock();
    }
}

/* RX and inflate belong exclusively to the link task. The canvas never borrows
 * worker memory. Don't take the LVGL lock for each chunk or while inflating. */
static uint32_t view_session;
static void clear_usb_bytes(void *p,size_t n) {
    volatile uint8_t *s=p;
    while (n--) *s++=0;
}
static void alpha_line(const char *line,size_t n) {
    const char *msg="NEXA_RESP:ALPHA CLOSED\n";
    static const char prefix[]="NEXA_CMD:ALPHA_IMPORT ";
    if (s_ui_ready && strlen(line)==n && lvgl_port_lock(150)) {
        if (!strcmp(line,"NEXA_CMD:ALPHA_STATUS")) {
            if (nexa_bot_usb_ready(&s_app)) msg="NEXA_RESP:ALPHA READY\n";
            else if (nexa_bot_usb_saved(&s_app)) msg="NEXA_RESP:ALPHA SAVED\n";
        } else if (!strncmp(line,prefix,sizeof(prefix)-1) && nexa_bot_import(&s_app,line+sizeof(prefix)-1)) {
            msg="NEXA_RESP:ALPHA STAGED\n";
        }
        lvgl_port_unlock();
    }
    usj_write_bytes(msg,strlen(msg));
}
static void view_line(const char *line) {
    bool query = !strcmp(line,"NEXA_CMD:VIEW");
    uint32_t id = query ? 0 : mirror_line(line,view_session,mono_ms());
    if (!query && strncmp(line,"MXE ",4)) return;
    uint32_t current = 0, last = 0;
    nexa_gesture_t events[8];
    unsigned n_events = 0;
    if (lvgl_port_lock(150)) {
        if (id) (void)nexa_mirror_present(&s_app,view_session,id,mirror_pixels(),MIRROR_BYTES);
        current = nexa_mirror_get(&s_app,&last);
        if (current && current == view_session && last) {
            while (n_events < 8 && nexa_mirror_pop(&s_app,current,&events[n_events])) ++n_events;
        }
        lvgl_port_unlock();
    }
    if (!current || current != view_session) mirror_release();
    view_session = current;
    char reply[72];
    for (unsigned i=0; i<n_events; ++i) {
        const nexa_gesture_t *g = &events[i];
        int used = snprintf(reply,sizeof(reply),"NEXA_RESP:TOUCH %lu %c %d %d %d %d\n",
                            (unsigned long)current,g->kind,g->x,g->y,g->to_x,g->to_y);
        if (used > 0 && (size_t)used < sizeof(reply)) usj_write_bytes(reply,(size_t)used);
    }
    int n = snprintf(reply,sizeof(reply),"NEXA_RESP:VIEW 1 %lu %lu\n",
                     (unsigned long)current,(unsigned long)last);
    if (n > 0 && (size_t)n < sizeof(reply)) usj_write_bytes(reply,(size_t)n);
}

static void radxa_link_task(void *arg) {
    (void)arg;
    char *line = (char *)malloc(4096);
    char *txbuf = (char *)malloc(1536);
    char *b64buf = (char *)malloc(1100);
    uint8_t *rxchunk = (uint8_t *)malloc(512);
    uint8_t *sd_dec = (uint8_t *)malloc(2800);
    if (!line || !txbuf || !b64buf || !rxchunk || !sd_dec) {
        free(line);
        free(txbuf);
        free(b64buf);
        free(rxchunk);
        free(sd_dec);
        vTaskDelete(NULL);
        return;
    }

    usb_serial_jtag_driver_config_t usj_cfg = {
        .tx_buffer_size = 4096,
        .rx_buffer_size = 8192,
    };
    if (!usb_serial_jtag_is_driver_installed()) {
        (void)usb_serial_jtag_driver_install(&usj_cfg);
    }

    size_t pos = 0;
    bool dropping = false;
    uint32_t seq_id = 1;
    uint64_t last_tx_ms = 0;
    FILE *sd_put_fp = NULL;
    uint32_t sd_put_written = 0;

    for (;;) {
        uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
        if (tick_retry && lvgl_port_lock(5)) {
            tick_retry = !resume_tick();
            lvgl_port_unlock();
        }
        poll_boot_button_lock(now_ms);

        if (!usb_serial_jtag_is_connected()) {
            if (view_session) { mirror_release(); view_session = 0; }
            clear_usb_bytes(line,pos);
            pos = 0;
            dropping = false;
            if (sd_put_fp) {
                fclose(sd_put_fp);
                sd_put_fp = NULL;
                sd_put_written = 0;
            }
            if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
            nexa_radxa_check_timeout(&s_rx_telem, now_ms, 3500U);
            bool clear = s_rx_mux && !s_rx_telem.connected && !s_rx_telem.link_ready &&
                         !s_voice_tx_active && !s_rx_q_count && !s_rx_telem.ai_busy;
            if (s_rx_mux) xSemaphoreGive(s_rx_mux);
            if (clear && !sd_put_fp) try_night(now_ms);
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        awake_until = now_ms + 5000;
        TickType_t wait_ticks = pdMS_TO_TICKS(20);
        for (int pass = 0; pass < 16; pass++) {
            int nread = usb_serial_jtag_read_bytes(rxchunk, 512, wait_ticks);
            if (nread <= 0) break;
            wait_ticks = 0;
            for (int i = 0; i < nread; i++) {
                uint8_t ch = rxchunk[i];
                if (ch == '\r' || ch == '\n') {
                    if (dropping) {
                        clear_usb_bytes(line,pos);
                        dropping = false;
                        pos = 0;
                        continue;
                    }
                    if (pos > 0) {
                        line[pos] = '\0';
                        size_t used=pos;
                        pos = 0;
                        if (!strncmp(line,"NEXA_CMD:ALPHA_",sizeof("NEXA_CMD:ALPHA_")-1)) {
                            alpha_line(line,used);
                        } else if (!strcmp(line,"NEXA_CMD:VIEW") || !strncmp(line,"MX",2)) {
                            view_line(line);
                        } else if (line[0] == '{') {
                            uint64_t rx_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
                            if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
                            s_last_usb_data_ms = rx_ms;
                            (void)nexa_radxa_parse_message(
                                line, rx_ms,
                                &s_rx_telem, s_rx_full);
                            if (s_rx_mux) xSemaphoreGive(s_rx_mux);
                        } else if (!strcmp(line, "NEXA_CMD:BOT")) {
                            char why[64];
                            int rn = snprintf(txbuf, 256,
                                "NEXA_RESP:BOT audio=%d i2c=%d gps=%d uart=%d https=%d idle=%d\n",
                                (int)es3c35p_audio_is_available(why, sizeof(why)),
                                s_hal.i2c_probe && es3c35p_board_get_i2c_bus(),
                                !!s_hal.gps_open, !!s_hal.uart_open,
                                s_hal.bot_send && s_hal.bot_result, (int)bot_transport_idle());
                            if (rn > 0 && rn < 256) usj_write_bytes(txbuf, (size_t)rn);
                        } else if (!strcmp(line, "NEXA_CMD:SLEEP")) {
                            int rn = snprintf(txbuf, 256,
                                "NEXA_RESP:SLEEP ready=%u slices=%lu ms=%llu gpio=%lu timer=%lu err=%lu fault=%u\n",
                                (unsigned)wake_ready, (unsigned long)slices, (unsigned long long)sleep_ms,
                                (unsigned long)gpio_wakes, (unsigned long)timer_wakes,
                                (unsigned long)sleep_errors, (unsigned)sleep_fault);
                            if (rn > 0 && rn < 256) usj_write_bytes(txbuf, (size_t)rn);
                        } else if (!strcmp(line, "NEXA_CMD:POWER") || !strcmp(line, "NEXA_CMD:AOD")) {
                            /* One producer (the UI) owns the filter and calibration state. */
                            if (!lvgl_port_lock(150)) {
                                const char busy[] = "NEXA_RESP:BUSY\n";
                                usj_write_bytes(busy, sizeof busy - 1);
                            } else {
                                nexa_power_status_t pwr = s_app.last_power;
                                int trim = s_app.settings.bat_cal_mv;
                                unsigned mode = s_app.settings.aod_mode;
                                unsigned idle = s_app.idle_mode;
                                unsigned locked = s_app.wake_guard.asleep;
                                uint64_t age = s_hal.monotonic_ms(s_hal.ctx) - s_app.last_power_poll_ms;
                                lvgl_port_unlock();
                                int rn;
                                if (!strcmp(line, "NEXA_CMD:AOD")) {
                                    rn = snprintf(txbuf, 256,
                                        "NEXA_RESP:AOD fw=%s mode=%u lock=%u idle=%u pre=%ld trim=%d mv=%ld pct=%u valid=%u curve=%u age=%llu\n",
                                        NEXA_FW_VERSION, mode, locked, idle, (long)pwr.before_trim_mv, trim,
                                        (long)pwr.vbat_mv, (unsigned)pwr.est_pct, (unsigned)pwr.vbat_valid,
                                        (unsigned)pwr.adc_calibrated, (unsigned long long)age);
                                } else {
                                    rn = snprintf(txbuf, 256,
                                        "NEXA_RESP:POWER vbat=%ld raw=%ld cal=%d pct=%u usb=%d ext=%d led=%d\n",
                                        (long)pwr.vbat_mv, (long)pwr.adc_raw, trim, (unsigned)pwr.est_pct,
                                        pwr.usb_connected, pwr.ext_power_inferred,
                                        (int)nexa_power_compute_led(&pwr, NULL, NULL, NULL));
                                }
                                if (rn > 0 && rn < 256) usj_write_bytes(txbuf, (size_t)rn);
                            }
                        } else if (strcmp(line, "NEXA_CMD:SD_LIST") == 0) {
                            mark_usb_data_now();
                            nexa_dir_entry_t *ents = (nexa_dir_entry_t *)calloc(16, sizeof(nexa_dir_entry_t));
                            size_t cnt = 0;
                            nexa_err_t err = (ents && s_hal.sd_list_dir)
                                                 ? s_hal.sd_list_dir(s_hal.ctx, "/", ents, 16, &cnt)
                                                 : NEXA_ERR_UNAVAILABLE;
                            free(ents);
                            nexa_sd_info_t info = {0};
                            if (s_hal.sd_stat_info) (void)s_hal.sd_stat_info(s_hal.ctx, &info);
                            int rn = snprintf(txbuf, 1024,
                                              "NEXA_RESP:SD_LIST err=%d count=%u free=%uMB total=%uMB\n",
                                              (int)err, (unsigned)cnt, (unsigned)info.free_mb, (unsigned)info.total_mb);
                            if (rn > 0) usj_write_bytes(txbuf, (size_t)rn);
                        } else if (strncmp(line, "NEXA_CMD:SD_STAT ", 17) == 0) {
                            mark_usb_data_now();
                            const char *rel = line + 17;
                            if (!is_safe_maps_path(rel) || !es3c35p_sd_is_mounted()) {
                                usj_write_bytes("NEXA_RESP:ERR\n", 14);
                            } else {
                                char full[160];
                                snprintf(full, sizeof(full), "%s%s", ES3C35P_SD_MOUNT_POINT, rel);
                                struct stat st;
                                if (stat(full, &st) == 0 && !S_ISDIR(st.st_mode)) {
                                    int rn = snprintf(txbuf, 128, "NEXA_RESP:STAT %lu\n", (unsigned long)st.st_size);
                                    if (rn > 0) usj_write_bytes(txbuf, (size_t)rn);
                                } else {
                                    usj_write_bytes("NEXA_RESP:MISSING\n", 18);
                                }
                            }
                        } else if (strncmp(line, "NEXA_CMD:CITY_NEXT ", 19) == 0) {
                            mark_usb_data_now();
                            uint32_t next = 0;
                            if (!sd_put_fp && es3c35p_sd_is_mounted()) next = city_next(line + 19, sd_dec);
                            int rn = snprintf(txbuf, 128, "NEXA_RESP:CITY AT %lu\n", (unsigned long)next);
                            if (rn > 0) usj_write_bytes(txbuf, (size_t)rn);
                        } else if (strcmp(line, "NEXA_CMD:CITY_BEGIN") == 0) {
                            mark_usb_data_now();
                            if (!sd_put_fp && es3c35p_sd_is_mounted() && (sd_put_fp = city_create())) {
                                sd_put_written = 0;
                                (void)setvbuf(sd_put_fp, NULL, _IOFBF, 16384);
                                usj_write_bytes("NEXA_RESP:CITY READY\n", 21);
                            } else usj_write_bytes("NEXA_RESP:ERR\n", 14);
                        } else if (strcmp(line, "NEXA_CMD:CITY_HASH") == 0) {
                            mark_usb_data_now();
                            char hex[65];
                            if (!sd_put_fp && es3c35p_sd_is_mounted() && city_hash(sd_dec, hex)) {
                                int rn = snprintf(txbuf, 128, "NEXA_RESP:CITY %s\n", hex);
                                if (rn > 0) usj_write_bytes(txbuf, (size_t)rn);
                            } else usj_write_bytes("NEXA_RESP:ERR\n", 14);
                        } else if (strncmp(line, "NEXA_CMD:SD_PUT_BEGIN ", 22) == 0) {
                            mark_usb_data_now();
                            if (sd_put_fp) {
                                fclose(sd_put_fp);
                                sd_put_fp = NULL;
                            }
                            sd_put_written = 0;
                            char rel[104] = {0};
                            unsigned long expected = 0;
                            if (sscanf(line + 22, "%103s %lu", rel, &expected) >= 1 &&
                                is_safe_maps_path(rel) && es3c35p_sd_is_mounted()) {
                                char full[160];
                                snprintf(full, sizeof(full), "%s%s", ES3C35P_SD_MOUNT_POINT, rel);
                                ensure_sd_parent_dirs(full);
                                sd_put_fp = fopen(full, "wb");
                                if (sd_put_fp) {
                                    (void)setvbuf(sd_put_fp, NULL, _IOFBF, 16384);
                                    usj_write_bytes("NEXA_RESP:OK\n", 13);
                                } else {
                                    usj_write_bytes("NEXA_RESP:ERR\n", 14);
                                }
                            } else {
                                usj_write_bytes("NEXA_RESP:ERR\n", 14);
                            }
                        } else if (strncmp(line, "NEXA_CMD:SD_PUT_CHUNK ", 22) == 0) {
                            mark_usb_data_now();
                            if (!sd_put_fp) {
                                usj_write_bytes("NEXA_RESP:ERR\n", 14);
                            } else {
                                int dlen = b64_decode_buf(line + 22, sd_dec, 2800);
                                if (dlen > 0 && fwrite(sd_dec, 1, (size_t)dlen, sd_put_fp) == (size_t)dlen) {
                                    sd_put_written += (uint32_t)dlen;
                                    usj_write_bytes("NEXA_RESP:OK\n", 13);
                                } else {
                                    fclose(sd_put_fp);
                                    sd_put_fp = NULL;
                                    usj_write_bytes("NEXA_RESP:ERR\n", 14);
                                }
                            }
                        } else if (strcmp(line, "NEXA_CMD:SD_PUT_END") == 0) {
                            mark_usb_data_now();
                            if (sd_put_fp) {
                                int rc = fclose(sd_put_fp);
                                sd_put_fp = NULL;
                                if (rc == 0) {
                                    int rn = snprintf(txbuf, 128, "NEXA_RESP:OK %lu\n", (unsigned long)sd_put_written);
                                    if (rn > 0) usj_write_bytes(txbuf, (size_t)rn);
                                } else {
                                    usj_write_bytes("NEXA_RESP:ERR\n", 14);
                                }
                            } else {
                                usj_write_bytes("NEXA_RESP:ERR\n", 14);
                            }
                            sd_put_written = 0;
                        }
                        clear_usb_bytes(line,used);
                    }
                } else if (pos + 1 < 4096U) {
                    line[pos++] = (char)ch;
                } else {
                    /* Never interpret a truncated command or telemetry frame. */
                    dropping = true;
                }
            }
            clear_usb_bytes(rxchunk,(size_t)nread);
            if (nread < 512) break;
        }

        now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
        bool link_ready = false;
        bool probe_now = false;
        rx_req_t req = {0};

        if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
        nexa_radxa_check_timeout(&s_rx_telem, now_ms, 3500U);
        link_ready = s_rx_telem.link_ready;
        probe_now = s_rx_probe_now;
        s_rx_probe_now = false;
        if (s_rx_q_count > 0) {
            req = s_rx_q[s_rx_q_head];
            s_rx_q_head = (uint8_t)((s_rx_q_head + 1U) % RX_Q_CAP);
            s_rx_q_count--;
        }
        if (s_rx_mux) xSemaphoreGive(s_rx_mux);

        size_t flen = 0;
        if (link_ready && req.type != RX_REQ_NONE) {
            switch (req.type) {
                case RX_REQ_POWER:
                    flen = nexa_radxa_build_power_req(seq_id++, req.arg1, txbuf, 1536);
                    break;
                case RX_REQ_AI:
                    flen = nexa_radxa_build_ai_req_ex(
                        seq_id++, req.arg1, req.flag, (strcmp(req.arg2, "rw") == 0), txbuf, 1536);
                    break;
                case RX_REQ_AI_CANCEL:
                    flen = nexa_radxa_build_ai_cancel_req(seq_id++, txbuf, 1536);
                    break;
                case RX_REQ_WIFI_SCAN:
                    flen = nexa_radxa_build_net_wifi_scan_req(seq_id++, txbuf, 1024);
                    break;
                case RX_REQ_WIFI_CONNECT:
                    flen = nexa_radxa_build_net_wifi_connect_req(seq_id++, req.arg1, req.arg2, txbuf, 1024);
                    break;
                case RX_REQ_WIFI_DISC:
                    flen = nexa_radxa_build_net_wifi_disconnect_req(seq_id++, txbuf, 1024);
                    break;
                case RX_REQ_WIFI_POWER:
                    flen = nexa_radxa_build_net_wifi_power_req(seq_id++, req.flag, txbuf, 1024);
                    break;
                case RX_REQ_BT_STATUS:
                    flen = nexa_radxa_build_net_bt_status_req(seq_id++, txbuf, 1024);
                    break;
                case RX_REQ_BT_SCAN:
                    flen = nexa_radxa_build_net_bt_scan_req(seq_id++, txbuf, 1024);
                    break;
                case RX_REQ_BT_ACTION:
                    flen = nexa_radxa_build_net_bt_action_req(seq_id++, req.arg1, req.arg2, txbuf, 1024);
                    break;
                case RX_REQ_TASKS:
                    flen = nexa_radxa_build_tasks_req(seq_id++, req.arg1, txbuf, 1024);
                    break;
                case RX_REQ_TASKS_ACT:
                    flen = nexa_radxa_build_tasks_action_req(seq_id++, req.arg1, req.arg2, txbuf, 1024);
                    break;
                case RX_REQ_FILES_LIST:
                    flen = nexa_radxa_build_files_list_req(seq_id++, req.arg1, txbuf, 1024);
                    break;
                case RX_REQ_FILES_READ:
                    flen = nexa_radxa_build_files_read_req(seq_id++, req.arg1, txbuf, 1024);
                    break;
                default:
                    break;
            }
        } else if (!link_ready && !sd_put_fp && (probe_now || (now_ms - last_tx_ms) >= 1500ULL)) {
            flen = nexa_radxa_build_hello_req(seq_id++, txbuf, 1024);
            last_tx_ms = now_ms;
        } else if (link_ready && !sd_put_fp && (probe_now || (now_ms - last_tx_ms) >= 1000ULL)) {
            flen = nexa_radxa_build_status_req(seq_id++, txbuf, 1024);
            last_tx_ms = now_ms;
        }

        if (flen > 0) {
            usj_write_bytes(txbuf, flen);
        }

        if (link_ready) {
            bool vtx = false;
            uint8_t vstage = 0;
            const uint8_t *vptr = NULL;
            uint32_t vtot = 0, voff = 0, vseq = 0;
            char vlang[8] = "vi";
            bool vagent = false;

            if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
            vtx = s_voice_tx_active;
            vstage = s_voice_tx_stage;
            vptr = s_voice_tx_ptr;
            vtot = s_voice_tx_total;
            voff = s_voice_tx_off;
            vseq = s_voice_tx_chunk_seq;
            snprintf(vlang, sizeof(vlang), "%s", s_voice_tx_lang);
            vagent = s_voice_tx_agent;
            if (s_rx_mux) xSemaphoreGive(s_rx_mux);

            if (vtx && vptr) {
                if (vstage == 0) {
                    size_t bn = nexa_radxa_build_ai_voice_begin_req(
                        seq_id++, 16000U, vtot, vlang, vagent, txbuf, 1536);
                    if (bn > 0) usj_write_bytes(txbuf, bn);
                    if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
                    s_voice_tx_stage = 1;
                    if (s_rx_mux) xSemaphoreGive(s_rx_mux);
                } else if (vstage == 1) {
                    for (int k = 0; k < 3 && voff < vtot; k++) {
                        uint32_t rem = vtot - voff;
                        uint32_t take = (rem > 768U) ? 768U : rem;
                        (void)nexa_base64_encode(vptr + voff, take, b64buf, 1100);
                        size_t cn = nexa_radxa_build_ai_voice_chunk_req(
                            seq_id++, vseq, b64buf, txbuf, 1536);
                        if (cn > 0) usj_write_bytes(txbuf, cn);
                        voff += take;
                        vseq++;
                    }
                    if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
                    s_voice_tx_off = voff;
                    s_voice_tx_chunk_seq = vseq;
                    if (s_rx_full && vtot > 0U) {
                        uint32_t pct = (voff * 100U) / vtot;
                        snprintf(s_rx_full->ai_stage, sizeof(s_rx_full->ai_stage),
                                 "Uploading voice %u%%...", (unsigned)pct);
                        s_rx_full->ai_seq++;
                    }
                    if (voff >= vtot) {
                        s_voice_tx_stage = 2;
                    }
                    if (s_rx_mux) xSemaphoreGive(s_rx_mux);
                } else {
                    size_t en = nexa_radxa_build_ai_voice_end_req(seq_id++, vseq, txbuf, 1536);
                    if (en > 0) usj_write_bytes(txbuf, en);
                    if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
                    s_voice_tx_active = false;
                    if (s_rx_full) {
                        snprintf(s_rx_full->ai_stage, sizeof(s_rx_full->ai_stage), "STT processing...");
                        s_rx_full->ai_seq++;
                    }
                    if (s_rx_mux) xSemaphoreGive(s_rx_mux);
                }
            }
        }
    }
}

void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret != ESP_OK) {
        /* A full or newer partition may contain user data. Leave it intact.
         * The HAL already tolerates nvs_open failing and uses RAM defaults. */
        ESP_LOGE(TAG, "NVS unavailable (%s), keeping existing data", esp_err_to_name(ret));
    }

    i2c_master_bus_handle_t i2c_bus = NULL;
    ESP_ERROR_CHECK(es3c35p_board_init_i2c(&i2c_bus));

    lv_display_t *disp = NULL;
    ESP_ERROR_CHECK(es3c35p_display_init(&disp));

    /* Optional / non-fatal peripherals degrade gracefully */
    (void)es3c35p_touch_init(i2c_bus, disp, on_touch_activity_cb, NULL);
    (void)es3c35p_led_init();
    (void)es3c35p_sd_mount();
    (void)es3c35p_audio_init(i2c_bus);

    s_rx_mux = xSemaphoreCreateMutex();
    s_rx_full = (nexa_radxa_full_t *)heap_caps_calloc(1, sizeof(nexa_radxa_full_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_rx_full) {
        s_rx_full = (nexa_radxa_full_t *)calloc(1, sizeof(nexa_radxa_full_t));
    }
    if (s_rx_full) {
        snprintf(s_rx_full->term_cwd, sizeof(s_rx_full->term_cwd), "~");
        snprintf(s_rx_full->files_path, sizeof(s_rx_full->files_path), "/home/radxa");
    }
    snprintf(s_rx_telem.status_msg, sizeof(s_rx_telem.status_msg), "Waiting for Radxa USB link...");
    nexa_esp_hal_init(&s_hal);

    lvgl_port_lock(0);
    nexa_ui_init(&s_app, &s_hal);
    nexa_power_status_t pst = s_app.last_power;
    s_ui_ready = true;
    lvgl_port_unlock();


    nexa_device_info_t info = {0};
    s_hal.get_device_info(s_hal.ctx, &info);
    uint32_t dma_max_kb = (uint32_t)(info.heap_largest_dma_bytes / 1024U);
    ESP_LOGI(TAG,
             "NEXA ONE Standard v%s booted | CPU=%uMHz | Reset=%s | Heap=%uKB (DMA=%uKB) | PSRAM=%uKB | Flash=%uMB | Touch=%s | SD=%s | Audio=%s | I2C=P4",
             info.fw_version,
             (unsigned)info.cpu_freq_mhz,
             info.reset_reason ? info.reset_reason : "Unknown",
             (unsigned)(info.heap_free_bytes / 1024U),
             (unsigned)dma_max_kb,
             (unsigned)(info.psram_total_bytes / 1024U),
             (unsigned)(info.flash_size_bytes / (1024U * 1024U)),
             info.touch_available ? "OK" : "MISSING",
             info.sd_mounted ? "OK" : "MISSING",
             info.audio_available ? "OK" : "UNAVAILABLE");
    ESP_LOGI(TAG,
             "Power: VBAT=%ldmV (raw=%ld cal=%s est=%u%% full=%s low=%s) | USB=%s | CHRG_HW=%s",
             (long)pst.vbat_mv,
             (long)pst.adc_raw,
             pst.adc_calibrated ? "YES" : "NO",
             (unsigned)pst.est_pct,
             pst.battery_full ? "YES" : "NO",
             pst.low_battery ? "YES" : "NO",
             pst.usb_connected ? "CONNECTED" : "DISCONNECTED",
             pst.charging_hw_available ? "YES" : "N/A");
    fflush(stdout);
    esp_log_level_set("*", ESP_LOG_ERROR);

    gpio_config_t boot_btn_cfg = {
        .pin_bit_mask = 1ULL << GPIO_NUM_0,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    bool boot_ready = gpio_config(&boot_btn_cfg) == ESP_OK;
    gpio_config_t irq = boot_btn_cfg;
    irq.pin_bit_mask = 1ULL << ES3C35P_TOUCH_PIN_INT;
    wake_ready = boot_ready && gpio_config(&irq) == ESP_OK && es3c35p_touch_is_available();
    awake_until = mono_ms() + 5000;

    xTaskCreatePinnedToCore(radxa_link_task, "radxa_link", 6144, NULL, 2, NULL, 0);
}