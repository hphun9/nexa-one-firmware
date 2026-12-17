#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_BLE_MAX_DEVS 24

typedef enum {
    NEXA_BLE_OFF = 0,
    NEXA_BLE_IDLE,
    NEXA_BLE_SCANNING,
    NEXA_BLE_ADVERTISING
} nexa_ble_mode_t;

typedef struct {
    char name[32];
    char addr[18];
    int8_t rssi;
    bool connectable;
    uint8_t addr_type;
} nexa_ble_device_t;

typedef struct {
    nexa_ble_mode_t mode;
    bool enabled;
    bool scanning;
    bool advertising;
    char adv_name[32];
    uint16_t device_count;
    char status_msg[64];
} nexa_ble_status_t;

uint8_t nexa_ble_rssi_bars(int8_t rssi);
void nexa_ble_format_mac(const uint8_t mac[6], char out[18]);
size_t nexa_ble_upsert_device(nexa_ble_device_t *list, size_t count, size_t cap,
                              const nexa_ble_device_t *dev);

#ifdef __cplusplus
}
#endif
