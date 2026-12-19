#include "mirror_rx.h"
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "miniz.h"
#else
#include <zlib.h>
#endif

typedef struct {
    uint8_t packed[MIRROR_BYTES + 1024], pixels[MIRROR_BYTES];
#ifdef ESP_PLATFORM
    tinfl_decompressor inflater;
#endif
    uint64_t started;
    uint32_t session, id, len, used;
} receiver_t;
static receiver_t *rx;

void mirror_release(void) {
    free(rx);
    rx = NULL;
}

const void *mirror_pixels(void) { return rx ? rx->pixels : NULL; }

static uint32_t number(const char **p, char end) {
    uint32_t value = 0;
    while (**p >= '0' && **p <= '9') {
        unsigned digit = *(*p)++ - '0';
        if (value > (UINT32_MAX - digit) / 10) return 0;
        value = value * 10 + digit;
    }
    if (**p != end) return 0;
    if (end) ++*p;
    return value;
}

static bool append(const char *p) {
    size_t n = strlen(p);
    if (!n || n > 2560 || n%4) return false;
    uint32_t acc = 0, bits = 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned c = (unsigned char)p[i];
        if (c == '=') {
            return (i%4 == 2 && !strcmp(p+i, "==")) || (i%4 == 3 && i+1 == n);
        }
        unsigned v;
        if (c >= 'A' && c <= 'Z') v = c-'A';
        else if (c >= 'a' && c <= 'z') v = c-'a'+26;
        else if (c >= '0' && c <= '9') v = c-'0'+52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else return false;
        acc = (acc<<6) | v;
        bits += 6;
        if (bits >= 8) {
            if (rx->used >= rx->len) return false;
            bits -= 8;
            rx->packed[rx->used++] = (uint8_t)(acc >> bits);
        }
    }
    return true;
}

static bool expand(void) {
#ifdef ESP_PLATFORM
    size_t in = rx->used, out = sizeof(rx->pixels);
    /* Keep the inflater off the link task's small stack. */
    tinfl_init(&rx->inflater);
    int status = tinfl_decompress(&rx->inflater, rx->packed, &in, rx->pixels, rx->pixels,
        &out, TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    return status == TINFL_STATUS_DONE && in == rx->used && out == sizeof(rx->pixels);
#else
    uLong in = rx->used, out = sizeof(rx->pixels);
    int status = uncompress2(rx->pixels, &out, rx->packed, &in);
    return status == Z_OK && in == rx->used && out == sizeof(rx->pixels);
#endif
}

uint32_t mirror_line(const char *line, uint32_t session, uint64_t now) {
    if (!session) { mirror_release(); return 0; }
    if (!strncmp(line, "MXB ", 4)) {
        if (rx) rx->id = 0;
        const char *p = line+4;
        if (number(&p, ' ') != session) return 0;
        uint32_t id = number(&p, ' ');
        if (!id) return 0;
        uint32_t len = number(&p, 0);
        if (!len || len > sizeof(rx->packed)) return 0;
        if (!rx) {
#ifdef ESP_PLATFORM
            rx = heap_caps_calloc(1, sizeof(*rx), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
            rx = calloc(1, sizeof(*rx));
#endif
        }
        if (rx) {
            rx->id = id;
            rx->session = session;
            rx->started = now;
            rx->used = 0;
            rx->len = len;
        }
        return 0;
    }
    if (!rx || !rx->id) return 0;
    uint32_t id = rx->id;
    rx->id = 0;
    if (rx->session != session || now - rx->started > 4000) return 0;
    if (!strncmp(line, "MXD ", 4)) {
        if (append(line+4)) rx->id = id;
    } else if (!strncmp(line, "MXE ", 4)) {
        const char *p = line+4;
        if (number(&p, 0) == id && rx->used == rx->len && expand()) return id;
    }
    return 0;
}
