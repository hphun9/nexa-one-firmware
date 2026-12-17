#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NEXA_FOCUS_WORK = 0,
    NEXA_FOCUS_BREAK = 1
} nexa_focus_phase_t;

typedef enum {
    NEXA_TIMER_IDLE = 0,
    NEXA_TIMER_RUNNING,
    NEXA_TIMER_PAUSED,
    NEXA_TIMER_COMPLETED
} nexa_timer_state_t;

typedef struct {
    uint32_t work_duration_sec;
    uint32_t break_duration_sec;
    nexa_focus_phase_t phase;
    nexa_timer_state_t state;
    uint32_t remaining_ms;
    uint64_t last_tick_ms;
    uint32_t completed_sessions;
    bool test_interval_active;
    bool just_completed_flag;
} nexa_focus_timer_t;

void nexa_focus_init(nexa_focus_timer_t *t);
void nexa_focus_set_test_mode(nexa_focus_timer_t *t, bool enabled);
void nexa_focus_set_phase(nexa_focus_timer_t *t, nexa_focus_phase_t phase);
void nexa_focus_start_or_resume(nexa_focus_timer_t *t, uint64_t now_ms);
void nexa_focus_pause(nexa_focus_timer_t *t, uint64_t now_ms);
void nexa_focus_reset(nexa_focus_timer_t *t);
/* Returns true if timer transitioned to COMPLETED on this tick */
bool nexa_focus_tick(nexa_focus_timer_t *t, uint64_t now_ms);
bool nexa_focus_consume_completed(nexa_focus_timer_t *t);
uint32_t nexa_focus_remaining_sec(const nexa_focus_timer_t *t);
uint32_t nexa_focus_total_sec(const nexa_focus_timer_t *t);
uint8_t nexa_focus_progress_pct(const nexa_focus_timer_t *t);

#ifdef __cplusplus
}
#endif
