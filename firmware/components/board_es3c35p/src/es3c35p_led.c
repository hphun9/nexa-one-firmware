#include "es3c35p_board.h"
#include "es3c35p_pins.h"
#include "esp_log.h"
#include "led_strip.h"

static const char *TAG = "es3c35p_led";
static led_strip_handle_t s_strip = NULL;

esp_err_t es3c35p_led_init(void) {
    led_strip_config_t strip_cfg = {
        .strip_gpio_num = ES3C35P_RGB_PIN_DATA,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
        .flags.invert_out = false,
    };
    led_strip_rmt_config_t rmt_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
        .flags.with_dma = false,
    };
    esp_err_t err = led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "WS2812B init failed: %s", esp_err_to_name(err));
        s_strip = NULL;
        return err;
    }
    led_strip_clear(s_strip);
    ESP_LOGI(TAG, "WS2812B RGB LED ready on GPIO%d", ES3C35P_RGB_PIN_DATA);
    return ESP_OK;
}

void es3c35p_led_set_rgb(uint8_t r, uint8_t g, uint8_t b) {
    if (!s_strip) return;
    led_strip_set_pixel(s_strip, 0, r, g, b);
    led_strip_refresh(s_strip);
}

bool es3c35p_led_is_available(void) {
    return s_strip != NULL;
}
