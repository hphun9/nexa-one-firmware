#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_WIFI_MAX_SCAN  48
#define NEXA_WIFI_MAX_SAVED 4

struct nexa_hal;

typedef struct {
    char ssid[33];
    char pass[65];
} nexa_wifi_saved_entry_t;

typedef struct {
    nexa_wifi_saved_entry_t entries[NEXA_WIFI_MAX_SAVED];
    size_t count;
} nexa_wifi_saved_list_t;

typedef enum {
    NEXA_WIFI_OFF = 0,
    NEXA_WIFI_STA,
    NEXA_WIFI_AP
} nexa_wifi_mode_t;

typedef struct {
    char ssid[33];
    uint8_t bssid[6];
    int8_t rssi;
    uint8_t channel;
    bool secured;
    bool hidden;
    char auth_str[12];
} nexa_wifi_ap_record_t;

typedef struct {
    nexa_wifi_mode_t mode;
    bool scanning;
    bool connecting;
    bool sta_connected;
    char sta_ssid[33];
    char sta_ip[20];
    char sta_gw[20];
    char sta_mask[20];
    char sta_dns[20];
    char mac_str[18];
    int8_t sta_rssi;
    uint8_t sta_channel;
    bool ap_active;
    char ap_ssid[33];
    char ap_pass[33];
    char ap_ip[20];
    uint8_t ap_channel;
    uint8_t ap_clients;
    char ap_client_macs[4][18];
    char last_error[64];
} nexa_wifi_status_t;

typedef struct {
    bool running;
    bool done;
    char target[32];
    uint8_t tx;
    uint8_t rx;
    uint32_t min_ms;
    uint32_t avg_ms;
    uint32_t max_ms;
    char status_msg[48];
} nexa_wifi_ping_result_t;

typedef struct {
    uint8_t count[14];    /* index 1..13 */
    int8_t peak_rssi[14]; /* index 1..13, -100 if empty */
    uint8_t best_channel; /* 1, 6, or 11 */
} nexa_wifi_channel_stats_t;

bool nexa_wifi_validate_ap_config(const char *ssid, const char *pass,
                                  char *err, size_t err_len);
uint8_t nexa_wifi_rssi_bars(int8_t rssi);
size_t nexa_wifi_sort_and_dedup(nexa_wifi_ap_record_t *list, size_t count);
void nexa_wifi_analyze_channels(const nexa_wifi_ap_record_t *list, size_t count,
                                nexa_wifi_channel_stats_t *out);

bool nexa_wifi_saved_find(const nexa_wifi_saved_list_t *list, const char *ssid,
                          char *out_pass, size_t pass_len);
void nexa_wifi_saved_load(const struct nexa_hal *hal, nexa_wifi_saved_list_t *out);
void nexa_wifi_saved_upsert(const struct nexa_hal *hal, nexa_wifi_saved_list_t *list,
                            const char *ssid, const char *pass);
void nexa_wifi_saved_remove(const struct nexa_hal *hal, nexa_wifi_saved_list_t *list,
                            const char *ssid);

#ifdef __cplusplus
}
#endif
