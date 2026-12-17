#include "es3c35p_board.h"
#include "es3c35p_pins.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "es3c35p_board";
static i2c_master_bus_handle_t s_i2c_bus = NULL;

esp_err_t es3c35p_board_init_i2c(i2c_master_bus_handle_t *out_bus) {
    if (s_i2c_bus != NULL) {
        if (out_bus) *out_bus = s_i2c_bus;
        return ESP_OK;
    }

    /*
     * Pulse CTP_RST (GPIO48) LOW -> HIGH before probing the shared I2C bus.
     * On cold boot the integrated Sitronix touch controller starts in reset
     * and can hold SDA low until reset is released.
     */
    gpio_config_t rst_cfg = {
        .pin_bit_mask = (1ULL << ES3C35P_TOUCH_PIN_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&rst_cfg);
    gpio_set_level(ES3C35P_TOUCH_PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(ES3C35P_TOUCH_PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = ES3C35P_I2C_PORT,
        .sda_io_num = ES3C35P_I2C_PIN_SDA,
        .scl_io_num = ES3C35P_I2C_PIN_SCL,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_i2c_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus failed: %s", esp_err_to_name(err));
        return err;
    }

    /* Recover bus if SDA was held during reset */
    (void)i2c_master_bus_reset(s_i2c_bus);
    vTaskDelay(pdMS_TO_TICKS(10));

    if (out_bus) *out_bus = s_i2c_bus;
    ESP_LOGI(TAG, "Shared I2C bus ready on SDA=%d SCL=%d",
             ES3C35P_I2C_PIN_SDA, ES3C35P_I2C_PIN_SCL);
    return ESP_OK;
}

i2c_master_bus_handle_t es3c35p_board_get_i2c_bus(void) {
    return s_i2c_bus;
}
