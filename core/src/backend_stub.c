#include "nexa/companion.h"

static nexa_backend_state_t stub_get_state(void *ctx) {
    (void)ctx;
    return NEXA_BACKEND_DISCONNECTED;
}

static const char *stub_get_status_label(void *ctx) {
    (void)ctx;
    return "Full Mode - Disconnected";
}

static void stub_poll_nonblocking(void *ctx) {
    (void)ctx;
}

void nexa_backend_init_disconnected(nexa_backend_iface_t *iface) {
    if (!iface) {
        return;
    }
    iface->get_state = stub_get_state;
    iface->get_status_label = stub_get_status_label;
    iface->poll_nonblocking = stub_poll_nonblocking;
}
