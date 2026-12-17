#include "nexa/focus_timer.h"

#define FOCUS_DEFAULT_WORK_SEC  (25U * 60U)
#define FOCUS_DEFAULT_BREAK_SEC (5U * 60U)
#define FOCUS_TEST_WORK_SEC     10U
#define FOCUS_TEST_BREAK_SEC    5U

static uint32_t current_phase_duration_sec(const nexa_focus_timer_t *t) {
    return (t->phase == NEXA_FOCUS_WORK) ? t->work_duration_sec : t->break_duration_sec;
}

void nexa_focus_init(nexa_focus_timer_t *t) {
    if (!t) {
        return;
    }
    t->work_duration_sec = FOCUS_DEFAULT_WORK_SEC;
    t->break_duration_sec = FOCUS_DEFAULT_BREAK_SEC;
    t->phase = NEXA_FOCUS_WORK;
    t->state = NEXA_TIMER_IDLE;
    t->remaining_ms = t->work_duration_sec * 1000U;
    t->last_tick_ms = 0;
    t->completed_sessions = 0;
    t->test_interval_active = false;
    t->just_completed_flag = false;
}

void nexa_focus_set_test_mode(nexa_focus_timer_t *t, bool enabled) {
    if (!t) {
        return;
    }
    t->test_interval_active = enabled;
    t->work_duration_sec = enabled ? FOCUS_TEST_WORK_SEC : FOCUS_DEFAULT_WORK_SEC;
    t->break_duration_sec = enabled ? FOCUS_TEST_BREAK_SEC : FOCUS_DEFAULT_BREAK_SEC;
    nexa_focus_reset(t);
}

void nexa_focus_set_phase(nexa_focus_timer_t *t, nexa_focus_phase_t phase) {
    if (!t) {
        return;
    }
    t->phase = phase;
    t->state = NEXA_TIMER_IDLE;
    t->remaining_ms = current_phase_duration_sec(t) * 1000U;
    t->just_completed_flag = false;
}

void nexa_focus_start_or_resume(nexa_focus_timer_t *t, uint64_t now_ms) {
    if (!t) {
        return;
    }
    if (t->state == NEXA_TIMER_RUNNING) {
        return;
    }
    if (t->state == NEXA_TIMER_COMPLETED || t->remaining_ms == 0) {
        t->remaining_ms = current_phase_duration_sec(t) * 1000U;
    }
    t->last_tick_ms = now_ms;
    t->state = NEXA_TIMER_RUNNING;
    t->just_completed_flag = false;
}

void nexa_focus_pause(nexa_focus_timer_t *t, uint64_t now_ms) {
    if (!t || t->state != NEXA_TIMER_RUNNING) {
        return;
    }
    (void)nexa_focus_tick(t, now_ms);
    if (t->state == NEXA_TIMER_RUNNING) {
        t->state = NEXA_TIMER_PAUSED;
    }
}

void nexa_focus_reset(nexa_focus_timer_t *t) {
    if (!t) {
        return;
    }
    t->state = NEXA_TIMER_IDLE;
    t->remaining_ms = current_phase_duration_sec(t) * 1000U;
    t->last_tick_ms = 0;
    t->just_completed_flag = false;
}

bool nexa_focus_tick(nexa_focus_timer_t *t, uint64_t now_ms) {
    if (!t || t->state != NEXA_TIMER_RUNNING) {
        return false;
    }
    if (now_ms <= t->last_tick_ms) {
        return false;
    }
    uint64_t delta = now_ms - t->last_tick_ms;
    t->last_tick_ms = now_ms;

    if (delta >= t->remaining_ms) {
        t->remaining_ms = 0;
        t->state = NEXA_TIMER_COMPLETED;
        if (t->phase == NEXA_FOCUS_WORK) {
            t->completed_sessions++;
        }
        t->just_completed_flag = true;
        return true;
    }
    t->remaining_ms -= (uint32_t)delta;
    return false;
}

bool nexa_focus_consume_completed(nexa_focus_timer_t *t) {
    if (!t || !t->just_completed_flag) {
        return false;
    }
    t->just_completed_flag = false;
    return true;
}

uint32_t nexa_focus_remaining_sec(const nexa_focus_timer_t *t) {
    if (!t) {
        return 0;
    }
    return (t->remaining_ms + 999U) / 1000U;
}

uint32_t nexa_focus_total_sec(const nexa_focus_timer_t *t) {
    if (!t) {
        return FOCUS_DEFAULT_WORK_SEC;
    }
    return current_phase_duration_sec(t);
}

uint8_t nexa_focus_progress_pct(const nexa_focus_timer_t *t) {
    if (!t) {
        return 0;
    }
    uint32_t total_ms = current_phase_duration_sec(t) * 1000U;
    if (total_ms == 0) {
        return 100;
    }
    uint32_t elapsed = total_ms - t->remaining_ms;
    uint32_t pct = (elapsed * 100U) / total_ms;
    return (uint8_t)(pct > 100U ? 100U : pct);
}
