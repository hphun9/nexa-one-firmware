#include "es3c35p_board.h"
#include "es3c35p_pins.h"
#include "esp_flash.h"
#include "esp_pm.h"
#include "esp_heap_caps.h"
#include "esp_private/esp_clk.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nexa/companion.h"
#include "nexa/hal.h"
#include "nexa/power_mgr.h"
#include "nexa/radxa_proto.h"
#include "nvs.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    nvs_handle_t nvs;
    bool nvs_open_ok;
} esp_hal_ctx_t;

typedef enum {
    SD_OP_RETRY_MOUNT = 1,
    SD_OP_STAT,
    SD_OP_LIST,
    SD_OP_READ,
    SD_OP_EXISTS,
    SD_OP_MKDIR,
    SD_OP_DELETE,
    SD_OP_CLEAN_ALL
} sd_op_type_t;

typedef struct {
    sd_op_type_t type;
    const char *path;
    nexa_sd_info_t *stat_out;
    nexa_dir_entry_t *entries;
    size_t max_entries;
    size_t *out_count;
    size_t offset;
    uint8_t *buf;
    size_t len;
    size_t *out_read;
    uint32_t *out_total;
    bool *out_exists;
    uint32_t *out_deleted;
    nexa_err_t result;
    SemaphoreHandle_t done_sem;
} sd_req_t;

static esp_hal_ctx_t s_hal_ctx = {0};
static QueueHandle_t s_sd_queue = NULL;
static SemaphoreHandle_t s_sd_call_mux = NULL;
static SemaphoreHandle_t s_sd_done_sem = NULL;
static sd_req_t s_sd_req = {0};

/* All SD worker requests retain this mutex through the completion signal. */
bool nexa_esp_sd_try_idle(void) {
    return s_sd_call_mux && xSemaphoreTake(s_sd_call_mux, 0) == pdTRUE;
}
void nexa_esp_sd_end_idle(void) { xSemaphoreGive(s_sd_call_mux); }

static void build_sd_path(const char *rel, char *out, size_t len) {
    if (!rel || strcmp(rel, "/") == 0) {
        snprintf(out, len, "%s", ES3C35P_SD_MOUNT_POINT);
    } else if (rel[0] == '/') {
        snprintf(out, len, "%s%.250s", ES3C35P_SD_MOUNT_POINT, rel);
    } else {
        snprintf(out, len, "%s/%.250s", ES3C35P_SD_MOUNT_POINT, rel);
    }
}

static nexa_err_t do_sd_stat(nexa_sd_info_t *out) {
    if (!out) return NEXA_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (!es3c35p_sd_is_mounted()) return NEXA_ERR_NO_SD;
    if (es3c35p_sd_stat(&out->total_mb, &out->free_mb) != ESP_OK) {
        return NEXA_ERR_NO_SD;
    }
    out->mounted = true;
    return NEXA_OK;
}

static nexa_err_t do_sd_list(const char *path, nexa_dir_entry_t *entries,
                             size_t max_entries, size_t *out_count) {
    if (!es3c35p_sd_is_mounted()) return NEXA_ERR_NO_SD;
    char full_dir[272];
    build_sd_path(path, full_dir, sizeof(full_dir));
    DIR *d = opendir(full_dir);
    if (!d) {
        if (errno == EIO || errno == ENODEV) {
            es3c35p_sd_unmount();
            return NEXA_ERR_NO_SD;
        }
        return NEXA_ERR_NOT_FOUND;
    }
    size_t n = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && n < max_entries) {
        if (ent->d_name[0] == '.') continue;
        char full_ent[544];
        snprintf(full_ent, sizeof(full_ent), "%.270s/%.255s", full_dir, ent->d_name);
        struct stat st;
        if (stat(full_ent, &st) != 0) continue;
        snprintf(entries[n].name, sizeof(entries[n].name), "%.95s", ent->d_name);
        entries[n].is_dir = S_ISDIR(st.st_mode);
        entries[n].size_bytes = entries[n].is_dir ? 0 : (uint32_t)st.st_size;
        n++;
    }
    closedir(d);
    *out_count = n;
    return NEXA_OK;
}

static nexa_err_t do_sd_read(const char *path, size_t offset, uint8_t *buf,
                             size_t len, size_t *out_read, uint32_t *out_total) {
    if (!es3c35p_sd_is_mounted()) return NEXA_ERR_NO_SD;
    char full[272];
    build_sd_path(path, full, sizeof(full));
    struct stat st;
    if (stat(full, &st) != 0) {
        if (errno == EIO || errno == ENODEV) {
            es3c35p_sd_unmount();
            return NEXA_ERR_NO_SD;
        }
        return NEXA_ERR_NOT_FOUND;
    }
    if (out_total) *out_total = (uint32_t)st.st_size;
    FILE *f = fopen(full, "rb");
    if (!f) return NEXA_ERR_IO;
    if (offset > 0) fseek(f, (long)offset, SEEK_SET);
    *out_read = fread(buf, 1, len, f);
    fclose(f);
    return NEXA_OK;
}

static bool is_safe_sd_rel_path(const char *path) {
    if (!path || path[0] == '\0' || strcmp(path, "/") == 0) return false;
    if (strchr(path, '\\') != NULL) return false;
    const char *p = path;
    while (*p) {
        while (*p == '/') p++;
        if (*p == '\0') break;
        const char *seg = p;
        while (*p && *p != '/') p++;
        size_t slen = (size_t)(p - seg);
        if ((slen == 1 && seg[0] == '.') ||
            (slen == 2 && seg[0] == '.' && seg[1] == '.')) {
            return false;
        }
    }
    return true;
}

static nexa_err_t rm_rf_internal(const char *full_path, int depth,
                                 uint32_t *deleted_count, uint32_t *visited) {
    if (depth > 8 || *visited >= 4096U) {
        return NEXA_ERR_FULL;
    }
    (*visited)++;
    if (((*visited) & 0x0FU) == 0U) {
        vTaskDelay(1);
    }

    struct stat st;
    if (stat(full_path, &st) != 0) {
        if (errno == EIO || errno == ENODEV) {
            es3c35p_sd_unmount();
            return NEXA_ERR_NO_SD;
        }
        return (errno == ENOENT) ? NEXA_ERR_NOT_FOUND : NEXA_ERR_IO;
    }

    if (!S_ISDIR(st.st_mode)) {
        if (unlink(full_path) == 0) {
            if (deleted_count) (*deleted_count)++;
            return NEXA_OK;
        }
        if (errno == EIO || errno == ENODEV) {
            es3c35p_sd_unmount();
            return NEXA_ERR_NO_SD;
        }
        return NEXA_ERR_IO;
    }

    char *child = (char *)malloc(544);
    if (!child) return NEXA_ERR_IO;

    nexa_err_t err = NEXA_OK;
    for (int pass = 0; pass < 3; pass++) {
        DIR *d = opendir(full_path);
        if (!d) {
            if (errno == EIO || errno == ENODEV) {
                es3c35p_sd_unmount();
                err = NEXA_ERR_NO_SD;
            } else {
                err = NEXA_ERR_IO;
            }
            break;
        }
        uint32_t before = deleted_count ? *deleted_count : 0;
        bool had_entries = false;
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
                continue;
            }
            had_entries = true;
            snprintf(child, 544, "%.270s/%.255s", full_path, ent->d_name);
            nexa_err_t sub_err = rm_rf_internal(child, depth + 1, deleted_count, visited);
            if (sub_err == NEXA_ERR_NO_SD) {
                err = NEXA_ERR_NO_SD;
                break;
            }
        }
        closedir(d);
        if (err == NEXA_ERR_NO_SD || !had_entries) {
            break;
        }
        if (deleted_count && *deleted_count == before) {
            break;
        }
    }
    free(child);

    if (err == NEXA_ERR_NO_SD) return NEXA_ERR_NO_SD;
    if (rmdir(full_path) == 0) {
        if (deleted_count) (*deleted_count)++;
        return NEXA_OK;
    }
    if (errno == EIO || errno == ENODEV) {
        es3c35p_sd_unmount();
        return NEXA_ERR_NO_SD;
    }
    return NEXA_ERR_IO;
}

static nexa_err_t ensure_audio_idle_for_sd_write(void) {
    nexa_rec_status_t rec = {0};
    es3c35p_audio_get_record_status(&rec);
    if (rec.active) {
        return NEXA_ERR_BUSY;
    }
    if (es3c35p_audio_is_playing()) {
        es3c35p_audio_stop_play();
    }
    return NEXA_OK;
}

static nexa_err_t do_sd_delete(const char *path) {
    if (!es3c35p_sd_is_mounted()) return NEXA_ERR_NO_SD;
    if (!is_safe_sd_rel_path(path)) return NEXA_ERR_INVALID_ARG;
    nexa_err_t busy_err = ensure_audio_idle_for_sd_write();
    if (busy_err != NEXA_OK) return busy_err;

    char full[272];
    build_sd_path(path, full, sizeof(full));
    if (strlen(full) <= strlen(ES3C35P_SD_MOUNT_POINT) + 1U) {
        return NEXA_ERR_INVALID_ARG;
    }
    uint32_t deleted = 0;
    uint32_t visited = 0;
    return rm_rf_internal(full, 0, &deleted, &visited);
}

static nexa_err_t do_sd_clean_all(uint32_t *out_deleted) {
    if (out_deleted) *out_deleted = 0;
    if (!es3c35p_sd_is_mounted()) return NEXA_ERR_NO_SD;
    nexa_err_t busy_err = ensure_audio_idle_for_sd_write();
    if (busy_err != NEXA_OK) return busy_err;

    esp_err_t ferr = es3c35p_sd_format();
    if (ferr == ESP_OK) {
        return NEXA_OK;
    }
    return es3c35p_sd_is_mounted() ? NEXA_ERR_IO : NEXA_ERR_NO_SD;
}

static void sd_worker_task(void *arg) {
    (void)arg;
    sd_req_t *req = NULL;
    for (;;) {
        if (xQueueReceive(s_sd_queue, &req, portMAX_DELAY) == pdTRUE && req) {
            switch (req->type) {
                case SD_OP_RETRY_MOUNT:
                    es3c35p_sd_unmount();
                    req->result = (es3c35p_sd_mount() == ESP_OK) ? NEXA_OK : NEXA_ERR_NO_SD;
                    break;
                case SD_OP_STAT:
                    req->result = do_sd_stat(req->stat_out);
                    break;
                case SD_OP_LIST:
                    req->result = do_sd_list(req->path, req->entries, req->max_entries, req->out_count);
                    break;
                case SD_OP_READ:
                    req->result = do_sd_read(req->path, req->offset, req->buf,
                                             req->len, req->out_read, req->out_total);
                    break;
                case SD_OP_EXISTS: {
                    if (!es3c35p_sd_is_mounted()) {
                        *req->out_exists = false;
                    } else {
                        char full[272];
                        build_sd_path(req->path, full, sizeof(full));
                        struct stat st;
                        *req->out_exists = (stat(full, &st) == 0);
                    }
                    req->result = NEXA_OK;
                    break;
                }
                case SD_OP_MKDIR: {
                    if (!es3c35p_sd_is_mounted()) {
                        req->result = NEXA_ERR_NO_SD;
                    } else {
                        char full[272];
                        build_sd_path(req->path, full, sizeof(full));
                        req->result = (mkdir(full, 0775) == 0 || errno == EEXIST) ? NEXA_OK : NEXA_ERR_IO;
                    }
                    break;
                }
                case SD_OP_DELETE:
                    req->result = do_sd_delete(req->path);
                    break;
                case SD_OP_CLEAN_ALL:
                    req->result = do_sd_clean_all(req->out_deleted);
                    break;
            }
            xSemaphoreGive(req->done_sem);
        }
    }
}

static nexa_err_t dispatch_sd_req(const sd_req_t *tmpl, sd_req_t *out_req) {
    if (!s_sd_queue || !s_sd_call_mux || !s_sd_done_sem) return NEXA_ERR_UNAVAILABLE;
    if (xSemaphoreTake(s_sd_call_mux, pdMS_TO_TICKS(5000)) != pdTRUE) {
        return NEXA_ERR_BUSY;
    }
    (void)xSemaphoreTake(s_sd_done_sem, 0);
    s_sd_req = *tmpl;
    s_sd_req.done_sem = s_sd_done_sem;
    sd_req_t *ptr = &s_sd_req;
    if (xQueueSend(s_sd_queue, &ptr, pdMS_TO_TICKS(500)) != pdTRUE) {
        xSemaphoreGive(s_sd_call_mux);
        return NEXA_ERR_BUSY;
    }
    (void)xSemaphoreTake(s_sd_done_sem, portMAX_DELAY);
    if (out_req) *out_req = s_sd_req;
    nexa_err_t res = s_sd_req.result;
    xSemaphoreGive(s_sd_call_mux);
    return res;
}

static uint64_t esp_monotonic_ms(void *ctx) {
    (void)ctx;
    return (uint64_t)(esp_timer_get_time() / 1000LL);
}

static nexa_err_t esp_nvs_get(void *ctx, const char *key, int32_t *out_val) {
    esp_hal_ctx_t *h = (esp_hal_ctx_t *)ctx;
    if (!h || !h->nvs_open_ok) return NEXA_ERR_UNAVAILABLE;
    esp_err_t err = nvs_get_i32(h->nvs, key, out_val);
    if (err == ESP_ERR_NVS_NOT_FOUND) return NEXA_ERR_NOT_FOUND;
    return err == ESP_OK ? NEXA_OK : NEXA_ERR_IO;
}

static nexa_err_t esp_nvs_set(void *ctx, const char *key, int32_t val) {
    esp_hal_ctx_t *h = (esp_hal_ctx_t *)ctx;
    if (!h || !h->nvs_open_ok) return NEXA_ERR_UNAVAILABLE;
    return (nvs_set_i32(h->nvs, key, val) == ESP_OK) ? NEXA_OK : NEXA_ERR_IO;
}

static nexa_err_t esp_nvs_get_str_fn(void *ctx, const char *key, char *out_buf, size_t max_len) {
    esp_hal_ctx_t *h = (esp_hal_ctx_t *)ctx;
    if (!h || !h->nvs_open_ok || !out_buf || max_len == 0) return NEXA_ERR_UNAVAILABLE;
    size_t len = max_len;
    esp_err_t err = nvs_get_str(h->nvs, key, out_buf, &len);
    return (err == ESP_OK) ? NEXA_OK : NEXA_ERR_NOT_FOUND;
}

static nexa_err_t esp_nvs_set_str_fn(void *ctx, const char *key, const char *val) {
    esp_hal_ctx_t *h = (esp_hal_ctx_t *)ctx;
    if (!h || !h->nvs_open_ok) return NEXA_ERR_UNAVAILABLE;
    return (nvs_set_str(h->nvs, key, val ? val : "") == ESP_OK) ? NEXA_OK : NEXA_ERR_IO;
}

static nexa_err_t esp_nvs_commit_fn(void *ctx) {
    esp_hal_ctx_t *h = (esp_hal_ctx_t *)ctx;
    if (!h || !h->nvs_open_ok) return NEXA_ERR_UNAVAILABLE;
    return (nvs_commit(h->nvs) == ESP_OK) ? NEXA_OK : NEXA_ERR_IO;
}

static nexa_power_filter_t s_bat_filter;
static void esp_set_backlight(void *ctx, uint8_t pct) {
    (void)ctx;
    /* A load change can mimic a rising battery voltage. */
    s_bat_filter.trend = (nexa_voltage_trend_t){0};
    es3c35p_display_set_backlight(pct);
}

static void esp_set_rgb(void *ctx, uint8_t r, uint8_t g, uint8_t b) {
    (void)ctx;
    es3c35p_led_set_rgb(r, g, b);
}

static bool esp_sd_mounted_fn(void *ctx) {
    (void)ctx;
    return es3c35p_sd_is_mounted();
}

static nexa_err_t esp_sd_retry_fn(void *ctx) {
    (void)ctx;
    sd_req_t req = { .type = SD_OP_RETRY_MOUNT, .result = NEXA_ERR_NO_SD };
    return dispatch_sd_req(&req, NULL);
}

static nexa_err_t esp_sd_stat_fn(void *ctx, nexa_sd_info_t *out) {
    (void)ctx;
    sd_req_t req = { .type = SD_OP_STAT, .stat_out = out, .result = NEXA_ERR_NO_SD };
    return dispatch_sd_req(&req, NULL);
}

static nexa_err_t esp_sd_list_fn(void *ctx, const char *path,
                                 nexa_dir_entry_t *entries, size_t max_entries,
                                 size_t *out_count) {
    (void)ctx;
    sd_req_t req = {
        .type = SD_OP_LIST,
        .path = path,
        .entries = entries,
        .max_entries = max_entries,
        .out_count = out_count,
        .result = NEXA_ERR_NO_SD,
    };
    return dispatch_sd_req(&req, NULL);
}

static nexa_err_t esp_sd_read_fn(void *ctx, const char *path, size_t offset,
                                 uint8_t *buf, size_t len, size_t *out_read,
                                 uint32_t *out_total) {
    (void)ctx;
    sd_req_t req = {
        .type = SD_OP_READ,
        .path = path,
        .offset = offset,
        .buf = buf,
        .len = len,
        .out_read = out_read,
        .out_total = out_total,
        .result = NEXA_ERR_NO_SD,
    };
    return dispatch_sd_req(&req, NULL);
}

static bool esp_sd_exists_fn(void *ctx, const char *path) {
    (void)ctx;
    bool exists = false;
    sd_req_t req = { .type = SD_OP_EXISTS, .path = path, .out_exists = &exists };
    (void)dispatch_sd_req(&req, NULL);
    return exists;
}

static nexa_err_t esp_sd_mkdir_fn(void *ctx, const char *path) {
    (void)ctx;
    sd_req_t req = { .type = SD_OP_MKDIR, .path = path, .result = NEXA_ERR_NO_SD };
    return dispatch_sd_req(&req, NULL);
}

static nexa_err_t esp_sd_delete_fn(void *ctx, const char *path) {
    (void)ctx;
    sd_req_t req = { .type = SD_OP_DELETE, .path = path, .result = NEXA_ERR_NO_SD };
    return dispatch_sd_req(&req, NULL);
}

static nexa_err_t esp_sd_clean_all_fn(void *ctx, uint32_t *out_deleted) {
    (void)ctx;
    sd_req_t req = { .type = SD_OP_CLEAN_ALL, .out_deleted = out_deleted, .result = NEXA_ERR_NO_SD };
    return dispatch_sd_req(&req, NULL);
}

static bool esp_audio_avail_fn(void *ctx, char *reason, size_t len) {
    (void)ctx;
    return es3c35p_audio_is_available(reason, len);
}

static nexa_err_t esp_audio_start_rec_fn(void *ctx, const char *path) {
    (void)ctx;
    return es3c35p_audio_start_record(path);
}

static nexa_err_t esp_audio_stop_rec_fn(void *ctx, uint32_t *out_bytes) {
    (void)ctx;
    return es3c35p_audio_stop_record(out_bytes);
}

static void esp_audio_status_fn(void *ctx, nexa_rec_status_t *out) {
    (void)ctx;
    es3c35p_audio_get_record_status(out);
}

static nexa_err_t esp_audio_play_fn(void *ctx, const char *path) {
    (void)ctx;
    return es3c35p_audio_start_play(path);
}

static void esp_audio_stop_play_fn(void *ctx) {
    (void)ctx;
    es3c35p_audio_stop_play();
}

static bool esp_audio_is_playing_fn(void *ctx) {
    (void)ctx;
    return es3c35p_audio_is_playing();
}

static void esp_audio_set_vol_fn(void *ctx, uint8_t vol, bool muted) {
    (void)ctx;
    es3c35p_audio_set_volume(vol, muted);
}

static bool esp_audio_preview_fn(void *ctx) {
    (void)ctx;
    return es3c35p_audio_preview();
}

static void esp_audio_beep_fn(void *ctx, uint16_t freq_hz, uint16_t duration_ms) {
    (void)ctx;
    es3c35p_audio_play_beep(freq_hz, duration_ms);
}
static nexa_err_t esp_audio_voice_start_fn(void *ctx) { (void)ctx; return es3c35p_audio_voice_start(); }
static nexa_err_t esp_audio_voice_stop_fn(void *ctx, uint32_t *out_bytes) { (void)ctx; return es3c35p_audio_voice_stop(out_bytes); }
static void esp_audio_voice_status_fn(void *ctx, bool *out_active, uint32_t *out_elapsed_ms,
                                      uint8_t *out_level_pct, uint32_t *out_bytes) {
    (void)ctx;
    es3c35p_audio_voice_status(out_active, out_elapsed_ms, out_level_pct, out_bytes);
}

extern void nexa_esp_power_get_usb_activity(bool *out_usb_conn, bool *out_data_active);

static bool s_power_saving_enabled = false;

static int16_t s_bat_cal_mv = 0;

static const char *esp_reset_reason_str(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_POWERON:  return "Power-On";
        case ESP_RST_EXT:      return "External Pin";
        case ESP_RST_SW:       return "Software";
        case ESP_RST_PANIC:    return "Panic/Crash";
        case ESP_RST_INT_WDT:  return "Interrupt WDT";
        case ESP_RST_TASK_WDT: return "Task WDT";
        case ESP_RST_WDT:      return "Other WDT";
        case ESP_RST_DEEPSLEEP:return "Deep Sleep";
        case ESP_RST_BROWNOUT: return "Brownout";
        case ESP_RST_SDIO:     return "SDIO Reset";
        case ESP_RST_USB:      return "USB Reset";
        case ESP_RST_JTAG:     return "JTAG Reset";
        default:               return "Unknown";
    }
}

static void esp_get_device_info_fn(void *ctx, nexa_device_info_t *out) {
    (void)ctx;
    memset(out, 0, sizeof(*out));
    out->uptime_ms = esp_monotonic_ms(NULL);
    out->fw_version = NEXA_FW_VERSION;
    out->board_name = "LCDWiki ES3C35P (ESP32-S3R8)";
    out->cpu_freq_mhz = (uint32_t)(esp_clk_cpu_freq() / 1000000);
    out->heap_free_bytes = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    out->heap_total_bytes = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    out->heap_largest_dma_bytes = (uint32_t)heap_caps_get_largest_free_block(
        MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    out->psram_free_bytes = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    out->psram_total_bytes = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_SPIRAM);

    uint32_t flash_sz = 0;
    if (esp_flash_get_size(NULL, &flash_sz) == ESP_OK) {
        out->flash_size_bytes = flash_sz;
    }

    nexa_sd_info_t sdi = {0};
    if (es3c35p_sd_is_mounted() && esp_sd_stat_fn(NULL, &sdi) == NEXA_OK) {
        out->sd_mounted = sdi.mounted;
        out->sd_total_mb = sdi.total_mb;
        out->sd_free_mb = sdi.free_mb;
    }
    out->touch_available = es3c35p_touch_is_available();
    bool usb_conn = false;
    bool usb_data = false;
    nexa_esp_power_get_usb_activity(&usb_conn, &usb_data);
    (void)usb_data;
    out->usb_connected = usb_conn;
    out->reset_reason = esp_reset_reason_str(esp_reset_reason());
    out->audio_available = es3c35p_audio_is_available(NULL, 0);
    out->rgb_available = es3c35p_led_is_available();
    out->is_simulator = false;
}

static void esp_wifi_get_status_fn(void *ctx, nexa_wifi_status_t *out) {
    (void)ctx;
    es3c35p_wifi_get_status(out);
}

static nexa_err_t esp_wifi_set_off_fn(void *ctx) {
    (void)ctx;
    return es3c35p_wifi_set_off();
}

static nexa_err_t esp_wifi_start_scan_fn(void *ctx) {
    (void)ctx;
    return es3c35p_wifi_start_scan();
}

static nexa_err_t esp_wifi_start_passive_fn(void *ctx) {
    (void)ctx;
    return es3c35p_wifi_start_passive_scan();
}

static size_t esp_wifi_get_scan_fn(void *ctx, nexa_wifi_ap_record_t *out, size_t max_entries) {
    (void)ctx;
    return es3c35p_wifi_get_scan_results(out, max_entries);
}

static nexa_err_t esp_wifi_connect_fn(void *ctx, const char *ssid, const char *password) {
    (void)ctx;
    return es3c35p_wifi_connect_sta(ssid, password);
}

static nexa_err_t esp_wifi_disconnect_fn(void *ctx) {
    (void)ctx;
    return es3c35p_wifi_disconnect_sta();
}

static nexa_err_t esp_wifi_start_ap_fn(void *ctx, const char *ssid, const char *password, uint8_t channel) {
    (void)ctx;
    return es3c35p_wifi_start_ap(ssid, password, channel);
}

static nexa_err_t esp_wifi_start_ping_fn(void *ctx, const char *target_ip) {
    (void)ctx;
    return es3c35p_wifi_start_ping(target_ip);
}

static void esp_wifi_get_ping_fn(void *ctx, nexa_wifi_ping_result_t *out) {
    (void)ctx;
    es3c35p_wifi_get_ping_result(out);
}

static void esp_ble_get_status_fn(void *ctx, nexa_ble_status_t *out) {
    (void)ctx;
    es3c35p_ble_get_status(out);
}
static nexa_err_t esp_ble_set_off_fn(void *ctx) { (void)ctx; return es3c35p_ble_set_off(); }
static nexa_err_t esp_ble_start_scan_fn(void *ctx) { (void)ctx; return es3c35p_ble_start_scan(); }
static size_t esp_ble_get_scan_fn(void *ctx, nexa_ble_device_t *out, size_t max_entries) {
    (void)ctx;
    return es3c35p_ble_get_scan_results(out, max_entries);
}
static nexa_err_t esp_ble_start_adv_fn(void *ctx, const char *name) { (void)ctx; return es3c35p_ble_start_adv(name); }
static nexa_err_t esp_ble_stop_adv_fn(void *ctx) { (void)ctx; return es3c35p_ble_stop_adv(); }

extern void nexa_esp_radxa_get_telemetry(nexa_radxa_telemetry_t *out);
extern void nexa_esp_radxa_get_full(nexa_radxa_full_t *out);
extern void nexa_esp_radxa_trigger_probe(void);
extern nexa_err_t nexa_esp_radxa_request_power(const char *action);
extern nexa_err_t nexa_esp_radxa_ai_ask(const char *prompt, bool new_chat);
extern nexa_err_t nexa_esp_radxa_ai_ask_mode(const char *prompt, bool new_chat, bool agent_mode);
extern nexa_err_t nexa_esp_radxa_ai_cancel(void);
extern nexa_err_t nexa_esp_radxa_ai_send_voice(const char *lang, bool agent_mode);
extern nexa_err_t nexa_esp_radxa_wifi_scan(void);
extern nexa_err_t nexa_esp_radxa_wifi_connect(const char *ssid, const char *password);
extern nexa_err_t nexa_esp_radxa_wifi_disconnect(void);
extern nexa_err_t nexa_esp_radxa_wifi_power(bool on);
extern nexa_err_t nexa_esp_radxa_bt_status(void);
extern nexa_err_t nexa_esp_radxa_bt_scan(void);
extern nexa_err_t nexa_esp_radxa_bt_action(const char *action, const char *mac);
extern nexa_err_t nexa_esp_radxa_tasks_fetch(const char *view);
extern nexa_err_t nexa_esp_radxa_tasks_action(const char *action, const char *target);
extern nexa_err_t nexa_esp_radxa_files_list(const char *path);
extern nexa_err_t nexa_esp_radxa_files_read(const char *path);

static nexa_backend_state_t esp_backend_get_state(void *ctx) {
    (void)ctx;
    nexa_radxa_telemetry_t rt = {0};
    nexa_esp_radxa_get_telemetry(&rt);
    if (rt.connected) return NEXA_BACKEND_CONNECTED;
    if (rt.link_ready) return NEXA_BACKEND_CONNECTING;
    return NEXA_BACKEND_DISCONNECTED;
}

static const char *esp_backend_status_label(void *ctx) {
    nexa_backend_state_t st = esp_backend_get_state(ctx);
    if (st == NEXA_BACKEND_CONNECTED) return "Full Mode - Connected";
    if (st == NEXA_BACKEND_CONNECTING) return "Full Mode - Handshake";
    return "Full Mode - Disconnected";
}

static void esp_backend_poll(void *ctx) { (void)ctx; }

static nexa_err_t esp_radxa_probe_fn(void *ctx, uint8_t transport, char *out_msg, size_t len) {
    (void)ctx;
    if (transport == 0) {
        nexa_esp_radxa_trigger_probe();
    }
    nexa_radxa_telemetry_t rt = {0};
    nexa_esp_radxa_get_telemetry(&rt);
    if (out_msg && len > 0) {
        if (transport == 1) {
            snprintf(out_msg, len, "UART0 IO43/44 selected (switch to USB Serial for OTG link)");
        } else if (rt.connected) {
            snprintf(out_msg, len, "Radxa online (%.16s) RX #%u",
                     rt.network[0] ? rt.network : "net", (unsigned)rt.rx_packets);
        } else {
            snprintf(out_msg, len, "%s",
                     rt.status_msg[0] ? rt.status_msg : "Probing Radxa over USB Serial...");
        }
    }
    return rt.connected ? NEXA_OK : NEXA_ERR_NOT_FOUND;
}

static void esp_radxa_get_telemetry_fn(void *ctx, nexa_radxa_telemetry_t *out) {
    (void)ctx;
    nexa_esp_radxa_get_telemetry(out);
}

static nexa_err_t esp_radxa_request_power_fn(void *ctx, const char *action) {
    (void)ctx;
    return nexa_esp_radxa_request_power(action);
}
static void esp_radxa_get_full_fn(void *ctx, nexa_radxa_full_t *out) { (void)ctx; nexa_esp_radxa_get_full(out); }
static nexa_err_t esp_radxa_ai_ask_fn(void *ctx, const char *p, bool n) { (void)ctx; return nexa_esp_radxa_ai_ask(p, n); }
static nexa_err_t esp_radxa_ai_ask_mode_fn(void *ctx, const char *p, bool n, bool a) {
    (void)ctx;
    return nexa_esp_radxa_ai_ask_mode(p, n, a);
}
static nexa_err_t esp_radxa_ai_cancel_fn(void *ctx) { (void)ctx; return nexa_esp_radxa_ai_cancel(); }
static nexa_err_t esp_radxa_ai_voice_fn(void *ctx, const char *l, bool a) {
    (void)ctx;
    return nexa_esp_radxa_ai_send_voice(l, a);
}
static nexa_err_t esp_radxa_wifi_scan_fn(void *ctx) { (void)ctx; return nexa_esp_radxa_wifi_scan(); }
static nexa_err_t esp_radxa_wifi_conn_fn(void *ctx, const char *s, const char *p) { (void)ctx; return nexa_esp_radxa_wifi_connect(s, p); }
static nexa_err_t esp_radxa_wifi_disc_fn(void *ctx) { (void)ctx; return nexa_esp_radxa_wifi_disconnect(); }
static nexa_err_t esp_radxa_wifi_pwr_fn(void *ctx, bool on) { (void)ctx; return nexa_esp_radxa_wifi_power(on); }
static nexa_err_t esp_radxa_bt_status_fn(void *ctx) { (void)ctx; return nexa_esp_radxa_bt_status(); }
static nexa_err_t esp_radxa_bt_scan_fn(void *ctx) { (void)ctx; return nexa_esp_radxa_bt_scan(); }
static nexa_err_t esp_radxa_bt_act_fn(void *ctx, const char *a, const char *m) { (void)ctx; return nexa_esp_radxa_bt_action(a, m); }
static nexa_err_t esp_radxa_tasks_fetch_fn(void *ctx, const char *v) { (void)ctx; return nexa_esp_radxa_tasks_fetch(v); }
static nexa_err_t esp_radxa_tasks_act_fn(void *ctx, const char *a, const char *t) { (void)ctx; return nexa_esp_radxa_tasks_action(a, t); }
static nexa_err_t esp_radxa_files_list_fn(void *ctx, const char *p) { (void)ctx; return nexa_esp_radxa_files_list(p); }
static nexa_err_t esp_radxa_files_read_fn(void *ctx, const char *p) { (void)ctx; return nexa_esp_radxa_files_read(p); }

static nexa_err_t esp_net_sync_ntp_fn(void *ctx) { (void)ctx; return es3c35p_net_sync_ntp(); }
static bool esp_net_get_epoch_fn(void *ctx, int64_t *ep, bool *syn) { (void)ctx; return es3c35p_net_get_wall_epoch(ep, syn); }
static nexa_err_t esp_net_w_start_fn(void *ctx, const char *la, const char *lo, const char *ci) { (void)ctx; return es3c35p_net_weather_start(la, lo, ci); }
static void esp_net_w_get_fn(void *ctx, nexa_weather_state_t *o) { (void)ctx; es3c35p_net_weather_get(o); }
static nexa_err_t esp_net_ha_call_fn(void *ctx, const char *u, const char *t, const char *d, const char *s, const char *e) { (void)ctx; return es3c35p_net_ha_call(u, t, d, s, e); }
static void esp_net_ha_get_fn(void *ctx, char *o, size_t l) { (void)ctx; es3c35p_net_ha_get_status(o, l); }
static nexa_err_t esp_net_v_q_fn(void *ctx, const char *u, const char *k, const char *p) { (void)ctx; return es3c35p_net_voice_query(u, k, p); }
static void esp_net_v_get_fn(void *ctx, nexa_voice_state_t *o) { (void)ctx; es3c35p_net_voice_get(o); }
static nexa_err_t esp_net_p_start_fn(void *ctx, const char *h, uint16_t p) { (void)ctx; return es3c35p_net_port_check_start(h, p); }
static void esp_net_p_get_fn(void *ctx, char *o, size_t l, bool *r) { (void)ctx; es3c35p_net_port_check_get(o, l, r); }
static nexa_err_t esp_mqtt_conn_fn(void *ctx, const char *b) { (void)ctx; return es3c35p_mqtt_connect(b); }
static nexa_err_t esp_mqtt_disc_fn(void *ctx) { (void)ctx; return es3c35p_mqtt_disconnect(); }
static nexa_err_t esp_mqtt_sub_fn(void *ctx, const char *t) { (void)ctx; return es3c35p_mqtt_subscribe(t); }
static nexa_err_t esp_mqtt_pub_fn(void *ctx, const char *t, const char *p) { (void)ctx; return es3c35p_mqtt_publish(t, p); }
static void esp_mqtt_get_fn(void *ctx, nexa_mqtt_state_t *o) { (void)ctx; es3c35p_mqtt_get_status(o); }
static int probe_external(void *ctx, uint8_t addr) {
    (void)ctx;
    i2c_master_bus_handle_t bus = es3c35p_board_get_i2c_bus();
    if (!bus || addr < 8 || addr > 0x77 || addr == ES3C35P_TOUCH_I2C_ADDR ||
        addr == ES3C35P_AUDIO_I2C_ADDR || !es3c35p_audio_quiet()) return -1;
    esp_err_t result = i2c_master_probe(bus, addr, 12);
    return result == ESP_OK ? 1 : result == ESP_ERR_NOT_FOUND ? 0 : -1;
}
static int esp_adc_bat_fn(void *ctx) { (void)ctx; return es3c35p_adc_read_bat_mv(); }

static nexa_err_t esp_power_get_status_fn(void *ctx, nexa_power_status_t *out) {
    (void)ctx;
    if (!out) return NEXA_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    int mv = -1, raw = -1;
    bool cal = false;
    es3c35p_adc_read_bat_detail(&mv, &raw, &cal);
    out->before_trim_mv = mv;
    if (!cal || mv < 2500 || mv > 4300) mv = -1;
    if (mv > 0) {
        mv += s_bat_cal_mv;
    }
    out->vbat_mv = mv;
    out->adc_raw = raw;
    out->adc_calibrated = cal;
    bool usb_conn = false;
    bool usb_data = false;
    nexa_esp_power_get_usb_activity(&usb_conn, &usb_data);
    out->usb_connected = usb_conn;
    out->usb_data_active = usb_data;
    out->power_saving = s_power_saving_enabled;
    static uint64_t previous;
    uint64_t now = esp_monotonic_ms(NULL);
    if (now - previous > 75000ULL) s_bat_filter.initialized = false;
    previous = now;
    out->sample_ms = now;
    nexa_power_filter_apply(&s_bat_filter, out);
    return NEXA_OK;
}

static nexa_err_t esp_power_set_saving_fn(void *ctx, bool enabled) {
    (void)ctx;
    s_power_saving_enabled = enabled;
    return NEXA_OK;
}

static void esp_power_set_cal_mv_fn(void *ctx, int16_t offset_mv) {
    (void)ctx;
    if (offset_mv < -300) offset_mv = -300;
    if (offset_mv > 300) offset_mv = 300;
    s_bat_cal_mv = offset_mv;
    s_bat_filter.initialized = false;
}


#if CONFIG_PM_ENABLE
/* Keep the APB clock stable while peripherals are active. */
static esp_pm_lock_handle_t s_foreground;
static bool s_held;
static void standby_budget(void *ctx, bool idle) {
    (void)ctx;
    if (idle && s_held) {
        if (esp_pm_lock_release(s_foreground) == ESP_OK) s_held = false;
    } else if (!idle && !s_held) {
        if (esp_pm_lock_acquire(s_foreground) == ESP_OK) s_held = true;
    }
}
#endif

extern bool bot_send_https(const bot_api_t *, const uint8_t *, size_t);
extern bool bot_read_reply(char *, size_t);
void nexa_esp_hal_init(nexa_hal_t *hal) {
    memset(hal, 0, sizeof(*hal));
    if (nvs_open("nexa_cfg", NVS_READWRITE, &s_hal_ctx.nvs) == ESP_OK) {
        s_hal_ctx.nvs_open_ok = true;
    }
    if (!s_sd_queue) {
        s_sd_queue = xQueueCreate(2, sizeof(sd_req_t *));
        s_sd_call_mux = xSemaphoreCreateMutex();
        s_sd_done_sem = xSemaphoreCreateBinary();
        xTaskCreatePinnedToCore(sd_worker_task, "sd_worker", 6144, NULL, 3, NULL, 1);
    }

    hal->ctx = &s_hal_ctx;
    hal->monotonic_ms = esp_monotonic_ms;
    hal->nvs_get_i32 = esp_nvs_get;
    hal->nvs_set_i32 = esp_nvs_set;
    hal->nvs_get_str = esp_nvs_get_str_fn;
    hal->nvs_set_str = esp_nvs_set_str_fn;
    hal->nvs_commit = esp_nvs_commit_fn;
    hal->set_backlight = esp_set_backlight;
    hal->set_rgb = esp_set_rgb;
    hal->rgb_supported = es3c35p_led_is_available();
    hal->sd_is_mounted = esp_sd_mounted_fn;
    hal->sd_retry_mount = esp_sd_retry_fn;
    hal->sd_stat_info = esp_sd_stat_fn;
    hal->sd_list_dir = esp_sd_list_fn;
    hal->sd_read_file_chunk = esp_sd_read_fn;
    hal->sd_file_exists = esp_sd_exists_fn;
    hal->sd_mkdir = esp_sd_mkdir_fn;
    hal->sd_delete = esp_sd_delete_fn;
    hal->sd_clean_all = esp_sd_clean_all_fn;
    hal->audio_is_available = esp_audio_avail_fn;
    hal->audio_start_record = esp_audio_start_rec_fn;
    hal->audio_stop_record = esp_audio_stop_rec_fn;
    hal->audio_get_record_status = esp_audio_status_fn;
    hal->audio_start_play = esp_audio_play_fn;
    hal->audio_stop_play = esp_audio_stop_play_fn;
    hal->audio_is_playing = esp_audio_is_playing_fn;
    hal->audio_set_volume = esp_audio_set_vol_fn;
    hal->audio_preview = esp_audio_preview_fn;
    hal->audio_play_beep = esp_audio_beep_fn;
    hal->audio_voice_start = esp_audio_voice_start_fn;
    hal->audio_voice_stop = esp_audio_voice_stop_fn;
    hal->audio_voice_status = esp_audio_voice_status_fn;
    hal->get_device_info = esp_get_device_info_fn;
    hal->wifi_get_status = esp_wifi_get_status_fn;
    hal->wifi_set_off = esp_wifi_set_off_fn;
    hal->wifi_start_scan = esp_wifi_start_scan_fn;
    hal->wifi_start_passive_scan = esp_wifi_start_passive_fn;
    hal->wifi_get_scan_results = esp_wifi_get_scan_fn;
    hal->wifi_connect_sta = esp_wifi_connect_fn;
    hal->wifi_disconnect_sta = esp_wifi_disconnect_fn;
    hal->wifi_start_ap = esp_wifi_start_ap_fn;
    hal->wifi_start_ping = esp_wifi_start_ping_fn;
    hal->wifi_get_ping_result = esp_wifi_get_ping_fn;
    hal->ble_get_status = esp_ble_get_status_fn;
    hal->ble_set_off = esp_ble_set_off_fn;
    hal->ble_start_scan = esp_ble_start_scan_fn;
    hal->ble_get_scan_results = esp_ble_get_scan_fn;
    hal->ble_start_adv = esp_ble_start_adv_fn;
    hal->ble_stop_adv = esp_ble_stop_adv_fn;
    hal->radxa_probe_nonblocking = esp_radxa_probe_fn;
    hal->radxa_get_telemetry = esp_radxa_get_telemetry_fn;
    hal->radxa_request_power = esp_radxa_request_power_fn;
    hal->radxa_get_full = esp_radxa_get_full_fn;
    hal->radxa_ai_ask = esp_radxa_ai_ask_fn;
    hal->radxa_ai_ask_mode = esp_radxa_ai_ask_mode_fn;
    hal->radxa_ai_cancel = esp_radxa_ai_cancel_fn;
    hal->radxa_ai_send_voice = esp_radxa_ai_voice_fn;
    hal->radxa_wifi_scan = esp_radxa_wifi_scan_fn;
    hal->radxa_wifi_connect = esp_radxa_wifi_conn_fn;
    hal->radxa_wifi_disconnect = esp_radxa_wifi_disc_fn;
    hal->radxa_wifi_power = esp_radxa_wifi_pwr_fn;
    hal->radxa_bt_status = esp_radxa_bt_status_fn;
    hal->radxa_bt_scan = esp_radxa_bt_scan_fn;
    hal->radxa_bt_action = esp_radxa_bt_act_fn;
    hal->radxa_tasks_fetch = esp_radxa_tasks_fetch_fn;
    hal->radxa_tasks_action = esp_radxa_tasks_act_fn;
    hal->radxa_files_list = esp_radxa_files_list_fn;
    hal->radxa_files_read = esp_radxa_files_read_fn;
    hal->net_sync_ntp = esp_net_sync_ntp_fn;
    hal->net_get_wall_epoch = esp_net_get_epoch_fn;
    hal->net_weather_start = esp_net_w_start_fn;
    hal->net_weather_get = esp_net_w_get_fn;
    hal->net_ha_call = esp_net_ha_call_fn;
    hal->net_ha_get_status = esp_net_ha_get_fn;
    hal->net_voice_query = esp_net_v_q_fn;
    hal->net_voice_get = esp_net_v_get_fn;
    hal->net_port_check_start = esp_net_p_start_fn;
    hal->net_port_check_get = esp_net_p_get_fn;
    hal->mqtt_connect = esp_mqtt_conn_fn;
    hal->mqtt_disconnect = esp_mqtt_disc_fn;
    hal->mqtt_subscribe = esp_mqtt_sub_fn;
    hal->mqtt_publish = esp_mqtt_pub_fn;
    hal->mqtt_get_status = esp_mqtt_get_fn;
    hal->bot_pcm = es3c35p_audio_voice_get_buffer;
    hal->bot_clear = es3c35p_audio_voice_clear;
    hal->bot_send = bot_send_https;
    hal->bot_result = bot_read_reply;
    hal->i2c_probe = probe_external;
    hal->adc_read_bat_mv = esp_adc_bat_fn;
    hal->power_get_status = esp_power_get_status_fn;
    hal->power_set_saving = esp_power_set_saving_fn;
    hal->power_set_cal_mv = esp_power_set_cal_mv_fn;
#if CONFIG_PM_ENABLE
    esp_pm_config_t config = {.max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
                              .min_freq_mhz = 80, .light_sleep_enable = false};
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "nexa-ui", &s_foreground) == ESP_OK) {
        standby_budget(NULL, false);
        if (s_held && esp_pm_configure(&config) == ESP_OK) hal->standby_budget = standby_budget;
        else {
            standby_budget(NULL, true);
            if (!s_held) {
                (void)esp_pm_lock_delete(s_foreground);
                s_foreground = NULL;
            }
        }
    }
#endif
    nexa_backend_init_disconnected(&hal->backend);
    hal->backend.get_state = esp_backend_get_state;
    hal->backend.get_status_label = esp_backend_status_label;
    hal->backend.poll_nonblocking = esp_backend_poll;
}