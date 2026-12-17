#include "nexa/iot_rules.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *find_json_key_val_from(const char *start, const char *key, const char **out_next) {
    if (!start || !key || key[0] == '\0') return NULL;
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t pat_len = strlen(pat);
    const char *p = start;
    while ((p = strstr(p, pat)) != NULL) {
        p += pat_len;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p == ':') {
            p++;
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
            if (out_next) *out_next = p;
            return p;
        }
    }
    return NULL;
}

bool nexa_json_find_number(const char *json, const char *key, double *out_val) {
    if (!json || !key || !out_val) return false;
    const char *cursor = json;
    const char *next = NULL;
    const char *v = NULL;
    while ((v = find_json_key_val_from(cursor, key, &next)) != NULL) {
        if (*v == '-' || isdigit((unsigned char)*v)) {
            char *endp = NULL;
            double val = strtod(v, &endp);
            if (endp != v) {
                *out_val = val;
                return true;
            }
        }
        cursor = next;
    }
    return false;
}

static bool find_json_string_impl(const char *json, const char *key, char *out, size_t max_len, bool preserve_nl) {
    if (!json || !key || !out || max_len == 0) return false;
    out[0] = '\0';
    const char *cursor = json;
    const char *next = NULL;
    const char *v = NULL;
    while ((v = find_json_key_val_from(cursor, key, &next)) != NULL) {
        if (*v == '"') {
            v++;
            size_t i = 0;
            while (*v && *v != '"' && i + 1 < max_len) {
                if (*v == '\\' && v[1] != '\0') {
                    v++;
                    if (*v == 'n') {
                        out[i++] = preserve_nl ? '\n' : ' ';
                    } else if (*v == 'r') {
                        if (!preserve_nl) out[i++] = ' ';
                    } else if (*v == 't') {
                        out[i++] = ' ';
                    } else if (*v == 'u') {
                        unsigned int cp = 0;
                        int valid_hex = 1;
                        for (int h = 1; h <= 4; h++) {
                            char c = v[h];
                            if (!isxdigit((unsigned char)c)) {
                                valid_hex = 0;
                                break;
                            }
                            cp <<= 4;
                            if (c >= '0' && c <= '9') cp |= (unsigned int)(c - '0');
                            else if (c >= 'a' && c <= 'f') cp |= (unsigned int)(c - 'a' + 10);
                            else cp |= (unsigned int)(c - 'A' + 10);
                        }
                        if (valid_hex) {
                            v += 4;
                            if (cp >= 0x20 && cp <= 0x7E) {
                                out[i++] = (char)cp;
                            } else if (cp == '\n' && preserve_nl) {
                                out[i++] = '\n';
                            } else if (cp == '\t' || cp == '\n') {
                                out[i++] = ' ';
                            } else {
                                out[i++] = '?';
                            }
                        } else {
                            out[i++] = 'u';
                        }
                    } else {
                        out[i++] = *v;
                    }
                    v++;
                } else {
                    out[i++] = *v++;
                }
            }
            out[i] = '\0';
            return true;
        }
        cursor = next;
    }
    return false;
}

bool nexa_json_find_string(const char *json, const char *key, char *out, size_t max_len) {
    return find_json_string_impl(json, key, out, max_len, false);
}

bool nexa_json_find_string_ml(const char *json, const char *key, char *out, size_t max_len) {
    return find_json_string_impl(json, key, out, max_len, true);
}

bool nexa_json_find_bool(const char *json, const char *key, bool *out_val) {
    if (!json || !key || !out_val) return false;
    const char *cursor = json;
    const char *next = NULL;
    const char *v = NULL;
    while ((v = find_json_key_val_from(cursor, key, &next)) != NULL) {
        if (strncmp(v, "true", 4) == 0) {
            *out_val = true;
            return true;
        }
        if (strncmp(v, "false", 5) == 0) {
            *out_val = false;
            return true;
        }
        cursor = next;
    }
    return false;
}

size_t nexa_json_escape(const char *src, char *dst, size_t dst_len) {
    if (!dst || dst_len == 0) return 0;
    if (!src) {
        dst[0] = '\0';
        return 0;
    }
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < dst_len; i++) {
        unsigned char ch = (unsigned char)src[i];
        const char *rep = NULL;
        if (ch == '"') rep = "\\\"";
        else if (ch == '\\') rep = "\\\\";
        else if (ch == '\n') rep = "\\n";
        else if (ch == '\r') rep = "\\r";
        else if (ch == '\t') rep = "\\t";
        else if (ch < 0x20U) continue;

        if (rep) {
            if (j + 2 >= dst_len) break;
            dst[j++] = rep[0];
            dst[j++] = rep[1];
        } else {
            dst[j++] = (char)ch;
        }
    }
    dst[j] = '\0';
    return j;
}

const char *nexa_weather_code_desc(int code) {
    if (code == 0) return "Clear Sky";
    if (code >= 1 && code <= 3) return "Partly Cloudy";
    if (code == 45 || code == 48) return "Foggy";
    if (code >= 51 && code <= 57) return "Drizzle";
    if (code >= 61 && code <= 67) return "Rain";
    if (code >= 71 && code <= 77) return "Snow";
    if (code >= 80 && code <= 82) return "Showers";
    if (code >= 95) return "Thunderstorm";
    return "Cloudy";
}
