#include "nexa/ble_ctrl.h"
#include <stdio.h>
#include <string.h>

uint8_t nexa_ble_rssi_bars(int8_t rssi) {
    if (rssi >= -55) return 4;
    if (rssi >= -68) return 3;
    if (rssi >= -80) return 2;
    if (rssi >= -92) return 1;
    return 0;
}

void nexa_ble_format_mac(const uint8_t mac[6], char out[18]) {
    if (!out) return;
    if (!mac) {
        out[0] = '\0';
        return;
    }
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
             (unsigned)mac[0], (unsigned)mac[1], (unsigned)mac[2],
             (unsigned)mac[3], (unsigned)mac[4], (unsigned)mac[5]);
}

static void sort_ble_desc(nexa_ble_device_t *list, size_t count) {
    for (size_t i = 1; i < count; i++) {
        nexa_ble_device_t key = list[i];
        size_t j = i;
        while (j > 0 && list[j - 1].rssi < key.rssi) {
            list[j] = list[j - 1];
            j--;
        }
        list[j] = key;
    }
}

size_t nexa_ble_upsert_device(nexa_ble_device_t *list, size_t count, size_t cap,
                              const nexa_ble_device_t *dev) {
    if (!list || cap == 0 || !dev || dev->addr[0] == '\0') {
        return count;
    }
    if (count > cap) count = cap;

    for (size_t i = 0; i < count; i++) {
        if (strcmp(list[i].addr, dev->addr) == 0) {
            list[i].rssi = dev->rssi;
            list[i].connectable = list[i].connectable || dev->connectable;
            list[i].addr_type = dev->addr_type;
            if (dev->name[0] != '\0') {
                snprintf(list[i].name, sizeof(list[i].name), "%.31s", dev->name);
            }
            sort_ble_desc(list, count);
            return count;
        }
    }

    if (count < cap) {
        list[count] = *dev;
        list[count].name[sizeof(list[count].name) - 1] = '\0';
        list[count].addr[sizeof(list[count].addr) - 1] = '\0';
        count++;
        sort_ble_desc(list, count);
        return count;
    }

    /* Full: replace weakest device if new one has stronger RSSI or a named entry */
    size_t worst = count - 1U;
    if (dev->rssi > list[worst].rssi || (dev->name[0] != '\0' && list[worst].name[0] == '\0')) {
        list[worst] = *dev;
        list[worst].name[sizeof(list[worst].name) - 1] = '\0';
        list[worst].addr[sizeof(list[worst].addr) - 1] = '\0';
        sort_ble_desc(list, count);
    }
    return count;
}
