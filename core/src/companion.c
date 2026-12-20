#include "nexa/companion.h"
#include <stddef.h>

void nexa_companion_init(nexa_companion_t *c) {
    if (!c) {
        return;
    }
    c->state = NEXA_ALPHA_BOOT;
    c->happy_until_ms = 0;
    c->warning_until_ms = 0;
}

void nexa_companion_trigger_happy(nexa_companion_t *c, uint64_t now_ms, uint32_t duration_ms) {
    if (!c) {
        return;
    }
    c->happy_until_ms = now_ms + duration_ms;
}

void nexa_companion_trigger_warning(nexa_companion_t *c, uint64_t now_ms, uint32_t duration_ms) {
    if (!c) {
        return;
    }
    c->warning_until_ms = now_ms + duration_ms;
}

nexa_alpha_state_t nexa_companion_resolve(const nexa_companion_t *c,
                                          uint64_t now_ms,
                                          bool asleep,
                                          bool recording,
                                          bool focus_running,
                                          bool focus_completed) {
    if (asleep) {
        return NEXA_ALPHA_SLEEP;
    }
    if (recording) {
        return NEXA_ALPHA_RECORDING;
    }
    if (c && c->warning_until_ms > now_ms) {
        return NEXA_ALPHA_WARNING;
    }
    if (focus_completed) {
        return NEXA_ALPHA_DONE;
    }
    if (c && c->happy_until_ms > now_ms) {
        return NEXA_ALPHA_HAPPY;
    }
    if (focus_running) {
        return NEXA_ALPHA_FOCUS;
    }
    return NEXA_ALPHA_IDLE;
}

const char *nexa_companion_caption(nexa_alpha_state_t state) {
    switch (state) {
        case NEXA_ALPHA_BOOT:      return "Initializing...";
        case NEXA_ALPHA_IDLE:      return "Alpha - Ready";
        case NEXA_ALPHA_HAPPY:     return "Alpha - High five!";
        case NEXA_ALPHA_FOCUS:     return "Alpha - Deep focus";
        case NEXA_ALPHA_DONE:      return "Alpha - Timer done!";
        case NEXA_ALPHA_RECORDING: return "Alpha - Listening";
        case NEXA_ALPHA_SCANNING:  return "Alpha - Scanning";
        case NEXA_ALPHA_WARNING:   return "Alpha - Check alert";
        case NEXA_ALPHA_SLEEP:     return "Alpha - Sleeping";
        case NEXA_ALPHA_SPEAKING:  return "Alpha - Replying";
        default:                   return "Alpha";
    }
}