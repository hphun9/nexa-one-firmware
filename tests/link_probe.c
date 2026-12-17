/* Host peer for test_link.py. Exercise the firmware's actual NDJSON codec. */
#include "nexa/radxa_proto.h"
#include "nexa/iot_rules.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void exchange(nexa_radxa_telemetry_t *state, const char *request,
                     const char *expected_id, uint64_t now) {
    char reply[4096], id[33];
    fputs(request, stdout);
    fflush(stdout);
    assert(fgets(reply, sizeof(reply), stdin));
    assert(nexa_json_find_string(reply, "id", id, sizeof(id)) && !strcmp(id, expected_id));
    assert(nexa_radxa_parse_response(reply, now, state));
}

int main(void) {
    nexa_radxa_telemetry_t state = {0};
    char request[192];
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t now = 1000 + i * 6000;
        assert(nexa_radxa_build_hello_req(1 + 2*i, request, sizeof(request)));
        exchange(&state, request, i ? "3" : "1", now);
        assert(state.link_ready && !state.connected);
        assert(nexa_radxa_build_status_req(2 + 2*i, request, sizeof(request)));
        exchange(&state, request, i ? "004" : "002", now + 1000);
        assert(state.connected && state.cpu_pct >= 0 && state.cpu_pct <= 100);
        assert(state.ram_pct >= 0 && state.ram_pct <= 100);
        assert(state.disk_pct >= 0 && state.disk_pct <= 100);
        assert(state.network[0]);
        nexa_radxa_check_timeout(&state, now + 4501, 3500);
        assert(!state.connected && !state.link_ready && !state.has_temp);
    }
    return 0;
}
