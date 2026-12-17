#pragma once

#include "nexa/hal.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_WAV_HEADER_SIZE 44
#define NEXA_REC_DIR "/recordings"

typedef struct {
    uint16_t sample_rate_hz;
    uint16_t channels;
    uint16_t bits_per_sample;
    uint32_t data_bytes;
} nexa_wav_info_t;

void nexa_wav_encode_header(uint8_t out_header[NEXA_WAV_HEADER_SIZE],
                            uint32_t sample_rate_hz,
                            uint16_t channels,
                            uint16_t bits_per_sample,
                            uint32_t data_bytes);

bool nexa_wav_parse_header(const uint8_t header[NEXA_WAV_HEADER_SIZE],
                           nexa_wav_info_t *out_info);

nexa_err_t nexa_rec_next_filename(const nexa_hal_t *hal, char *out_path, size_t out_len);
nexa_err_t nexa_rec_start(const nexa_hal_t *hal, char *out_path, size_t out_len,
                          char *err_msg, size_t err_len);
nexa_err_t nexa_rec_stop(const nexa_hal_t *hal, uint32_t *out_bytes);
nexa_err_t nexa_rec_play(const nexa_hal_t *hal, const char *wav_path,
                         char *err_msg, size_t err_len);

#ifdef __cplusplus
}
#endif
