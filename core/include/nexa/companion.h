#pragma once

#include "nexa/app_types.h"
#include "nexa/hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    nexa_alpha_state_t state;
    uint64_t happy_until_ms;
    uint64_t warning_until_ms;
} nexa_companion_t;

void nexa_companion_init(nexa_companion_t *c);
void nexa_companion_trigger_happy(nexa_companion_t *c, uint64_t now_ms, uint32_t duration_ms);
void nexa_companion_trigger_warning(nexa_companion_t *c, uint64_t now_ms, uint32_t duration_ms);
nexa_alpha_state_t nexa_companion_resolve(const nexa_companion_t *c,
                                          uint64_t now_ms,
                                          bool asleep,
                                          bool recording,
                                          bool focus_running,
                                          bool focus_completed);
const char *nexa_companion_caption(nexa_alpha_state_t state);

void nexa_backend_init_disconnected(nexa_backend_iface_t *iface);

#ifdef __cplusplus
}
#endif
