#include "es3c35p_board.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "es3c35p_io";

static bool s_uart_open = false;
static char s_uart_log[512] = {0};
static size_t s_uart_len = 0;

static adc_oneshot_unit_handle_t s_adc_hdl = NULL;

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

static bool is_safe_gpio(int pin, bool allow_write) {
    if (pin == 45 || pin == 46) return true;
    if ((pin == 43 || pin == 44) && !s_uart_open) return true;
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

int es3c35p_adc_read_bat_mv(void) {
    if (!s_adc_hdl) {
        adc_oneshot_unit_init_cfg_t ucfg = {
            .unit_id = ADC_UNIT_1,
        };
        if (adc_oneshot_new_unit(&ucfg, &s_adc_hdl) != ESP_OK) {
            return -1;
        }
        adc_oneshot_chan_cfg_t ccfg = {
            .atten = ADC_ATTEN_DB_12,
            .bitwidth = ADC_BITWIDTH_12,
        };
        (void)adc_oneshot_config_channel(s_adc_hdl, ADC_CHANNEL_7, &ccfg);
    }
    int raw = 0;
    if (adc_oneshot_read(s_adc_hdl, ADC_CHANNEL_7, &raw) != ESP_OK) {
        return -1;
    }
    /* GPIO8 BAT_ADC uses 100K/100K divider (2x ratio) */
    return (raw * 3300 * 2) / 4095;
}
