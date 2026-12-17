#include "nexa/recorder_ctrl.h"
#include <stdio.h>
#include <string.h>

static void put_le16(uint8_t *dst, uint16_t v) {
    dst[0] = (uint8_t)(v & 0xFFU);
    dst[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void put_le32(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFU);
    dst[1] = (uint8_t)((v >> 8) & 0xFFU);
    dst[2] = (uint8_t)((v >> 16) & 0xFFU);
    dst[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint16_t get_le16(const uint8_t *src) {
    return (uint16_t)src[0] | ((uint16_t)src[1] << 8);
}

static uint32_t get_le32(const uint8_t *src) {
    return (uint32_t)src[0] |
           ((uint32_t)src[1] << 8) |
           ((uint32_t)src[2] << 16) |
           ((uint32_t)src[3] << 24);
}

void nexa_wav_encode_header(uint8_t out_header[NEXA_WAV_HEADER_SIZE],
                            uint32_t sample_rate_hz,
                            uint16_t channels,
                            uint16_t bits_per_sample,
                            uint32_t data_bytes) {
    if (!out_header) {
        return;
    }
    uint16_t block_align = (uint16_t)(channels * (bits_per_sample / 8U));
    uint32_t byte_rate = sample_rate_hz * block_align;
    uint32_t riff_size = 36U + data_bytes;

    memcpy(out_header + 0, "RIFF", 4);
    put_le32(out_header + 4, riff_size);
    memcpy(out_header + 8, "WAVE", 4);
    memcpy(out_header + 12, "fmt ", 4);
    put_le32(out_header + 16, 16U); /* PCM fmt chunk size */
    put_le16(out_header + 20, 1U);  /* PCM format */
    put_le16(out_header + 22, channels);
    put_le32(out_header + 24, sample_rate_hz);
    put_le32(out_header + 28, byte_rate);
    put_le16(out_header + 32, block_align);
    put_le16(out_header + 34, bits_per_sample);
    memcpy(out_header + 36, "data", 4);
    put_le32(out_header + 40, data_bytes);
}

bool nexa_wav_parse_header(const uint8_t header[NEXA_WAV_HEADER_SIZE],
                           nexa_wav_info_t *out_info) {
    if (!header) {
        return false;
    }
    if (memcmp(header + 0, "RIFF", 4) != 0 ||
        memcmp(header + 8, "WAVE", 4) != 0 ||
        memcmp(header + 12, "fmt ", 4) != 0 ||
        memcmp(header + 36, "data", 4) != 0) {
        return false;
    }
    if (get_le32(header + 16) != 16U || get_le16(header + 20) != 1U) {
        return false;
    }
    if (out_info) {
        out_info->channels = get_le16(header + 22);
        out_info->sample_rate_hz = (uint16_t)get_le32(header + 24);
        out_info->bits_per_sample = get_le16(header + 34);
        out_info->data_bytes = get_le32(header + 40);
    }
    return true;
}

nexa_err_t nexa_rec_next_filename(const nexa_hal_t *hal, char *out_path, size_t out_len) {
    if (!hal || !out_path || out_len < 32) {
        return NEXA_ERR_INVALID_ARG;
    }
    if (!hal->sd_is_mounted || !hal->sd_is_mounted(hal->ctx)) {
        return NEXA_ERR_NO_SD;
    }
    if (hal->sd_mkdir) {
        (void)hal->sd_mkdir(hal->ctx, NEXA_REC_DIR);
    }
    for (int i = 1; i <= 9999; i++) {
        char candidate[NEXA_MAX_PATH];
        snprintf(candidate, sizeof(candidate), "%s/REC_%04d.WAV", NEXA_REC_DIR, i);
        if (!hal->sd_file_exists || !hal->sd_file_exists(hal->ctx, candidate)) {
            snprintf(out_path, out_len, "%s", candidate);
            return NEXA_OK;
        }
    }
    return NEXA_ERR_FULL;
}

nexa_err_t nexa_rec_start(const nexa_hal_t *hal, char *out_path, size_t out_len,
                          char *err_msg, size_t err_len) {
    if (!hal) {
        return NEXA_ERR_INVALID_ARG;
    }
    if (!hal->audio_is_available || !hal->audio_is_available(hal->ctx, err_msg, err_len)) {
        if (err_msg && err_len > 0 && err_msg[0] == '\0') {
            snprintf(err_msg, err_len, "Audio codec unavailable");
        }
        return NEXA_ERR_UNAVAILABLE;
    }
    if (!hal->sd_is_mounted || !hal->sd_is_mounted(hal->ctx)) {
        if (err_msg) snprintf(err_msg, err_len, "Insert microSD card to record");
        return NEXA_ERR_NO_SD;
    }
    nexa_sd_info_t sd_info = {0};
    if (hal->sd_stat_info && hal->sd_stat_info(hal->ctx, &sd_info) == NEXA_OK) {
        if (sd_info.total_mb > 0 && sd_info.free_mb == 0) {
            if (err_msg) snprintf(err_msg, err_len, "MicroSD card full");
            return NEXA_ERR_FULL;
        }
    }
    char path[NEXA_MAX_PATH];
    nexa_err_t err = nexa_rec_next_filename(hal, path, sizeof(path));
    if (err != NEXA_OK) {
        if (err_msg) snprintf(err_msg, err_len, "Cannot allocate WAV filename");
        return err;
    }
    if (!hal->audio_start_record) {
        if (err_msg) snprintf(err_msg, err_len, "Recording driver unavailable");
        return NEXA_ERR_UNAVAILABLE;
    }
    err = hal->audio_start_record(hal->ctx, path);
    if (err != NEXA_OK) {
        if (err_msg) {
            snprintf(err_msg, err_len,
                     err == NEXA_ERR_FULL ? "Storage full during recording" :
                     err == NEXA_ERR_NO_SD ? "MicroSD card removed" :
                     "Audio write failed");
        }
        return err;
    }
    if (out_path && out_len > 0) {
        snprintf(out_path, out_len, "%s", path);
    }
    return NEXA_OK;
}

nexa_err_t nexa_rec_stop(const nexa_hal_t *hal, uint32_t *out_bytes) {
    if (!hal || !hal->audio_stop_record) {
        return NEXA_ERR_UNAVAILABLE;
    }
    return hal->audio_stop_record(hal->ctx, out_bytes);
}

nexa_err_t nexa_rec_play(const nexa_hal_t *hal, const char *wav_path,
                         char *err_msg, size_t err_len) {
    if (!hal || !wav_path) {
        return NEXA_ERR_INVALID_ARG;
    }
    if (!hal->audio_is_available || !hal->audio_is_available(hal->ctx, err_msg, err_len)) {
        return NEXA_ERR_UNAVAILABLE;
    }
    if (!hal->sd_is_mounted || !hal->sd_is_mounted(hal->ctx)) {
        if (err_msg) snprintf(err_msg, err_len, "MicroSD card not mounted");
        return NEXA_ERR_NO_SD;
    }
    if (!hal->audio_start_play) {
        return NEXA_ERR_UNAVAILABLE;
    }
    nexa_err_t err = hal->audio_start_play(hal->ctx, wav_path);
    if (err != NEXA_OK && err_msg) {
        snprintf(err_msg, err_len, "Failed to play WAV file");
    }
    return err;
}
