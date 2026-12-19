#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool uart_open;
    uint32_t baud_rate;
    bool connected;       /* True when valid NMEA checksummed data arrived within 3s */
    bool has_fix;         /* True when GGA quality >= 1 or RMC status == 'A' */
    uint8_t fix_quality;  /* 0 = none, 1 = GPS, 2 = DGPS, etc. */
    uint8_t satellites;
    double latitude;
    double longitude;
    float altitude_m;
    float speed_knots;
    float hdop;
    char utc_time[12];
    uint32_t sentences_ok;
    uint32_t checksum_err;
    uint32_t bytes_rx;
    uint64_t last_rx_ms;
    char last_sentence[96];

    /* Internal line reassembly state */
    char line_buf[128];
    uint8_t line_pos;
    bool line_drop;
} nexa_gps_status_t;

void nexa_gps_init(nexa_gps_status_t *st, uint32_t baud_rate);
void nexa_gps_feed_bytes(nexa_gps_status_t *st, const uint8_t *data, size_t len, uint64_t now_ms);
void nexa_gps_update_timeout(nexa_gps_status_t *st, uint64_t now_ms);

#ifdef __cplusplus
}
#endif
