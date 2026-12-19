#include "nexa/gps_nmea.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    return -1;
}

static bool verify_nmea_checksum(const char *line, size_t *out_payload_len) {
    if (!line || line[0] != '$') return false;
    const char *star = strchr(line + 1, '*');
    if (!star || !star[1] || !star[2]) return false;
    int h1 = hex_val(star[1]);
    int h2 = hex_val(star[2]);
    if (h1 < 0 || h2 < 0) return false;
    uint8_t expected = (uint8_t)((h1 << 4) | h2);
    uint8_t calc = 0;
    for (const char *p = line + 1; p < star; p++) {
        calc ^= (uint8_t)(*p);
    }
    if (out_payload_len) {
        *out_payload_len = (size_t)(star - line);
    }
    return calc == expected;
}

static double nmea_coord_to_deg(const char *val, const char *hemi) {
    if (!val || !val[0] || !hemi || !hemi[0]) return 0.0;
    double raw = strtod(val, NULL);
    int deg = (int)(raw / 100.0);
    double mins = raw - (double)deg * 100.0;
    double out = (double)deg + mins / 60.0;
    if (hemi[0] == 'S' || hemi[0] == 'W') {
        out = -out;
    }
    return out;
}

static void split_csv(char *buf, char *fields[], int max_fields, int *out_count) {
    int n = 0;
    char *p = buf;
    while (n < max_fields) {
        fields[n++] = p;
        char *comma = strchr(p, ',');
        if (!comma) break;
        *comma = '\0';
        p = comma + 1;
    }
    *out_count = n;
}

static void format_utc(const char *raw, char *out, size_t out_len) {
    if (!raw || strlen(raw) < 6U) return;
    snprintf(out, out_len, "%c%c:%c%c:%c%c",
             raw[0], raw[1], raw[2], raw[3], raw[4], raw[5]);
}

static void process_nmea_sentence(nexa_gps_status_t *st, const char *line, uint64_t now_ms) {
    size_t payload_len = 0;
    if (!verify_nmea_checksum(line, &payload_len)) {
        if (line[0] == '$') st->checksum_err++;
        return;
    }

    st->sentences_ok++;
    st->connected = true;
    st->last_rx_ms = now_ms;
    snprintf(st->last_sentence, sizeof(st->last_sentence), "%.95s", line);

    char work[128];
    size_t copy_len = payload_len < sizeof(work) - 1U ? payload_len : sizeof(work) - 1U;
    memcpy(work, line, copy_len);
    work[copy_len] = '\0';

    char *fields[20] = {0};
    int nf = 0;
    split_csv(work, fields, 20, &nf);
    if (nf < 2) return;

    const char *talker = fields[0];
    if (strlen(talker) != 6U) return;
    const char *msg_type = talker + 3; /* e.g. GGA, RMC, GSA, GSV, VTG */

    if (strcmp(msg_type, "GGA") == 0 && nf >= 10) {
        format_utc(fields[1], st->utc_time, sizeof(st->utc_time));
        int qual = fields[6][0] ? atoi(fields[6]) : 0;
        st->fix_quality = (qual >= 0 && qual <= 9) ? (uint8_t)qual : 0;
        st->satellites = fields[7][0] ? (uint8_t)atoi(fields[7]) : 0;
        if (fields[8][0]) st->hdop = strtof(fields[8], NULL);
        if (qual > 0 && fields[2][0] && fields[4][0]) {
            st->has_fix = true;
            st->latitude = nmea_coord_to_deg(fields[2], fields[3]);
            st->longitude = nmea_coord_to_deg(fields[4], fields[5]);
            if (fields[9][0]) st->altitude_m = strtof(fields[9], NULL);
        } else if (qual == 0) {
            st->has_fix = false;
        }
    } else if (strcmp(msg_type, "RMC") == 0 && nf >= 8) {
        format_utc(fields[1], st->utc_time, sizeof(st->utc_time));
        char status = fields[2][0];
        if (status == 'A' && fields[3][0] && fields[5][0]) {
            st->has_fix = true;
            if (st->fix_quality == 0) st->fix_quality = 1;
            st->latitude = nmea_coord_to_deg(fields[3], fields[4]);
            st->longitude = nmea_coord_to_deg(fields[5], fields[6]);
            if (fields[7][0]) st->speed_knots = strtof(fields[7], NULL);
        } else if (status == 'V') {
            st->has_fix = false;
            st->fix_quality = 0;
        }
    }
}

void nexa_gps_init(nexa_gps_status_t *st, uint32_t baud_rate) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->baud_rate = baud_rate ? baud_rate : 38400U;
    snprintf(st->utc_time, sizeof(st->utc_time), "--:--:--");
}

void nexa_gps_feed_bytes(nexa_gps_status_t *st, const uint8_t *data, size_t len, uint64_t now_ms) {
    if (!st || !data || len == 0) return;
    st->bytes_rx += (uint32_t)len;

    for (size_t i = 0; i < len; i++) {
        uint8_t ch = data[i];
        if (ch == '\r' || ch == '\n') {
            if (st->line_drop) {
                st->line_drop = false;
                st->line_pos = 0;
                continue;
            }
            if (st->line_pos > 0) {
                st->line_buf[st->line_pos] = '\0';
                process_nmea_sentence(st, st->line_buf, now_ms);
                st->line_pos = 0;
            }
        } else if (ch == '$') {
            /* Start of new NMEA frame resets partial buffer cleanly */
            st->line_drop = false;
            st->line_buf[0] = '$';
            st->line_pos = 1;
        } else if (!st->line_drop) {
            if (st->line_pos + 1U < sizeof(st->line_buf)) {
                st->line_buf[st->line_pos++] = (char)ch;
            } else {
                st->line_drop = true;
            }
        }
    }
}

void nexa_gps_update_timeout(nexa_gps_status_t *st, uint64_t now_ms) {
    if (!st) return;
    if (st->connected && now_ms > st->last_rx_ms && (now_ms - st->last_rx_ms) > 3000ULL) {
        st->connected = false;
        st->has_fix = false;
        st->fix_quality = 0;
        st->satellites = 0;
    }
}
