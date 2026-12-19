#include "nexa/companion.h"
#include "nexa/gps_nmea.h"
#include "nexa/hal.h"
#include "nexa/power_mgr.h"
#include "nexa/radxa_proto.h"
#include "nexa/recorder_ctrl.h"

#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    uint64_t boot_ms;
    bool sd_enabled;
    bool audio_enabled;
    char sd_root[512];
    char nvs_path[512];

    bool recording;
    uint64_t rec_start_ms;
    char rec_rel_path[NEXA_MAX_PATH];
    bool sim_voice_rec;
    uint64_t sim_voice_start_ms;

    bool playing;
    uint64_t play_until_ms;

    uint8_t backlight_pct;
    uint8_t vol_pct;
    bool muted;

    nexa_wifi_status_t wifi;
    nexa_wifi_ap_record_t sim_aps[8];
    size_t sim_ap_count;
    nexa_wifi_ping_result_t sim_ping;
    nexa_ble_status_t sim_ble;
    nexa_ble_device_t sim_ble_devs[NEXA_BLE_MAX_DEVS];
    size_t sim_ble_count;

    struct { char key[24]; char val[128]; bool used; } sim_strs[32];
    bool sim_ntp_synced;
    nexa_weather_state_t sim_weather;
    nexa_voice_state_t sim_voice;
    nexa_mqtt_state_t sim_mqtt;
    char sim_ha_st[96];
    char sim_port_st[96];
    bool sim_uart_open;
    char sim_uart_log[512];
    int sim_gpio_val[48];
    bool sim_power_saving;
    int16_t trim_mv;
    nexa_gps_status_t sim_gps;
    nexa_radxa_telemetry_t sim_radxa;
    nexa_radxa_full_t sim_radxa_full;
} sim_hal_ctx_t;

static uint64_t host_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

static uint64_t sim_monotonic_ms(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    return host_now_ms() - s->boot_ms;
}

static void build_host_path(const sim_hal_ctx_t *s, const char *rel, char *out, size_t len) {
    if (!rel || strcmp(rel, "/") == 0) {
        snprintf(out, len, "%s", s->sd_root);
    } else if (rel[0] == '/') {
        snprintf(out, len, "%s%s", s->sd_root, rel);
    } else {
        snprintf(out, len, "%s/%s", s->sd_root, rel);
    }
}

static nexa_err_t sim_nvs_get(void *ctx, const char *key, int32_t *out_val) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    FILE *f = fopen(s->nvs_path, "r");
    if (!f) return NEXA_ERR_NOT_FOUND;
    char line[128];
    while (fgets(line, sizeof(line), f)) {
        char k[64];
        int v = 0;
        if (sscanf(line, "%63[^=]=%d", k, &v) == 2 && strcmp(k, key) == 0) {
            *out_val = (int32_t)v;
            fclose(f);
            return NEXA_OK;
        }
    }
    fclose(f);
    return NEXA_ERR_NOT_FOUND;
}

static nexa_err_t sim_nvs_set(void *ctx, const char *key, int32_t val) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    char keys[32][64];
    int32_t vals[32];
    size_t count = 0;
    bool updated = false;

    FILE *f = fopen(s->nvs_path, "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof(line), f) && count < 32) {
            if (sscanf(line, "%63[^=]=%d", keys[count], &vals[count]) == 2) {
                if (strcmp(keys[count], key) == 0) {
                    vals[count] = val;
                    updated = true;
                }
                count++;
            }
        }
        fclose(f);
    }
    if (!updated && count < 32) {
        snprintf(keys[count], sizeof(keys[count]), "%s", key);
        vals[count] = val;
        count++;
    }
    f = fopen(s->nvs_path, "w");
    if (!f) return NEXA_ERR_IO;
    for (size_t i = 0; i < count; i++) {
        fprintf(f, "%s=%d\n", keys[i], (int)vals[i]);
    }
    fclose(f);
    return NEXA_OK;
}

static nexa_err_t sim_nvs_commit(void *ctx) {
    (void)ctx;
    return NEXA_OK;
}

static void sim_set_backlight(void *ctx, uint8_t pct) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->backlight_pct = pct;
}

static void sim_set_rgb(void *ctx, uint8_t r, uint8_t g, uint8_t b) {
    (void)ctx;
    printf("[SIM RGB] R=%u G=%u B=%u\n", (unsigned)r, (unsigned)g, (unsigned)b);
}

static bool sim_sd_mounted(void *ctx) {
    return ((sim_hal_ctx_t *)ctx)->sd_enabled;
}

static nexa_err_t sim_sd_retry(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    return s->sd_enabled ? NEXA_OK : NEXA_ERR_NO_SD;
}

static nexa_err_t sim_sd_stat(void *ctx, nexa_sd_info_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sd_enabled) return NEXA_ERR_NO_SD;
    out->mounted = true;
    out->total_mb = 4096;
    out->free_mb = 3512;
    return NEXA_OK;
}

static nexa_err_t sim_sd_list(void *ctx, const char *path,
                              nexa_dir_entry_t *entries, size_t max_entries,
                              size_t *out_count) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sd_enabled) return NEXA_ERR_NO_SD;

    char host_path[768];
    build_host_path(s, path, host_path, sizeof(host_path));
    DIR *d = opendir(host_path);
    if (!d) return NEXA_ERR_NOT_FOUND;

    size_t n = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && n < max_entries) {
        if (ent->d_name[0] == '.') continue;
        char full[1024];
        snprintf(full, sizeof(full), "%s/%s", host_path, ent->d_name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        snprintf(entries[n].name, sizeof(entries[n].name), "%s", ent->d_name);
        entries[n].is_dir = S_ISDIR(st.st_mode);
        entries[n].size_bytes = entries[n].is_dir ? 0 : (uint32_t)st.st_size;
        n++;
    }
    closedir(d);
    *out_count = n;
    return NEXA_OK;
}

static nexa_err_t sim_sd_read(void *ctx, const char *path, size_t offset,
                              uint8_t *buf, size_t len, size_t *out_read,
                              uint32_t *out_total) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sd_enabled) return NEXA_ERR_NO_SD;

    char host_path[768];
    build_host_path(s, path, host_path, sizeof(host_path));
    struct stat st;
    if (stat(host_path, &st) != 0) return NEXA_ERR_NOT_FOUND;
    if (out_total) *out_total = (uint32_t)st.st_size;

    FILE *f = fopen(host_path, "rb");
    if (!f) return NEXA_ERR_IO;
    if (offset > 0) fseek(f, (long)offset, SEEK_SET);
    *out_read = fread(buf, 1, len, f);
    fclose(f);
    return NEXA_OK;
}

static bool sim_sd_exists(void *ctx, const char *path) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sd_enabled) return false;
    char host_path[768];
    build_host_path(s, path, host_path, sizeof(host_path));
    struct stat st;
    return stat(host_path, &st) == 0;
}

static nexa_err_t sim_sd_mkdir(void *ctx, const char *path) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sd_enabled) return NEXA_ERR_NO_SD;
    char host_path[768];
    build_host_path(s, path, host_path, sizeof(host_path));
    if (mkdir(host_path, 0755) == 0 || errno == EEXIST) return NEXA_OK;
    return NEXA_ERR_IO;
}

static bool sim_is_safe_rel_path(const char *path) {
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

static nexa_err_t sim_rm_rf(const char *host_path, int depth, uint32_t *deleted_count) {
    if (depth > 8) return NEXA_ERR_FULL;
    struct stat st;
    if (stat(host_path, &st) != 0) {
        return (errno == ENOENT) ? NEXA_ERR_NOT_FOUND : NEXA_ERR_IO;
    }
    if (!S_ISDIR(st.st_mode)) {
        if (unlink(host_path) == 0) {
            if (deleted_count) (*deleted_count)++;
            return NEXA_OK;
        }
        return NEXA_ERR_IO;
    }
    DIR *d = opendir(host_path);
    if (!d) return NEXA_ERR_IO;
    struct dirent *ent;
    char child[1024];
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        snprintf(child, sizeof(child), "%s/%s", host_path, ent->d_name);
        (void)sim_rm_rf(child, depth + 1, deleted_count);
    }
    closedir(d);
    if (rmdir(host_path) == 0) {
        if (deleted_count) (*deleted_count)++;
        return NEXA_OK;
    }
    return NEXA_ERR_IO;
}

static nexa_err_t sim_sd_delete(void *ctx, const char *path) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sd_enabled) return NEXA_ERR_NO_SD;
    if (!sim_is_safe_rel_path(path)) return NEXA_ERR_INVALID_ARG;
    char host_path[768];
    build_host_path(s, path, host_path, sizeof(host_path));
    if (strlen(host_path) <= strlen(s->sd_root) + 1U) {
        return NEXA_ERR_INVALID_ARG;
    }
    uint32_t deleted = 0;
    return sim_rm_rf(host_path, 0, &deleted);
}

static nexa_err_t sim_sd_clean_all(void *ctx, uint32_t *out_deleted_count) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (out_deleted_count) *out_deleted_count = 0;
    if (!s->sd_enabled) return NEXA_ERR_NO_SD;
    DIR *d = opendir(s->sd_root);
    if (!d) return NEXA_ERR_IO;
    uint32_t deleted = 0;
    struct dirent *ent;
    char child[1024];
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        snprintf(child, sizeof(child), "%s/%s", s->sd_root, ent->d_name);
        (void)sim_rm_rf(child, 0, &deleted);
    }
    closedir(d);
    if (out_deleted_count) *out_deleted_count = deleted;
    return NEXA_OK;
}

static bool sim_audio_avail(void *ctx, char *reason, size_t len) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->audio_enabled) {
        if (reason) snprintf(reason, len, "Simulator: audio disabled (--no-audio)");
        return false;
    }
    return true;
}

static nexa_err_t sim_audio_start_rec(void *ctx, const char *wav_path) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->audio_enabled) return NEXA_ERR_UNAVAILABLE;
    if (!s->sd_enabled) return NEXA_ERR_NO_SD;
    s->recording = true;
    s->rec_start_ms = sim_monotonic_ms(s);
    snprintf(s->rec_rel_path, sizeof(s->rec_rel_path), "%s", wav_path);
    printf("[SIM AUDIO] Mock recording started -> %s\n", wav_path);
    return NEXA_OK;
}

static nexa_err_t sim_audio_stop_rec(void *ctx, uint32_t *out_bytes) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->recording) return NEXA_ERR_INVALID_ARG;
    s->recording = false;

    uint64_t dur_ms = sim_monotonic_ms(s) - s->rec_start_ms;
    if (dur_ms < 500) dur_ms = 500;
    uint32_t samples = (uint32_t)((dur_ms * 16000ULL) / 1000ULL);
    if (samples > 16000U * 10U) samples = 16000U * 10U;
    uint32_t data_bytes = samples * 2U;

    char host_path[768];
    build_host_path(s, s->rec_rel_path, host_path, sizeof(host_path));
    FILE *f = fopen(host_path, "wb");
    if (!f) return NEXA_ERR_IO;

    uint8_t hdr[NEXA_WAV_HEADER_SIZE];
    nexa_wav_encode_header(hdr, 16000, 1, 16, data_bytes);
    fwrite(hdr, 1, NEXA_WAV_HEADER_SIZE, f);

    /* Write quiet 440 Hz simulator test tone so generated WAV is structurally valid */
    for (uint32_t i = 0; i < samples; i++) {
        int16_t smp = (int16_t)(2200.0 * sin(2.0 * 3.14159265 * 440.0 * (double)i / 16000.0));
        fwrite(&smp, sizeof(int16_t), 1, f);
    }
    fclose(f);
    if (out_bytes) *out_bytes = NEXA_WAV_HEADER_SIZE + data_bytes;
    return NEXA_OK;
}

static void sim_audio_rec_status(void *ctx, nexa_rec_status_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    memset(out, 0, sizeof(*out));
    out->active = s->recording;
    if (s->recording) {
        out->elapsed_ms = (uint32_t)(sim_monotonic_ms(s) - s->rec_start_ms);
        out->level_pct = (uint8_t)(30U + ((out->elapsed_ms / 150U) % 55U));
        snprintf(out->current_path, sizeof(out->current_path), "%s", s->rec_rel_path);
    }
}

static nexa_err_t sim_audio_start_play(void *ctx, const char *wav_path) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->audio_enabled) return NEXA_ERR_UNAVAILABLE;
    if (!sim_sd_exists(ctx, wav_path)) return NEXA_ERR_NOT_FOUND;
    s->playing = true;
    s->play_until_ms = sim_monotonic_ms(s) + 2000ULL;
    printf("[SIM AUDIO] Mock playback -> %s\n", wav_path);
    return NEXA_OK;
}

static void sim_audio_stop_play(void *ctx) {
    ((sim_hal_ctx_t *)ctx)->playing = false;
}

static bool sim_audio_is_playing(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (s->playing && sim_monotonic_ms(s) >= s->play_until_ms) {
        s->playing = false;
    }
    return s->playing;
}

static void sim_audio_set_vol(void *ctx, uint8_t vol, bool muted) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->vol_pct = vol;
    s->muted = muted;
}

static void sim_get_device_info(void *ctx, nexa_device_info_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    memset(out, 0, sizeof(*out));
    out->uptime_ms = sim_monotonic_ms(s);
    out->fw_version = NEXA_FW_VERSION;
    out->board_name = "ES3C35P (Host Simulator)";
    out->cpu_freq_mhz = 240;
    out->heap_free_bytes = 264 * 1024;
    out->heap_total_bytes = 320 * 1024;
    out->heap_largest_dma_bytes = 128 * 1024;
    out->psram_free_bytes = 7950 * 1024;
    out->psram_total_bytes = 8192 * 1024;
    out->flash_size_bytes = 16 * 1024 * 1024;
    out->sd_mounted = s->sd_enabled;
    out->sd_total_mb = s->sd_enabled ? 4096 : 0;
    out->sd_free_mb = s->sd_enabled ? 3512 : 0;
    out->touch_available = true;
    out->usb_connected = true;
    out->reset_reason = "Power-On";
    out->audio_available = s->audio_enabled;
    out->rgb_available = true;
    out->is_simulator = true;
}

static void sim_wifi_get_status(void *ctx, nexa_wifi_status_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (out) *out = s->wifi;
}

static nexa_err_t sim_wifi_set_off(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    memset(&s->wifi, 0, sizeof(s->wifi));
    s->wifi.mode = NEXA_WIFI_OFF;
    snprintf(s->wifi.ap_ssid, sizeof(s->wifi.ap_ssid), "NEXA-ONE-SIM");
    snprintf(s->wifi.ap_ip, sizeof(s->wifi.ap_ip), "192.168.4.1");
    return NEXA_OK;
}

static nexa_err_t sim_wifi_start_scan(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->wifi.ap_active = false;
    s->wifi.mode = NEXA_WIFI_STA;
    s->wifi.scanning = false;
    s->wifi.last_error[0] = '\0';
    s->sim_aps[0] = (nexa_wifi_ap_record_t){
        .ssid = "NEXA_Lab_24G", .bssid = {0xA4, 0x2B, 0xB0, 0x11, 0x22, 0x01},
        .rssi = -48, .channel = 1, .secured = true, .hidden = false, .auth_str = "WPA2"
    };
    s->sim_aps[1] = (nexa_wifi_ap_record_t){
        .ssid = "Phone_Hotspot_24G", .bssid = {0x3A, 0xC1, 0x8F, 0x44, 0x55, 0x02},
        .rssi = -54, .channel = 6, .secured = true, .hidden = false, .auth_str = "WPA2/3"
    };
    s->sim_aps[2] = (nexa_wifi_ap_record_t){
        .ssid = "Home_WiFi", .bssid = {0xD8, 0x0D, 0x17, 0x77, 0x88, 0x03},
        .rssi = -63, .channel = 11, .secured = true, .hidden = false, .auth_str = "WPA2"
    };
    s->sim_aps[3] = (nexa_wifi_ap_record_t){
        .ssid = "Guest_Open", .bssid = {0xE0, 0x63, 0xDA, 0x99, 0xAA, 0x04},
        .rssi = -73, .channel = 13, .secured = false, .hidden = false, .auth_str = "OPEN"
    };
    s->sim_aps[4] = (nexa_wifi_ap_record_t){
        .ssid = "", .bssid = {0x9C, 0xA2, 0xF4, 0xBB, 0xCC, 0x05},
        .rssi = -79, .channel = 3, .secured = true, .hidden = true, .auth_str = "WPA2"
    };
    s->sim_ap_count = nexa_wifi_sort_and_dedup(s->sim_aps, 5);
    return NEXA_OK;
}

static size_t sim_wifi_get_scan_results(void *ctx, nexa_wifi_ap_record_t *out, size_t max_entries) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    size_t n = s->sim_ap_count < max_entries ? s->sim_ap_count : max_entries;
    if (n > 0) memcpy(out, s->sim_aps, n * sizeof(nexa_wifi_ap_record_t));
    return n;
}

static nexa_err_t sim_wifi_connect_sta(void *ctx, const char *ssid, const char *password) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    (void)password;
    s->wifi.ap_active = false;
    s->wifi.mode = NEXA_WIFI_STA;
    s->wifi.sta_connected = true;
    s->wifi.connecting = false;
    s->wifi.sta_rssi = -52;
    s->wifi.sta_channel = 6;
    snprintf(s->wifi.sta_ssid, sizeof(s->wifi.sta_ssid), "%s", ssid);
    snprintf(s->wifi.sta_ip, sizeof(s->wifi.sta_ip), "192.168.1.42");
    snprintf(s->wifi.sta_gw, sizeof(s->wifi.sta_gw), "192.168.1.1");
    snprintf(s->wifi.sta_mask, sizeof(s->wifi.sta_mask), "255.255.255.0");
    snprintf(s->wifi.sta_dns, sizeof(s->wifi.sta_dns), "1.1.1.1");
    snprintf(s->wifi.mac_str, sizeof(s->wifi.mac_str), "AA:BB:CC:DD:EE:01");
    s->wifi.last_error[0] = '\0';
    return NEXA_OK;
}

static nexa_err_t sim_wifi_disconnect_sta(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->wifi.sta_connected = false;
    s->wifi.sta_ssid[0] = '\0';
    s->wifi.sta_ip[0] = '\0';
    s->wifi.sta_gw[0] = '\0';
    s->wifi.sta_mask[0] = '\0';
    s->wifi.sta_dns[0] = '\0';
    return NEXA_OK;
}

static nexa_err_t sim_wifi_start_ap(void *ctx, const char *ssid, const char *password, uint8_t channel) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    char err[64] = {0};
    if (!nexa_wifi_validate_ap_config(ssid, password, err, sizeof(err))) {
        snprintf(s->wifi.last_error, sizeof(s->wifi.last_error), "%s", err);
        return NEXA_ERR_INVALID_ARG;
    }
    s->wifi.sta_connected = false;
    s->wifi.mode = NEXA_WIFI_AP;
    s->wifi.ap_active = true;
    s->wifi.ap_channel = channel;
    s->wifi.ap_clients = 1;
    snprintf(s->wifi.ap_client_macs[0], sizeof(s->wifi.ap_client_macs[0]), "3A:C1:8F:44:55:02");
    snprintf(s->wifi.ap_ssid, sizeof(s->wifi.ap_ssid), "%s", ssid);
    snprintf(s->wifi.ap_pass, sizeof(s->wifi.ap_pass), "%s", password ? password : "");
    snprintf(s->wifi.ap_ip, sizeof(s->wifi.ap_ip), "192.168.4.1");
    snprintf(s->wifi.mac_str, sizeof(s->wifi.mac_str), "AA:BB:CC:DD:EE:02");
    return NEXA_OK;
}

static nexa_err_t sim_wifi_start_ping(void *ctx, const char *target_ip) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    memset(&s->sim_ping, 0, sizeof(s->sim_ping));
    s->sim_ping.running = false;
    s->sim_ping.done = true;
    snprintf(s->sim_ping.target, sizeof(s->sim_ping.target), "%s", target_ip ? target_ip : "1.1.1.1");
    s->sim_ping.tx = 4;
    s->sim_ping.rx = 4;
    s->sim_ping.avg_ms = 14;
    s->sim_ping.min_ms = 11;
    s->sim_ping.max_ms = 19;
    snprintf(s->sim_ping.status_msg, sizeof(s->sim_ping.status_msg),
             "4/4 rx avg 14ms (11..19ms)");
    return NEXA_OK;
}

static void sim_wifi_get_ping_result(void *ctx, nexa_wifi_ping_result_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (out) *out = s->sim_ping;
}

static nexa_err_t sim_radxa_probe(void *ctx, uint8_t transport, char *out_msg, size_t len) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    (void)transport;
    s->sim_radxa.connected = true;
    s->sim_radxa.link_ready = true;
    s->sim_radxa.full_caps = true;
    s->sim_radxa.has_temp = true;
    s->sim_radxa.cpu_pct = 24.5f;
    s->sim_radxa.ram_pct = 38.2f;
    s->sim_radxa.temp_c = 52.5f;
    s->sim_radxa.disk_pct = 49.0f;
    s->sim_radxa.uptime_s = 7420U;
    snprintf(s->sim_radxa.network, sizeof(s->sim_radxa.network), "wlan0");
    snprintf(s->sim_radxa.ip_addr, sizeof(s->sim_radxa.ip_addr), "192.168.1.215");
    snprintf(s->sim_radxa.cwd, sizeof(s->sim_radxa.cwd), "/home/radxa");
    s->sim_radxa.rx_packets++;
    s->sim_radxa.last_rx_ms = sim_monotonic_ms(s);
    snprintf(s->sim_radxa.status_msg, sizeof(s->sim_radxa.status_msg), "Connected (wlan0)");
    if (s->sim_radxa_full.term_cwd[0] == '\0') {
        snprintf(s->sim_radxa_full.term_cwd, sizeof(s->sim_radxa_full.term_cwd), "/home/radxa");
        snprintf(s->sim_radxa_full.term_out, sizeof(s->sim_radxa_full.term_out), "radxa@radxa-zero3:~$ ");
        snprintf(s->sim_radxa_full.files_path, sizeof(s->sim_radxa_full.files_path), "/home/radxa");
        snprintf(s->sim_radxa_full.files_parent, sizeof(s->sim_radxa_full.files_parent), "/home");
        snprintf(s->sim_radxa_full.files_entries, sizeof(s->sim_radxa_full.files_entries),
                 "D|projects|0\nD|nexa-one-full|0\nF|README.md|1024");
        s->sim_radxa_full.files_seq = 1;
        s->sim_radxa_full.rwifi_radio = true;
        snprintf(s->sim_radxa_full.rwifi_ssid, sizeof(s->sim_radxa_full.rwifi_ssid), "KhanhMap");
        snprintf(s->sim_radxa_full.rwifi_ip, sizeof(s->sim_radxa_full.rwifi_ip), "192.168.1.215");
        snprintf(s->sim_radxa_full.rwifi_status, sizeof(s->sim_radxa_full.rwifi_status), "Connected: KhanhMap");
        snprintf(s->sim_radxa_full.rwifi_items, sizeof(s->sim_radxa_full.rwifi_items),
                 "*|KhanhMap|78|WPA2\n|iPhone_5G|66|WPA2/3\n|Nexa_Lab|54|WPA2");
        s->sim_radxa_full.rwifi_seq = 1;
        s->sim_radxa_full.rbt_powered = true;
        snprintf(s->sim_radxa_full.rbt_name, sizeof(s->sim_radxa_full.rbt_name), "radxa-zero3");
        snprintf(s->sim_radxa_full.rbt_status, sizeof(s->sim_radxa_full.rbt_status), "BT ON (1 conn / 3 devs)");
        snprintf(s->sim_radxa_full.rbt_items, sizeof(s->sim_radxa_full.rbt_items),
                 "C|AA:BB:CC:11:22:33|JBL Flip 6\nP|12:34:56:78:9A:BC|Keychron K3\nF|54:12:C6:53:CB:57|BLE Tag");
        s->sim_radxa_full.rbt_seq = 1;
    }
    if (out_msg && len > 0) {
        snprintf(out_msg, len, "SIM Radxa Zero 3W connected (wlan0)");
    }
    return NEXA_OK;
}

static void sim_radxa_get_telemetry(void *ctx, nexa_radxa_telemetry_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!out) return;
    if (s->sim_radxa.connected) {
        s->sim_radxa.last_rx_ms = sim_monotonic_ms(s);
    }
    *out = s->sim_radxa;
}

static nexa_err_t sim_radxa_request_power(void *ctx, const char *action) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sim_radxa.connected) return NEXA_ERR_UNAVAILABLE;
    snprintf(s->sim_radxa.status_msg, sizeof(s->sim_radxa.status_msg),
             "SIM power req: %.16s", action ? action : "");
    return NEXA_OK;
}

static void sim_radxa_get_full(void *ctx, nexa_radxa_full_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (out) *out = s->sim_radxa_full;
}

static nexa_err_t sim_radxa_ai_ask_mode(void *ctx, const char *prompt, bool new_chat, bool agent_mode) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    (void)new_chat;
    if (!s->sim_radxa.connected) return NEXA_ERR_UNAVAILABLE;
    s->sim_radxa_full.ai_busy = false;
    s->sim_radxa_full.ai_ready = true;
    s->sim_radxa_full.ai_agent_mode = agent_mode;
    s->sim_radxa_full.ai_seq++;
    s->sim_radxa_full.ai_stage[0] = '\0';
    s->sim_radxa_full.ai_error[0] = '\0';
    snprintf(s->sim_radxa_full.ai_prompt, sizeof(s->sim_radxa_full.ai_prompt), "%.191s", prompt ? prompt : "");
    snprintf(s->sim_radxa_full.ai_reply, sizeof(s->sim_radxa_full.ai_reply),
             "You: %.64s\n\nCodex (%s): Radxa Zero 3W healthy - CPU 24.5%%, RAM 38.2%%, Temp 52.5C on wlan0 (192.168.1.215).",
             prompt ? prompt : "", agent_mode ? "Agent" : "RO");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_ai_ask(void *ctx, const char *prompt, bool new_chat) {
    return sim_radxa_ai_ask_mode(ctx, prompt, new_chat, false);
}

static nexa_err_t sim_radxa_ai_cancel(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.ai_busy = false;
    s->sim_radxa_full.ai_seq++;
    snprintf(s->sim_radxa_full.ai_stage, sizeof(s->sim_radxa_full.ai_stage), "Cancelled");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_ai_send_voice(void *ctx, const char *lang, bool agent_mode) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_voice_rec = false;
    const char *q = (lang && strcmp(lang, "en") == 0)
                        ? "Check Radxa CPU temperature"
                        : "Kiem tra nhiet do CPU va dung luong o cung";
    return sim_radxa_ai_ask_mode(s, q, false, agent_mode);
}

static nexa_err_t sim_audio_voice_start(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_voice_rec = true;
    s->sim_voice_start_ms = sim_monotonic_ms(s);
    return NEXA_OK;
}

static nexa_err_t sim_audio_voice_stop(void *ctx, uint32_t *out_bytes) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_voice_rec = false;
    if (out_bytes) *out_bytes = 32000U;
    return NEXA_OK;
}

static void sim_audio_voice_status(void *ctx, bool *out_active, uint32_t *out_elapsed_ms,
                                   uint8_t *out_level_pct, uint32_t *out_bytes) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    uint32_t el = s->sim_voice_rec ? (uint32_t)(sim_monotonic_ms(s) - s->sim_voice_start_ms) : 0U;
    if (out_active) *out_active = s->sim_voice_rec;
    if (out_elapsed_ms) *out_elapsed_ms = el;
    if (out_level_pct) *out_level_pct = s->sim_voice_rec ? (uint8_t)(25U + ((el / 120U) % 55U)) : 0U;
    if (out_bytes) *out_bytes = s->sim_voice_rec ? (el * 32U) : 0U;
}

static nexa_err_t sim_radxa_term_exec(void *ctx, const char *cmd) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sim_radxa.connected) return NEXA_ERR_UNAVAILABLE;
    s->sim_radxa_full.term_busy = false;
    s->sim_radxa_full.term_rc = 0;
    s->sim_radxa_full.term_seq++;
    snprintf(s->sim_radxa_full.term_last_cmd, sizeof(s->sim_radxa_full.term_last_cmd), "%s", cmd ? cmd : "");
    snprintf(s->sim_radxa_full.term_cwd, sizeof(s->sim_radxa_full.term_cwd), "/home/radxa/projects");
    snprintf(s->sim_radxa_full.term_out, sizeof(s->sim_radxa_full.term_out),
             "~/projects$ %s\nwlan0 UP 192.168.1.215/24\n/dev/mmcblk0p2  29G  13G  15G 46%%\n~/projects$ ",
             cmd ? cmd : "");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_term_input(void *ctx, const char *data) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sim_radxa.connected || !data) return NEXA_ERR_UNAVAILABLE;
    s->sim_radxa_full.term_seq++;
    size_t cur = strlen(s->sim_radxa_full.term_out);
    snprintf(s->sim_radxa_full.term_out + cur,
             sizeof(s->sim_radxa_full.term_out) - cur, "%s", data);
    return NEXA_OK;
}

static nexa_err_t sim_radxa_term_interrupt(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.term_busy = false;
    s->sim_radxa_full.term_seq++;
    return NEXA_OK;
}

static nexa_err_t sim_radxa_term_clear(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.term_seq++;
    snprintf(s->sim_radxa_full.term_out, sizeof(s->sim_radxa_full.term_out), "%s$ ",
             s->sim_radxa_full.term_cwd[0] ? s->sim_radxa_full.term_cwd : "~");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_term_sync(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.term_seq++;
    if (s->sim_radxa_full.term_out[0] == '\0') {
        snprintf(s->sim_radxa_full.term_out, sizeof(s->sim_radxa_full.term_out), "radxa@radxa-zero3:~$ ");
    }
    return NEXA_OK;
}

static nexa_err_t sim_radxa_wifi_scan(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.rwifi_seq++;
    s->sim_radxa_full.rwifi_busy = false;
    snprintf(s->sim_radxa_full.rwifi_status, sizeof(s->sim_radxa_full.rwifi_status),
             s->sim_radxa_full.rwifi_radio ? "Found 3 AP(s)" : "Radxa Wi-Fi radio OFF");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_wifi_connect(void *ctx, const char *ssid, const char *password) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    (void)password;
    s->sim_radxa_full.rwifi_radio = true;
    s->sim_radxa_full.rwifi_busy = false;
    s->sim_radxa_full.rwifi_seq++;
    snprintf(s->sim_radxa_full.rwifi_ssid, sizeof(s->sim_radxa_full.rwifi_ssid), "%s", ssid ? ssid : "");
    snprintf(s->sim_radxa_full.rwifi_ip, sizeof(s->sim_radxa_full.rwifi_ip), "192.168.1.215");
    snprintf(s->sim_radxa_full.rwifi_status, sizeof(s->sim_radxa_full.rwifi_status),
             "Connected: %.24s", s->sim_radxa_full.rwifi_ssid);
    snprintf(s->sim_radxa_full.rwifi_items, sizeof(s->sim_radxa_full.rwifi_items),
             "*|%.30s|82|WPA2\n|KhanhMap|76|WPA2\n|Nexa_Lab|54|WPA2",
             s->sim_radxa_full.rwifi_ssid);
    return NEXA_OK;
}

static nexa_err_t sim_radxa_wifi_disconnect(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.rwifi_seq++;
    s->sim_radxa_full.rwifi_ssid[0] = '\0';
    s->sim_radxa_full.rwifi_ip[0] = '\0';
    snprintf(s->sim_radxa_full.rwifi_status, sizeof(s->sim_radxa_full.rwifi_status), "Disconnected wlan0");
    snprintf(s->sim_radxa_full.rwifi_items, sizeof(s->sim_radxa_full.rwifi_items),
             "|KhanhMap|78|WPA2\n|iPhone_5G|66|WPA2/3");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_wifi_power(void *ctx, bool on) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.rwifi_radio = on;
    s->sim_radxa_full.rwifi_seq++;
    snprintf(s->sim_radxa_full.rwifi_status, sizeof(s->sim_radxa_full.rwifi_status),
             on ? "Wi-Fi radio ON" : "Radxa Wi-Fi radio OFF");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_bt_status(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.rbt_seq++;
    return NEXA_OK;
}

static nexa_err_t sim_radxa_bt_scan(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.rbt_powered = true;
    s->sim_radxa_full.rbt_scanning = false;
    s->sim_radxa_full.rbt_seq++;
    snprintf(s->sim_radxa_full.rbt_status, sizeof(s->sim_radxa_full.rbt_status), "BT scan complete (3 devs)");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_bt_action(void *ctx, const char *action, const char *mac) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.rbt_seq++;
    if (strcmp(action, "power_off") == 0) {
        s->sim_radxa_full.rbt_powered = false;
        snprintf(s->sim_radxa_full.rbt_status, sizeof(s->sim_radxa_full.rbt_status), "BT Powered OFF");
    } else if (strcmp(action, "power_on") == 0) {
        s->sim_radxa_full.rbt_powered = true;
        snprintf(s->sim_radxa_full.rbt_status, sizeof(s->sim_radxa_full.rbt_status), "BT Powered ON");
    } else {
        snprintf(s->sim_radxa_full.rbt_status, sizeof(s->sim_radxa_full.rbt_status),
                 "BT %.12s %.17s OK", action ? action : "", mac ? mac : "");
    }
    return NEXA_OK;
}

static void sim_ble_get_status(void *ctx, nexa_ble_status_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (out) *out = s->sim_ble;
}

static nexa_err_t sim_ble_set_off(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    memset(&s->sim_ble, 0, sizeof(s->sim_ble));
    s->sim_ble.mode = NEXA_BLE_OFF;
    snprintf(s->sim_ble.adv_name, sizeof(s->sim_ble.adv_name), "NEXA-ONE-BLE");
    snprintf(s->sim_ble.status_msg, sizeof(s->sim_ble.status_msg), "BLE OFF");
    return NEXA_OK;
}

static nexa_err_t sim_ble_start_scan(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_ble.enabled = true;
    s->sim_ble.scanning = false;
    s->sim_ble.advertising = false;
    s->sim_ble.mode = NEXA_BLE_IDLE;
    s->sim_ble_count = 0;
    nexa_ble_device_t sample[4] = {
        { .name = "radxa-zero3", .addr = "38:7A:CC:49:70:46", .rssi = -46, .connectable = true, .addr_type = 0 },
        { .name = "iPhone BLE", .addr = "54:12:C6:53:CB:57", .rssi = -59, .connectable = true, .addr_type = 1 },
        { .name = "SmartWatch", .addr = "6C:10:6E:0F:6C:F2", .rssi = -67, .connectable = true, .addr_type = 1 },
        { .name = "", .addr = "78:FC:F6:87:09:D4", .rssi = -81, .connectable = false, .addr_type = 1 },
    };
    for (int i = 0; i < 4; i++) {
        s->sim_ble_count = nexa_ble_upsert_device(s->sim_ble_devs, s->sim_ble_count, NEXA_BLE_MAX_DEVS, &sample[i]);
    }
    s->sim_ble.device_count = (uint16_t)s->sim_ble_count;
    snprintf(s->sim_ble.status_msg, sizeof(s->sim_ble.status_msg), "BLE Scan done: %u dev(s)", (unsigned)s->sim_ble_count);
    return NEXA_OK;
}

static size_t sim_ble_get_scan_results(void *ctx, nexa_ble_device_t *out, size_t max_entries) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    size_t n = (s->sim_ble_count < max_entries) ? s->sim_ble_count : max_entries;
    if (n > 0) memcpy(out, s->sim_ble_devs, n * sizeof(nexa_ble_device_t));
    return n;
}

static nexa_err_t sim_ble_start_adv(void *ctx, const char *name) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_ble.enabled = true;
    s->sim_ble.scanning = false;
    s->sim_ble.advertising = true;
    s->sim_ble.mode = NEXA_BLE_ADVERTISING;
    snprintf(s->sim_ble.adv_name, sizeof(s->sim_ble.adv_name), "%s", (name && name[0]) ? name : "NEXA-ONE-BLE");
    snprintf(s->sim_ble.status_msg, sizeof(s->sim_ble.status_msg), "Beacon ON: %s", s->sim_ble.adv_name);
    return NEXA_OK;
}

static nexa_err_t sim_ble_stop_adv(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_ble.advertising = false;
    s->sim_ble.mode = s->sim_ble.enabled ? NEXA_BLE_IDLE : NEXA_BLE_OFF;
    snprintf(s->sim_ble.status_msg, sizeof(s->sim_ble.status_msg), "Beacon stopped");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_tasks_fetch(void *ctx, const char *view) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!s->sim_radxa.connected) return NEXA_ERR_UNAVAILABLE;
    const char *v = (view && view[0]) ? view : "overview";
    s->sim_radxa_full.tasks_seq++;
    snprintf(s->sim_radxa_full.tasks_view, sizeof(s->sim_radxa_full.tasks_view), "%s", v);
    if (strcmp(v, "projects") == 0) {
        snprintf(s->sim_radxa_full.tasks_items, sizeof(s->sim_radxa_full.tasks_items),
                 "nexa-one|main\nasmara|main\neranin-web|feat/ui");
        snprintf(s->sim_radxa_full.tasks_text, sizeof(s->sim_radxa_full.tasks_text), "3 projects");
    } else if (strcmp(v, "services") == 0) {
        snprintf(s->sim_radxa_full.tasks_items, sizeof(s->sim_radxa_full.tasks_items),
                 "nexa.service|user|active\nssh.service|sys|active\npipewire.service|user|active");
        snprintf(s->sim_radxa_full.tasks_text, sizeof(s->sim_radxa_full.tasks_text), "Services OK");
    } else {
        s->sim_radxa_full.tasks_items[0] = '\0';
        snprintf(s->sim_radxa_full.tasks_text, sizeof(s->sim_radxa_full.tasks_text),
                 "Host: radxa-zero3 (192.168.1.215)\nUptime: 2h 03m | Load: 0.42 0.31 0.25\nCodex: READY (read-only)");
    }
    return NEXA_OK;
}

static nexa_err_t sim_radxa_tasks_action(void *ctx, const char *action, const char *target) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.tasks_seq++;
    s->sim_radxa_full.tasks_items[0] = '\0';
    snprintf(s->sim_radxa_full.tasks_text, sizeof(s->sim_radxa_full.tasks_text),
             "Action %.24s on %.32s: OK", action ? action : "", target ? target : "");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_files_list(void *ctx, const char *path) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.files_seq++;
    snprintf(s->sim_radxa_full.files_path, sizeof(s->sim_radxa_full.files_path), "%s",
             (path && path[0]) ? path : "/home/radxa");
    snprintf(s->sim_radxa_full.files_parent, sizeof(s->sim_radxa_full.files_parent), "/home");
    snprintf(s->sim_radxa_full.files_entries, sizeof(s->sim_radxa_full.files_entries),
             "D|projects|0\nD|nexa-one-full|0\nF|README.md|1024\nF|notes.txt|256");
    return NEXA_OK;
}

static nexa_err_t sim_radxa_files_read(void *ctx, const char *path) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_radxa_full.preview_seq++;
    snprintf(s->sim_radxa_full.preview_path, sizeof(s->sim_radxa_full.preview_path), "%s", path ? path : "");
    snprintf(s->sim_radxa_full.preview_text, sizeof(s->sim_radxa_full.preview_text),
             "# Radxa Preview\nSample content for %.64s", path ? path : "");
    return NEXA_OK;
}

static nexa_err_t sim_nvs_get_str(void *ctx, const char *key, char *out_buf, size_t max_len) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    for (int i = 0; i < 32; i++) {
        if (s->sim_strs[i].used && strcmp(s->sim_strs[i].key, key) == 0) {
            snprintf(out_buf, max_len, "%s", s->sim_strs[i].val);
            return NEXA_OK;
        }
    }
    return NEXA_ERR_NOT_FOUND;
}

static nexa_err_t sim_nvs_set_str(void *ctx, const char *key, const char *val) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    for (int i = 0; i < 32; i++) {
        if (s->sim_strs[i].used && strcmp(s->sim_strs[i].key, key) == 0) {
            snprintf(s->sim_strs[i].val, sizeof(s->sim_strs[i].val), "%s", val ? val : "");
            return NEXA_OK;
        }
    }
    for (int i = 0; i < 32; i++) {
        if (!s->sim_strs[i].used) {
            s->sim_strs[i].used = true;
            snprintf(s->sim_strs[i].key, sizeof(s->sim_strs[i].key), "%s", key);
            snprintf(s->sim_strs[i].val, sizeof(s->sim_strs[i].val), "%s", val ? val : "");
            return NEXA_OK;
        }
    }
    return NEXA_ERR_FULL;
}

static bool sim_audio_preview(void *ctx) {
    (void)ctx;
    puts("[SIM] Speaker preview requested (no physical output)");
    return true;
}

static void sim_audio_play_beep(void *ctx, uint16_t freq_hz, uint16_t duration_ms) {
    (void)ctx;
    printf("[SIM BEEP] %u Hz for %u ms\n", (unsigned)freq_hz, (unsigned)duration_ms);
}

static nexa_err_t sim_net_sync_ntp(void *ctx) {
    ((sim_hal_ctx_t *)ctx)->sim_ntp_synced = true;
    return NEXA_OK;
}

static bool sim_net_get_wall_epoch(void *ctx, int64_t *out_epoch_sec, bool *out_synced) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (out_synced) *out_synced = s->sim_ntp_synced;
    if (out_epoch_sec) *out_epoch_sec = (int64_t)time(NULL);
    return s->sim_ntp_synced;
}

static nexa_err_t sim_net_weather_start(void *ctx, const char *lat, const char *lon, const char *city) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    (void)lat; (void)lon;
    s->sim_weather.loading = false;
    s->sim_weather.valid = true;
    snprintf(s->sim_weather.city, sizeof(s->sim_weather.city), "%s", city ? city : "Ho Chi Minh");
    s->sim_weather.temp_c = 31.4f;
    s->sim_weather.humidity_pct = 68;
    s->sim_weather.wind_kmh = 11.2f;
    s->sim_weather.weather_code = 2;
    snprintf(s->sim_weather.desc, sizeof(s->sim_weather.desc), "Partly Cloudy (SIM)");
    s->sim_weather.error[0] = '\0';
    return NEXA_OK;
}

static void sim_net_weather_get(void *ctx, nexa_weather_state_t *out) {
    if (out) *out = ((sim_hal_ctx_t *)ctx)->sim_weather;
}

static nexa_err_t sim_net_ha_call(void *ctx, const char *url, const char *token,
                                  const char *domain, const char *service, const char *entity_id) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    (void)url; (void)token;
    snprintf(s->sim_ha_st, sizeof(s->sim_ha_st), "SIM HTTP 200: %s.%s -> %s", domain, service, entity_id);
    return NEXA_OK;
}

static void sim_net_ha_get_status(void *ctx, char *out, size_t len) {
    snprintf(out, len, "%s", ((sim_hal_ctx_t *)ctx)->sim_ha_st);
}

static nexa_err_t sim_net_voice_query(void *ctx, const char *url, const char *api_key, const char *prompt) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    (void)url; (void)api_key;
    s->sim_voice.loading = false;
    s->sim_voice.ready = true;
    snprintf(s->sim_voice.last_prompt, sizeof(s->sim_voice.last_prompt), "%s", prompt ? prompt : "");
    snprintf(s->sim_voice.reply, sizeof(s->sim_voice.reply), "SIM Cloud AI response to: %.48s", prompt ? prompt : "");
    return NEXA_OK;
}

static void sim_net_voice_get(void *ctx, nexa_voice_state_t *out) {
    if (out) *out = ((sim_hal_ctx_t *)ctx)->sim_voice;
}

static nexa_err_t sim_net_port_check_start(void *ctx, const char *host, uint16_t port) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    snprintf(s->sim_port_st, sizeof(s->sim_port_st), "SIM TCP %s:%u -> OPEN (12ms)", host, (unsigned)port);
    return NEXA_OK;
}

static void sim_net_port_check_get(void *ctx, char *out, size_t len, bool *out_running) {
    if (out_running) *out_running = false;
    snprintf(out, len, "%s", ((sim_hal_ctx_t *)ctx)->sim_port_st);
}

static nexa_err_t sim_mqtt_connect(void *ctx, const char *broker_uri) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_mqtt.connected = true;
    snprintf(s->sim_mqtt.broker, sizeof(s->sim_mqtt.broker), "%s", broker_uri);
    snprintf(s->sim_mqtt.status, sizeof(s->sim_mqtt.status), "SIM Connected");
    return NEXA_OK;
}

static nexa_err_t sim_mqtt_disconnect(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_mqtt.connected = false;
    snprintf(s->sim_mqtt.status, sizeof(s->sim_mqtt.status), "Disconnected");
    return NEXA_OK;
}

static nexa_err_t sim_mqtt_sub(void *ctx, const char *topic) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    snprintf(s->sim_mqtt.last_topic, sizeof(s->sim_mqtt.last_topic), "%s", topic);
    snprintf(s->sim_mqtt.status, sizeof(s->sim_mqtt.status), "SIM Subscribed");
    return NEXA_OK;
}

static nexa_err_t sim_mqtt_pub(void *ctx, const char *topic, const char *payload) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    snprintf(s->sim_mqtt.last_topic, sizeof(s->sim_mqtt.last_topic), "%s", topic);
    snprintf(s->sim_mqtt.last_msg, sizeof(s->sim_mqtt.last_msg), "%s", payload);
    snprintf(s->sim_mqtt.status, sizeof(s->sim_mqtt.status), "SIM Published");
    return NEXA_OK;
}

static void sim_mqtt_get_status(void *ctx, nexa_mqtt_state_t *out) {
    if (out) *out = ((sim_hal_ctx_t *)ctx)->sim_mqtt;
}

static nexa_err_t sim_uart_open(void *ctx, uint32_t baud) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_uart_open = true;
    snprintf(s->sim_uart_log, sizeof(s->sim_uart_log), "[SIM UART0 %lu 8N1 Open]\n> ready\n", (unsigned long)baud);
    return NEXA_OK;
}

static void sim_uart_close(void *ctx) { ((sim_hal_ctx_t *)ctx)->sim_uart_open = false; }
static bool sim_uart_is_open(void *ctx) { return ((sim_hal_ctx_t *)ctx)->sim_uart_open; }

static nexa_err_t sim_uart_send(void *ctx, const uint8_t *data, size_t len) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    size_t cur = strlen(s->sim_uart_log);
    if (cur + len + 8 < sizeof(s->sim_uart_log)) {
        snprintf(s->sim_uart_log + cur, sizeof(s->sim_uart_log) - cur, "TX> %.*s", (int)len, (const char *)data);
    }
    return NEXA_OK;
}

static size_t sim_uart_get_log(void *ctx, char *out, size_t max_len) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    size_t n = strlen(s->sim_uart_log);
    if (n >= max_len) n = max_len - 1;
    memcpy(out, s->sim_uart_log, n);
    out[n] = '\0';
    return n;
}

static void sim_uart_clear_log(void *ctx) { ((sim_hal_ctx_t *)ctx)->sim_uart_log[0] = '\0'; }

static nexa_err_t sim_gpio_set_dir(void *ctx, int pin, bool output) {
    (void)ctx; (void)pin; (void)output;
    return NEXA_OK;
}

static nexa_err_t sim_gpio_write(void *ctx, int pin, bool high) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (pin >= 0 && pin < 48) s->sim_gpio_val[pin] = high ? 1 : 0;
    return NEXA_OK;
}

static int sim_gpio_read(void *ctx, int pin) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (pin == 0) return 1;
    if (pin >= 0 && pin < 48) return s->sim_gpio_val[pin];
    return 0;
}

static int sim_adc_read_bat_mv(void *ctx) { (void)ctx; return 4120; }

static nexa_err_t sim_power_get_status(void *ctx, nexa_power_status_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (!out) return NEXA_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    out->before_trim_mv = 4120;
    out->vbat_mv = 4120 + s->trim_mv;
    out->adc_raw = 2560;
    out->adc_calibrated = true;
    out->usb_connected = true;
    out->usb_data_active = s->sim_radxa.connected;
    out->power_saving = s->sim_power_saving;
    nexa_power_eval(out);
    return NEXA_OK;
}

static void sim_set_cal(void *ctx, int16_t offset) {
    ((sim_hal_ctx_t *)ctx)->trim_mv = offset;
}

static nexa_err_t sim_power_set_saving(void *ctx, bool enabled) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_power_saving = enabled;
    return NEXA_OK;
}

static nexa_err_t sim_gps_open(void *ctx, uint32_t baud) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    nexa_gps_init(&s->sim_gps, baud ? baud : 38400U);
    s->sim_gps.uart_open = true;
    return NEXA_OK;
}

static void sim_gps_close(void *ctx) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    s->sim_gps.uart_open = false;
    s->sim_gps.connected = false;
    s->sim_gps.has_fix = false;
}

static nexa_err_t sim_gps_poll(void *ctx, nexa_gps_status_t *out) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)ctx;
    if (out) *out = s->sim_gps;
    return s->sim_gps.uart_open ? NEXA_OK : NEXA_ERR_UNAVAILABLE;
}

void nexa_sim_hal_init(nexa_hal_t *hal, const char *sd_root, const char *nvs_path,
                       bool sd_enabled, bool audio_enabled) {
    sim_hal_ctx_t *s = (sim_hal_ctx_t *)calloc(1, sizeof(sim_hal_ctx_t));
    s->boot_ms = host_now_ms();
    s->sd_enabled = sd_enabled;
    s->audio_enabled = audio_enabled;
    s->backlight_pct = 85;
    s->vol_pct = 75;
    snprintf(s->sd_root, sizeof(s->sd_root), "%s", sd_root);
    snprintf(s->nvs_path, sizeof(s->nvs_path), "%s", nvs_path);

    memset(hal, 0, sizeof(*hal));
    hal->ctx = s;
    hal->monotonic_ms = sim_monotonic_ms;
    hal->nvs_get_i32 = sim_nvs_get;
    hal->nvs_set_i32 = sim_nvs_set;
    hal->nvs_get_str = sim_nvs_get_str;
    hal->nvs_set_str = sim_nvs_set_str;
    hal->nvs_commit = sim_nvs_commit;
    hal->set_backlight = sim_set_backlight;
    hal->set_rgb = sim_set_rgb;
    hal->rgb_supported = true;
    hal->sd_is_mounted = sim_sd_mounted;
    hal->sd_retry_mount = sim_sd_retry;
    hal->sd_stat_info = sim_sd_stat;
    hal->sd_list_dir = sim_sd_list;
    hal->sd_read_file_chunk = sim_sd_read;
    hal->sd_file_exists = sim_sd_exists;
    hal->sd_mkdir = sim_sd_mkdir;
    hal->sd_delete = sim_sd_delete;
    hal->sd_clean_all = sim_sd_clean_all;
    hal->audio_is_available = sim_audio_avail;
    hal->audio_start_record = sim_audio_start_rec;
    hal->audio_stop_record = sim_audio_stop_rec;
    hal->audio_get_record_status = sim_audio_rec_status;
    hal->audio_start_play = sim_audio_start_play;
    hal->audio_stop_play = sim_audio_stop_play;
    hal->audio_is_playing = sim_audio_is_playing;
    hal->audio_set_volume = sim_audio_set_vol;
    hal->audio_preview = sim_audio_preview;
    hal->audio_play_beep = sim_audio_play_beep;
    hal->audio_voice_start = sim_audio_voice_start;
    hal->audio_voice_stop = sim_audio_voice_stop;
    hal->audio_voice_status = sim_audio_voice_status;
    hal->get_device_info = sim_get_device_info;
    sim_wifi_set_off(s);
    sim_ble_set_off(s);
    hal->wifi_get_status = sim_wifi_get_status;
    hal->wifi_set_off = sim_wifi_set_off;
    hal->wifi_start_scan = sim_wifi_start_scan;
    hal->wifi_start_passive_scan = sim_wifi_start_scan;
    hal->wifi_get_scan_results = sim_wifi_get_scan_results;
    hal->wifi_connect_sta = sim_wifi_connect_sta;
    hal->wifi_disconnect_sta = sim_wifi_disconnect_sta;
    hal->wifi_start_ap = sim_wifi_start_ap;
    hal->wifi_start_ping = sim_wifi_start_ping;
    hal->wifi_get_ping_result = sim_wifi_get_ping_result;
    hal->ble_get_status = sim_ble_get_status;
    hal->ble_set_off = sim_ble_set_off;
    hal->ble_start_scan = sim_ble_start_scan;
    hal->ble_get_scan_results = sim_ble_get_scan_results;
    hal->ble_start_adv = sim_ble_start_adv;
    hal->ble_stop_adv = sim_ble_stop_adv;
    hal->radxa_probe_nonblocking = sim_radxa_probe;
    hal->radxa_get_telemetry = sim_radxa_get_telemetry;
    hal->radxa_request_power = sim_radxa_request_power;
    hal->radxa_get_full = sim_radxa_get_full;
    hal->radxa_ai_ask = sim_radxa_ai_ask;
    hal->radxa_ai_ask_mode = sim_radxa_ai_ask_mode;
    hal->radxa_ai_cancel = sim_radxa_ai_cancel;
    hal->radxa_ai_send_voice = sim_radxa_ai_send_voice;
    hal->radxa_term_exec = sim_radxa_term_exec;
    hal->radxa_term_input = sim_radxa_term_input;
    hal->radxa_term_interrupt = sim_radxa_term_interrupt;
    hal->radxa_term_clear = sim_radxa_term_clear;
    hal->radxa_term_sync = sim_radxa_term_sync;
    hal->radxa_wifi_scan = sim_radxa_wifi_scan;
    hal->radxa_wifi_connect = sim_radxa_wifi_connect;
    hal->radxa_wifi_disconnect = sim_radxa_wifi_disconnect;
    hal->radxa_wifi_power = sim_radxa_wifi_power;
    hal->radxa_bt_status = sim_radxa_bt_status;
    hal->radxa_bt_scan = sim_radxa_bt_scan;
    hal->radxa_bt_action = sim_radxa_bt_action;
    hal->radxa_tasks_fetch = sim_radxa_tasks_fetch;
    hal->radxa_tasks_action = sim_radxa_tasks_action;
    hal->radxa_files_list = sim_radxa_files_list;
    hal->radxa_files_read = sim_radxa_files_read;
    hal->net_sync_ntp = sim_net_sync_ntp;
    hal->net_get_wall_epoch = sim_net_get_wall_epoch;
    hal->net_weather_start = sim_net_weather_start;
    hal->net_weather_get = sim_net_weather_get;
    hal->net_ha_call = sim_net_ha_call;
    hal->net_ha_get_status = sim_net_ha_get_status;
    hal->net_voice_query = sim_net_voice_query;
    hal->net_voice_get = sim_net_voice_get;
    hal->net_port_check_start = sim_net_port_check_start;
    hal->net_port_check_get = sim_net_port_check_get;
    hal->mqtt_connect = sim_mqtt_connect;
    hal->mqtt_disconnect = sim_mqtt_disconnect;
    hal->mqtt_subscribe = sim_mqtt_sub;
    hal->mqtt_publish = sim_mqtt_pub;
    hal->mqtt_get_status = sim_mqtt_get_status;
    hal->uart_open = sim_uart_open;
    hal->uart_close = sim_uart_close;
    hal->uart_is_open = sim_uart_is_open;
    hal->uart_send = sim_uart_send;
    hal->uart_get_log = sim_uart_get_log;
    hal->uart_clear_log = sim_uart_clear_log;
    hal->gpio_set_dir = sim_gpio_set_dir;
    hal->gpio_write = sim_gpio_write;
    hal->gpio_read = sim_gpio_read;
    hal->adc_read_bat_mv = sim_adc_read_bat_mv;
    hal->power_get_status = sim_power_get_status;
    hal->power_set_saving = sim_power_set_saving;
    hal->power_set_cal_mv = sim_set_cal;
    hal->gps_open = sim_gps_open;
    hal->gps_close = sim_gps_close;
    hal->gps_poll = sim_gps_poll;
    (void)sim_gps_open(s, 38400U);
    nexa_backend_init_disconnected(&hal->backend);
}
