#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "lvgl.h"
#include "nexa/gps_nmea.h"
#include "nexa/hal.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef bool (*es3c35p_touch_activity_cb_t)(bool pressed, void *user_ctx);

esp_err_t es3c35p_board_init_i2c(i2c_master_bus_handle_t *out_bus);
i2c_master_bus_handle_t es3c35p_board_get_i2c_bus(void);

esp_err_t es3c35p_display_init(lv_display_t **out_disp);
void es3c35p_display_set_backlight(uint8_t pct);
/* Caller holds LVGL and owns USB, excluding new work during one idle slice. */
bool es3c35p_display_park(void);
bool es3c35p_audio_quiet(void);
bool es3c35p_wifi_quiet(void);
bool es3c35p_ble_quiet(void);
bool es3c35p_net_quiet(void);
bool es3c35p_gps_resync(void);

esp_err_t es3c35p_touch_init(i2c_master_bus_handle_t bus, lv_display_t *disp,
                             es3c35p_touch_activity_cb_t activity_cb, void *cb_ctx);
bool es3c35p_touch_is_available(void);

esp_err_t es3c35p_sd_mount(void);
void es3c35p_sd_unmount(void);
bool es3c35p_sd_is_mounted(void);
esp_err_t es3c35p_sd_stat(uint32_t *out_total_mb, uint32_t *out_free_mb);
esp_err_t es3c35p_sd_format(void);

esp_err_t es3c35p_audio_init(i2c_master_bus_handle_t bus);
bool es3c35p_audio_is_available(char *reason_buf, size_t len);
nexa_err_t es3c35p_audio_start_record(const char *rel_wav_path);
nexa_err_t es3c35p_audio_stop_record(uint32_t *out_bytes);
void es3c35p_audio_get_record_status(nexa_rec_status_t *out_status);
nexa_err_t es3c35p_audio_start_play(const char *rel_wav_path);
void es3c35p_audio_stop_play(void);
bool es3c35p_audio_is_playing(void);
void es3c35p_audio_set_volume(uint8_t vol_pct, bool muted);
bool es3c35p_audio_preview(void);
void es3c35p_audio_play_beep(uint16_t freq_hz, uint16_t duration_ms);
nexa_err_t es3c35p_audio_voice_start(void);
nexa_err_t es3c35p_audio_voice_stop(uint32_t *out_bytes);
void es3c35p_audio_voice_status(bool *out_active, uint32_t *out_elapsed_ms,
                              uint8_t *out_level_pct, uint32_t *out_bytes);
void es3c35p_audio_voice_clear(void);
void es3c35p_audio_voice_get_buffer(const uint8_t **out_ptr, uint32_t *out_bytes);

esp_err_t es3c35p_led_init(void);
void es3c35p_led_set_rgb(uint8_t r, uint8_t g, uint8_t b);
bool es3c35p_led_is_available(void);

/* Optional 2.4 GHz Wi-Fi STA + SoftAP (OFF by default at boot; lazy-init on use) */
void es3c35p_wifi_get_status(nexa_wifi_status_t *out_status);
nexa_err_t es3c35p_wifi_set_off(void);
nexa_err_t es3c35p_wifi_start_scan(void);
nexa_err_t es3c35p_wifi_start_passive_scan(void);
size_t es3c35p_wifi_get_scan_results(nexa_wifi_ap_record_t *out, size_t max_entries);
nexa_err_t es3c35p_wifi_connect_sta(const char *ssid, const char *password);
nexa_err_t es3c35p_wifi_disconnect_sta(void);
nexa_err_t es3c35p_wifi_start_ap(const char *ssid, const char *password, uint8_t channel);
nexa_err_t es3c35p_wifi_start_ping(const char *target_ip);
void es3c35p_wifi_get_ping_result(nexa_wifi_ping_result_t *out_ping);

/* Optional Standalone BLE 5.0 (NimBLE, OFF by default at boot; lazy-init on use) */
void es3c35p_ble_get_status(nexa_ble_status_t *out_status);
nexa_err_t es3c35p_ble_set_off(void);
nexa_err_t es3c35p_ble_start_scan(void);
size_t es3c35p_ble_get_scan_results(nexa_ble_device_t *out, size_t max_entries);
nexa_err_t es3c35p_ble_start_adv(const char *name);
nexa_err_t es3c35p_ble_stop_adv(void);

/* Cloud / Network (NTP, Weather, HA, Voice AI, Port Check, MQTT) */
nexa_err_t es3c35p_net_sync_ntp(void);
bool es3c35p_net_get_wall_epoch(int64_t *out_epoch_sec, bool *out_synced);
nexa_err_t es3c35p_net_weather_start(const char *lat, const char *lon, const char *city);
void es3c35p_net_weather_get(nexa_weather_state_t *out);
nexa_err_t es3c35p_net_ha_call(const char *url, const char *token,
                               const char *domain, const char *service, const char *entity_id);
void es3c35p_net_ha_get_status(char *out, size_t len);
nexa_err_t es3c35p_net_voice_query(const char *url, const char *api_key, const char *prompt);
void es3c35p_net_voice_get(nexa_voice_state_t *out);
nexa_err_t es3c35p_net_port_check_start(const char *host, uint16_t port);
void es3c35p_net_port_check_get(char *out, size_t len, bool *out_running);
nexa_err_t es3c35p_mqtt_connect(const char *broker_uri);
nexa_err_t es3c35p_mqtt_disconnect(void);
nexa_err_t es3c35p_mqtt_subscribe(const char *topic);
nexa_err_t es3c35p_mqtt_publish(const char *topic, const char *payload);
void es3c35p_mqtt_get_status(nexa_mqtt_state_t *out);

/* UART0 Serial (GPIO43/44) & Safe GPIO / BAT ADC */
nexa_err_t es3c35p_uart_open(uint32_t baud);
void es3c35p_uart_close(void);
bool es3c35p_uart_is_open(void);
nexa_err_t es3c35p_uart_send(const uint8_t *data, size_t len);
size_t es3c35p_uart_get_log(char *out, size_t max_len);
void es3c35p_uart_clear_log(void);
nexa_err_t es3c35p_gpio_set_dir(int pin, bool output);
nexa_err_t es3c35p_gpio_write(int pin, bool high);
int es3c35p_gpio_read(int pin);
int es3c35p_adc_read_bat_mv(void);
void es3c35p_adc_read_bat_detail(int *out_mv, int *out_raw, bool *out_calibrated);

/* GPS NEO-M10N (UART0 GPIO43 TX / GPIO44 RX, mutually exclusive with raw Serial Term) */
nexa_err_t es3c35p_gps_open(uint32_t baud);
void es3c35p_gps_close(void);
nexa_err_t es3c35p_gps_poll(nexa_gps_status_t *out);

#ifdef __cplusplus
}
#endif