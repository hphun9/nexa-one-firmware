#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_RULE_ALARM_RGB      (1U << 0)
#define NEXA_RULE_FOCUS_BEEP_LED (1U << 1)
#define NEXA_RULE_GPIO45_LED     (1U << 2)
#define NEXA_RULE_WIFI_NTP       (1U << 3)

typedef struct {
    bool loading;
    bool valid;
    char city[24];
    float temp_c;
    float wind_kmh;
    int humidity_pct;
    int weather_code;
    char desc[32];
    char error[64];
} nexa_weather_state_t;

typedef struct {
    bool loading;
    bool ready;
    char last_prompt[96];
    char reply[256];
    char error[64];
} nexa_voice_state_t;

typedef struct {
    bool connected;
    bool connecting;
    char broker[64];
    char last_topic[48];
    char last_msg[96];
    char status[48];
} nexa_mqtt_state_t;

bool nexa_json_find_number(const char *json, const char *key, double *out_val);
bool nexa_json_find_string(const char *json, const char *key, char *out, size_t max_len);
bool nexa_json_find_string_ml(const char *json, const char *key, char *out, size_t max_len);
bool nexa_json_find_bool(const char *json, const char *key, bool *out_val);
size_t nexa_json_escape(const char *src, char *dst, size_t dst_len);
const char *nexa_weather_code_desc(int code);

#ifdef __cplusplus
}
#endif
