#include "es3c35p_board.h"
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nexa/hal.h"
#include "nexa/radxa_proto.h"
#include "nexa_ui/ui_app.h"
#include "nvs_flash.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern void nexa_esp_hal_init(nexa_hal_t *hal);

static const char *TAG = "nexa_main";
static nexa_hal_t s_hal;
static nexa_ui_app_t s_app;
static volatile bool s_ui_ready = false;

static bool on_touch_activity_cb(bool pressed, void *user_ctx) {
    (void)user_ctx;
    if (!s_ui_ready) return true;
    /* Called from LVGL task context while LVGL lock is held */
    uint64_t now = s_hal.monotonic_ms(s_hal.ctx);
    bool sleep_changed = false;
    bool pass_to_ui = true;
    nexa_wake_guard_process(&s_app.wake_guard, now,
                            s_app.settings.screen_timeout_sec,
                            pressed, &sleep_changed, &pass_to_ui);
    if (sleep_changed) {
        if (s_app.wake_guard.asleep) {
            lv_obj_clear_flag(s_app.sleep_overlay, LV_OBJ_FLAG_HIDDEN);
            if (s_hal.set_backlight) s_hal.set_backlight(s_hal.ctx, 0);
        } else {
            lv_obj_add_flag(s_app.sleep_overlay, LV_OBJ_FLAG_HIDDEN);
            if (s_hal.set_backlight) s_hal.set_backlight(s_hal.ctx, s_app.settings.brightness_pct);
        }
    }
    return pass_to_ui;
}

typedef enum {
    RX_REQ_NONE = 0,
    RX_REQ_POWER,
    RX_REQ_AI,
    RX_REQ_AI_CANCEL,
    RX_REQ_TERM,
    RX_REQ_TERM_INPUT,
    RX_REQ_TERM_INT,
    RX_REQ_TERM_CLEAR,
    RX_REQ_TERM_SYNC,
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
    uint32_t bytes = 0;
    const uint8_t *ptr = NULL;
    (void)es3c35p_audio_voice_stop(&bytes);
    es3c35p_audio_voice_get_buffer(&ptr, &bytes);
    if (!ptr || bytes < 3200U) {
        if (s_rx_mux && s_rx_full) {
            xSemaphoreTake(s_rx_mux, portMAX_DELAY);
            snprintf(s_rx_full->ai_error, sizeof(s_rx_full->ai_error), "Voice clip too short (<0.1s)");
            s_rx_full->ai_seq++;
            xSemaphoreGive(s_rx_mux);
        }
        return NEXA_ERR_INVALID_ARG;
    }

    if (!s_rx_mux) return NEXA_ERR_UNAVAILABLE;
    xSemaphoreTake(s_rx_mux, portMAX_DELAY);
    if (!s_rx_telem.link_ready) {
        xSemaphoreGive(s_rx_mux);
        return NEXA_ERR_UNAVAILABLE;
    }
    if (s_voice_tx_active || s_rx_telem.ai_busy) {
        xSemaphoreGive(s_rx_mux);
        return NEXA_ERR_BUSY;
    }
    s_voice_tx_ptr = ptr;
    s_voice_tx_total = bytes;
    s_voice_tx_off = 0;
    s_voice_tx_chunk_seq = 0;
    s_voice_tx_stage = 0;
    snprintf(s_voice_tx_lang, sizeof(s_voice_tx_lang), "%s", (lang && lang[0]) ? lang : "vi");
    s_voice_tx_agent = agent_mode;
    s_voice_tx_active = true;

    s_rx_telem.ai_busy = true;
    if (s_rx_full) {
        s_rx_full->ai_busy = true;
        s_rx_full->ai_agent_mode = agent_mode;
        s_rx_full->ai_error[0] = '\0';
        snprintf(s_rx_full->ai_prompt, sizeof(s_rx_full->ai_prompt), "(Voice %s)", s_voice_tx_lang);
        snprintf(s_rx_full->ai_stage, sizeof(s_rx_full->ai_stage), "Uploading voice...");
        s_rx_full->ai_seq++;
    }
    xSemaphoreGive(s_rx_mux);
    return NEXA_OK;
}

nexa_err_t nexa_esp_radxa_term_exec(const char *cmd) {
    if (!cmd || cmd[0] == '\0') return NEXA_ERR_INVALID_ARG;
    nexa_err_t err = enqueue_rx_req(RX_REQ_TERM, false, cmd, NULL);
    if (err == NEXA_OK && s_rx_mux) {
        xSemaphoreTake(s_rx_mux, portMAX_DELAY);
        s_rx_telem.term_busy = true;
        if (s_rx_full) {
            s_rx_full->term_busy = true;
            snprintf(s_rx_full->term_last_cmd, sizeof(s_rx_full->term_last_cmd), "%s", cmd);
        }
        xSemaphoreGive(s_rx_mux);
    }
    return err;
}

nexa_err_t nexa_esp_radxa_term_input(const char *data) {
    if (!data || data[0] == '\0') return NEXA_ERR_INVALID_ARG;
    return enqueue_rx_req(RX_REQ_TERM_INPUT, false, data, NULL);
}

nexa_err_t nexa_esp_radxa_term_interrupt(void) {
    return enqueue_rx_req(RX_REQ_TERM_INT, false, NULL, NULL);
}

nexa_err_t nexa_esp_radxa_term_clear(void) {
    nexa_err_t err = enqueue_rx_req(RX_REQ_TERM_CLEAR, false, NULL, NULL);
    if (err == NEXA_OK && s_rx_mux) {
        xSemaphoreTake(s_rx_mux, portMAX_DELAY);
        if (s_rx_full) {
            s_rx_full->term_out[0] = '\0';
            s_rx_full->term_last_cmd[0] = '\0';
            s_rx_full->term_seq++;
        }
        xSemaphoreGive(s_rx_mux);
    }
    return err;
}

nexa_err_t nexa_esp_radxa_term_sync(void) {
    return enqueue_rx_req(RX_REQ_TERM_SYNC, false, NULL, NULL);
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

static void radxa_link_task(void *arg) {
    (void)arg;
    char *line = (char *)malloc(4096);
    char *txbuf = (char *)malloc(1536);
    char *b64buf = (char *)malloc(1100);
    uint8_t *rxchunk = (uint8_t *)malloc(512);
    if (!line || !txbuf || !b64buf || !rxchunk) {
        free(line);
        free(txbuf);
        free(b64buf);
        free(rxchunk);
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
    uint32_t seq_id = 1;
    uint64_t last_tx_ms = 0;

    for (;;) {
        uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);

        if (!usb_serial_jtag_is_connected()) {
            pos = 0;
            if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
            nexa_radxa_check_timeout(&s_rx_telem, now_ms, 3500U);
            if (s_rx_mux) xSemaphoreGive(s_rx_mux);
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        TickType_t wait_ticks = pdMS_TO_TICKS(20);
        for (int pass = 0; pass < 8; pass++) {
            int nread = usb_serial_jtag_read_bytes(rxchunk, 512, wait_ticks);
            if (nread <= 0) break;
            wait_ticks = 0;
            for (int i = 0; i < nread; i++) {
                uint8_t ch = rxchunk[i];
                if (ch == '\r' || ch == '\n') {
                    if (pos > 0) {
                        line[pos] = '\0';
                        pos = 0;
                        if (line[0] == '{') {
                            if (s_rx_mux) xSemaphoreTake(s_rx_mux, portMAX_DELAY);
                            (void)nexa_radxa_parse_message(
                                line, (uint64_t)(esp_timer_get_time() / 1000LL),
                                &s_rx_telem, s_rx_full);
                            if (s_rx_mux) xSemaphoreGive(s_rx_mux);
                        } else if (strcmp(line, "NEXA_CMD:FORMAT_SD") == 0) {
                            nexa_err_t err = s_hal.sd_clean_all ? s_hal.sd_clean_all(s_hal.ctx, NULL) : NEXA_ERR_UNAVAILABLE;
                            nexa_sd_info_t info = {0};
                            if (s_hal.sd_stat_info) (void)s_hal.sd_stat_info(s_hal.ctx, &info);
                            int rn = (err == NEXA_OK)
                                ? snprintf(txbuf, 1024, "NEXA_RESP:FORMAT_SD_OK free=%uMB total=%uMB\n",
                                           (unsigned)info.free_mb, (unsigned)info.total_mb)
                                : snprintf(txbuf, 1024, "NEXA_RESP:FORMAT_SD_ERR code=%d\n", (int)err);
                            if (rn > 0) usj_write_bytes(txbuf, (size_t)rn);
                        } else if (strcmp(line, "NEXA_CMD:SD_LIST") == 0) {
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
                        }
                    }
                } else if (pos + 1 < 4096U) {
                    line[pos++] = (char)ch;
                }
            }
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
                case RX_REQ_TERM:
                    flen = nexa_radxa_build_term_req(seq_id++, req.arg1, txbuf, 1024);
                    break;
                case RX_REQ_TERM_INPUT:
                    flen = nexa_radxa_build_term_input_req(seq_id++, req.arg1, txbuf, 1024);
                    break;
                case RX_REQ_TERM_INT:
                    flen = nexa_radxa_build_term_interrupt_req(seq_id++, txbuf, 1024);
                    break;
                case RX_REQ_TERM_CLEAR:
                    flen = nexa_radxa_build_term_clear_req(seq_id++, txbuf, 1024);
                    break;
                case RX_REQ_TERM_SYNC:
                    flen = nexa_radxa_build_term_sync_req(seq_id++, txbuf, 1024);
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
        } else if (!link_ready && (probe_now || (now_ms - last_tx_ms) >= 1500ULL)) {
            flen = nexa_radxa_build_hello_req(seq_id++, txbuf, 1024);
            last_tx_ms = now_ms;
        } else if (link_ready && (probe_now || (now_ms - last_tx_ms) >= 1000ULL)) {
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
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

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
    s_ui_ready = true;
    lvgl_port_unlock();

    nexa_device_info_t info = {0};
    s_hal.get_device_info(s_hal.ctx, &info);
    uint32_t dma_max_kb = (uint32_t)(heap_caps_get_largest_free_block(
        MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) / 1024U);
    ESP_LOGI(TAG, "NEXA ONE Standard v%s booted | Heap=%uKB | DMA_max=%uKB | PSRAM=%uKB | Flash=%uMB | SD=%s | Audio=%s",
             info.fw_version,
             (unsigned)(info.heap_free_bytes / 1024U),
             (unsigned)dma_max_kb,
             (unsigned)(info.psram_total_bytes / 1024U),
             (unsigned)(info.flash_size_bytes / (1024U * 1024U)),
             info.sd_mounted ? "OK" : "MISSING",
             info.audio_available ? "OK" : "UNAVAILABLE");
    fflush(stdout);
    esp_log_level_set("*", ESP_LOG_ERROR);

    xTaskCreatePinnedToCore(radxa_link_task, "radxa_link", 6144, NULL, 2, NULL, 0);
}
