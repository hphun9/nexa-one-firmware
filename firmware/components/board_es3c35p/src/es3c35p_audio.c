#include "es3c35p_board.h"
#include <stdatomic.h>
#include "es3c35p_pins.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nexa/recorder_ctrl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "es3c35p_audio";

#define AUDIO_SAMPLE_RATE 16000U
#define AUDIO_CHUNK_FRAMES 256U
#define AUDIO_VOICE_MAX_BYTES (AUDIO_SAMPLE_RATE * 2U * 10U) /* 320 KB (10s @ 16kHz 16-bit mono) */

typedef enum {
    CMD_START_REC = 1,
    CMD_STOP_REC,
    CMD_START_PLAY,
    CMD_STOP_PLAY,
    CMD_PLAY_BEEP,
    CMD_START_VOICE,
    CMD_STOP_VOICE,
    CMD_PREVIEW
} audio_cmd_type_t;

typedef struct {
    audio_cmd_type_t type;
    char path[NEXA_MAX_PATH];
    uint16_t freq_hz;
    uint16_t duration_ms;
} audio_cmd_t;

static i2s_chan_handle_t s_tx_chan = NULL;
static i2s_chan_handle_t s_rx_chan = NULL;
static esp_codec_dev_handle_t s_codec_dev = NULL;
static bool s_audio_ready = false;
static char s_unavail_reason[96] = "Audio codec not initialized";

static QueueHandle_t s_cmd_queue = NULL;
static portMUX_TYPE s_state_mux = portMUX_INITIALIZER_UNLOCKED;

static volatile bool s_recording = false;
static volatile bool s_playing = false;
static uint64_t s_rec_start_ms = 0;
static uint32_t s_rec_data_bytes = 0;
static uint8_t s_rec_level_pct = 0;
static nexa_err_t s_rec_err = NEXA_OK;
static char s_rec_path[NEXA_MAX_PATH] = {0};

static uint8_t s_vol_pct = 75;
static bool s_muted = false;
static bool s_volume_dirty = true;
static bool s_preview_pending;

static uint8_t *s_voice_buf = NULL;
static atomic_bool s_voice_rec;
static atomic_bool s_capture_requested;
static uint64_t s_voice_start_ms = 0;
static uint32_t s_voice_bytes = 0;
static uint8_t s_voice_level_pct = 0;

static void build_sd_path(const char *rel, char *out, size_t len) {
    if (rel[0] == '/') {
        snprintf(out, len, "%s%s", ES3C35P_SD_MOUNT_POINT, rel);
    } else {
        snprintf(out, len, "%s/%s", ES3C35P_SD_MOUNT_POINT, rel);
    }
}

/* Only audio_worker_task owns the codec, including open/close and gain. */
static void apply_codec_volume(void) {
    if (!s_audio_ready || !s_codec_dev) return;
    portENTER_CRITICAL(&s_state_mux);
    bool muted = s_muted;
    int volume = s_vol_pct;
    s_volume_dirty = false;
    portEXIT_CRITICAL(&s_state_mux);
    if (muted) esp_codec_dev_set_out_mute(s_codec_dev, true);
    int rc = esp_codec_dev_set_out_vol(s_codec_dev, volume);
    if (!muted) esp_codec_dev_set_out_mute(s_codec_dev, rc != ESP_CODEC_DEV_OK);
}

static bool speaker_muted(void) {
    portENTER_CRITICAL(&s_state_mux);
    bool muted = s_muted;
    portEXIT_CRITICAL(&s_state_mux);
    return muted;
}

static void refresh_playback_volume(void) {
    portENTER_CRITICAL(&s_state_mux);
    bool dirty = s_volume_dirty;
    portEXIT_CRITICAL(&s_state_mux);
    if (dirty) apply_codec_volume();
}

/* User preview at 16 kHz: two 320 ms sine tones with 40 ms edge ramps.
 * Keep alerts and media on their original path and do not boost codec gain. */
static int16_t preview_sample(uint32_t pos) {
    static const int16_t low[20] = {
        0,1978,3762,5178,6087,6400,6087,5178,3762,1978,
        0,-1978,-3762,-5178,-6087,-6400,-6087,-5178,-3762,-1978
    };
    static const int16_t high[16] = {
        0,4898,9051,11826,12800,11826,9051,4898,
        0,-4898,-9051,-11826,-12800,-11826,-9051,-4898
    };
    const bool second = pos >= 6400U;
    const uint32_t offset = second ? pos - 6400U : pos;
    if (offset >= 5120U) return 0; /* gap and trailing silence */
    const int32_t v = second ? high[offset % 16U] : low[offset % 20U];
    const uint32_t edge = offset < 2560U ? offset : 5119U - offset;
    return (int16_t)(edge < 640U ? v * (int32_t)edge / 640 : v);
}

static void preview_done(void) {
    portENTER_CRITICAL(&s_state_mux);
    s_preview_pending = false;
    portEXIT_CRITICAL(&s_state_mux);
}

static void play_preview(int16_t *pcm) {
    if (s_recording || s_voice_rec || s_playing || !s_codec_dev || speaker_muted() ||
        uxQueueMessagesWaiting(s_cmd_queue)) return;
    esp_codec_dev_sample_info_t fs = {
        .sample_rate = AUDIO_SAMPLE_RATE, .channel = 1, .bits_per_sample = 16,
    };
    if (esp_codec_dev_open(s_codec_dev, &fs) != ESP_CODEC_DEV_OK) return;
    apply_codec_volume();
    /* Pad 120 ms after the last note for the TX DMA ring before codec close. */
    const uint32_t frames = 13440U;
    for (uint32_t pos = 0; pos < frames; pos += AUDIO_CHUNK_FRAMES) {
        if (speaker_muted() || uxQueueMessagesWaiting(s_cmd_queue)) break;
        refresh_playback_volume();
        uint32_t n = frames - pos;
        if (n > AUDIO_CHUNK_FRAMES) n = AUDIO_CHUNK_FRAMES;
        for (uint32_t i = 0; i < n; ++i) pcm[i] = preview_sample(pos + i);
        if (esp_codec_dev_write(s_codec_dev, pcm, (int)(n * sizeof(*pcm))) != ESP_CODEC_DEV_OK) break;
    }
    esp_codec_dev_close(s_codec_dev);
}

/* A dequeue must never appear idle between removal and dispatch. The
 * single consumer publishes busy while its item is still visible. */
static atomic_bool s_quiet = true;
bool es3c35p_audio_quiet(void) {
    return (!s_cmd_queue || !uxQueueMessagesWaiting(s_cmd_queue)) && atomic_load(&s_quiet);
}

static void audio_worker_task(void *arg) {
    (void)arg;
    int16_t pcm_buf[AUDIO_CHUNK_FRAMES];
    FILE *rec_file = NULL;
    FILE *play_file = NULL;

    for (;;) {
        audio_cmd_t cmd;
        bool idle = !s_recording && !s_playing && !s_voice_rec && !rec_file && !play_file;
        atomic_store(&s_quiet, idle);
        TickType_t wait_ticks = idle ? portMAX_DELAY : 0;
        if (xQueuePeek(s_cmd_queue, &cmd, wait_ticks) == pdTRUE) {
            atomic_store(&s_quiet, false);
            if (xQueueReceive(s_cmd_queue, &cmd, 0) != pdTRUE) continue;
            if (cmd.type == CMD_START_REC) {
                if (s_voice_rec) {
                    esp_codec_dev_close(s_codec_dev);
                    portENTER_CRITICAL(&s_state_mux);
                    s_voice_rec = false;
                    s_voice_level_pct = 0;
                    portEXIT_CRITICAL(&s_state_mux);
                }
                if (play_file) {
                    fclose(play_file);
                    play_file = NULL;
                    s_playing = false;
                }
                char full_path[NEXA_MAX_PATH + 16];
                build_sd_path(cmd.path, full_path, sizeof(full_path));
                rec_file = fopen(full_path, "wb");
                if (!rec_file) {
                    portENTER_CRITICAL(&s_state_mux);
                    s_recording = false;
                    s_rec_err = NEXA_ERR_IO;
                    portEXIT_CRITICAL(&s_state_mux);
                } else {
                    uint8_t hdr[NEXA_WAV_HEADER_SIZE];
                    nexa_wav_encode_header(hdr, AUDIO_SAMPLE_RATE, 1, 16, 0);
                    fwrite(hdr, 1, NEXA_WAV_HEADER_SIZE, rec_file);
                    esp_codec_dev_sample_info_t fs = {
                        .sample_rate = AUDIO_SAMPLE_RATE,
                        .channel = 1,
                        .bits_per_sample = 16,
                    };
                    esp_codec_dev_open(s_codec_dev, &fs);
                    esp_codec_dev_set_in_gain(s_codec_dev, 24.0f);
                    portENTER_CRITICAL(&s_state_mux);
                    s_recording = true;
                    s_rec_start_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
                    s_rec_data_bytes = 0;
                    s_rec_err = NEXA_OK;
                    snprintf(s_rec_path, sizeof(s_rec_path), "%s", cmd.path);
                    portEXIT_CRITICAL(&s_state_mux);
                }
            } else if (cmd.type == CMD_STOP_REC) {
                if (rec_file) {
                    uint8_t hdr[NEXA_WAV_HEADER_SIZE];
                    nexa_wav_encode_header(hdr, AUDIO_SAMPLE_RATE, 1, 16, s_rec_data_bytes);
                    fseek(rec_file, 0, SEEK_SET);
                    fwrite(hdr, 1, NEXA_WAV_HEADER_SIZE, rec_file);
                    fflush(rec_file);
                    fclose(rec_file);
                    rec_file = NULL;
                    esp_codec_dev_close(s_codec_dev);
                }
                portENTER_CRITICAL(&s_state_mux);
                s_recording = false;
                s_rec_level_pct = 0;
                portEXIT_CRITICAL(&s_state_mux);
            } else if (cmd.type == CMD_START_PLAY) {
                if (rec_file) {
                    fclose(rec_file);
                    rec_file = NULL;
                    s_recording = false;
                }
                char full_path[NEXA_MAX_PATH + 16];
                build_sd_path(cmd.path, full_path, sizeof(full_path));
                play_file = fopen(full_path, "rb");
                if (play_file) {
                    uint8_t hdr[NEXA_WAV_HEADER_SIZE];
                    nexa_wav_info_t info;
                    if (fread(hdr, 1, NEXA_WAV_HEADER_SIZE, play_file) == NEXA_WAV_HEADER_SIZE &&
                        nexa_wav_parse_header(hdr, &info)) {
                        esp_codec_dev_sample_info_t fs = {
                            .sample_rate = info.sample_rate_hz,
                            .channel = info.channels,
                            .bits_per_sample = info.bits_per_sample,
                        };
                        esp_codec_dev_open(s_codec_dev, &fs);
                        apply_codec_volume();
                        s_playing = true;
                    } else {
                        fclose(play_file);
                        play_file = NULL;
                        s_playing = false;
                    }
                }
            } else if (cmd.type == CMD_STOP_PLAY) {
                if (play_file) {
                    fclose(play_file);
                    play_file = NULL;
                    esp_codec_dev_close(s_codec_dev);
                }
                s_playing = false;
            } else if (cmd.type == CMD_PLAY_BEEP) {
                if (!s_recording && !s_playing && !s_voice_rec && s_codec_dev && !speaker_muted()) {
                    esp_codec_dev_sample_info_t fs = {
                        .sample_rate = AUDIO_SAMPLE_RATE,
                        .channel = 1,
                        .bits_per_sample = 16,
                    };
                    if (esp_codec_dev_open(s_codec_dev, &fs) == ESP_CODEC_DEV_OK) {
                        apply_codec_volume();
                        uint32_t total_samples = (AUDIO_SAMPLE_RATE * (uint32_t)cmd.duration_ms) / 1000U;
                        uint32_t half_period = (cmd.freq_hz > 0) ? (AUDIO_SAMPLE_RATE / ((uint32_t)cmd.freq_hz * 2U)) : 9U;
                        if (half_period == 0) half_period = 1;
                        uint32_t pos = 0;
                        while (pos < total_samples && !speaker_muted()) {
                            refresh_playback_volume();
                            size_t chunk = total_samples - pos;
                            if (chunk > AUDIO_CHUNK_FRAMES) chunk = AUDIO_CHUNK_FRAMES;
                            for (size_t i = 0; i < chunk; i++) {
                                uint32_t idx = pos + (uint32_t)i;
                                pcm_buf[i] = ((idx / half_period) & 1U) ? 4500 : -4500;
                            }
                            esp_codec_dev_write(s_codec_dev, pcm_buf, (int)(chunk * sizeof(int16_t)));
                            pos += (uint32_t)chunk;
                        }
                        esp_codec_dev_close(s_codec_dev);
                    }
                }
            } else if (cmd.type == CMD_PREVIEW) {
                play_preview(pcm_buf);
                preview_done();
            } else if (cmd.type == CMD_START_VOICE) {
                if (!atomic_load(&s_capture_requested) || play_file || rec_file || s_voice_rec) continue;
                if (!s_voice_buf) {
                    s_voice_buf = (uint8_t *)heap_caps_malloc(
                        AUDIO_VOICE_MAX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                    if (!s_voice_buf) {
                        s_voice_buf = (uint8_t *)malloc(AUDIO_VOICE_MAX_BYTES);
                    }
                }
                if (s_voice_buf && s_codec_dev) {
                    esp_codec_dev_sample_info_t fs = {
                        .sample_rate = AUDIO_SAMPLE_RATE,
                        .channel = 1,
                        .bits_per_sample = 16,
                    };
                    if (esp_codec_dev_open(s_codec_dev, &fs) == ESP_CODEC_DEV_OK) {
                        esp_codec_dev_set_in_gain(s_codec_dev, 30.0f);
                        if (!atomic_load(&s_capture_requested)) {
                            esp_codec_dev_close(s_codec_dev);
                            continue;
                        }
                        portENTER_CRITICAL(&s_state_mux);
                        s_voice_rec = true;
                        s_voice_start_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
                        s_voice_bytes = 0;
                        s_voice_level_pct = 0;
                        portEXIT_CRITICAL(&s_state_mux);
                    }
                }
            } else if (cmd.type == CMD_STOP_VOICE) {
                if (s_voice_rec) {
                    esp_codec_dev_close(s_codec_dev);
                }
                portENTER_CRITICAL(&s_state_mux);
                s_voice_rec = false;
                s_voice_level_pct = 0;
                portEXIT_CRITICAL(&s_state_mux);
            }
        }

        if (s_voice_rec && !atomic_load(&s_capture_requested)) {
            esp_codec_dev_close(s_codec_dev);
            s_voice_rec = false;
        }
        if (s_voice_rec && s_voice_buf) {
            if (esp_codec_dev_read(s_codec_dev, pcm_buf, sizeof(pcm_buf)) == ESP_CODEC_DEV_OK) {
                uint32_t room = (s_voice_bytes < AUDIO_VOICE_MAX_BYTES)
                                    ? (AUDIO_VOICE_MAX_BYTES - s_voice_bytes)
                                    : 0U;
                uint32_t take = (uint32_t)sizeof(pcm_buf);
                if (take > room) take = room;
                if (take > 0U) {
                    memcpy(s_voice_buf + s_voice_bytes, pcm_buf, take);
                }
                int peak = 0;
                for (size_t i = 0; i < AUDIO_CHUNK_FRAMES; i++) {
                    int v = abs((int)pcm_buf[i]);
                    if (v > peak) peak = v;
                }
                uint8_t lvl = (uint8_t)((peak * 100) / 16384);
                if (lvl > 100) lvl = 100;
                bool full_now = false;
                portENTER_CRITICAL(&s_state_mux);
                s_voice_bytes += take;
                s_voice_level_pct = lvl;
                if (s_voice_bytes >= AUDIO_VOICE_MAX_BYTES) {
                    full_now = true;
                }
                portEXIT_CRITICAL(&s_state_mux);
                if (full_now) {
                    esp_codec_dev_close(s_codec_dev);
                    portENTER_CRITICAL(&s_state_mux);
                    s_voice_rec = false;
                    s_voice_level_pct = 0;
                    portEXIT_CRITICAL(&s_state_mux);
                }
            } else {
                esp_codec_dev_close(s_codec_dev);
                s_voice_rec = false;
            }
        } else if (s_recording && rec_file) {
            if (esp_codec_dev_read(s_codec_dev, pcm_buf, sizeof(pcm_buf)) == ESP_CODEC_DEV_OK) {
                size_t wrote = fwrite(pcm_buf, 1, sizeof(pcm_buf), rec_file);
                if (wrote != sizeof(pcm_buf)) {
                    uint8_t hdr[NEXA_WAV_HEADER_SIZE];
                    nexa_wav_encode_header(hdr, AUDIO_SAMPLE_RATE, 1, 16, s_rec_data_bytes);
                    fseek(rec_file, 0, SEEK_SET);
                    fwrite(hdr, 1, NEXA_WAV_HEADER_SIZE, rec_file);
                    fclose(rec_file);
                    rec_file = NULL;
                    esp_codec_dev_close(s_codec_dev);
                    portENTER_CRITICAL(&s_state_mux);
                    s_recording = false;
                    s_rec_err = NEXA_ERR_FULL;
                    portEXIT_CRITICAL(&s_state_mux);
                } else {
                    int peak = 0;
                    for (size_t i = 0; i < AUDIO_CHUNK_FRAMES; i++) {
                        int v = abs((int)pcm_buf[i]);
                        if (v > peak) peak = v;
                    }
                    uint8_t lvl = (uint8_t)((peak * 100) / 16384);
                    if (lvl > 100) lvl = 100;
                    portENTER_CRITICAL(&s_state_mux);
                    s_rec_data_bytes += (uint32_t)wrote;
                    s_rec_level_pct = lvl;
                    portEXIT_CRITICAL(&s_state_mux);
                }
            }
        } else if (s_playing && play_file) {
            refresh_playback_volume();
            size_t n = fread(pcm_buf, 1, sizeof(pcm_buf), play_file);
            if (n > 0) {
                esp_codec_dev_write(s_codec_dev, pcm_buf, (int)n);
            } else {
                fclose(play_file);
                play_file = NULL;
                esp_codec_dev_close(s_codec_dev);
                s_playing = false;
            }
        }
    }
}

esp_err_t es3c35p_audio_init(i2c_master_bus_handle_t bus) {
    if (!bus) return ESP_ERR_INVALID_ARG;

    /* Probe ES8311 at 0x18 on shared I2C bus before allocating I2S */
    if (i2c_master_probe(bus, ES3C35P_AUDIO_I2C_ADDR, 50) != ESP_OK) {
        snprintf(s_unavail_reason, sizeof(s_unavail_reason),
                 "ES8311 codec not detected at I2C 0x18");
        ESP_LOGW(TAG, "%s", s_unavail_reason);
        s_audio_ready = false;
        return ESP_ERR_NOT_FOUND;
    }

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(ES3C35P_AUDIO_I2S_PORT, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true;
    esp_err_t err = i2s_new_channel(&chan_cfg, &s_tx_chan, &s_rx_chan);
    if (err != ESP_OK) {
        snprintf(s_unavail_reason, sizeof(s_unavail_reason), "I2S init failed (%s)", esp_err_to_name(err));
        return err;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = ES3C35P_AUDIO_PIN_MCLK,
            .bclk = ES3C35P_AUDIO_PIN_BCLK,
            .ws   = ES3C35P_AUDIO_PIN_WS,
            .dout = ES3C35P_AUDIO_PIN_DOUT,
            .din  = ES3C35P_AUDIO_PIN_DIN,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
        },
    };
    std_cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;

    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_tx_chan, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_rx_chan, &std_cfg));
    /* Leave both channels READY, not RUNNING. esp_codec_dev_open starts them. */

    audio_codec_i2s_cfg_t i2s_cfg = {
        .port = ES3C35P_AUDIO_I2S_PORT,
        .rx_handle = s_rx_chan,
        .tx_handle = s_tx_chan,
    };
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&i2s_cfg);

    audio_codec_i2c_cfg_t i2c_cfg = {
        .port = ES3C35P_I2C_PORT,
        .addr = ES8311_CODEC_DEFAULT_ADDR, /* 0x30 (8-bit for 7-bit 0x18) */
        .bus_handle = bus,
        .clock_speed_hz = ES3C35P_I2C_FREQ_HZ,
    };
    const audio_codec_ctrl_if_t *ctrl_if = audio_codec_new_i2c_ctrl(&i2c_cfg);
    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();

    es8311_codec_cfg_t es8311_cfg = {
        .ctrl_if = ctrl_if,
        .gpio_if = gpio_if,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_BOTH,
        .pa_pin = ES3C35P_AUDIO_PIN_PA_EN,
        .pa_reverted = true, /* SC8002B SHUTDOWN is active LOW enable */
        .use_mclk = true,
        .digital_mic = false,
        .mclk_div = 256,
    };
    const audio_codec_if_t *codec_if = es8311_codec_new(&es8311_cfg);

    esp_codec_dev_cfg_t dev_cfg = {
        .dev_type = ESP_CODEC_DEV_TYPE_IN_OUT,
        .codec_if = codec_if,
        .data_if = data_if,
    };
    s_codec_dev = esp_codec_dev_new(&dev_cfg);
    if (!s_codec_dev) {
        snprintf(s_unavail_reason, sizeof(s_unavail_reason), "esp_codec_dev_new failed");
        return ESP_FAIL;
    }

    s_cmd_queue = xQueueCreate(4, sizeof(audio_cmd_t));
    if (!s_cmd_queue || xTaskCreatePinnedToCore(audio_worker_task, "audio_worker", 4096,
                                               NULL, 4, NULL, 1) != pdPASS) return ESP_ERR_NO_MEM;

    s_audio_ready = true;
    s_unavail_reason[0] = '\0';
    ESP_LOGI(TAG, "ES8311 + SC8002B audio ready (PA_EN=GPIO%d active LOW)",
             ES3C35P_AUDIO_PIN_PA_EN);
    return ESP_OK;
}

bool es3c35p_audio_is_available(char *reason_buf, size_t len) {
    if (!s_audio_ready && reason_buf && len > 0) {
        snprintf(reason_buf, len, "%s", s_unavail_reason);
    }
    return s_audio_ready;
}

nexa_err_t es3c35p_audio_start_record(const char *rel_wav_path) {
    if (!s_audio_ready || !s_cmd_queue) return NEXA_ERR_UNAVAILABLE;
    if (!es3c35p_sd_is_mounted()) return NEXA_ERR_NO_SD;
    audio_cmd_t cmd = { .type = CMD_START_REC };
    snprintf(cmd.path, sizeof(cmd.path), "%s", rel_wav_path);
    return (xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE) ? NEXA_OK : NEXA_ERR_BUSY;
}

nexa_err_t es3c35p_audio_stop_record(uint32_t *out_bytes) {
    if (!s_audio_ready || !s_cmd_queue) return NEXA_ERR_UNAVAILABLE;
    audio_cmd_t cmd = { .type = CMD_STOP_REC };
    if (xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(50)) != pdTRUE) return NEXA_ERR_BUSY;
    for (int i = 0; i < 40 && s_recording; i++) {
        vTaskDelay(pdMS_TO_TICKS(15));
    }
    if (out_bytes) *out_bytes = NEXA_WAV_HEADER_SIZE + s_rec_data_bytes;
    return NEXA_OK;
}

void es3c35p_audio_get_record_status(nexa_rec_status_t *out_status) {
    if (!out_status) return;
    memset(out_status, 0, sizeof(*out_status));
    portENTER_CRITICAL(&s_state_mux);
    out_status->active = s_recording;
    out_status->bytes_written = s_rec_data_bytes;
    out_status->level_pct = s_rec_level_pct;
    out_status->last_error = s_rec_err;
    snprintf(out_status->current_path, sizeof(out_status->current_path), "%s", s_rec_path);
    if (s_recording) {
        uint64_t now = (uint64_t)(esp_timer_get_time() / 1000LL);
        out_status->elapsed_ms = (uint32_t)(now - s_rec_start_ms);
    }
    portEXIT_CRITICAL(&s_state_mux);
}

nexa_err_t es3c35p_audio_start_play(const char *rel_wav_path) {
    if (!s_audio_ready || !s_cmd_queue) return NEXA_ERR_UNAVAILABLE;
    if (!es3c35p_sd_is_mounted()) return NEXA_ERR_NO_SD;
    audio_cmd_t cmd = { .type = CMD_START_PLAY };
    snprintf(cmd.path, sizeof(cmd.path), "%s", rel_wav_path);
    return (xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE) ? NEXA_OK : NEXA_ERR_BUSY;
}

void es3c35p_audio_stop_play(void) {
    if (!s_audio_ready || !s_cmd_queue) return;
    audio_cmd_t cmd = { .type = CMD_STOP_PLAY };
    (void)xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(50));
}

bool es3c35p_audio_is_playing(void) {
    return s_playing;
}

void es3c35p_audio_set_volume(uint8_t vol_pct, bool muted) {
    portENTER_CRITICAL(&s_state_mux);
    s_vol_pct = vol_pct > 100 ? 100 : vol_pct;
    s_muted = muted || !s_vol_pct;
    s_volume_dirty = true;
    portEXIT_CRITICAL(&s_state_mux);
}

bool es3c35p_audio_preview(void) {
    if (!s_audio_ready || !s_cmd_queue || s_recording || s_playing || s_voice_rec ||
        uxQueueMessagesWaiting(s_cmd_queue)) return false;
    portENTER_CRITICAL(&s_state_mux);
    bool accept = !s_muted && !s_preview_pending;
    if (accept) s_preview_pending = true;
    portEXIT_CRITICAL(&s_state_mux);
    if (!accept) return false;
    audio_cmd_t cmd = { .type = CMD_PREVIEW };
    if (xQueueSend(s_cmd_queue, &cmd, 0) == pdTRUE) return true;
    preview_done();
    return false;
}

void es3c35p_audio_play_beep(uint16_t freq_hz, uint16_t duration_ms) {
    if (!s_audio_ready || !s_cmd_queue || speaker_muted()) return;
    audio_cmd_t cmd = {
        .type = CMD_PLAY_BEEP,
        .freq_hz = freq_hz ? freq_hz : 880,
        .duration_ms = duration_ms ? duration_ms : 150,
    };
    (void)xQueueSend(s_cmd_queue, &cmd, 0);
}

nexa_err_t es3c35p_audio_voice_start(void) {
    if (!s_audio_ready || !s_cmd_queue) return NEXA_ERR_UNAVAILABLE;
    if (!es3c35p_audio_quiet() || atomic_exchange(&s_capture_requested,true)) return NEXA_ERR_BUSY;
    audio_cmd_t cmd = { .type = CMD_START_VOICE };
    if (xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE) {
        for (int i = 0; i < 50; i++) {
            if (s_voice_rec) return NEXA_OK;
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    atomic_store(&s_capture_requested,false);
    return NEXA_ERR_IO;
}

nexa_err_t es3c35p_audio_voice_stop(uint32_t *out_bytes) {
    if (!s_audio_ready || !s_cmd_queue) return NEXA_ERR_UNAVAILABLE;
    atomic_store(&s_capture_requested,false);
    for (int i=0;i<40 && s_voice_rec;i++) vTaskDelay(pdMS_TO_TICKS(15));
    if (s_voice_rec) return NEXA_ERR_BUSY;
    if (out_bytes) *out_bytes = s_voice_bytes;
    return NEXA_OK;
}

void es3c35p_audio_voice_status(bool *out_active, uint32_t *out_elapsed_ms,
                              uint8_t *out_level_pct, uint32_t *out_bytes) {
    portENTER_CRITICAL(&s_state_mux);
    bool act = s_voice_rec;
    uint32_t b = s_voice_bytes;
    uint8_t lvl = s_voice_level_pct;
    uint32_t el = act ? (uint32_t)((uint64_t)(esp_timer_get_time() / 1000LL) - s_voice_start_ms) : 0U;
    portEXIT_CRITICAL(&s_state_mux);
    if (out_active) *out_active = act;
    if (out_elapsed_ms) *out_elapsed_ms = el;
    if (out_level_pct) *out_level_pct = lvl;
    if (out_bytes) *out_bytes = b;
}

void es3c35p_audio_voice_get_buffer(const uint8_t **out_ptr, uint32_t *out_bytes) {
    portENTER_CRITICAL(&s_state_mux);
    const uint8_t *p = s_voice_buf;
    uint32_t b = s_voice_bytes;
    portEXIT_CRITICAL(&s_state_mux);
    if (out_ptr) *out_ptr = p;
    if (out_bytes) *out_bytes = b;
}
void es3c35p_audio_voice_clear(void) {
    if (s_voice_rec || atomic_load(&s_capture_requested)) return;
    if (s_voice_buf) memset(s_voice_buf,0,AUDIO_VOICE_MAX_BYTES);
    portENTER_CRITICAL(&s_state_mux);
    s_voice_bytes=0;
    s_voice_level_pct=0;
    portEXIT_CRITICAL(&s_state_mux);
}