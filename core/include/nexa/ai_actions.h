#pragma once

#include "nexa/app_types.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NEXA_AI_DEEPSEEK = 0,
    NEXA_AI_QWEN_DASHSCOPE = 1,
    NEXA_AI_QWEN_OPENROUTER = 2,
    NEXA_AI_CUSTOM = 3,
    NEXA_AI_PROVIDER_COUNT
} nexa_ai_provider_t;

typedef enum {
    NEXA_ACT_NONE = 0,
    NEXA_ACT_OPEN_MAP_POI,
    NEXA_ACT_OPEN_SCREEN,
    NEXA_ACT_START_FOCUS_MIN
} nexa_ai_act_type_t;

typedef struct {
    nexa_ai_act_type_t type;
    char arg[48];
    char label[48];
    double lat;
    double lon;
    nexa_screen_id_t screen;
    uint16_t minutes;
} nexa_ai_action_t;

const char *nexa_ai_provider_name(nexa_ai_provider_t p);
const char *nexa_ai_provider_default_url(nexa_ai_provider_t p);
const char *nexa_ai_provider_default_model(nexa_ai_provider_t p);

/* Extracts [[MAP:...]], [[APP:...]], [[TIMER:...]] from an AI reply */
bool nexa_ai_extract_action(const char *reply, char *clean_reply, size_t clean_len,
                            nexa_ai_action_t *out_act);

/* Parses direct local intents (map navigation, screen shortcuts, timer) offline */
bool nexa_ai_parse_local_intent(const char *prompt, nexa_ai_action_t *out_act,
                                char *out_msg, size_t msg_len);

#ifdef __cplusplus
}
#endif
