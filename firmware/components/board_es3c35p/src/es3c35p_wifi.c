#include "es3c35p_board.h"
#include <stdatomic.h>
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/ip4_addr.h"
#include "nexa/app_types.h"
#include "ping/ping_sock.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "es3c35p_wifi";

typedef enum {
    WIFI_CMD_OFF = 1,
    WIFI_CMD_SCAN,
    WIFI_CMD_PASSIVE_SCAN,
    WIFI_CMD_CONNECT_STA,
    WIFI_CMD_DISCONNECT_STA,
    WIFI_CMD_START_AP,
    WIFI_CMD_PING_START,
    WIFI_CMD_PING_CLEANUP
} wifi_cmd_type_t;

typedef struct {
    wifi_cmd_type_t type;
    char ssid[33];
    char pass[64];
    uint8_t channel;
    char ping_target[32];
} wifi_cmd_t;

static SemaphoreHandle_t s_mux = NULL;
static QueueHandle_t s_cmd_queue = NULL;
static TaskHandle_t s_worker_task = NULL;

static bool s_inited = false;
static bool s_handlers_registered = false;
static bool s_started = false;
static bool s_stop_fault;
static wifi_mode_t s_cur_mode = WIFI_MODE_NULL;
static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif = NULL;
static httpd_handle_t s_httpd = NULL;
static esp_ping_handle_t s_ping_hdl = NULL;
static nexa_wifi_ping_result_t s_ping = {0};
static uint32_t s_ping_rtt_sum = 0;

static nexa_err_t enqueue_wifi_cmd(const wifi_cmd_t *cmd);

static const char *authmode_to_str(wifi_auth_mode_t m) {
    switch (m) {
        case WIFI_AUTH_OPEN:            return "OPEN";
        case WIFI_AUTH_WEP:             return "WEP";
        case WIFI_AUTH_WPA_PSK:         return "WPA";
        case WIFI_AUTH_WPA2_PSK:        return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/2";
        case WIFI_AUTH_WPA3_PSK:        return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/3";
        default:                        return "ENT";
    }
}

static void format_mac_str(const uint8_t mac[6], char *out, size_t len) {
    snprintf(out, len, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

static nexa_wifi_status_t s_status = {
    .mode = NEXA_WIFI_OFF,
    .ap_ssid = "NEXA-ONE",
    .ap_ip = "192.168.4.1",
    .ap_channel = 6,
};

static nexa_wifi_ap_record_t s_scan_list[NEXA_WIFI_MAX_SCAN];
static size_t s_scan_count = 0;

static void lock_wifi(void) {
    if (!s_mux) {
        s_mux = xSemaphoreCreateMutex();
    }
    if (s_mux) {
        xSemaphoreTake(s_mux, portMAX_DELAY);
    }
}

static void unlock_wifi(void) {
    if (s_mux) {
        xSemaphoreGive(s_mux);
    }
}

static void set_error_locked(const char *msg) {
    snprintf(s_status.last_error, sizeof(s_status.last_error), "%.63s", msg ? msg : "Wi-Fi error");
}

static esp_err_t portal_root_get(httpd_req_t *req) {
    nexa_wifi_status_t st;
    es3c35p_wifi_get_status(&st);

    uint32_t up_s = (uint32_t)(esp_timer_get_time() / 1000000LL);
    char html[768];
    snprintf(html, sizeof(html),
             "<!doctype html><html><head><meta charset=utf-8>"
             "<meta name=viewport content='width=device-width,initial-scale=1'>"
             "<title>NEXA ONE Standard</title>"
             "<style>body{font-family:system-ui;background:#0b1220;color:#f8fafc;padding:20px}"
             ".c{background:#162033;border:1px solid #22d3ee;border-radius:10px;padding:16px;max-width:420px}"
             "h1{color:#22d3ee;font-size:20px;margin:0 0 10px}</style></head><body>"
             "<div class=c><h1>NEXA ONE Standard v" NEXA_FW_VERSION "</h1>"
             "<p>Board: LCDWiki ES3C35P (ESP32-S3R8)</p>"
             "<p>Hotspot SSID: %.32s (CH %u)</p>"
             "<p>Clients: %u / 4</p>"
             "<p>Uptime: %us</p></div></body></html>",
             st.ap_ssid, (unsigned)st.ap_channel, (unsigned)st.ap_clients, (unsigned)up_s);

    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

static void stop_portal_locked(void) {
    if (s_httpd) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
}

static void start_portal_locked(void) {
    if (s_httpd) return;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.max_uri_handlers = 4;
    if (httpd_start(&s_httpd, &cfg) == ESP_OK) {
        httpd_uri_t root = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = portal_root_get,
        };
        httpd_register_uri_handler(s_httpd, &root);
        ESP_LOGI(TAG, "SoftAP status portal started at http://192.168.4.1/");
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data) {
    (void)arg;
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_SCAN_DONE) {
            uint16_t ap_num = 0;
            if (esp_wifi_scan_get_ap_num(&ap_num) != ESP_OK) {
                ap_num = 0;
            }
            if (ap_num > NEXA_WIFI_MAX_SCAN) ap_num = NEXA_WIFI_MAX_SCAN;

            wifi_ap_record_t *raw = NULL;
            nexa_wifi_ap_record_t *tmp = NULL;
            size_t unique = 0;

            if (ap_num > 0) {
                raw = (wifi_ap_record_t *)calloc(ap_num, sizeof(wifi_ap_record_t));
                tmp = (nexa_wifi_ap_record_t *)calloc(ap_num, sizeof(nexa_wifi_ap_record_t));
                uint16_t fetch = ap_num;
                if (raw && tmp && esp_wifi_scan_get_ap_records(&fetch, raw) == ESP_OK) {
                    size_t cnt = fetch < ap_num ? fetch : ap_num;
                    for (size_t i = 0; i < cnt; i++) {
                        snprintf(tmp[i].ssid, sizeof(tmp[i].ssid), "%s", (const char *)raw[i].ssid);
                        memcpy(tmp[i].bssid, raw[i].bssid, 6);
                        tmp[i].rssi = raw[i].rssi;
                        tmp[i].channel = raw[i].primary;
                        tmp[i].secured = (raw[i].authmode != WIFI_AUTH_OPEN);
                        tmp[i].hidden = (raw[i].ssid[0] == '\0');
                        snprintf(tmp[i].auth_str, sizeof(tmp[i].auth_str), "%s",
                                 authmode_to_str(raw[i].authmode));
                        ESP_LOGI(TAG, "  AP[%u] '%s' ch=%u rssi=%d auth=%s",
                                 (unsigned)i, tmp[i].hidden ? "<hidden>" : tmp[i].ssid,
                                 (unsigned)tmp[i].channel, (int)tmp[i].rssi, tmp[i].auth_str);
                    }
                    unique = nexa_wifi_sort_and_dedup(tmp, cnt);
                }
            }

            lock_wifi();
            if (unique > 0 && tmp) {
                memcpy(s_scan_list, tmp, unique * sizeof(nexa_wifi_ap_record_t));
            }
            s_scan_count = unique;
            s_status.scanning = false;
            unlock_wifi();

            free(raw);
            free(tmp);
            ESP_LOGI(TAG, "Scan done: %u unique networks", (unsigned)unique);
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
            lock_wifi();
            s_status.sta_connected = false;
            s_status.connecting = false;
            s_status.sta_ip[0] = '\0';
            s_status.sta_gw[0] = '\0';
            s_status.sta_mask[0] = '\0';
            s_status.sta_dns[0] = '\0';
            s_status.sta_channel = 0;
            if (s_status.mode == NEXA_WIFI_STA) {
                snprintf(s_status.last_error, sizeof(s_status.last_error),
                         "Disconnected (reason %u)", ev ? (unsigned)ev->reason : 0U);
            }
            unlock_wifi();
        } else if (id == WIFI_EVENT_AP_STACONNECTED) {
            lock_wifi();
            if (s_status.ap_clients < 4) s_status.ap_clients++;
            unlock_wifi();
        } else if (id == WIFI_EVENT_AP_STADISCONNECTED) {
            lock_wifi();
            if (s_status.ap_clients > 0) s_status.ap_clients--;
            unlock_wifi();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        wifi_ap_record_t ap_info = {0};
        (void)esp_wifi_sta_get_ap_info(&ap_info);
        esp_netif_dns_info_t dns = {0};
        if (s_sta_netif) {
            (void)esp_netif_get_dns_info(s_sta_netif, ESP_NETIF_DNS_MAIN, &dns);
        }
        uint8_t sta_mac[6] = {0};
        (void)esp_read_mac(sta_mac, ESP_MAC_WIFI_STA);

        lock_wifi();
        s_status.sta_connected = true;
        s_status.connecting = false;
        s_status.sta_rssi = ap_info.rssi;
        s_status.sta_channel = ap_info.primary;
        s_status.last_error[0] = '\0';
        format_mac_str(sta_mac, s_status.mac_str, sizeof(s_status.mac_str));
        if (ev) {
            (void)esp_ip4addr_ntoa(&ev->ip_info.ip, s_status.sta_ip, sizeof(s_status.sta_ip));
            (void)esp_ip4addr_ntoa(&ev->ip_info.gw, s_status.sta_gw, sizeof(s_status.sta_gw));
            (void)esp_ip4addr_ntoa(&ev->ip_info.netmask, s_status.sta_mask, sizeof(s_status.sta_mask));
        }
        if (dns.ip.type == ESP_IPADDR_TYPE_V4 && dns.ip.u_addr.ip4.addr != 0) {
            (void)esp_ip4addr_ntoa(&dns.ip.u_addr.ip4, s_status.sta_dns, sizeof(s_status.sta_dns));
        } else {
            snprintf(s_status.sta_dns, sizeof(s_status.sta_dns), "%s", s_status.sta_gw);
        }
        unlock_wifi();
        ESP_LOGI(TAG, "STA connected IP=%s GW=%s CH=%u",
                 s_status.sta_ip, s_status.sta_gw, (unsigned)s_status.sta_channel);
    }
}

static esp_err_t ensure_wifi_inited(void) {
    lock_wifi();
    bool already = s_inited;
    unlock_wifi();
    if (already) return ESP_OK;

    uint32_t int_kb = (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U);
    uint32_t dma_kb = (uint32_t)(heap_caps_get_largest_free_block(
        MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) / 1024U);
    ESP_LOGI(TAG, "Lazy-init Wi-Fi: int_free=%uKB dma_max=%uKB",
             (unsigned)int_kb, (unsigned)dma_kb);

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
        lock_wifi();
        snprintf(s_status.last_error, sizeof(s_status.last_error),
                 "netif_init: %s", esp_err_to_name(err));
        unlock_wifi();
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_event_loop_create_default failed: %s", esp_err_to_name(err));
        lock_wifi();
        snprintf(s_status.last_error, sizeof(s_status.last_error),
                 "evt_loop: %s", esp_err_to_name(err));
        unlock_wifi();
        return err;
    }

    if (!s_sta_netif) s_sta_netif = esp_netif_create_default_wifi_sta();
    if (!s_ap_netif)  s_ap_netif  = esp_netif_create_default_wifi_ap();
    if (!s_sta_netif || !s_ap_netif) {
        ESP_LOGE(TAG, "esp_netif_create_default_wifi_* failed");
        lock_wifi();
        set_error_locked("netif_create: NO_MEM");
        unlock_wifi();
        return ESP_ERR_NO_MEM;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        int_kb = (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U);
        ESP_LOGE(TAG, "esp_wifi_init failed: %s (int_free=%uKB)",
                 esp_err_to_name(err), (unsigned)int_kb);
        lock_wifi();
        snprintf(s_status.last_error, sizeof(s_status.last_error),
                 "wifi_init: %.24s (%uK)", esp_err_to_name(err), (unsigned)int_kb);
        unlock_wifi();
        return err;
    }

    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_set_storage failed: %s", esp_err_to_name(err));
        lock_wifi();
        snprintf(s_status.last_error, sizeof(s_status.last_error),
                 "wifi_storage: %s", esp_err_to_name(err));
        unlock_wifi();
        return err;
    }

    wifi_country_t vn_country = {
        .cc = "VN",
        .schan = 1,
        .nchan = 13,
        .policy = WIFI_COUNTRY_POLICY_MANUAL,
    };
    (void)esp_wifi_set_country(&vn_country);

    if (!s_handlers_registered) {
        err = esp_event_handler_instance_register(
            WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "register WIFI_EVENT failed: %s", esp_err_to_name(err));
            lock_wifi();
            snprintf(s_status.last_error, sizeof(s_status.last_error),
                     "reg_wifi_evt: %s", esp_err_to_name(err));
            unlock_wifi();
            return err;
        }

        err = esp_event_handler_instance_register(
            IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "register IP_EVENT failed: %s", esp_err_to_name(err));
            lock_wifi();
            snprintf(s_status.last_error, sizeof(s_status.last_error),
                     "reg_ip_evt: %s", esp_err_to_name(err));
            unlock_wifi();
            return err;
        }
        s_handlers_registered = true;
    }

    uint8_t mac[6] = {0};
    char ap_ssid[33] = "NEXA-ONE";
    if (esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP) == ESP_OK) {
        snprintf(ap_ssid, sizeof(ap_ssid), "NEXA-ONE-%02X%02X", mac[4], mac[5]);
    }
    uint8_t sta_mac[6] = {0};
    char mac_str[18] = {0};
    if (esp_read_mac(sta_mac, ESP_MAC_WIFI_STA) == ESP_OK) {
        format_mac_str(sta_mac, mac_str, sizeof(mac_str));
    }

    lock_wifi();
    snprintf(s_status.ap_ssid, sizeof(s_status.ap_ssid), "%s", ap_ssid);
    if (mac_str[0]) snprintf(s_status.mac_str, sizeof(s_status.mac_str), "%s", mac_str);
    snprintf(s_status.ap_ip, sizeof(s_status.ap_ip), "192.168.4.1");
    s_inited = true;
    unlock_wifi();

    ESP_LOGI(TAG, "Wi-Fi driver lazy-initialized (AP SSID=%s)", ap_ssid);
    return ESP_OK;
}

static void on_ping_success(esp_ping_handle_t hdl, void *args) {
    (void)args;
    uint32_t elapsed_ms = 0;
    uint32_t tx = 0;
    uint32_t rx = 0;
    (void)esp_ping_get_profile(hdl, ESP_PING_PROF_TIMEGAP, &elapsed_ms, sizeof(elapsed_ms));
    (void)esp_ping_get_profile(hdl, ESP_PING_PROF_REQUEST, &tx, sizeof(tx));
    (void)esp_ping_get_profile(hdl, ESP_PING_PROF_REPLY, &rx, sizeof(rx));

    lock_wifi();
    s_ping.tx = (uint8_t)tx;
    s_ping.rx = (uint8_t)rx;
    s_ping_rtt_sum += elapsed_ms;
    if (s_ping.min_ms == 0 || elapsed_ms < s_ping.min_ms) s_ping.min_ms = elapsed_ms;
    if (elapsed_ms > s_ping.max_ms) s_ping.max_ms = elapsed_ms;
    if (s_ping.rx > 0) s_ping.avg_ms = s_ping_rtt_sum / s_ping.rx;
    snprintf(s_ping.status_msg, sizeof(s_ping.status_msg),
             "Pinging... %u/%u %lums",
             (unsigned)s_ping.rx, (unsigned)s_ping.tx, (unsigned long)elapsed_ms);
    unlock_wifi();
}

static void on_ping_timeout(esp_ping_handle_t hdl, void *args) {
    (void)args;
    uint32_t tx = 0;
    uint32_t rx = 0;
    (void)esp_ping_get_profile(hdl, ESP_PING_PROF_REQUEST, &tx, sizeof(tx));
    (void)esp_ping_get_profile(hdl, ESP_PING_PROF_REPLY, &rx, sizeof(rx));
    lock_wifi();
    s_ping.tx = (uint8_t)tx;
    s_ping.rx = (uint8_t)rx;
    snprintf(s_ping.status_msg, sizeof(s_ping.status_msg),
             "Pinging... %u/%u timeout", (unsigned)s_ping.rx, (unsigned)s_ping.tx);
    unlock_wifi();
}

static void on_ping_end(esp_ping_handle_t hdl, void *args) {
    (void)args;
    uint32_t tx = 0;
    uint32_t rx = 0;
    (void)esp_ping_get_profile(hdl, ESP_PING_PROF_REQUEST, &tx, sizeof(tx));
    (void)esp_ping_get_profile(hdl, ESP_PING_PROF_REPLY, &rx, sizeof(rx));

    lock_wifi();
    s_ping.tx = (uint8_t)tx;
    s_ping.rx = (uint8_t)rx;
    s_ping.running = false;
    s_ping.done = true;
    if (s_ping.rx > 0) {
        snprintf(s_ping.status_msg, sizeof(s_ping.status_msg),
                 "%u/%u rx avg %lums (%lu..%lu)",
                 (unsigned)s_ping.rx, (unsigned)s_ping.tx,
                 (unsigned long)s_ping.avg_ms,
                 (unsigned long)s_ping.min_ms,
                 (unsigned long)s_ping.max_ms);
    } else {
        snprintf(s_ping.status_msg, sizeof(s_ping.status_msg),
                 "No reply (0/%u rx)", (unsigned)s_ping.tx);
    }
    unlock_wifi();

    wifi_cmd_t cmd = { .type = WIFI_CMD_PING_CLEANUP };
    (void)enqueue_wifi_cmd(&cmd);
}

static void exec_cmd_ping_cleanup(void) {
    lock_wifi();
    esp_ping_handle_t h = s_ping_hdl;
    s_ping_hdl = NULL;
    unlock_wifi();
    if (h) {
        (void)esp_ping_stop(h);
        (void)esp_ping_delete_session(h);
    }
}

static void exec_cmd_ping_start(const wifi_cmd_t *cmd) {
    exec_cmd_ping_cleanup();

    ip_addr_t target_addr;
    if (!ipaddr_aton(cmd->ping_target, &target_addr)) {
        lock_wifi();
        s_ping.running = false;
        s_ping.done = true;
        snprintf(s_ping.status_msg, sizeof(s_ping.status_msg), "Bad target IP");
        unlock_wifi();
        return;
    }

    lock_wifi();
    s_ping_rtt_sum = 0;
    unlock_wifi();

    esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
    cfg.target_addr = target_addr;
    cfg.count = 4;
    cfg.interval_ms = 400;
    cfg.timeout_ms = 1000;

    esp_ping_callbacks_t cbs = {
        .cb_args = NULL,
        .on_ping_success = on_ping_success,
        .on_ping_timeout = on_ping_timeout,
        .on_ping_end = on_ping_end,
    };

    esp_ping_handle_t h = NULL;
    esp_err_t err = esp_ping_new_session(&cfg, &cbs, &h);
    if (err == ESP_OK && h) {
        lock_wifi();
        s_ping_hdl = h;
        unlock_wifi();
        err = esp_ping_start(h);
    }
    if (err != ESP_OK) {
        if (h) {
            (void)esp_ping_delete_session(h);
        }
        lock_wifi();
        s_ping_hdl = NULL;
        s_ping.running = false;
        s_ping.done = true;
        snprintf(s_ping.status_msg, sizeof(s_ping.status_msg), "Ping start err");
        unlock_wifi();
    }
}

static void exec_cmd_off(void) {
    exec_cmd_ping_cleanup();
    stop_portal_locked();
    if (s_inited && s_started) {
        (void)esp_wifi_scan_stop();
        (void)esp_wifi_disconnect();
        if (esp_wifi_stop() != ESP_OK) s_stop_fault = true;
        s_started = false;
        s_cur_mode = WIFI_MODE_NULL;
    }
    lock_wifi();
    s_status.mode = NEXA_WIFI_OFF;
    s_status.scanning = false;
    s_status.connecting = false;
    s_status.sta_connected = false;
    s_status.sta_ssid[0] = '\0';
    s_status.sta_ip[0] = '\0';
    s_status.sta_gw[0] = '\0';
    s_status.sta_mask[0] = '\0';
    s_status.sta_dns[0] = '\0';
    s_status.sta_channel = 0;
    s_status.ap_active = false;
    s_status.ap_clients = 0;
    memset(s_status.ap_client_macs, 0, sizeof(s_status.ap_client_macs));
    s_status.last_error[0] = '\0';
    unlock_wifi();
    ESP_LOGI(TAG, "Wi-Fi radio turned OFF");
}

static void exec_cmd_scan(bool passive) {
    if (ensure_wifi_inited() != ESP_OK) {
        lock_wifi();
        s_status.scanning = false;
        unlock_wifi();
        return;
    }
    stop_portal_locked();

    lock_wifi();
    s_status.ap_active = false;
    s_status.ap_clients = 0;
    s_status.mode = NEXA_WIFI_STA;
    s_status.last_error[0] = '\0';
    unlock_wifi();

    if (s_started && s_cur_mode == WIFI_MODE_STA) {
        (void)esp_wifi_scan_stop();
        vTaskDelay(pdMS_TO_TICKS(80));
        (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        (void)esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
    } else {
        if (s_started) {
            (void)esp_wifi_scan_stop();
            (void)esp_wifi_disconnect();
            if (esp_wifi_stop() != ESP_OK) s_stop_fault = true;
            s_started = false;
            s_cur_mode = WIFI_MODE_NULL;
        }

        esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
        if (err == ESP_OK) {
            (void)esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
            (void)esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
            err = esp_wifi_start();
        }
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "STA start for scan failed: %s", esp_err_to_name(err));
            lock_wifi();
            s_status.scanning = false;
            snprintf(s_status.last_error, sizeof(s_status.last_error),
                     "STA start: %s", esp_err_to_name(err));
            unlock_wifi();
            return;
        }
        s_started = true;
        s_cur_mode = WIFI_MODE_STA;
        (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        vTaskDelay(pdMS_TO_TICKS(150));
    }

    wifi_scan_config_t scan_cfg = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = true,
        .scan_type = passive ? WIFI_SCAN_TYPE_PASSIVE : WIFI_SCAN_TYPE_ACTIVE,
        .scan_time.active.min = 150,
        .scan_time.active.max = 350,
        .scan_time.passive = passive ? 400 : 360,
    };
    esp_err_t err = esp_wifi_scan_start(&scan_cfg, false);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_scan_start failed: %s", esp_err_to_name(err));
        lock_wifi();
        s_status.scanning = false;
        snprintf(s_status.last_error, sizeof(s_status.last_error),
                 "Scan start: %s", esp_err_to_name(err));
        unlock_wifi();
        return;
    }
    lock_wifi();
    s_status.scanning = true;
    unlock_wifi();
}

static void exec_cmd_connect_sta(const wifi_cmd_t *cmd) {
    if (ensure_wifi_inited() != ESP_OK) {
        lock_wifi();
        s_status.connecting = false;
        unlock_wifi();
        return;
    }
    stop_portal_locked();

    lock_wifi();
    s_status.ap_active = false;
    s_status.ap_clients = 0;
    s_status.mode = NEXA_WIFI_STA;
    s_status.scanning = false;
    s_status.sta_connected = false;
    s_status.connecting = true;
    s_status.sta_ip[0] = '\0';
    s_status.last_error[0] = '\0';
    snprintf(s_status.sta_ssid, sizeof(s_status.sta_ssid), "%.32s", cmd->ssid);
    unlock_wifi();

    if (s_started) {
        (void)esp_wifi_scan_stop();
        (void)esp_wifi_disconnect();
        if (esp_wifi_stop() != ESP_OK) s_stop_fault = true;
        s_started = false;
        s_cur_mode = WIFI_MODE_NULL;
    }

    wifi_config_t wcfg = {0};
    size_t slen = strlen(cmd->ssid);
    if (slen > sizeof(wcfg.sta.ssid)) slen = sizeof(wcfg.sta.ssid);
    memcpy(wcfg.sta.ssid, cmd->ssid, slen);
    wcfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wcfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    wcfg.sta.pmf_cfg.capable = true;
    wcfg.sta.pmf_cfg.required = false;
    wcfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    if (cmd->pass[0] != '\0') {
        size_t plen = strlen(cmd->pass);
        if (plen > sizeof(wcfg.sta.password)) plen = sizeof(wcfg.sta.password);
        memcpy(wcfg.sta.password, cmd->pass, plen);
        wcfg.sta.threshold.authmode = WIFI_AUTH_WPA_PSK;
    } else {
        wcfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    }

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_STA, &wcfg);
    if (err == ESP_OK) {
        (void)esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
        (void)esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
        err = esp_wifi_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "STA connect config/start failed: %s", esp_err_to_name(err));
        lock_wifi();
        s_status.connecting = false;
        snprintf(s_status.last_error, sizeof(s_status.last_error),
                 "STA start: %s", esp_err_to_name(err));
        unlock_wifi();
        return;
    }
    s_started = true;
    s_cur_mode = WIFI_MODE_STA;
    (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    vTaskDelay(pdMS_TO_TICKS(120));

    err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_connect failed: %s", esp_err_to_name(err));
        lock_wifi();
        s_status.connecting = false;
        snprintf(s_status.last_error, sizeof(s_status.last_error),
                 "Connect: %s", esp_err_to_name(err));
        unlock_wifi();
    }
}

static void exec_cmd_disconnect_sta(void) {
    if (s_inited && s_started) {
        (void)esp_wifi_disconnect();
    }
    lock_wifi();
    s_status.sta_connected = false;
    s_status.connecting = false;
    s_status.sta_ip[0] = '\0';
    unlock_wifi();
}

static void exec_cmd_start_ap(const wifi_cmd_t *cmd) {
    uint8_t ch = (cmd->channel >= 1 && cmd->channel <= 13) ? cmd->channel : 6;
    if (ensure_wifi_inited() != ESP_OK) {
        return;
    }

    if (s_started) {
        (void)esp_wifi_scan_stop();
        (void)esp_wifi_disconnect();
        if (esp_wifi_stop() != ESP_OK) s_stop_fault = true;
        s_started = false;
        s_cur_mode = WIFI_MODE_NULL;
    }

    wifi_config_t ap_cfg = {0};
    size_t slen = strlen(cmd->ssid);
    if (slen > sizeof(ap_cfg.ap.ssid)) slen = sizeof(ap_cfg.ap.ssid);
    memcpy(ap_cfg.ap.ssid, cmd->ssid, slen);
    ap_cfg.ap.ssid_len = (uint8_t)slen;
    ap_cfg.ap.channel = ch;
    ap_cfg.ap.max_connection = 4;
    if (cmd->pass[0] != '\0') {
        size_t plen = strlen(cmd->pass);
        if (plen > sizeof(ap_cfg.ap.password)) plen = sizeof(ap_cfg.ap.password);
        memcpy(ap_cfg.ap.password, cmd->pass, plen);
        ap_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        ap_cfg.ap.authmode = WIFI_AUTH_OPEN;
    }

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_AP);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SoftAP start failed: %s", esp_err_to_name(err));
        lock_wifi();
        snprintf(s_status.last_error, sizeof(s_status.last_error),
                 "SoftAP: %s", esp_err_to_name(err));
        unlock_wifi();
        return;
    }
    s_started = true;
    s_cur_mode = WIFI_MODE_AP;

    lock_wifi();
    s_status.mode = NEXA_WIFI_AP;
    s_status.scanning = false;
    s_status.connecting = false;
    s_status.sta_connected = false;
    s_status.sta_ip[0] = '\0';
    s_status.ap_active = true;
    s_status.ap_channel = ch;
    s_status.ap_clients = 0;
    memset(s_status.ap_client_macs, 0, sizeof(s_status.ap_client_macs));
    s_status.last_error[0] = '\0';
    snprintf(s_status.ap_ssid, sizeof(s_status.ap_ssid), "%.32s", cmd->ssid);
    snprintf(s_status.ap_pass, sizeof(s_status.ap_pass), "%.32s", cmd->pass);
    snprintf(s_status.ap_ip, sizeof(s_status.ap_ip), "192.168.4.1");
    start_portal_locked();
    unlock_wifi();
    ESP_LOGI(TAG, "SoftAP broadcasting SSID=%s CH=%u", cmd->ssid, (unsigned)ch);
}

/* A dequeue must never appear idle between removal and dispatch. The
 * single consumer publishes busy while its item is still visible. */
static atomic_bool s_quiet = true;
bool es3c35p_wifi_quiet(void) {
    return (!s_cmd_queue || !uxQueueMessagesWaiting(s_cmd_queue)) && atomic_load(&s_quiet);
}

static void wifi_worker_task(void *arg) {
    (void)arg;
    wifi_cmd_t cmd;
    for (;;) {
        bool idle = !s_started && !s_httpd && !s_ping_hdl && !s_stop_fault;
        atomic_store(&s_quiet, idle);
        if (xQueuePeek(s_cmd_queue, &cmd, portMAX_DELAY) == pdTRUE) {
            atomic_store(&s_quiet, false);
            if (xQueueReceive(s_cmd_queue, &cmd, 0) != pdTRUE) continue;
            switch (cmd.type) {
                case WIFI_CMD_OFF:            exec_cmd_off(); break;
                case WIFI_CMD_SCAN:           exec_cmd_scan(false); break;
                case WIFI_CMD_PASSIVE_SCAN:   exec_cmd_scan(true); break;
                case WIFI_CMD_CONNECT_STA:    exec_cmd_connect_sta(&cmd); break;
                case WIFI_CMD_DISCONNECT_STA: exec_cmd_disconnect_sta(); break;
                case WIFI_CMD_START_AP:       exec_cmd_start_ap(&cmd); break;
                case WIFI_CMD_PING_START:     exec_cmd_ping_start(&cmd); break;
                case WIFI_CMD_PING_CLEANUP:   exec_cmd_ping_cleanup(); break;
            }
        }
    }
}

static nexa_err_t enqueue_wifi_cmd(const wifi_cmd_t *cmd) {
    lock_wifi();
    if (!s_cmd_queue) {
        s_cmd_queue = xQueueCreate(4, sizeof(wifi_cmd_t));
    }
    if (!s_worker_task && s_cmd_queue) {
        xTaskCreatePinnedToCore(wifi_worker_task, "wifi_worker", 6144, NULL, 3, &s_worker_task, 0);
    }
    unlock_wifi();
    if (!s_cmd_queue || !s_worker_task) return NEXA_ERR_IO;
    return (xQueueSend(s_cmd_queue, cmd, pdMS_TO_TICKS(50)) == pdTRUE) ? NEXA_OK : NEXA_ERR_BUSY;
}

void es3c35p_wifi_get_status(nexa_wifi_status_t *out_status) {
    if (!out_status) return;
    lock_wifi();
    if (!s_inited) {
        uint8_t mac[6] = {0};
        if (esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP) == ESP_OK) {
            snprintf(s_status.ap_ssid, sizeof(s_status.ap_ssid),
                     "NEXA-ONE-%02X%02X", mac[4], mac[5]);
        }
    } else if (s_status.sta_connected) {
        wifi_ap_record_t ap_info = {0};
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
            s_status.sta_rssi = ap_info.rssi;
            s_status.sta_channel = ap_info.primary;
        }
    } else if (s_status.ap_active) {
        wifi_sta_list_t stas = {0};
        if (esp_wifi_ap_get_sta_list(&stas) == ESP_OK) {
            uint8_t n = stas.num > 4 ? 4 : (uint8_t)stas.num;
            s_status.ap_clients = (uint8_t)stas.num;
            memset(s_status.ap_client_macs, 0, sizeof(s_status.ap_client_macs));
            for (uint8_t i = 0; i < n; i++) {
                format_mac_str(stas.sta[i].mac, s_status.ap_client_macs[i],
                               sizeof(s_status.ap_client_macs[i]));
            }
        }
    }
    *out_status = s_status;
    unlock_wifi();
}

nexa_err_t es3c35p_wifi_set_off(void) {
    wifi_cmd_t cmd = { .type = WIFI_CMD_OFF };
    return enqueue_wifi_cmd(&cmd);
}

nexa_err_t es3c35p_wifi_start_scan(void) {
    lock_wifi();
    s_status.mode = NEXA_WIFI_STA;
    s_status.scanning = true;
    s_status.last_error[0] = '\0';
    unlock_wifi();
    wifi_cmd_t cmd = { .type = WIFI_CMD_SCAN };
    nexa_err_t err = enqueue_wifi_cmd(&cmd);
    if (err != NEXA_OK) {
        lock_wifi();
        s_status.scanning = false;
        unlock_wifi();
    }
    return err;
}

nexa_err_t es3c35p_wifi_start_passive_scan(void) {
    lock_wifi();
    s_status.mode = NEXA_WIFI_STA;
    s_status.scanning = true;
    s_status.last_error[0] = '\0';
    unlock_wifi();
    wifi_cmd_t cmd = { .type = WIFI_CMD_PASSIVE_SCAN };
    nexa_err_t err = enqueue_wifi_cmd(&cmd);
    if (err != NEXA_OK) {
        lock_wifi();
        s_status.scanning = false;
        unlock_wifi();
    }
    return err;
}

size_t es3c35p_wifi_get_scan_results(nexa_wifi_ap_record_t *out, size_t max_entries) {
    if (!out || max_entries == 0) return 0;
    lock_wifi();
    size_t n = s_scan_count < max_entries ? s_scan_count : max_entries;
    if (n > 0) memcpy(out, s_scan_list, n * sizeof(nexa_wifi_ap_record_t));
    unlock_wifi();
    return n;
}

nexa_err_t es3c35p_wifi_connect_sta(const char *ssid, const char *password) {
    if (!ssid || ssid[0] == '\0') return NEXA_ERR_INVALID_ARG;
    lock_wifi();
    s_status.mode = NEXA_WIFI_STA;
    s_status.connecting = true;
    s_status.last_error[0] = '\0';
    snprintf(s_status.sta_ssid, sizeof(s_status.sta_ssid), "%.32s", ssid);
    unlock_wifi();

    wifi_cmd_t cmd = { .type = WIFI_CMD_CONNECT_STA };
    snprintf(cmd.ssid, sizeof(cmd.ssid), "%.32s", ssid);
    if (password && password[0] != '\0') {
        snprintf(cmd.pass, sizeof(cmd.pass), "%.63s", password);
    }
    return enqueue_wifi_cmd(&cmd);
}

nexa_err_t es3c35p_wifi_disconnect_sta(void) {
    wifi_cmd_t cmd = { .type = WIFI_CMD_DISCONNECT_STA };
    return enqueue_wifi_cmd(&cmd);
}

nexa_err_t es3c35p_wifi_start_ap(const char *ssid, const char *password, uint8_t channel) {
    char err_msg[64] = {0};
    if (!nexa_wifi_validate_ap_config(ssid, password, err_msg, sizeof(err_msg))) {
        lock_wifi();
        set_error_locked(err_msg);
        unlock_wifi();
        return NEXA_ERR_INVALID_ARG;
    }
    wifi_cmd_t cmd = { .type = WIFI_CMD_START_AP, .channel = channel };
    snprintf(cmd.ssid, sizeof(cmd.ssid), "%.32s", ssid);
    if (password && password[0] != '\0') {
        snprintf(cmd.pass, sizeof(cmd.pass), "%.63s", password);
    }
    return enqueue_wifi_cmd(&cmd);
}

nexa_err_t es3c35p_wifi_start_ping(const char *target_ip) {
    char resolved[32] = {0};
    lock_wifi();
    if (!s_status.sta_connected || s_status.sta_ip[0] == '\0') {
        snprintf(s_ping.status_msg, sizeof(s_ping.status_msg), "Connect Wi-Fi STA first");
        s_ping.running = false;
        s_ping.done = true;
        unlock_wifi();
        return NEXA_ERR_UNAVAILABLE;
    }
    if (!target_ip || target_ip[0] == '\0' || strcmp(target_ip, "gateway") == 0) {
        snprintf(resolved, sizeof(resolved), "%.31s",
                 s_status.sta_gw[0] ? s_status.sta_gw : "192.168.4.1");
    } else {
        snprintf(resolved, sizeof(resolved), "%.31s", target_ip);
    }
    memset(&s_ping, 0, sizeof(s_ping));
    s_ping.running = true;
    s_ping.done = false;
    snprintf(s_ping.target, sizeof(s_ping.target), "%.31s", resolved);
    snprintf(s_ping.status_msg, sizeof(s_ping.status_msg), "Pinging %.31s...", resolved);
    unlock_wifi();

    wifi_cmd_t cmd = { .type = WIFI_CMD_PING_START };
    snprintf(cmd.ping_target, sizeof(cmd.ping_target), "%.31s", resolved);
    return enqueue_wifi_cmd(&cmd);
}

void es3c35p_wifi_get_ping_result(nexa_wifi_ping_result_t *out_ping) {
    if (!out_ping) return;
    lock_wifi();
    *out_ping = s_ping;
    unlock_wifi();
}