#include "nexa/bot.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "mbedtls/platform_util.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Worker owns a snapshot, no borrowed UI or codec pointers. */
static atomic_bool busy;
static char reply[1024];
typedef struct {
    bot_api_t cfg;
    size_t used;
    bool overflow;
    char response[16384];
    size_t bytes;
    uint8_t pcm[];
} request_t;

bool bot_transport_idle(void) { return !atomic_load(&busy); }
static esp_err_t receive_data(esp_http_client_event_t *event) {
    if (event->event_id==HTTP_EVENT_ON_DATA && event->data_len>0) {
        request_t *r=event->user_data;
        if ((size_t)event->data_len>=sizeof(r->response)-r->used) {
            r->overflow=true;
            return ESP_FAIL;
        }
        memcpy(r->response+r->used,event->data,event->data_len);
        r->used+=event->data_len;
    }
    return ESP_OK;
}
static void destroy_request(request_t *r) {
    mbedtls_platform_zeroize(r,sizeof(*r)+r->bytes);
    free(r);
}
static void perform(void *arg) {
    request_t *r=arg;
    esp_http_client_config_t cfg={
        .url=r->cfg.url, .method=HTTP_METHOD_POST, .timeout_ms=15000,
        .disable_auto_redirect = true, .crt_bundle_attach=esp_crt_bundle_attach,
        .transport_type=HTTP_TRANSPORT_OVER_SSL, .user_data=r, .event_handler=receive_data,
        .buffer_size_tx=1536,.buffer_size=2048,
    };
    char token[340];
    snprintf(token,sizeof(token),"Bearer %s",r->cfg.key);
    char *body=bot_body(r->cfg.model,r->pcm,r->bytes);
    esp_http_client_handle_t client=body ? esp_http_client_init(&cfg) : NULL;
    strcpy(reply,"Lỗi HTTPS. Kiểm tra mạng, địa chỉ và giờ hệ thống.");
    if (client && esp_http_client_set_header(client,"Authorization",token)==ESP_OK &&
        esp_http_client_set_header(client,"Content-Type","application/json")==ESP_OK &&
        esp_http_client_set_post_field(client,body,(int)strlen(body))==ESP_OK &&
        esp_http_client_perform(client)==ESP_OK) {
        int status=esp_http_client_get_status_code(client);
        if (status!=200) snprintf(reply,sizeof(reply),"HTTP %d. Kiểm tra URL, model và khóa.",status);
        else if (r->overflow || !bot_parse(r->response,reply,sizeof(reply)))
            strcpy(reply,"API không trả về văn bản hợp lệ.");
    }
    if (client) esp_http_client_cleanup(client);
    if (body) { mbedtls_platform_zeroize(body,strlen(body)); free(body); }
    mbedtls_platform_zeroize(token,sizeof(token));
    destroy_request(r);
    atomic_store(&busy,false);
    vTaskDelete(NULL);
}

bool bot_send_https(const bot_api_t *cfg,const uint8_t *pcm,size_t n) {
    if (!bot_valid(cfg) || !pcm || n<3200 || n>320000 || n%2 || atomic_exchange(&busy,true)) return false;
    if (time(NULL)<1704067200) {
        strcpy(reply,"Cần đồng bộ giờ qua Wi-Fi trước khi gửi.");
        atomic_store(&busy,false);
        return true;
    }
    request_t *r=calloc(1,sizeof(*r)+n);
    if (r) {
        r->bytes=n;
        memcpy(r->pcm,pcm,n);
        r->cfg=*cfg;
        if (xTaskCreate(perform,"alpha_https",12288,r,4,NULL)==pdPASS) return true;
        destroy_request(r);
    }
    atomic_store(&busy,false);
    return false;
}

bool bot_read_reply(char *out,size_t cap) {
    if (!out || cap<sizeof(reply) || atomic_load(&busy)) return false;
    memcpy(out,reply,sizeof(reply));
    mbedtls_platform_zeroize(reply,sizeof(reply));
    return true;
}
