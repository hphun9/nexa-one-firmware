#pragma once
#include <stdint.h>
#define MIRROR_BYTES (480u * 320u * 2u)
/* Single USB task owns the assembly and output buffers. */
uint32_t mirror_line(const char *line, uint32_t session, uint64_t now);
const void *mirror_pixels(void);
void mirror_release(void);
