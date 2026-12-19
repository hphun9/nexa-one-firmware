#include "es3c35p_board.h"
#include "nexa/power_mgr.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "es3c35p_io";

static bool s_uart_open = false;
static char s_uart_log[512] = {0};
static size_t s_uart_len = 0;

static bool s_gps_open = false;
static nexa_gps_status_t s_gps_state = {0};
static SemaphoreHandle_t s_gps_mux = NULL;

static adc_oneshot_unit_handle_t s_adc_hdl = NULL;
static adc_cali_handle_t s_adc_cali = NULL;
static bool s_adc_cali_checked = false;

static void ensure_gps_mux(void) {
    if (!s_gps_mux) {
        s_gps_mux = xSemaphoreCreateMutex();
        nexa_gps_init(&s_gps_state, 38400U);
    }
}

static void append_uart_text(const char *buf, size_t n) {
    if (!buf || n == 0) return;
    if (n > 256) {
        buf += (n - 256);
        n = 256;
    }
    if (s_uart_len + n >= sizeof(s_uart_log)) {
        size_t keep = sizeof(s_uart_log) / 2U;
        if (s_uart_len > keep) {
            memmove(s_uart_log, s_uart_log + (s_uart_len - keep), keep);
            s_uart_len = keep;
        } else {
            s_uart_len = 0;
        }
    }
    memcpy(s_uart_log + s_uart_len, buf, n);
    s_uart_len += n;
    s_uart_log[s_uart_len] = '\0';
}

nexa_err_t es3c35p_uart_open(uint32_t baud) {
    if (s_gps_open) {
        es3c35p_gps_close();
    }
    if (s_uart_open) {
        (void)uart_set_baudrate(UART_NUM_0, baud ? baud : 115200U);
        return NEXA_OK;
    }
    uart_config_t ucfg = {
        .baud_rate = (int)(baud ? baud : 115200U),
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    if (uart_driver_install(UART_NUM_0, 1024, 0, 0, NULL, 0) != ESP_OK) {
        return NEXA_ERR_IO;
    }
    (void)uart_param_config(UART_NUM_0, &ucfg);
    (void)uart_set_pin(UART_NUM_0, 43, 44, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    s_uart_open = true;
    ESP_LOGI(TAG, "UART0 opened at %lu baud (TX=43, RX=44)", (unsigned long)ucfg.baud_rate);
    return NEXA_OK;
}

void es3c35p_uart_close(void) {
    if (!s_uart_open) return;
    (void)uart_driver_delete(UART_NUM_0);
    s_uart_open = false;
}

/* No GNSS logging during idle. Never join partial NMEA across a sleep gap. */
bool es3c35p_gps_resync(void) {
    if (s_uart_open) return false;
    if (!s_gps_open) return true;
    if (!s_gps_mux || xSemaphoreTake(s_gps_mux, 0) != pdTRUE) return false;
    bool ok = uart_flush_input(UART_NUM_0) == ESP_OK;
    nexa_gps_init(&s_gps_state, s_gps_state.baud_rate);
    s_gps_state.uart_open = true;
    xSemaphoreGive(s_gps_mux);
    return ok;
}

bool es3c35p_uart_is_open(void) {
    return s_uart_open;
}

nexa_err_t es3c35p_uart_send(const uint8_t *data, size_t len) {
    if (!s_uart_open || !data || len == 0) return NEXA_ERR_UNAVAILABLE;
    int wrote = uart_write_bytes(UART_NUM_0, (const char *)data, len);
    if (wrote > 0) {
        append_uart_text("TX> ", 4);
        append_uart_text((const char *)data, (size_t)wrote);
    }
    return (wrote >= 0) ? NEXA_OK : NEXA_ERR_IO;
}

size_t es3c35p_uart_get_log(char *out, size_t max_len) {
    if (s_uart_open) {
        uint8_t rx[128];
        int n = uart_read_bytes(UART_NUM_0, rx, sizeof(rx), 0);
        if (n > 0) {
            append_uart_text((const char *)rx, (size_t)n);
        }
    }
    if (!out || max_len == 0) return 0;
    size_t copy = (s_uart_len < max_len) ? s_uart_len : (max_len - 1U);
    if (copy > 0) memcpy(out, s_uart_log, copy);
    out[copy] = '\0';
    return copy;
}

void es3c35p_uart_clear_log(void) {
    s_uart_len = 0;
    s_uart_log[0] = '\0';
}

nexa_err_t es3c35p_gps_open(uint32_t baud) {
    ensure_gps_mux();
    uint32_t target_baud = baud ? baud : 38400U;
    if (s_uart_open) {
        es3c35p_uart_close();
    }
    if (s_gps_mux) xSemaphoreTake(s_gps_mux, portMAX_DELAY);
    if (s_gps_open) {
        (void)uart_set_baudrate(UART_NUM_0, (int)target_baud);
        s_gps_state.baud_rate = target_baud;
        s_gps_state.uart_open = true;
        if (s_gps_mux) xSemaphoreGive(s_gps_mux);
        return NEXA_OK;
    }

    uart_config_t ucfg = {
        .baud_rate = (int)target_baud,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    if (uart_driver_install(UART_NUM_0, 2048, 0, 0, NULL, 0) != ESP_OK) {
        if (s_gps_mux) xSemaphoreGive(s_gps_mux);
        return NEXA_ERR_IO;
    }
    (void)uart_param_config(UART_NUM_0, &ucfg);
    (void)uart_set_pin(UART_NUM_0, 43, 44, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    s_gps_open = true;
    nexa_gps_init(&s_gps_state, target_baud);
    s_gps_state.uart_open = true;
    if (s_gps_mux) xSemaphoreGive(s_gps_mux);
    ESP_LOGI(TAG, "GPS UART0 opened at %lu baud (TX=43, RX=44)", (unsigned long)target_baud);
    return NEXA_OK;
}

void es3c35p_gps_close(void) {
    ensure_gps_mux();
    if (s_gps_mux) xSemaphoreTake(s_gps_mux, portMAX_DELAY);
    if (s_gps_open) {
        (void)uart_driver_delete(UART_NUM_0);
        s_gps_open = false;
    }
    s_gps_state.uart_open = false;
    s_gps_state.connected = false;
    s_gps_state.has_fix = false;
    if (s_gps_mux) xSemaphoreGive(s_gps_mux);
}

nexa_err_t es3c35p_gps_poll(nexa_gps_status_t *out) {
    ensure_gps_mux();
    if (s_gps_mux) xSemaphoreTake(s_gps_mux, portMAX_DELAY);
    uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000LL);
    if (s_gps_open) {
        uint8_t rx[256];
        for (int pass = 0; pass < 4; pass++) {
            int n = uart_read_bytes(UART_NUM_0, rx, sizeof(rx), 0);
            if (n <= 0) break;
            nexa_gps_feed_bytes(&s_gps_state, rx, (size_t)n, now_ms);
            if (n < (int)sizeof(rx)) break;
        }
        nexa_gps_update_timeout(&s_gps_state, now_ms);
    }
    if (out) {
        *out = s_gps_state;
    }
    bool is_open = s_gps_open;
    if (s_gps_mux) xSemaphoreGive(s_gps_mux);
    return is_open ? NEXA_OK : NEXA_ERR_UNAVAILABLE;
}

static bool is_safe_gpio(int pin, bool allow_write) {
    if (pin == 45 || pin == 46) return true;
    if ((pin == 43 || pin == 44) && !s_uart_open && !s_gps_open) return true;
    if (pin == 0 && !allow_write) return true;
    return false;
}

nexa_err_t es3c35p_gpio_set_dir(int pin, bool output) {
    if (!is_safe_gpio(pin, output)) return NEXA_ERR_UNAVAILABLE;
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << pin,
        .mode = output ? GPIO_MODE_INPUT_OUTPUT : GPIO_MODE_INPUT,
        .pull_up_en = (pin == 0) ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    return (gpio_config(&cfg) == ESP_OK) ? NEXA_OK : NEXA_ERR_IO;
}

nexa_err_t es3c35p_gpio_write(int pin, bool high) {
    if (!is_safe_gpio(pin, true)) return NEXA_ERR_UNAVAILABLE;
    return (gpio_set_level((gpio_num_t)pin, high ? 1 : 0) == ESP_OK) ? NEXA_OK : NEXA_ERR_IO;
}

int es3c35p_gpio_read(int pin) {
    if (!is_safe_gpio(pin, false)) return -1;
    return gpio_get_level((gpio_num_t)pin);
}

void es3c35p_adc_read_bat_detail(int *out_mv, int *out_raw, bool *out_calibrated) {
    if (out_mv) *out_mv = -1;
    if (out_raw) *out_raw = -1;
    if (out_calibrated) *out_calibrated = false;

    if (!s_adc_hdl) {
        adc_oneshot_unit_init_cfg_t ucfg = {
            .unit_id = ADC_UNIT_1,
        };
        if (adc_oneshot_new_unit(&ucfg, &s_adc_hdl) != ESP_OK) {
            return;
        }
        adc_oneshot_chan_cfg_t ccfg = {
            .atten = ADC_ATTEN_DB_12,
            .bitwidth = ADC_BITWIDTH_12,
        };
        if (adc_oneshot_config_channel(s_adc_hdl, ADC_CHANNEL_7, &ccfg) != ESP_OK) {
            return;
        }
    }

    if (!s_adc_cali_checked) {
        s_adc_cali_checked = true;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
        adc_cali_curve_fitting_config_t cal_cfg = {
            .unit_id = ADC_UNIT_1,
            .chan = ADC_CHANNEL_7,
            .atten = ADC_ATTEN_DB_12,
            .bitwidth = ADC_BITWIDTH_12,
        };
        if (adc_cali_create_scheme_curve_fitting(&cal_cfg, &s_adc_cali) != ESP_OK) {
            s_adc_cali = NULL;
        }
#endif
    }

    int discard, samples[16];
    if (!s_adc_cali || adc_oneshot_read(s_adc_hdl, ADC_CHANNEL_7, &discard) != ESP_OK) return;
    for (int i = 0; i < 16; ++i) {
        if (adc_oneshot_read(s_adc_hdl, ADC_CHANNEL_7, &samples[i]) != ESP_OK) return;
    }
    const int avg_raw = nexa_adc_trimmed(samples);
    int pin_mv = 0;
    if (avg_raw < 0 || adc_cali_raw_to_voltage(s_adc_cali, avg_raw, &pin_mv) != ESP_OK ||
        pin_mv <= 0 || pin_mv > 3100) return;

    /* GPIO8 BAT_ADC uses 100K/100K resistor divider (R14/R15 -> 2x ratio) */
    if (out_mv) *out_mv = pin_mv * 2;
    if (out_raw) *out_raw = avg_raw;
    if (out_calibrated) *out_calibrated = true;
}

int es3c35p_adc_read_bat_mv(void) {
    int mv = -1;
    es3c35p_adc_read_bat_detail(&mv, NULL, NULL);
    return mv;
}