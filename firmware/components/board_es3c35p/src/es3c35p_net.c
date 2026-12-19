#include "es3c35p_board.h"
#include <stdatomic.h>
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mqtt_client.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>

static const char *TAG = "es3c35p_net";

typedef enum {
    NET_JOB_WEATHER = 1,
    NET_JOB_HA,
    NET_JOB_VOICE,
    NET_JOB_PORT
} net_job_type_t;

typedef struct {
    net_job_type_t type;
    char a[192];
    char b[128];
    char c[160];
    char d[32];
    char e[48];
    uint16_t port;
} net_job_t;

static SemaphoreHandle_t s_mux = NULL;
static QueueHandle_t s_job_q = NULL;
static TaskHandle_t s_net_task = NULL;

static nexa_weather_state_t s_weather = {0};
static nexa_voice_state_t s_voice = {0};
static char s_ha_status[96] = {0};
static char s_port_status[96] = {0};
static bool s_port_running = false;
static bool s_sntp_started = false;

static esp_mqtt_client_handle_t s_mqtt_client = NULL;
static nexa_mqtt_state_t s_mqtt = {0};

static void lock_net(void) {
    if (!s_mux) s_mux = xSemaphoreCreateMutex();
    if (s_mux) xSemaphoreTake(s_mux, portMAX_DELAY);
}

static void unlock_net(void) {
    if (s_mux) xSemaphoreGive(s_mux);
}

static bool is_sta_ready(void) {
    nexa_wifi_status_t wst = {0};
    es3c35p_wifi_get_status(&wst);
    return wst.sta_connected;
}

typedef struct {
    char *buf;
    size_t cap;
    size_t len;
} http_resp_acc_t;

static esp_err_t http_evt_cb(esp_http_client_event_t *evt) {
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->user_data && evt->data_len > 0) {
        http_resp_acc_t *acc = (http_resp_acc_t *)evt->user_data;
        size_t avail = (acc->cap > acc->len + 1) ? (acc->cap - acc->len - 1) : 0;
        size_t copy = ((size_t)evt->data_len < avail) ? (size_t)evt->data_len : avail;
        if (copy > 0) {
            memcpy(acc->buf + acc->len, evt->data, copy);
            acc->len += copy;
            acc->buf[acc->len] = '\0';
        }
    }
    return ESP_OK;
}

static int run_http_req(const char *url, esp_http_client_method_t method,
                        const char *auth_bearer, const char *body,
                        char *resp_buf, size_t resp_cap) {
    http_resp_acc_t acc = { .buf = resp_buf, .cap = resp_cap, .len = 0 };
    if (resp_buf && resp_cap > 0) resp_buf[0] = '\0';

    esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = 7000,
        .event_handler = http_evt_cb,
        .user_data = &acc,
        .buffer_size = 1024,
        .buffer_size_tx = 1024,
    };
    if (strncmp(url, "https://", 8) == 0) {
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
    }

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return -1;

    if (auth_bearer && auth_bearer[0] != '\0') {
        char hdr[140];
        snprintf(hdr, sizeof(hdr), "Bearer %.120s", auth_bearer);
        esp_http_client_set_header(client, "Authorization", hdr);
    }
    if (body) {
        esp_http_client_set_header(client, "Content-Type", "application/json");
        esp_http_client_set_post_field(client, body, (int)strlen(body));
    }

    esp_err_t err = esp_http_client_perform(client);
    int code = (err == ESP_OK) ? esp_http_client_get_status_code(client) : -1;
    esp_http_client_cleanup(client);
    return code;
}

static void exec_weather(const net_job_t *j) {
    char url[220];
    snprintf(url, sizeof(url),
             "http://api.open-meteo.com/v1/forecast?latitude=%.20s&longitude=%.20s"
             "&current=temperature_2m,relative_humidity_2m,wind_speed_10m,weather_code",
             j->a, j->b);

    char *resp = (char *)calloc(1, 2048);
    if (!resp) {
        lock_net();
        s_weather.loading = false;
        snprintf(s_weather.error, sizeof(s_weather.error), "Out of memory");
        unlock_net();
        return;
    }

    int code = run_http_req(url, HTTP_METHOD_GET, NULL, NULL, resp, 2048);
    const char *cur = strstr(resp, "\"current\"");
    const char *src = cur ? cur : resp;
    double temp = 0.0, hum = 0.0, wind = 0.0, wcode = 0.0;
    bool ok = (code >= 200 && code < 300 &&
               nexa_json_find_number(src, "temperature_2m", &temp));
    (void)nexa_json_find_number(src, "relative_humidity_2m", &hum);
    (void)nexa_json_find_number(src, "wind_speed_10m", &wind);
    (void)nexa_json_find_number(src, "weather_code", &wcode);

    lock_net();
    s_weather.loading = false;
    if (ok) {
        s_weather.valid = true;
        snprintf(s_weather.city, sizeof(s_weather.city), "%.23s", j->c);
        s_weather.temp_c = (float)temp;
        s_weather.humidity_pct = (int)hum;
        s_weather.wind_kmh = (float)wind;
        s_weather.weather_code = (int)wcode;
        snprintf(s_weather.desc, sizeof(s_weather.desc), "%s", nexa_weather_code_desc((int)wcode));
        s_weather.error[0] = '\0';
    } else {
        if (code >= 200 && code < 300) {
            ESP_LOGW(TAG, "Weather parse fail (HTTP %d): %.160s", code, resp);
            snprintf(s_weather.error, sizeof(s_weather.error), "Parse error (HTTP %d)", code);
        } else {
            snprintf(s_weather.error, sizeof(s_weather.error),
                     code > 0 ? "HTTP %d error" : "Weather network fail", code);
        }
    }
    unlock_net();
    free(resp);
}

static void exec_ha(const net_job_t *j) {
    char url[256];
    snprintf(url, sizeof(url), "%.120s/api/services/%.20s/%.24s", j->a, j->d, j->e);
    char body[96];
    snprintf(body, sizeof(body), "{\"entity_id\":\"%.64s\"}", j->c);
    char *resp = (char *)calloc(1, 512);
    int code = run_http_req(url, HTTP_METHOD_POST, j->b, body, resp, 512);
    free(resp);

    lock_net();
    if (code >= 200 && code < 300) {
        snprintf(s_ha_status, sizeof(s_ha_status), "HA OK (%d): %.20s %.32s", code, j->e, j->c);
    } else {
        snprintf(s_ha_status, sizeof(s_ha_status),
                 code > 0 ? "HA HTTP %d (check URL/token)" : "HA unreachable", code);
    }
    unlock_net();
}

static void exec_voice(const net_job_t *j) {
    const char *raw_url = j->a;
    char model[64] = {0};
    const char *url = raw_url;
    const char *sep = strchr(raw_url, '|');
    if (sep && sep > raw_url && (size_t)(sep - raw_url) < sizeof(model)) {
        memcpy(model, raw_url, (size_t)(sep - raw_url));
        model[sep - raw_url] = '\0';
        url = sep + 1;
    } else if (strstr(raw_url, "deepseek") != NULL) {
        snprintf(model, sizeof(model), "deepseek-chat");
    } else if (strstr(raw_url, "dashscope") != NULL) {
        snprintf(model, sizeof(model), "qwen-plus");
    } else if (strstr(raw_url, "openrouter") != NULL) {
        snprintf(model, sizeof(model), "qwen/qwen-2.5-72b-instruct");
    } else {
        snprintf(model, sizeof(model), "gpt-4o-mini");
    }

    char *esc_prompt = (char *)calloc(1, 360);
    char *body = (char *)calloc(1, 896);
    char *resp = (char *)calloc(1, 4096);
    if (!esc_prompt || !body || !resp) {
        free(esc_prompt);
        free(body);
        free(resp);
        lock_net();
        s_voice.loading = false;
        snprintf(s_voice.error, sizeof(s_voice.error), "Out of memory");
        unlock_net();
        return;
    }

    (void)nexa_json_escape(j->c, esc_prompt, 360);
    snprintf(body, 896,
             "{\"model\":\"%.63s\",\"max_tokens\":220,\"messages\":["
             "{\"role\":\"system\",\"content\":\"You are NEXA ONE concise handheld assistant. "
             "Answer briefly in user language (plain ASCII or simple text). "
             "If user asks to open map or navigate to a Vietnam place, append [[MAP:PlaceName]]. "
             "If user asks to open GPS/Diag/WiFi/BT/Weather/Clock/Files/Settings, append [[APP:Name]]. "
             "If user asks for a focus timer, append [[TIMER:25]].\"},"
             "{\"role\":\"user\",\"content\":\"%.350s\"}]}",
             model, esc_prompt);

    int code = run_http_req(url, HTTP_METHOD_POST, j->b, body, resp, 4096);
    char reply[512] = {0};
    bool got = (code >= 200 && code < 300) &&
               (nexa_json_find_string_ml(resp, "content", reply, sizeof(reply)) ||
                nexa_json_find_string(resp, "reply", reply, sizeof(reply)) ||
                nexa_json_find_string(resp, "text", reply, sizeof(reply)));

    lock_net();
    s_voice.loading = false;
    snprintf(s_voice.last_prompt, sizeof(s_voice.last_prompt), "%.95s", j->c);
    if (got) {
        s_voice.ready = true;
        snprintf(s_voice.reply, sizeof(s_voice.reply), "%s", reply);
        s_voice.error[0] = '\0';
    } else {
        snprintf(s_voice.error, sizeof(s_voice.error),
                 code > 0 ? "AI HTTP %d" : "AI request failed", code);
    }
    unlock_net();
    free(esc_prompt);
    free(body);
    free(resp);
}

static void exec_port(const net_job_t *j) {
    struct sockaddr_in sa = {0};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(j->port);
    if (inet_pton(AF_INET, j->a, &sa.sin_addr) != 1) {
        lock_net();
        s_port_running = false;
        snprintf(s_port_status, sizeof(s_port_status), "Bad IP: %.32s", j->a);
        unlock_net();
        return;
    }

    int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    bool open = false;
    int64_t t0 = esp_timer_get_time();
    if (sock >= 0) {
        int flags = fcntl(sock, F_GETFL, 0);
        fcntl(sock, F_SETFL, flags | O_NONBLOCK);
        int rc = connect(sock, (struct sockaddr *)&sa, sizeof(sa));
        if (rc == 0) {
            open = true;
        } else if (errno == EINPROGRESS) {
            fd_set wfds;
            FD_ZERO(&wfds);
            FD_SET(sock, &wfds);
            struct timeval tv = { .tv_sec = 1, .tv_usec = 500000 };
            if (select(sock + 1, NULL, &wfds, NULL, &tv) > 0) {
                int so_err = 0;
                socklen_t slen = sizeof(so_err);
                getsockopt(sock, SOL_SOCKET, SO_ERROR, &so_err, &slen);
                open = (so_err == 0);
            }
        }
        close(sock);
    }
    uint32_t ms = (uint32_t)((esp_timer_get_time() - t0) / 1000LL);

    lock_net();
    s_port_running = false;
    snprintf(s_port_status, sizeof(s_port_status), "TCP %.32s:%u -> %s (%lums)",
             j->a, (unsigned)j->port, open ? "OPEN" : "CLOSED/TIMEOUT", (unsigned long)ms);
    unlock_net();
}

/* A dequeue must never appear idle between removal and dispatch. The
 * single consumer publishes busy while its item is still visible. */
static atomic_bool s_quiet = true;
bool es3c35p_net_quiet(void) {
    return (!s_job_q || !uxQueueMessagesWaiting(s_job_q)) && atomic_load(&s_quiet) && !s_mqtt_client;
}

static void net_worker_task(void *arg) {
    (void)arg;
    net_job_t job;
    for (;;) {
        bool idle = true;
        atomic_store(&s_quiet, idle);
        if (xQueuePeek(s_job_q, &job, portMAX_DELAY) == pdTRUE) {
            atomic_store(&s_quiet, false);
            if (xQueueReceive(s_job_q, &job, 0) != pdTRUE) continue;
            switch (job.type) {
                case NET_JOB_WEATHER: exec_weather(&job); break;
                case NET_JOB_HA:      exec_ha(&job); break;
                case NET_JOB_VOICE:   exec_voice(&job); break;
                case NET_JOB_PORT:    exec_port(&job); break;
            }
        }
    }
}

static nexa_err_t enqueue_job(const net_job_t *job) {
    lock_net();
    if (!s_job_q) s_job_q = xQueueCreate(4, sizeof(net_job_t));
    if (!s_net_task && s_job_q) {
        xTaskCreatePinnedToCore(net_worker_task, "net_worker", 6144, NULL, 3, &s_net_task, 1);
    }
    unlock_net();
    if (!s_job_q || !s_net_task) return NEXA_ERR_IO;
    return (xQueueSend(s_job_q, job, pdMS_TO_TICKS(50)) == pdTRUE) ? NEXA_OK : NEXA_ERR_BUSY;
}

nexa_err_t es3c35p_net_sync_ntp(void) {
    if (!is_sta_ready()) return NEXA_ERR_UNAVAILABLE;
    if (!s_sntp_started) {
        esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, "pool.ntp.org");
        esp_sntp_setservername(1, "time.google.com");
        esp_sntp_init();
        s_sntp_started = true;
        ESP_LOGI(TAG, "SNTP started (pool.ntp.org)");
    } else {
        esp_sntp_restart();
    }
    return NEXA_OK;
}

bool es3c35p_net_get_wall_epoch(int64_t *out_epoch_sec, bool *out_synced) {
    time_t now = 0;
    time(&now);
    bool synced = (now > 1700000000L);
    if (out_epoch_sec) *out_epoch_sec = (int64_t)now;
    if (out_synced) *out_synced = synced;
    return synced;
}

nexa_err_t es3c35p_net_weather_start(const char *lat, const char *lon, const char *city) {
    if (!is_sta_ready()) {
        lock_net();
        s_weather.loading = false;
        snprintf(s_weather.error, sizeof(s_weather.error), "Connect Wi-Fi STA first");
        unlock_net();
        return NEXA_ERR_UNAVAILABLE;
    }
    lock_net();
    s_weather.loading = true;
    s_weather.error[0] = '\0';
    unlock_net();

    net_job_t j = { .type = NET_JOB_WEATHER };
    snprintf(j.a, sizeof(j.a), "%.31s", lat ? lat : "10.8231");
    snprintf(j.b, sizeof(j.b), "%.31s", lon ? lon : "106.6297");
    snprintf(j.c, sizeof(j.c), "%.23s", city ? city : "City");
    return enqueue_job(&j);
}

void es3c35p_net_weather_get(nexa_weather_state_t *out) {
    if (!out) return;
    lock_net();
    *out = s_weather;
    unlock_net();
}

nexa_err_t es3c35p_net_ha_call(const char *url, const char *token,
                               const char *domain, const char *service, const char *entity_id) {
    if (!is_sta_ready()) {
        lock_net();
        snprintf(s_ha_status, sizeof(s_ha_status), "Connect Wi-Fi STA first");
        unlock_net();
        return NEXA_ERR_UNAVAILABLE;
    }
    if (!url || url[0] == '\0') return NEXA_ERR_INVALID_ARG;
    net_job_t j = { .type = NET_JOB_HA };
    snprintf(j.a, sizeof(j.a), "%.120s", url);
    snprintf(j.b, sizeof(j.b), "%.120s", token ? token : "");
    snprintf(j.c, sizeof(j.c), "%.64s", entity_id ? entity_id : "light.living_room");
    snprintf(j.d, sizeof(j.d), "%.20s", domain ? domain : "homeassistant");
    snprintf(j.e, sizeof(j.e), "%.24s", service ? service : "toggle");
    lock_net();
    snprintf(s_ha_status, sizeof(s_ha_status), "Sending %.20s...", j.e);
    unlock_net();
    return enqueue_job(&j);
}

void es3c35p_net_ha_get_status(char *out, size_t len) {
    if (!out || len == 0) return;
    lock_net();
    snprintf(out, len, "%s", s_ha_status);
    unlock_net();
}

nexa_err_t es3c35p_net_voice_query(const char *url, const char *api_key, const char *prompt) {
    if (!is_sta_ready()) {
        lock_net();
        s_voice.loading = false;
        snprintf(s_voice.error, sizeof(s_voice.error), "Connect Wi-Fi STA first");
        unlock_net();
        return NEXA_ERR_UNAVAILABLE;
    }
    if (!url || url[0] == '\0') {
        lock_net();
        snprintf(s_voice.error, sizeof(s_voice.error), "Set AI endpoint in Config");
        unlock_net();
        return NEXA_ERR_INVALID_ARG;
    }
    lock_net();
    s_voice.loading = true;
    s_voice.error[0] = '\0';
    unlock_net();

    net_job_t j = { .type = NET_JOB_VOICE };
    snprintf(j.a, sizeof(j.a), "%.191s", url);
    snprintf(j.b, sizeof(j.b), "%.127s", api_key ? api_key : "");
    snprintf(j.c, sizeof(j.c), "%.159s", prompt ? prompt : "");
    return enqueue_job(&j);
}

void es3c35p_net_voice_get(nexa_voice_state_t *out) {
    if (!out) return;
    lock_net();
    *out = s_voice;
    unlock_net();
}

nexa_err_t es3c35p_net_port_check_start(const char *host, uint16_t port) {
    if (!is_sta_ready()) {
        lock_net();
        s_port_running = false;
        snprintf(s_port_status, sizeof(s_port_status), "Connect Wi-Fi STA first");
        unlock_net();
        return NEXA_ERR_UNAVAILABLE;
    }
    lock_net();
    s_port_running = true;
    snprintf(s_port_status, sizeof(s_port_status), "Probing %.32s:%u...", host ? host : "", (unsigned)port);
    unlock_net();

    net_job_t j = { .type = NET_JOB_PORT, .port = port };
    snprintf(j.a, sizeof(j.a), "%.63s", host ? host : "1.1.1.1");
    return enqueue_job(&j);
}

void es3c35p_net_port_check_get(char *out, size_t len, bool *out_running) {
    lock_net();
    if (out_running) *out_running = s_port_running;
    if (out && len > 0) snprintf(out, len, "%s", s_port_status);
    unlock_net();
}

static void mqtt_event_cb(void *arg, esp_event_base_t base, int32_t event_id, void *data) {
    (void)arg; (void)base;
    esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t)data;
    lock_net();
    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED:
            s_mqtt.connected = true;
            s_mqtt.connecting = false;
            snprintf(s_mqtt.status, sizeof(s_mqtt.status), "Connected");
            break;
        case MQTT_EVENT_DISCONNECTED:
            s_mqtt.connected = false;
            s_mqtt.connecting = false;
            snprintf(s_mqtt.status, sizeof(s_mqtt.status), "Disconnected");
            break;
        case MQTT_EVENT_DATA:
            snprintf(s_mqtt.last_topic, sizeof(s_mqtt.last_topic), "%.*s",
                     ev->topic_len < 47 ? ev->topic_len : 47, ev->topic ? ev->topic : "");
            snprintf(s_mqtt.last_msg, sizeof(s_mqtt.last_msg), "%.*s",
                     ev->data_len < 95 ? ev->data_len : 95, ev->data ? ev->data : "");
            break;
        case MQTT_EVENT_ERROR:
            s_mqtt.connecting = false;
            snprintf(s_mqtt.status, sizeof(s_mqtt.status), "MQTT error");
            break;
        default:
            break;
    }
    unlock_net();
}

nexa_err_t es3c35p_mqtt_connect(const char *broker_uri) {
    if (!is_sta_ready()) {
        lock_net();
        snprintf(s_mqtt.status, sizeof(s_mqtt.status), "Connect Wi-Fi STA first");
        unlock_net();
        return NEXA_ERR_UNAVAILABLE;
    }
    if (!broker_uri || broker_uri[0] == '\0') return NEXA_ERR_INVALID_ARG;
    (void)es3c35p_mqtt_disconnect();

    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = broker_uri,
    };
    esp_mqtt_client_handle_t cl = esp_mqtt_client_init(&cfg);
    if (!cl) return NEXA_ERR_IO;
    esp_mqtt_client_register_event(cl, ESP_EVENT_ANY_ID, mqtt_event_cb, NULL);
    esp_err_t err = esp_mqtt_client_start(cl);
    if (err != ESP_OK) {
        esp_mqtt_client_destroy(cl);
        return NEXA_ERR_IO;
    }

    lock_net();
    s_mqtt_client = cl;
    s_mqtt.connecting = true;
    s_mqtt.connected = false;
    snprintf(s_mqtt.broker, sizeof(s_mqtt.broker), "%.63s", broker_uri);
    snprintf(s_mqtt.status, sizeof(s_mqtt.status), "Connecting...");
    unlock_net();
    return NEXA_OK;
}

nexa_err_t es3c35p_mqtt_disconnect(void) {
    lock_net();
    esp_mqtt_client_handle_t cl = s_mqtt_client;
    s_mqtt_client = NULL;
    s_mqtt.connected = false;
    s_mqtt.connecting = false;
    snprintf(s_mqtt.status, sizeof(s_mqtt.status), "Disconnected");
    unlock_net();
    if (cl) {
        esp_mqtt_client_stop(cl);
        esp_mqtt_client_destroy(cl);
    }
    return NEXA_OK;
}

nexa_err_t es3c35p_mqtt_subscribe(const char *topic) {
    lock_net();
    esp_mqtt_client_handle_t cl = s_mqtt_client;
    bool ok = s_mqtt.connected && cl && topic && topic[0] != '\0';
    unlock_net();
    if (!ok) return NEXA_ERR_UNAVAILABLE;
    return (esp_mqtt_client_subscribe(cl, topic, 0) >= 0) ? NEXA_OK : NEXA_ERR_IO;
}

nexa_err_t es3c35p_mqtt_publish(const char *topic, const char *payload) {
    lock_net();
    esp_mqtt_client_handle_t cl = s_mqtt_client;
    bool ok = s_mqtt.connected && cl && topic && topic[0] != '\0';
    unlock_net();
    if (!ok) return NEXA_ERR_UNAVAILABLE;
    return (esp_mqtt_client_publish(cl, topic, payload ? payload : "", 0, 0, 0) >= 0)
               ? NEXA_OK : NEXA_ERR_IO;
}

void es3c35p_mqtt_get_status(nexa_mqtt_state_t *out) {
    if (!out) return;
    lock_net();
    *out = s_mqtt;
    unlock_net();
}