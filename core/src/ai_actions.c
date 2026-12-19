#include "nexa/ai_actions.h"
#include "nexa/osm_tiles.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *nexa_ai_provider_name(nexa_ai_provider_t p) {
    switch (p) {
        case NEXA_AI_DEEPSEEK:        return "DeepSeek";
        case NEXA_AI_QWEN_DASHSCOPE:  return "Qwen API";
        case NEXA_AI_QWEN_OPENROUTER: return "Qwen OR";
        case NEXA_AI_CUSTOM:          return "Custom";
        default:                      return "DeepSeek";
    }
}

const char *nexa_ai_provider_default_url(nexa_ai_provider_t p) {
    switch (p) {
        case NEXA_AI_DEEPSEEK:
            return "https://api.deepseek.com/chat/completions";
        case NEXA_AI_QWEN_DASHSCOPE:
            return "https://dashscope-intl.aliyuncs.com/compatible-mode/v1/chat/completions";
        case NEXA_AI_QWEN_OPENROUTER:
            return "https://openrouter.ai/api/v1/chat/completions";
        case NEXA_AI_CUSTOM:
        default:
            return "https://api.openai.com/v1/chat/completions";
    }
}

const char *nexa_ai_provider_default_model(nexa_ai_provider_t p) {
    switch (p) {
        case NEXA_AI_DEEPSEEK:        return "deepseek-chat";
        case NEXA_AI_QWEN_DASHSCOPE:  return "qwen-plus";
        case NEXA_AI_QWEN_OPENROUTER: return "qwen/qwen-2.5-72b-instruct";
        case NEXA_AI_CUSTOM:
        default:                      return "gpt-4o-mini";
    }
}

static bool map_app_name(const char *raw, nexa_screen_id_t *out_scr, char *out_lbl, size_t len) {
    char norm[48];
    nexa_text_fold_ascii(raw, norm, sizeof(norm));
    if (strstr(norm, "gps")) {
        *out_scr = NEXA_SCREEN_GPS;
        snprintf(out_lbl, len, "Open GPS");
        return true;
    }
    if (strstr(norm, "diag") || strstr(norm, "pin") || strstr(norm, "battery")) {
        *out_scr = NEXA_SCREEN_DIAG;
        snprintf(out_lbl, len, "Open Diagnostics");
        return true;
    }
    if (strstr(norm, "wifi") || strstr(norm, "wi-fi")) {
        *out_scr = NEXA_SCREEN_WIFI;
        snprintf(out_lbl, len, "Open Wi-Fi");
        return true;
    }
    if (strstr(norm, "bt") || strstr(norm, "bluetooth")) {
        *out_scr = NEXA_SCREEN_BT;
        snprintf(out_lbl, len, "Open Bluetooth");
        return true;
    }
    if (strstr(norm, "weather") || strstr(norm, "thoi tiet")) {
        *out_scr = NEXA_SCREEN_WEATHER;
        snprintf(out_lbl, len, "Open Weather");
        return true;
    }
    if (strstr(norm, "setting") || strstr(norm, "cai dat")) {
        *out_scr = NEXA_SCREEN_SETTINGS;
        snprintf(out_lbl, len, "Open Settings");
        return true;
    }
    if (strstr(norm, "file") || strstr(norm, "sd")) {
        *out_scr = NEXA_SCREEN_FILES;
        snprintf(out_lbl, len, "Open Files");
        return true;
    }
    if (strstr(norm, "clock") || strstr(norm, "alarm") || strstr(norm, "dong ho")) {
        *out_scr = NEXA_SCREEN_CLOCK;
        snprintf(out_lbl, len, "Open Clock");
        return true;
    }
    if (strstr(norm, "torch") || strstr(norm, "den")) {
        *out_scr = NEXA_SCREEN_TORCH;
        snprintf(out_lbl, len, "Open Torch");
        return true;
    }
    if (strstr(norm, "map") || strstr(norm, "ban do")) {
        *out_scr = NEXA_SCREEN_MAP;
        snprintf(out_lbl, len, "Open Map");
        return true;
    }
    return false;
}

static void trim_tail_ws(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

bool nexa_ai_extract_action(const char *reply, char *clean_reply, size_t clean_len,
                            nexa_ai_action_t *out_act) {
    if (out_act) memset(out_act, 0, sizeof(*out_act));
    if (clean_reply && clean_len > 0) {
        snprintf(clean_reply, clean_len, "%s", reply ? reply : "");
    }
    if (!reply || !out_act) return false;

    const char *start = strstr(reply, "[[");
    if (!start) return false;
    const char *end = strstr(start + 2, "]]");
    if (!end) return false;

    char tag[96];
    size_t tlen = (size_t)(end - (start + 2));
    if (tlen >= sizeof(tag)) tlen = sizeof(tag) - 1U;
    memcpy(tag, start + 2, tlen);
    tag[tlen] = '\0';

    if (clean_reply && clean_len > 0) {
        size_t pre = (size_t)(start - reply);
        if (pre >= clean_len) pre = clean_len - 1U;
        memcpy(clean_reply, reply, pre);
        size_t rem = clean_len - 1U - pre;
        snprintf(clean_reply + pre, rem + 1U, "%s", end + 2);
        trim_tail_ws(clean_reply);
    }

    if (strncmp(tag, "MAP:", 4) == 0) {
        const char *place = tag + 4;
        nexa_poi_t poi = {0};
        if (nexa_osm_find_poi(place, &poi)) {
            out_act->type = NEXA_ACT_OPEN_MAP_POI;
            snprintf(out_act->arg, sizeof(out_act->arg), "%s", poi.name);
            snprintf(out_act->label, sizeof(out_act->label), "Map: %s", poi.name);
            out_act->lat = poi.lat;
            out_act->lon = poi.lon;
            return true;
        }
        out_act->type = NEXA_ACT_OPEN_SCREEN;
        out_act->screen = NEXA_SCREEN_MAP;
        snprintf(out_act->label, sizeof(out_act->label), "Open Map");
        return true;
    }

    if (strncmp(tag, "APP:", 4) == 0) {
        nexa_screen_id_t scr = NEXA_SCREEN_LAUNCHER;
        if (map_app_name(tag + 4, &scr, out_act->label, sizeof(out_act->label))) {
            out_act->type = NEXA_ACT_OPEN_SCREEN;
            out_act->screen = scr;
            snprintf(out_act->arg, sizeof(out_act->arg), "%.47s", tag + 4);
            return true;
        }
    }

    if (strncmp(tag, "TIMER:", 6) == 0) {
        int mins = atoi(tag + 6);
        if (mins < 1) mins = 25;
        if (mins > 90) mins = 90;
        out_act->type = NEXA_ACT_START_FOCUS_MIN;
        out_act->minutes = (uint16_t)mins;
        snprintf(out_act->label, sizeof(out_act->label), "Focus %dm", mins);
        return true;
    }
    return false;
}

bool nexa_ai_parse_local_intent(const char *prompt, nexa_ai_action_t *out_act,
                                char *out_msg, size_t msg_len) {
    if (!prompt || !out_act) return false;
    memset(out_act, 0, sizeof(*out_act));

    char norm[192];
    nexa_text_fold_ascii(prompt, norm, sizeof(norm));
    if (norm[0] == '\0') return false;

    bool asks_map = (strstr(norm, "map") != NULL || strstr(norm, "ban do") != NULL ||
                     strstr(norm, "chi duong") != NULL || strstr(norm, "duong di") != NULL ||
                     strstr(norm, "vi tri") != NULL || strstr(norm, "o dau") != NULL);

    nexa_poi_t poi = {0};
    if (asks_map) {
        if (nexa_osm_find_poi(norm, &poi)) {
            out_act->type = NEXA_ACT_OPEN_MAP_POI;
            snprintf(out_act->arg, sizeof(out_act->arg), "%s", poi.name);
            snprintf(out_act->label, sizeof(out_act->label), "Map: %s", poi.name);
            out_act->lat = poi.lat;
            out_act->lon = poi.lon;
            if (out_msg && msg_len > 0) {
                snprintf(out_msg, msg_len, "Ready to open Map centered on %s (%.4f, %.4f).",
                         poi.name, poi.lat, poi.lon);
            }
            return true;
        }
        out_act->type = NEXA_ACT_OPEN_SCREEN;
        out_act->screen = NEXA_SCREEN_MAP;
        snprintf(out_act->label, sizeof(out_act->label), "Open Map");
        if (out_msg && msg_len > 0) {
            snprintf(out_msg, msg_len, "Opening Offline/OSM Map + GPS view.");
        }
        return true;
    }

    if (strncmp(norm, "mo ", 3) == 0 || strncmp(norm, "open ", 5) == 0) {
        nexa_screen_id_t scr = NEXA_SCREEN_LAUNCHER;
        if (map_app_name(norm, &scr, out_act->label, sizeof(out_act->label))) {
            out_act->type = NEXA_ACT_OPEN_SCREEN;
            out_act->screen = scr;
            if (out_msg && msg_len > 0) {
                snprintf(out_msg, msg_len, "Action ready: %s.", out_act->label);
            }
            return true;
        }
    }

    if (strstr(norm, "timer") != NULL || strstr(norm, "focus") != NULL || strstr(norm, "hen gio") != NULL) {
        int mins = 25;
        for (const char *p = norm; *p; p++) {
            if (*p >= '0' && *p <= '9') {
                mins = atoi(p);
                break;
            }
        }
        if (mins < 1 || mins > 90) mins = 25;
        out_act->type = NEXA_ACT_START_FOCUS_MIN;
        out_act->minutes = (uint16_t)mins;
        snprintf(out_act->label, sizeof(out_act->label), "Start Focus %dm", mins);
        if (out_msg && msg_len > 0) {
            snprintf(out_msg, msg_len, "Ready to start %d-minute Focus timer.", mins);
        }
        return true;
    }

    return false;
}
