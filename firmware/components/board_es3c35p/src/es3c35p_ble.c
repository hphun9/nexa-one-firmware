#include "es3c35p_board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "es3c35p_ble";

typedef enum {
    BLE_PENDING_NONE = 0,
    BLE_PENDING_SCAN,
    BLE_PENDING_ADV
} ble_pending_op_t;

static SemaphoreHandle_t s_mux = NULL;
static bool s_inited = false;
bool es3c35p_ble_quiet(void) { return !s_inited; }
static bool s_synced = false;
static uint8_t s_own_addr_type = BLE_OWN_ADDR_PUBLIC;
static ble_pending_op_t s_pending_op = BLE_PENDING_NONE;
static char s_pending_adv_name[24] = "NEXA-ONE-BLE";

static nexa_ble_status_t s_status = {
    .mode = NEXA_BLE_OFF,
    .enabled = false,
    .scanning = false,
    .advertising = false,
    .adv_name = "NEXA-ONE-BLE",
    .device_count = 0,
    .status_msg = "BLE OFF (NimBLE ready)",
};
static nexa_ble_device_t s_devs[NEXA_BLE_MAX_DEVS];
static size_t s_dev_count = 0;

static void ensure_mux(void) {
    if (!s_mux) {
        s_mux = xSemaphoreCreateMutex();
    }
}

static int ble_gap_event_cb(struct ble_gap_event *event, void *arg) {
    (void)arg;
    if (!event) return 0;

    switch (event->type) {
        case BLE_GAP_EVENT_DISC: {
            const struct ble_gap_disc_desc *disc = &event->disc;
            struct ble_hs_adv_fields fields;
            memset(&fields, 0, sizeof(fields));
            char name[32] = {0};
            if (disc->length_data > 0 &&
                ble_hs_adv_parse_fields(&fields, disc->data, disc->length_data) == 0) {
                if (fields.name && fields.name_len > 0) {
                    size_t n = fields.name_len;
                    if (n >= sizeof(name)) n = sizeof(name) - 1U;
                    memcpy(name, fields.name, n);
                    name[n] = '\0';
                }
            }

            nexa_ble_device_t dev;
            memset(&dev, 0, sizeof(dev));
            uint8_t mac[6] = {
                disc->addr.val[5], disc->addr.val[4], disc->addr.val[3],
                disc->addr.val[2], disc->addr.val[1], disc->addr.val[0],
            };
            nexa_ble_format_mac(mac, dev.addr);
            snprintf(dev.name, sizeof(dev.name), "%s", name);
            dev.rssi = disc->rssi;
            dev.addr_type = disc->addr.type;
            dev.connectable = (disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                               disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND);

            ensure_mux();
            if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_dev_count = nexa_ble_upsert_device(s_devs, s_dev_count, NEXA_BLE_MAX_DEVS, &dev);
                s_status.device_count = (uint16_t)s_dev_count;
                xSemaphoreGive(s_mux);
            }
            break;
        }
        case BLE_GAP_EVENT_DISC_COMPLETE:
            ensure_mux();
            if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_status.scanning = false;
                if (!s_status.advertising && s_status.enabled) {
                    s_status.mode = NEXA_BLE_IDLE;
                    snprintf(s_status.status_msg, sizeof(s_status.status_msg),
                             "BLE Scan done: %u dev(s)", (unsigned)s_dev_count);
                }
                xSemaphoreGive(s_mux);
            }
            break;
        case BLE_GAP_EVENT_ADV_COMPLETE:
            ensure_mux();
            if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
                s_status.advertising = false;
                if (!s_status.scanning && s_status.enabled) {
                    s_status.mode = NEXA_BLE_IDLE;
                    snprintf(s_status.status_msg, sizeof(s_status.status_msg), "BLE Beacon stopped");
                }
                xSemaphoreGive(s_mux);
            }
            break;
        default:
            break;
    }
    return 0;
}

static nexa_err_t start_scan_internal(void) {
    (void)ble_gap_disc_cancel();
    (void)ble_gap_adv_stop();

    uint8_t own_addr_type = s_own_addr_type;
    int rc = ble_hs_id_infer_auto(0, &own_addr_type);
    if (rc == 0) {
        s_own_addr_type = own_addr_type;
    }

    ensure_mux();
    if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_dev_count = 0;
        s_status.device_count = 0;
        s_status.advertising = false;
        s_status.scanning = true;
        s_status.enabled = true;
        s_status.mode = NEXA_BLE_SCANNING;
        snprintf(s_status.status_msg, sizeof(s_status.status_msg), "Scanning BLE (5s)...");
        xSemaphoreGive(s_mux);
    }

    struct ble_gap_disc_params disc_params = {
        .itvl = 0,
        .window = 0,
        .filter_policy = BLE_HCI_SCAN_FILT_NO_WL,
        .limited = 0,
        .passive = 0,
        .filter_duplicates = 0,
    };
    rc = ble_gap_disc(s_own_addr_type, 5000, &disc_params, ble_gap_event_cb, NULL);
    if (rc != 0) {
        ESP_LOGW(TAG, "ble_gap_disc rc=%d", rc);
        if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_status.scanning = false;
            s_status.mode = NEXA_BLE_IDLE;
            snprintf(s_status.status_msg, sizeof(s_status.status_msg), "BLE scan fail (%d)", rc);
            xSemaphoreGive(s_mux);
        }
        return NEXA_ERR_IO;
    }
    return NEXA_OK;
}

static nexa_err_t start_adv_internal(const char *adv_name) {
    char safe_name[21];
    snprintf(safe_name, sizeof(safe_name), "%s",
             (adv_name && adv_name[0]) ? adv_name : "NEXA-ONE-BLE");

    (void)ble_gap_disc_cancel();
    (void)ble_gap_adv_stop();

    uint8_t own_addr_type = s_own_addr_type;
    if (ble_hs_id_infer_auto(0, &own_addr_type) == 0) {
        s_own_addr_type = own_addr_type;
    }

    (void)ble_svc_gap_device_name_set(safe_name);

    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)safe_name;
    fields.name_len = (uint8_t)strlen(safe_name);
    fields.name_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc == 0) {
        struct ble_gap_adv_params adv_params;
        memset(&adv_params, 0, sizeof(adv_params));
        adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
        adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
        rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                               &adv_params, ble_gap_event_cb, NULL);
    }

    ensure_mux();
    if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_status.scanning = false;
        s_status.enabled = true;
        snprintf(s_status.adv_name, sizeof(s_status.adv_name), "%s", safe_name);
        if (rc == 0) {
            s_status.advertising = true;
            s_status.mode = NEXA_BLE_ADVERTISING;
            snprintf(s_status.status_msg, sizeof(s_status.status_msg), "Beacon ON: %s", safe_name);
        } else {
            s_status.advertising = false;
            s_status.mode = NEXA_BLE_IDLE;
            snprintf(s_status.status_msg, sizeof(s_status.status_msg), "Beacon err (%d)", rc);
        }
        xSemaphoreGive(s_mux);
    }
    return (rc == 0) ? NEXA_OK : NEXA_ERR_IO;
}

static void ble_on_reset(int reason) {
    ESP_LOGW(TAG, "NimBLE reset reason=%d", reason);
    s_synced = false;
}

static void ble_on_sync(void) {
    int rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGW(TAG, "ble_hs_id_infer_auto rc=%d", rc);
    }
    s_synced = true;

    ble_pending_op_t op = BLE_PENDING_NONE;
    char adv_name[24] = "NEXA-ONE-BLE";
    ensure_mux();
    if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
        op = s_pending_op;
        s_pending_op = BLE_PENDING_NONE;
        snprintf(adv_name, sizeof(adv_name), "%s", s_pending_adv_name);
        xSemaphoreGive(s_mux);
    }

    if (op == BLE_PENDING_SCAN) {
        (void)start_scan_internal();
    } else if (op == BLE_PENDING_ADV) {
        (void)start_adv_internal(adv_name);
    }
}

static void ble_host_task(void *param) {
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static nexa_err_t ensure_ble_started(ble_pending_op_t op, const char *adv_name) {
    ensure_mux();
    if (s_inited) {
        return NEXA_OK;
    }

    if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
        s_pending_op = op;
        if (adv_name && adv_name[0]) {
            snprintf(s_pending_adv_name, sizeof(s_pending_adv_name), "%.20s", adv_name);
        }
        s_status.enabled = true;
        s_status.scanning = (op == BLE_PENDING_SCAN);
        s_status.advertising = (op == BLE_PENDING_ADV);
        s_status.mode = (op == BLE_PENDING_SCAN) ? NEXA_BLE_SCANNING
                        : (op == BLE_PENDING_ADV ? NEXA_BLE_ADVERTISING : NEXA_BLE_IDLE);
        snprintf(s_status.status_msg, sizeof(s_status.status_msg), "Starting BLE stack...");
        xSemaphoreGive(s_mux);
    }

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
            s_pending_op = BLE_PENDING_NONE;
            s_status.enabled = false;
            s_status.scanning = false;
            s_status.advertising = false;
            s_status.mode = NEXA_BLE_OFF;
            snprintf(s_status.status_msg, sizeof(s_status.status_msg), "BLE init failed");
            xSemaphoreGive(s_mux);
        }
        return NEXA_ERR_UNAVAILABLE;
    }

    ble_hs_cfg.reset_cb = ble_on_reset;
    ble_hs_cfg.sync_cb = ble_on_sync;
    ble_svc_gap_init();
    nimble_port_freertos_init(ble_host_task);
    s_inited = true;
    return NEXA_OK;
}

void es3c35p_ble_get_status(nexa_ble_status_t *out_status) {
    if (!out_status) return;
    ensure_mux();
    if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
        *out_status = s_status;
        xSemaphoreGive(s_mux);
    } else {
        *out_status = s_status;
    }
}

nexa_err_t es3c35p_ble_start_scan(void) {
    ensure_mux();
    if (!s_inited) {
        return ensure_ble_started(BLE_PENDING_SCAN, NULL);
    }
    if (!s_synced) {
        if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_pending_op = BLE_PENDING_SCAN;
            s_status.scanning = true;
            s_status.mode = NEXA_BLE_SCANNING;
            snprintf(s_status.status_msg, sizeof(s_status.status_msg), "Syncing BLE...");
            xSemaphoreGive(s_mux);
        }
        return NEXA_OK;
    }
    return start_scan_internal();
}

size_t es3c35p_ble_get_scan_results(nexa_ble_device_t *out, size_t max_entries) {
    if (!out || max_entries == 0) return 0;
    ensure_mux();
    size_t n = 0;
    if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
        n = (s_dev_count < max_entries) ? s_dev_count : max_entries;
        if (n > 0) memcpy(out, s_devs, n * sizeof(nexa_ble_device_t));
        xSemaphoreGive(s_mux);
    }
    return n;
}

nexa_err_t es3c35p_ble_start_adv(const char *name) {
    ensure_mux();
    if (!s_inited) {
        return ensure_ble_started(BLE_PENDING_ADV, name);
    }
    if (!s_synced) {
        if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_pending_op = BLE_PENDING_ADV;
            snprintf(s_pending_adv_name, sizeof(s_pending_adv_name), "%.20s",
                     (name && name[0]) ? name : "NEXA-ONE-BLE");
            s_status.advertising = true;
            s_status.mode = NEXA_BLE_ADVERTISING;
            snprintf(s_status.status_msg, sizeof(s_status.status_msg), "Starting Beacon...");
            xSemaphoreGive(s_mux);
        }
        return NEXA_OK;
    }
    return start_adv_internal(name);
}

nexa_err_t es3c35p_ble_stop_adv(void) {
    if (!s_inited) return NEXA_OK;
    (void)ble_gap_adv_stop();
    ensure_mux();
    if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_status.advertising = false;
        if (!s_status.scanning) {
            s_status.mode = s_status.enabled ? NEXA_BLE_IDLE : NEXA_BLE_OFF;
            snprintf(s_status.status_msg, sizeof(s_status.status_msg), "Beacon stopped");
        }
        xSemaphoreGive(s_mux);
    }
    return NEXA_OK;
}

nexa_err_t es3c35p_ble_set_off(void) {
    ensure_mux();
    if (s_inited) {
        (void)ble_gap_disc_cancel();
        (void)ble_gap_adv_stop();
        int rc = nimble_port_stop();
        if (rc != 0 || nimble_port_deinit() != ESP_OK) return NEXA_ERR_IO;
        s_inited = false;
        s_synced = false;
    }
    if (xSemaphoreTake(s_mux, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_pending_op = BLE_PENDING_NONE;
        s_status.enabled = false;
        s_status.scanning = false;
        s_status.advertising = false;
        s_status.mode = NEXA_BLE_OFF;
        snprintf(s_status.status_msg, sizeof(s_status.status_msg), "BLE OFF");
        xSemaphoreGive(s_mux);
    }
    return NEXA_OK;
}