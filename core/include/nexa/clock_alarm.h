#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int64_t epoch_base_sec;
    uint64_t base_mono_ms;
    int8_t tz_offset_hr;
    bool valid_time;
    bool ntp_synced;

    bool alarm_enabled;
    uint8_t alarm_hour;
    uint8_t alarm_min;
    bool alarm_ringing;
    int32_t last_fired_min;

    bool sw_running;
    uint32_t sw_accum_ms;
    uint64_t sw_start_ms;
    uint32_t sw_laps[4];
    uint8_t sw_lap_count;
} nexa_clock_t;

void nexa_clock_init(nexa_clock_t *clk, uint64_t now_ms);
void nexa_clock_set_epoch(nexa_clock_t *clk, int64_t utc_epoch_sec, uint64_t now_ms, bool from_ntp);
void nexa_clock_adjust_manual(nexa_clock_t *clk, int delta_sec, uint64_t now_ms);
void nexa_clock_get_hm_s(const nexa_clock_t *clk, uint64_t now_ms,
                         uint8_t *out_h, uint8_t *out_m, uint8_t *out_s);
bool nexa_clock_check_alarm(nexa_clock_t *clk, uint64_t now_ms);
void nexa_clock_stop_alarm(nexa_clock_t *clk);
void nexa_clock_snooze_alarm(nexa_clock_t *clk, uint64_t now_ms, uint8_t snooze_min);

void nexa_sw_toggle(nexa_clock_t *clk, uint64_t now_ms);
void nexa_sw_lap(nexa_clock_t *clk, uint64_t now_ms);
void nexa_sw_reset(nexa_clock_t *clk, uint64_t now_ms);
uint32_t nexa_sw_elapsed_ms(const nexa_clock_t *clk, uint64_t now_ms);

#ifdef __cplusplus
}
#endif
