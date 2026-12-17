#include "nexa/clock_alarm.h"
#include <string.h>

void nexa_clock_init(nexa_clock_t *clk, uint64_t now_ms) {
    if (!clk) return;
    memset(clk, 0, sizeof(*clk));
    clk->tz_offset_hr = 7; /* ICT (UTC+7) default */
    clk->alarm_hour = 7;
    clk->alarm_min = 0;
    clk->last_fired_min = -1;
    clk->base_mono_ms = now_ms;
}

void nexa_clock_set_epoch(nexa_clock_t *clk, int64_t utc_epoch_sec, uint64_t now_ms, bool from_ntp) {
    if (!clk || utc_epoch_sec <= 0) return;
    clk->epoch_base_sec = utc_epoch_sec;
    clk->base_mono_ms = now_ms;
    clk->valid_time = true;
    clk->ntp_synced = from_ntp;
}

static int64_t current_local_sec(const nexa_clock_t *clk, uint64_t now_ms) {
    uint64_t delta_ms = (now_ms >= clk->base_mono_ms) ? (now_ms - clk->base_mono_ms) : 0ULL;
    int64_t elapsed_s = (int64_t)(delta_ms / 1000ULL);
    int64_t tz_sec = (int64_t)clk->tz_offset_hr * 3600LL;
    if (clk->valid_time) {
        return clk->epoch_base_sec + elapsed_s + tz_sec;
    }
    /* Offline fallback starting at 12:00:00 local */
    return 12LL * 3600LL + elapsed_s;
}

void nexa_clock_adjust_manual(nexa_clock_t *clk, int delta_sec, uint64_t now_ms) {
    if (!clk) return;
    if (!clk->valid_time) {
        /* Anchor offline manual clock around synthetic midnight + 12h UTC */
        uint64_t delta_ms = (now_ms >= clk->base_mono_ms) ? (now_ms - clk->base_mono_ms) : 0ULL;
        clk->epoch_base_sec = 1704067200LL + (12LL * 3600LL) - (int64_t)clk->tz_offset_hr * 3600LL
                              + (int64_t)(delta_ms / 1000ULL);
        clk->base_mono_ms = now_ms;
        clk->valid_time = true;
    }
    clk->epoch_base_sec += (int64_t)delta_sec;
}

void nexa_clock_get_hm_s(const nexa_clock_t *clk, uint64_t now_ms,
                         uint8_t *out_h, uint8_t *out_m, uint8_t *out_s) {
    if (!clk) return;
    int64_t local_s = current_local_sec(clk, now_ms);
    int64_t sod = local_s % 86400LL;
    if (sod < 0) sod += 86400LL;
    if (out_h) *out_h = (uint8_t)(sod / 3600LL);
    if (out_m) *out_m = (uint8_t)((sod % 3600LL) / 60LL);
    if (out_s) *out_s = (uint8_t)(sod % 60LL);
}

bool nexa_clock_check_alarm(nexa_clock_t *clk, uint64_t now_ms) {
    if (!clk || !clk->alarm_enabled) return false;
    uint8_t h = 0, m = 0, s = 0;
    nexa_clock_get_hm_s(clk, now_ms, &h, &m, &s);
    int64_t total_min = current_local_sec(clk, now_ms) / 60LL;
    if (h == clk->alarm_hour && m == clk->alarm_min && s <= 2U &&
        clk->last_fired_min != (int32_t)total_min) {
        clk->last_fired_min = (int32_t)total_min;
        clk->alarm_ringing = true;
        return true;
    }
    return false;
}

void nexa_clock_stop_alarm(nexa_clock_t *clk) {
    if (clk) clk->alarm_ringing = false;
}

void nexa_clock_snooze_alarm(nexa_clock_t *clk, uint64_t now_ms, uint8_t snooze_min) {
    if (!clk) return;
    uint8_t h = 0, m = 0, s = 0;
    nexa_clock_get_hm_s(clk, now_ms, &h, &m, &s);
    uint32_t tot = (uint32_t)h * 60U + (uint32_t)m + (uint32_t)snooze_min;
    tot %= 1440U;
    clk->alarm_hour = (uint8_t)(tot / 60U);
    clk->alarm_min = (uint8_t)(tot % 60U);
    clk->alarm_ringing = false;
    clk->alarm_enabled = true;
}

void nexa_sw_toggle(nexa_clock_t *clk, uint64_t now_ms) {
    if (!clk) return;
    if (clk->sw_running) {
        clk->sw_accum_ms = nexa_sw_elapsed_ms(clk, now_ms);
        clk->sw_running = false;
    } else {
        clk->sw_start_ms = now_ms;
        clk->sw_running = true;
    }
}

void nexa_sw_lap(nexa_clock_t *clk, uint64_t now_ms) {
    if (!clk || !clk->sw_running) return;
    if (clk->sw_lap_count < 4U) {
        clk->sw_laps[clk->sw_lap_count++] = nexa_sw_elapsed_ms(clk, now_ms);
    }
}

void nexa_sw_reset(nexa_clock_t *clk, uint64_t now_ms) {
    if (!clk) return;
    clk->sw_running = false;
    clk->sw_accum_ms = 0;
    clk->sw_start_ms = now_ms;
    clk->sw_lap_count = 0;
    memset(clk->sw_laps, 0, sizeof(clk->sw_laps));
}

uint32_t nexa_sw_elapsed_ms(const nexa_clock_t *clk, uint64_t now_ms) {
    if (!clk) return 0;
    if (!clk->sw_running) return clk->sw_accum_ms;
    uint64_t d = (now_ms >= clk->sw_start_ms) ? (now_ms - clk->sw_start_ms) : 0ULL;
    return clk->sw_accum_ms + (uint32_t)d;
}
