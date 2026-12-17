#include "nexa/wifi_ctrl.h"
#include "nexa/hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool nexa_wifi_validate_ap_config(const char *ssid, const char *pass,
                                  char *err, size_t err_len) {
    if (!ssid || ssid[0] == '\0') {
        if (err && err_len > 0) snprintf(err, err_len, "AP SSID cannot be empty");
        return false;
    }
    size_t slen = strlen(ssid);
    if (slen > 32U) {
        if (err && err_len > 0) snprintf(err, err_len, "AP SSID max 32 chars");
        return false;
    }
    if (pass && pass[0] != '\0') {
        size_t plen = strlen(pass);
        if (plen < 8U || plen > 63U) {
            if (err && err_len > 0) snprintf(err, err_len, "WPA2 password must be 8..63 chars");
            return false;
        }
    }
    if (err && err_len > 0) err[0] = '\0';
    return true;
}

uint8_t nexa_wifi_rssi_bars(int8_t rssi) {
    if (rssi >= -55) return 4;
    if (rssi >= -67) return 3;
    if (rssi >= -78) return 2;
    if (rssi >= -88) return 1;
    return 0;
}

static int cmp_ap_rssi_desc(const void *pa, const void *pb) {
    const nexa_wifi_ap_record_t *a = (const nexa_wifi_ap_record_t *)pa;
    const nexa_wifi_ap_record_t *b = (const nexa_wifi_ap_record_t *)pb;
    if (a->hidden != b->hidden) {
        return a->hidden ? 1 : -1;
    }
    if (b->rssi != a->rssi) {
        return (int)b->rssi - (int)a->rssi;
    }
    return strcmp(a->ssid, b->ssid);
}

size_t nexa_wifi_sort_and_dedup(nexa_wifi_ap_record_t *list, size_t count) {
    if (!list || count == 0) {
        return 0;
    }

    for (size_t i = 0; i < count; i++) {
        if (list[i].ssid[0] == '\0') {
            list[i].hidden = true;
            snprintf(list[i].ssid, sizeof(list[i].ssid),
                     "<Hidden CH%u>", (unsigned)list[i].channel);
        }
        if (list[i].auth_str[0] == '\0') {
            snprintf(list[i].auth_str, sizeof(list[i].auth_str),
                     "%s", list[i].secured ? "WPA" : "OPEN");
        }
    }

    qsort(list, count, sizeof(nexa_wifi_ap_record_t), cmp_ap_rssi_desc);

    size_t unique = 0;
    for (size_t i = 0; i < count; i++) {
        bool dup = false;
        for (size_t j = 0; j < unique; j++) {
            if (list[i].hidden && list[j].hidden) {
                if (memcmp(list[i].bssid, list[j].bssid, 6) == 0) {
                    dup = true;
                    break;
                }
            } else if (!list[i].hidden && !list[j].hidden) {
                if (strcmp(list[j].ssid, list[i].ssid) == 0) {
                    dup = true;
                    break;
                }
            }
        }
        if (!dup) {
            if (unique != i) {
                list[unique] = list[i];
            }
            unique++;
        }
    }
    return unique;
}

void nexa_wifi_analyze_channels(const nexa_wifi_ap_record_t *list, size_t count,
                                nexa_wifi_channel_stats_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    for (int ch = 1; ch <= 13; ch++) {
        out->peak_rssi[ch] = -100;
    }
    if (list && count > 0) {
        for (size_t i = 0; i < count; i++) {
            uint8_t ch = list[i].channel;
            if (ch >= 1 && ch <= 13) {
                if (out->count[ch] < 255) out->count[ch]++;
                if (list[i].rssi > out->peak_rssi[ch]) {
                    out->peak_rssi[ch] = list[i].rssi;
                }
            }
        }
    }

    /* Score non-overlapping channels 1, 6, 11 with neighbor overlap penalty */
    const uint8_t candidates[3] = {1, 6, 11};
    int best_score = 0x7FFFFFFF;
    uint8_t best_ch = 6;
    for (size_t k = 0; k < 3; k++) {
        uint8_t c = candidates[k];
        int score = 0;
        for (int ch = 1; ch <= 13; ch++) {
            int dist = abs((int)c - ch);
            if (dist <= 2 && out->count[ch] > 0) {
                int weight = 3 - dist;
                int strength = (int)out->peak_rssi[ch] + 100;
                if (strength < 5) strength = 5;
                score += (int)out->count[ch] * weight * strength;
            }
        }
        if (score < best_score) {
            best_score = score;
            best_ch = c;
        }
    }
    out->best_channel = best_ch;
}

static void save_saved_list_to_nvs(const nexa_hal_t *hal, const nexa_wifi_saved_list_t *list) {
    if (!hal || !hal->nvs_set_str || !list) return;
    for (size_t i = 0; i < NEXA_WIFI_MAX_SAVED; i++) {
        char ks[8], kp[8];
        snprintf(ks, sizeof(ks), "wf_s%u", (unsigned)i);
        snprintf(kp, sizeof(kp), "wf_p%u", (unsigned)i);
        if (i < list->count) {
            (void)hal->nvs_set_str(hal->ctx, ks, list->entries[i].ssid);
            (void)hal->nvs_set_str(hal->ctx, kp, list->entries[i].pass);
        } else {
            (void)hal->nvs_set_str(hal->ctx, ks, "");
            (void)hal->nvs_set_str(hal->ctx, kp, "");
        }
    }
    if (hal->nvs_commit) {
        (void)hal->nvs_commit(hal->ctx);
    }
}

bool nexa_wifi_saved_find(const nexa_wifi_saved_list_t *list, const char *ssid,
                          char *out_pass, size_t pass_len) {
    if (out_pass && pass_len > 0) out_pass[0] = '\0';
    if (!list || !ssid || ssid[0] == '\0') return false;
    for (size_t i = 0; i < list->count && i < NEXA_WIFI_MAX_SAVED; i++) {
        if (strcmp(list->entries[i].ssid, ssid) == 0) {
            if (out_pass && pass_len > 0) {
                snprintf(out_pass, pass_len, "%s", list->entries[i].pass);
            }
            return true;
        }
    }
    return false;
}

void nexa_wifi_saved_load(const struct nexa_hal *hal, nexa_wifi_saved_list_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!hal || !hal->nvs_get_str) return;
    for (size_t i = 0; i < NEXA_WIFI_MAX_SAVED; i++) {
        char ks[8], kp[8];
        snprintf(ks, sizeof(ks), "wf_s%u", (unsigned)i);
        snprintf(kp, sizeof(kp), "wf_p%u", (unsigned)i);
        char ssid[33] = {0};
        char pass[65] = {0};
        if (hal->nvs_get_str(hal->ctx, ks, ssid, sizeof(ssid)) == NEXA_OK && ssid[0] != '\0') {
            (void)hal->nvs_get_str(hal->ctx, kp, pass, sizeof(pass));
            snprintf(out->entries[out->count].ssid, sizeof(out->entries[out->count].ssid), "%s", ssid);
            snprintf(out->entries[out->count].pass, sizeof(out->entries[out->count].pass), "%s", pass);
            out->count++;
        }
    }
}

void nexa_wifi_saved_upsert(const struct nexa_hal *hal, nexa_wifi_saved_list_t *list,
                            const char *ssid, const char *pass) {
    if (!list || !ssid || ssid[0] == '\0') return;

    nexa_wifi_saved_entry_t entry;
    memset(&entry, 0, sizeof(entry));
    snprintf(entry.ssid, sizeof(entry.ssid), "%s", ssid);
    snprintf(entry.pass, sizeof(entry.pass), "%s", pass ? pass : "");

    nexa_wifi_saved_list_t next;
    memset(&next, 0, sizeof(next));
    next.entries[next.count++] = entry;

    for (size_t i = 0; i < list->count && next.count < NEXA_WIFI_MAX_SAVED; i++) {
        if (strcmp(list->entries[i].ssid, entry.ssid) == 0) continue;
        next.entries[next.count++] = list->entries[i];
    }

    *list = next;
    save_saved_list_to_nvs(hal, list);
}

void nexa_wifi_saved_remove(const struct nexa_hal *hal, nexa_wifi_saved_list_t *list,
                            const char *ssid) {
    if (!list || !ssid || ssid[0] == '\0') return;
    size_t write_idx = 0;
    bool removed = false;
    for (size_t i = 0; i < list->count && i < NEXA_WIFI_MAX_SAVED; i++) {
        if (strcmp(list->entries[i].ssid, ssid) == 0) {
            removed = true;
            continue;
        }
        if (write_idx != i) {
            list->entries[write_idx] = list->entries[i];
        }
        write_idx++;
    }
    for (size_t i = write_idx; i < NEXA_WIFI_MAX_SAVED; i++) {
        memset(&list->entries[i], 0, sizeof(list->entries[i]));
    }
    list->count = write_idx;
    if (removed) {
        save_saved_list_to_nvs(hal, list);
    }
}
