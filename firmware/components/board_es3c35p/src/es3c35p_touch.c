#include "es3c35p_board.h"
#include "es3c35p_pins.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "es3c35p_touch";

/* Sitronix ST7123-compatible 16-bit big-endian registers on ST77922 touch core */
#define REG_STATUS      0x0001
#define REG_MAX_TOUCHES 0x0009
#define REG_TOUCH_INFO  0x0010
#define REG_POINT0      0x0014

#define TOUCH_INFO_READY 0x08
#define POINT_VALID      0x80
#define MAX_SUPPORTED_PT 5

static i2c_master_dev_handle_t s_touch_dev = NULL;
static uint8_t s_max_touches = MAX_SUPPORTED_PT;
static bool s_touch_ok = false;

static es3c35p_touch_activity_cb_t s_act_cb = NULL;
static void *s_act_ctx = NULL;
static int32_t s_last_x = 0;
static int32_t s_last_y = 0;

static esp_err_t touch_read_reg(uint16_t reg, uint8_t *out, size_t len) {
    if (!s_touch_dev) return ESP_ERR_INVALID_STATE;
    uint8_t addr[2] = {(uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF)};
    return i2c_master_transmit_receive(s_touch_dev, addr, 2, out, len, 50);
}

static void lvgl_touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data) {
    (void)indev;
    bool pressed = false;
    int32_t x = s_last_x;
    int32_t y = s_last_y;

    if (s_touch_ok) {
        uint8_t info = 0;
        if (touch_read_reg(REG_TOUCH_INFO, &info, 1) == ESP_OK && (info & TOUCH_INFO_READY)) {
            uint8_t pts_buf[7 * MAX_SUPPORTED_PT] = {0};
            uint8_t count = s_max_touches;
            if (count == 0 || count > MAX_SUPPORTED_PT) count = MAX_SUPPORTED_PT;
            /* Always read full report to clear controller ready flag */
            if (touch_read_reg(REG_POINT0, pts_buf, (size_t)count * 7U) == ESP_OK) {
                if (pts_buf[0] & POINT_VALID) {
                    int32_t x_raw = (int32_t)(((pts_buf[0] & 0x3F) << 8) | pts_buf[1]);
                    int32_t y_raw = (int32_t)(((pts_buf[2] & 0x3F) << 8) | pts_buf[3]);
                    /* Return raw native 320x480 portrait coords; LVGL v9 applies the current display rotation */
                    x = x_raw;
                    y = y_raw;
                    if (x < 0) x = 0;
                    if (x >= ES3C35P_LCD_NATIVE_W) x = ES3C35P_LCD_NATIVE_W - 1;
                    if (y < 0) y = 0;
                    if (y >= ES3C35P_LCD_NATIVE_H) y = ES3C35P_LCD_NATIVE_H - 1;
                    s_last_x = x;
                    s_last_y = y;
                    pressed = true;
                }
            }
        }
    }

    bool pass_to_ui = true;
    if (s_act_cb) {
        pass_to_ui = s_act_cb(pressed, s_act_ctx);
    }

    data->point.x = x;
    data->point.y = y;
    data->state = (pressed && pass_to_ui) ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

esp_err_t es3c35p_touch_init(i2c_master_bus_handle_t bus, lv_display_t *disp,
                             es3c35p_touch_activity_cb_t activity_cb, void *cb_ctx) {
    if (!bus || !disp) return ESP_ERR_INVALID_ARG;
    s_act_cb = activity_cb;
    s_act_ctx = cb_ctx;

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = ES3C35P_TOUCH_I2C_ADDR,
        .scl_speed_hz = ES3C35P_I2C_FREQ_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_touch_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add touch I2C device 0x%02X: %s",
                 ES3C35P_TOUCH_I2C_ADDR, esp_err_to_name(err));
        return err;
    }

    uint8_t status = 0xFF;
    for (int i = 0; i < 20; i++) {
        if (touch_read_reg(REG_STATUS, &status, 1) == ESP_OK && (status & 0x0F) == 0) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }

    if ((status & 0x0F) == 0) {
        uint8_t max_pt = 0;
        if (touch_read_reg(REG_MAX_TOUCHES, &max_pt, 1) == ESP_OK &&
            max_pt >= 1 && max_pt <= MAX_SUPPORTED_PT) {
            s_max_touches = max_pt;
        }
        s_touch_ok = true;
        ESP_LOGI(TAG, "Touch ready @ 0x%02X (max_touches=%u)",
                 ES3C35P_TOUCH_I2C_ADDR, (unsigned)s_max_touches);
    } else {
        s_touch_ok = false;
        ESP_LOGW(TAG, "Touch controller 0x%02X not ready (status=0x%02X); continuing without touch",
                 ES3C35P_TOUCH_I2C_ADDR, status);
    }

    lvgl_port_lock(0);
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(indev, disp);
    lv_indev_set_read_cb(indev, lvgl_touch_read_cb);
    lvgl_port_unlock();

    return s_touch_ok ? ESP_OK : ESP_ERR_NOT_FOUND;
}

bool es3c35p_touch_is_available(void) {
    return s_touch_ok;
}
