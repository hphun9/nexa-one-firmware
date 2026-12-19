#pragma once

#include "nexa/app_types.h"
#include "nexa/bot.h"
#include "nexa/ble_ctrl.h"
#include "nexa/gps_nmea.h"
#include "nexa/iot_rules.h"
#include "nexa/power_mgr.h"
#include "nexa/radxa_proto.h"
#include "nexa/wifi_ctrl.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_MAX_PATH 256
#define NEXA_MAX_NAME 96

typedef struct {
    char name[NEXA_MAX_NAME];
    bool is_dir;
    uint32_t size_bytes;
} nexa_dir_entry_t;

typedef struct {
    bool mounted;
    uint32_t total_mb;
    uint32_t free_mb;
} nexa_sd_info_t;

typedef struct {
    bool active;
    uint32_t elapsed_ms;
    uint32_t bytes_written;
    uint8_t level_pct;
    char current_path[NEXA_MAX_PATH];
    nexa_err_t last_error;
} nexa_rec_status_t;

typedef struct nexa_hal {
    void *ctx;

    uint64_t (*monotonic_ms)(void *ctx);

    /* NVS key-value persistence */
    nexa_err_t (*nvs_get_i32)(void *ctx, const char *key, int32_t *out_val);
    nexa_err_t (*nvs_set_i32)(void *ctx, const char *key, int32_t val);
    nexa_err_t (*nvs_get_str)(void *ctx, const char *key, char *out_buf, size_t max_len);
    nexa_err_t (*nvs_set_str)(void *ctx, const char *key, const char *val);
    nexa_err_t (*nvs_commit)(void *ctx);

    /* Display backlight (0 = off, 1..100 = brightness %) and WS2812 RGB LED */
    void (*set_backlight)(void *ctx, uint8_t pct);
    void (*set_rgb)(void *ctx, uint8_t r, uint8_t g, uint8_t b);
    bool rgb_supported;

    /* MicroSD storage (read-only browser + bounded audio writes) */
    bool (*sd_is_mounted)(void *ctx);
    nexa_err_t (*sd_retry_mount)(void *ctx);
    nexa_err_t (*sd_stat_info)(void *ctx, nexa_sd_info_t *out_info);
    nexa_err_t (*sd_list_dir)(void *ctx, const char *path,
                              nexa_dir_entry_t *entries, size_t max_entries,
                              size_t *out_count);
    nexa_err_t (*sd_read_file_chunk)(void *ctx, const char *path,
                                     size_t offset, uint8_t *buf, size_t len,
                                     size_t *out_read, uint32_t *out_total_size);
    bool (*sd_file_exists)(void *ctx, const char *path);
    nexa_err_t (*sd_mkdir)(void *ctx, const char *path);
    nexa_err_t (*sd_delete)(void *ctx, const char *path);
    nexa_err_t (*sd_clean_all)(void *ctx, uint32_t *out_deleted_count);

    /* Local audio recording & playback (never fakes hardware) */
    bool (*audio_is_available)(void *ctx, char *reason_buf, size_t reason_len);
    nexa_err_t (*audio_start_record)(void *ctx, const char *wav_path);
    nexa_err_t (*audio_stop_record)(void *ctx, uint32_t *out_bytes);
    void (*audio_get_record_status)(void *ctx, nexa_rec_status_t *out_status);
    nexa_err_t (*audio_start_play)(void *ctx, const char *wav_path);
    void (*audio_stop_play)(void *ctx);
    bool (*audio_is_playing)(void *ctx);
    void (*audio_set_volume)(void *ctx, uint8_t vol_pct, bool muted);
    bool (*audio_preview)(void *ctx); /* Settings only; false if busy */
    void (*audio_play_beep)(void *ctx, uint16_t freq_hz, uint16_t duration_ms);
    nexa_err_t (*audio_voice_start)(void *ctx);
    nexa_err_t (*audio_voice_stop)(void *ctx, uint32_t *out_bytes);
    void (*audio_voice_status)(void *ctx, bool *out_active, uint32_t *out_elapsed_ms,
                               uint8_t *out_level_pct, uint32_t *out_bytes);

    /* Device telemetry */
    void (*get_device_info)(void *ctx, nexa_device_info_t *out_info);

    /* Optional 2.4 GHz Wi-Fi (STA + SoftAP, OFF by default at boot) */
    void (*wifi_get_status)(void *ctx, nexa_wifi_status_t *out_status);
    nexa_err_t (*wifi_set_off)(void *ctx);
    nexa_err_t (*wifi_start_scan)(void *ctx);
    nexa_err_t (*wifi_start_passive_scan)(void *ctx);
    size_t (*wifi_get_scan_results)(void *ctx, nexa_wifi_ap_record_t *out, size_t max_entries);
    nexa_err_t (*wifi_connect_sta)(void *ctx, const char *ssid, const char *password);
    nexa_err_t (*wifi_disconnect_sta)(void *ctx);
    nexa_err_t (*wifi_start_ap)(void *ctx, const char *ssid, const char *password, uint8_t channel);
    nexa_err_t (*wifi_start_ping)(void *ctx, const char *target_ip);
    void (*wifi_get_ping_result)(void *ctx, nexa_wifi_ping_result_t *out_ping);

    /* Optional Standalone BLE 5.0 (NimBLE, OFF by default at boot) */
    void (*ble_get_status)(void *ctx, nexa_ble_status_t *out_status);
    nexa_err_t (*ble_set_off)(void *ctx);
    nexa_err_t (*ble_start_scan)(void *ctx);
    size_t (*ble_get_scan_results)(void *ctx, nexa_ble_device_t *out, size_t max_entries);
    nexa_err_t (*ble_start_adv)(void *ctx, const char *name);
    nexa_err_t (*ble_stop_adv)(void *ctx);

    /* Full/Desktop Mode (Radxa Zero 3W) interface */
    nexa_backend_iface_t backend;
    nexa_err_t (*radxa_probe_nonblocking)(void *ctx, uint8_t transport, char *out_msg, size_t len);
    void (*radxa_get_telemetry)(void *ctx, nexa_radxa_telemetry_t *out);
    nexa_err_t (*radxa_request_power)(void *ctx, const char *action);
    void (*radxa_get_full)(void *ctx, nexa_radxa_full_t *out);
    nexa_err_t (*radxa_ai_ask)(void *ctx, const char *prompt, bool new_chat);
    nexa_err_t (*radxa_ai_ask_mode)(void *ctx, const char *prompt, bool new_chat, bool agent_mode);
    nexa_err_t (*radxa_ai_cancel)(void *ctx);
    nexa_err_t (*radxa_ai_send_voice)(void *ctx, const char *lang, bool agent_mode);
    nexa_err_t (*radxa_term_exec)(void *ctx, const char *cmd);
    nexa_err_t (*radxa_term_input)(void *ctx, const char *data);
    nexa_err_t (*radxa_term_interrupt)(void *ctx);
    nexa_err_t (*radxa_term_clear)(void *ctx);
    nexa_err_t (*radxa_term_sync)(void *ctx);
    nexa_err_t (*radxa_wifi_scan)(void *ctx);
    nexa_err_t (*radxa_wifi_connect)(void *ctx, const char *ssid, const char *password);
    nexa_err_t (*radxa_wifi_disconnect)(void *ctx);
    nexa_err_t (*radxa_wifi_power)(void *ctx, bool on);
    nexa_err_t (*radxa_bt_status)(void *ctx);
    nexa_err_t (*radxa_bt_scan)(void *ctx);
    nexa_err_t (*radxa_bt_action)(void *ctx, const char *action, const char *mac);
    nexa_err_t (*radxa_tasks_fetch)(void *ctx, const char *view);
    nexa_err_t (*radxa_tasks_action)(void *ctx, const char *action, const char *target);
    nexa_err_t (*radxa_files_list)(void *ctx, const char *path);
    nexa_err_t (*radxa_files_read)(void *ctx, const char *path);

    /* Clock / NTP + Cloud HTTP (Weather / Voice AI / Home Assistant / Port Check) */
    nexa_err_t (*net_sync_ntp)(void *ctx);
    bool (*net_get_wall_epoch)(void *ctx, int64_t *out_epoch_sec, bool *out_synced);
    nexa_err_t (*net_weather_start)(void *ctx, const char *lat, const char *lon, const char *city);
    void (*net_weather_get)(void *ctx, nexa_weather_state_t *out);
    nexa_err_t (*net_ha_call)(void *ctx, const char *url, const char *token,
                              const char *domain, const char *service, const char *entity_id);
    void (*net_ha_get_status)(void *ctx, char *out, size_t len);
    nexa_err_t (*net_voice_query)(void *ctx, const char *url, const char *api_key, const char *prompt);
    void (*net_voice_get)(void *ctx, nexa_voice_state_t *out);
    nexa_err_t (*net_port_check_start)(void *ctx, const char *host, uint16_t port);
    void (*net_port_check_get)(void *ctx, char *out, size_t len, bool *out_running);

    /* MQTT Client */
    nexa_err_t (*mqtt_connect)(void *ctx, const char *broker_uri);
    nexa_err_t (*mqtt_disconnect)(void *ctx);
    nexa_err_t (*mqtt_subscribe)(void *ctx, const char *topic);
    nexa_err_t (*mqtt_publish)(void *ctx, const char *topic, const char *payload);
    void (*mqtt_get_status)(void *ctx, nexa_mqtt_state_t *out);

    void (*bot_pcm)(const uint8_t **pcm, uint32_t *bytes);
    void (*bot_clear)(void);
    bool (*bot_send)(const bot_api_t *, const uint8_t *, size_t);
    bool (*bot_result)(char *, size_t);
    int (*i2c_probe)(void *ctx, uint8_t address);

    /* UART0 Serial Terminal (P2 GPIO43 TX / GPIO44 RX) */
    nexa_err_t (*uart_open)(void *ctx, uint32_t baud);
    void (*uart_close)(void *ctx);
    bool (*uart_is_open)(void *ctx);
    nexa_err_t (*uart_send)(void *ctx, const uint8_t *data, size_t len);
    size_t (*uart_get_log)(void *ctx, char *out, size_t max_len);
    void (*uart_clear_log)(void *ctx);

    /* Safe Whitelisted GPIO + Battery ADC */
    nexa_err_t (*gpio_set_dir)(void *ctx, int pin, bool output);
    nexa_err_t (*gpio_write)(void *ctx, int pin, bool high);
    int (*gpio_read)(void *ctx, int pin);
    int (*adc_read_bat_mv)(void *ctx);

    /* Power Manager (GPIO8 calibrated ADC + USB + LED policy) */
    nexa_err_t (*power_get_status)(void *ctx, nexa_power_status_t *out);
    nexa_err_t (*power_set_saving)(void *ctx, bool enabled);
    void (*standby_budget)(void *ctx, bool idle);
    void (*power_set_cal_mv)(void *ctx, int16_t offset_mv);

    /* GPS NEO-M10N (UART0 GPIO43/44, independent from USB-Serial/JTAG) */
    nexa_err_t (*gps_open)(void *ctx, uint32_t baud);
    void (*gps_close)(void *ctx);
    nexa_err_t (*gps_poll)(void *ctx, nexa_gps_status_t *out);
} nexa_hal_t;

#ifdef __cplusplus
}
#endif