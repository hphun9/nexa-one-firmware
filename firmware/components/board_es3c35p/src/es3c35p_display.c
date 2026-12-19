#include "es3c35p_board.h"
#include "es3c35p_pins.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st77922.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "nexa/app_types.h"

static const char *TAG = "es3c35p_disp";

#define BL_LEDC_TIMER   LEDC_TIMER_0
#define BL_LEDC_MODE    LEDC_LOW_SPEED_MODE
#define BL_LEDC_CH      LEDC_CHANNEL_0
#define BL_LEDC_RES     LEDC_TIMER_10_BIT
#define BL_MAX_DUTY     1023U

/*
 * Verified 60-command init sequence for ES3C35P 320x480 ST77922 QSPI panel:
 * First 56 panel-tuning + CASET/RASET commands + SLPOUT (120ms), INVON, DISPON, TEON (20ms).
 * Overrides esp_lcd_st77922's built-in 532x300 default init array.
 */
static const uint8_t d_f1[] = {0x00};
static const uint8_t d_60[] = {0x00, 0x00, 0x00};
static const uint8_t d_65[] = {0x80};
static const uint8_t d_79[] = {0x06};
static const uint8_t d_7b_a[] = {0x00, 0x08, 0x08};
static const uint8_t d_80[] = {0x55, 0x62, 0x2F, 0x17, 0xF0, 0x52, 0x70, 0xD2, 0x52, 0x62, 0xEA};
static const uint8_t d_81[] = {0x26, 0x52, 0x72, 0x27};
static const uint8_t d_84[] = {0x92, 0x25};
static const uint8_t d_87[] = {0x10, 0x10, 0x58, 0x00, 0x02, 0x3A};
static const uint8_t d_88[] = {0x00, 0x00, 0x2C, 0x10, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x06};
static const uint8_t d_89[] = {0x00, 0x00, 0x00};
static const uint8_t d_8a[] = {0x13, 0x00, 0x2C, 0x00, 0x00, 0x2C, 0x10, 0x10, 0x00, 0x3E, 0x19};
static const uint8_t d_8b[] = {0x15, 0xB1, 0xB1, 0x44, 0x96, 0x2C, 0x10, 0x97, 0x8E};
static const uint8_t d_8c[] = {0x1D, 0xB1, 0xB1, 0x44, 0x96, 0x2C, 0x10, 0x50, 0x0F, 0x01, 0xC5, 0x12, 0x09};
static const uint8_t d_8d[] = {0x0C};
static const uint8_t d_8e[] = {0x33, 0x01, 0x0C, 0x13, 0x01, 0x01};
static const uint8_t d_b3[] = {0x00, 0x30};
static const uint8_t d_71[] = {0xD0};
static const uint8_t d_66[] = {0x02, 0x3F};
static const uint8_t d_be[] = {0x26, 0x00, 0x9D};
static const uint8_t d_70[] = {0x01, 0xA6, 0x11, 0x40, 0xE0, 0x00, 0x11, 0x60, 0x11, 0x00, 0x00, 0x1A};
static const uint8_t d_90[] = {0x04, 0x04, 0x55, 0x74, 0x00, 0x40, 0x43, 0x2D, 0x2D};
static const uint8_t d_91[] = {0x04, 0x04, 0x55, 0x75, 0x00, 0x40, 0x42, 0x2D, 0x2D};
static const uint8_t d_92[] = {0x04, 0x44, 0x55, 0xC0, 0x06, 0x00, 0x07, 0x05, 0x90, 0x2D};
static const uint8_t d_93[] = {0x04, 0x43, 0x11, 0x00, 0x00, 0x00, 0x00, 0x05, 0x90, 0x2D};
static const uint8_t d_94[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t d_95[] = {0x96, 0x16, 0x00, 0x00, 0xFF};
static const uint8_t d_96[] = {0x44, 0x53, 0x03, 0x12, 0x23, 0x24, 0x06, 0x05, 0x9A, 0x2D, 0x00, 0x44};
static const uint8_t d_97[] = {0x44, 0x53, 0x47, 0x56, 0x20, 0x20, 0x02, 0x01, 0x9A, 0x2D, 0x00, 0x44};
static const uint8_t d_ba[] = {0x55, 0x9A, 0x2D, 0x9A, 0x2D};
static const uint8_t d_9a[] = {0x40, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00};
static const uint8_t d_9b[] = {0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00};
static const uint8_t d_9c[] = {0x5C, 0x12, 0x00, 0x00, 0x10, 0x12, 0x00, 0x00, 0x10, 0x02, 0x00, 0x00, 0x00};
static const uint8_t d_9d[] = {0x8A, 0x51, 0x00, 0x00, 0x00, 0x80, 0x1E, 0x01};
static const uint8_t d_9e[] = {0x51, 0x00, 0x00, 0x00, 0x80, 0x1E, 0x01};
static const uint8_t d_b4[] = {0x1D, 0x1C, 0x1E, 0x0B, 0x14, 0x02, 0x13, 0x09, 0x1E, 0x00, 0x1E, 0x10};
static const uint8_t d_b5[] = {0x1D, 0x1C, 0x1E, 0x0A, 0x15, 0x03, 0x11, 0x08, 0x1E, 0x01, 0x1E, 0x12};
static const uint8_t d_b6[] = {0x77, 0x77, 0x00, 0x0A, 0xFF, 0x0A, 0xFF};
static const uint8_t d_86[] = {0xC6, 0x04, 0xB1, 0x02, 0x58, 0x12, 0x58, 0x0C, 0x13, 0x01, 0xA5, 0x00, 0xA5, 0xA5};
static const uint8_t d_b7[] = {0x07, 0x0A, 0x0E, 0x06, 0x05, 0x03, 0x2B, 0x03, 0x03, 0x42, 0x07, 0x10, 0x10, 0x2E, 0x3F, 0x0D};
static const uint8_t d_b8[] = {0x07, 0x0A, 0x0D, 0x05, 0x05, 0x02, 0x2B, 0x02, 0x03, 0x42, 0x06, 0x10, 0x0F, 0x2E, 0x3F, 0x0D};
static const uint8_t d_b9[] = {0x23, 0x23};
static const uint8_t d_bf_a[] = {0x10, 0x14, 0x14, 0x0B, 0x0B, 0x0B};
static const uint8_t d_f2[] = {0x00};
static const uint8_t d_73[] = {0x04, 0xDA, 0x12, 0x54, 0x47};
static const uint8_t d_77[] = {0x6B, 0x5B, 0xFD, 0xC3, 0xC5};
static const uint8_t d_7a[] = {0x15, 0x27};
static const uint8_t d_7b_b[] = {0x04, 0x57};
static const uint8_t d_7e[] = {0x01, 0x0E};
static const uint8_t d_bf_b[] = {0x36};
static const uint8_t d_e3[] = {0x40, 0x40};
static const uint8_t d_f0[] = {0x00};
static const uint8_t d_d0[] = {0x00};
static const uint8_t d_2a[] = {0x00, 0x00, 0x01, 0x3F}; /* 0..319 */
static const uint8_t d_2b[] = {0x00, 0x00, 0x01, 0xDF}; /* 0..479 */
static const uint8_t d_35[] = {0x00};

static const st77922_lcd_init_cmd_t s_es3c35p_init_cmds[] = {
    {0xF1, d_f1, sizeof(d_f1), 0},
    {0x60, d_60, sizeof(d_60), 0},
    {0x65, d_65, sizeof(d_65), 0},
    {0x79, d_79, sizeof(d_79), 0},
    {0x7B, d_7b_a, sizeof(d_7b_a), 0},
    {0x80, d_80, sizeof(d_80), 0},
    {0x81, d_81, sizeof(d_81), 0},
    {0x84, d_84, sizeof(d_84), 0},
    {0x87, d_87, sizeof(d_87), 0},
    {0x88, d_88, sizeof(d_88), 0},
    {0x89, d_89, sizeof(d_89), 0},
    {0x8A, d_8a, sizeof(d_8a), 0},
    {0x8B, d_8b, sizeof(d_8b), 0},
    {0x8C, d_8c, sizeof(d_8c), 0},
    {0x8D, d_8d, sizeof(d_8d), 0},
    {0x8E, d_8e, sizeof(d_8e), 0},
    {0xB3, d_b3, sizeof(d_b3), 0},
    {0xF1, d_f1, sizeof(d_f1), 0},
    {0x71, d_71, sizeof(d_71), 0},
    {0x66, d_66, sizeof(d_66), 0},
    {0xBE, d_be, sizeof(d_be), 0},
    {0x70, d_70, sizeof(d_70), 0},
    {0x90, d_90, sizeof(d_90), 0},
    {0x91, d_91, sizeof(d_91), 0},
    {0x92, d_92, sizeof(d_92), 0},
    {0x93, d_93, sizeof(d_93), 0},
    {0x94, d_94, sizeof(d_94), 0},
    {0x95, d_95, sizeof(d_95), 0},
    {0x96, d_96, sizeof(d_96), 0},
    {0x97, d_97, sizeof(d_97), 0},
    {0xBA, d_ba, sizeof(d_ba), 0},
    {0x9A, d_9a, sizeof(d_9a), 0},
    {0x9B, d_9b, sizeof(d_9b), 0},
    {0x9C, d_9c, sizeof(d_9c), 0},
    {0x9D, d_9d, sizeof(d_9d), 0},
    {0x9E, d_9e, sizeof(d_9e), 0},
    {0xB4, d_b4, sizeof(d_b4), 0},
    {0xB5, d_b5, sizeof(d_b5), 0},
    {0xB6, d_b6, sizeof(d_b6), 0},
    {0x86, d_86, sizeof(d_86), 0},
    {0xB7, d_b7, sizeof(d_b7), 0},
    {0xB8, d_b8, sizeof(d_b8), 0},
    {0xB9, d_b9, sizeof(d_b9), 0},
    {0xBF, d_bf_a, sizeof(d_bf_a), 0},
    {0xF2, d_f2, sizeof(d_f2), 0},
    {0x73, d_73, sizeof(d_73), 0},
    {0x77, d_77, sizeof(d_77), 0},
    {0x7A, d_7a, sizeof(d_7a), 0},
    {0x7B, d_7b_b, sizeof(d_7b_b), 0},
    {0x7E, d_7e, sizeof(d_7e), 0},
    {0xBF, d_bf_b, sizeof(d_bf_b), 0},
    {0xE3, d_e3, sizeof(d_e3), 0},
    {0xF0, d_f0, sizeof(d_f0), 0},
    {0xD0, d_d0, sizeof(d_d0), 0},
    {0x2A, d_2a, sizeof(d_2a), 0},
    {0x2B, d_2b, sizeof(d_2b), 0},
    {0x11, NULL, 0, 120},
    {0x21, NULL, 0, 0},
    {0x29, NULL, 0, 0},
    {0x35, d_35, sizeof(d_35), 20},
};

/*
 * ST77922 QSPI requires CASET/RASET window coordinates aligned to 4 pixels.
 * Note: lvgl_port invokes rounder_cb on LVGL logical coordinates
 * before lvgl_port_rotate_area() transforms to physical 320x480. Both
 * dimensions are multiples of four in every orientation.
 */
static void st77922_rounder_cb(lv_area_t *area) {
    if (!area) return;

    area->x1 = area->x1 & ~3;
    area->y1 = area->y1 & ~3;
    area->x2 = ((area->x2 + 4) & ~3) - 1;
    area->y2 = ((area->y2 + 4) & ~3) - 1;

    const int w = lv_display_get_horizontal_resolution(NULL);
    const int h = lv_display_get_vertical_resolution(NULL);
    if (area->x2 >= w) area->x2 = w - 1;
    if (area->y2 >= h) area->y2 = h - 1;
}

static void init_backlight_pwm(void) {
    ledc_timer_config_t tcfg = {
        .speed_mode = BL_LEDC_MODE,
        .duty_resolution = BL_LEDC_RES,
        .timer_num = BL_LEDC_TIMER,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&tcfg);

    ledc_channel_config_t ccfg = {
        .gpio_num = ES3C35P_LCD_PIN_BL,
        .speed_mode = BL_LEDC_MODE,
        .channel = BL_LEDC_CH,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = BL_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ledc_channel_config(&ccfg);
}

static esp_lcd_panel_io_handle_t s_lcd_io;
static bool s_parked;

bool es3c35p_display_park(void) {
    /* Synchronous no-command transaction drains any outstanding QSPI DMA. */
    if (!s_lcd_io || esp_lcd_panel_io_tx_param(s_lcd_io, -1, NULL, 0) != ESP_OK) return false;
    if (s_parked) return true;
    if (ledc_get_duty(BL_LEDC_MODE, BL_LEDC_CH) != 0 ||
        ledc_stop(BL_LEDC_MODE, BL_LEDC_CH, 0) != ESP_OK ||
        ledc_timer_pause(BL_LEDC_MODE, BL_LEDC_TIMER) != ESP_OK) return false;
    s_parked = true;
    return true;
}

void es3c35p_display_set_backlight(uint8_t pct) {
    if (s_parked) {
        if (!pct) return;
        if (ledc_timer_resume(BL_LEDC_MODE, BL_LEDC_TIMER) != ESP_OK) init_backlight_pwm();
        s_parked = false;
    }
    if (pct > 100) pct = 100;
    uint32_t duty = (pct == 0) ? 0U : ((uint32_t)pct * BL_MAX_DUTY) / 100U;
    ledc_set_duty(BL_LEDC_MODE, BL_LEDC_CH, duty);
    ledc_update_duty(BL_LEDC_MODE, BL_LEDC_CH);
}

esp_err_t es3c35p_display_init(lv_display_t **out_disp) {
    init_backlight_pwm();
    es3c35p_display_set_backlight(0);

    const uint32_t buf_pixels = ES3C35P_LCD_H_RES * 20U;
    const spi_bus_config_t buscfg = ST77922_PANEL_BUS_QSPI_CONFIG(
        ES3C35P_LCD_PIN_CLK,
        ES3C35P_LCD_PIN_D0,
        ES3C35P_LCD_PIN_D1,
        ES3C35P_LCD_PIN_D2,
        ES3C35P_LCD_PIN_D3,
        (int)(buf_pixels * sizeof(uint16_t))
    );
    esp_err_t err = spi_bus_initialize(ES3C35P_LCD_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize failed: %s", esp_err_to_name(err));
        return err;
    }

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_cfg = ST77922_PANEL_IO_QSPI_CONFIG(
        ES3C35P_LCD_PIN_CS, NULL, NULL);
    io_cfg.pclk_hz = ES3C35P_LCD_PCLK_HZ;
    err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)ES3C35P_LCD_HOST, &io_cfg, &io_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_new_panel_io_spi failed: %s", esp_err_to_name(err));
        return err;
    }

    s_lcd_io = io_handle;
    st77922_vendor_config_t vendor_cfg = {
        .init_cmds = s_es3c35p_init_cmds,
        .init_cmds_size = sizeof(s_es3c35p_init_cmds) / sizeof(s_es3c35p_init_cmds[0]),
        .flags = {
            .use_qspi_interface = 1,
            .supports_madctl_mv = 0,
        },
    };

    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = ES3C35P_LCD_PIN_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor_cfg,
    };

    esp_lcd_panel_handle_t panel_handle = NULL;
    err = esp_lcd_new_panel_st77922(io_handle, &panel_cfg, &panel_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_new_panel_st77922 failed: %s", esp_err_to_name(err));
        return err;
    }

    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel_handle, false, false));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_handle, true));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_handle, true));

    lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    lvgl_cfg.task_stack = 10240;
    err = lvgl_port_init(&lvgl_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "lvgl_port_init failed: %s", esp_err_to_name(err));
        return err;
    }

    /* Native 320x480 portrait (MADCTL=0x00) + LVGL SW rotation 270 -> 480x320 landscape */
    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io_handle,
        .panel_handle = panel_handle,
        .buffer_size = buf_pixels,
        .double_buffer = true,
        .hres = ES3C35P_LCD_NATIVE_W,
        .vres = ES3C35P_LCD_NATIVE_H,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation = {
            .swap_xy = false,
            .mirror_x = false,
            .mirror_y = false,
        },
        .rounder_cb = st77922_rounder_cb,
        .flags = {
            .buff_dma = true,
            .buff_spiram = false,
            .swap_bytes = true,
            .sw_rotate = true,
        },
    };

    lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
    if (!disp) {
        ESP_LOGE(TAG, "lvgl_port_add_disp failed");
        return ESP_FAIL;
    }

    lvgl_port_lock(0);
    lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_270);
    lvgl_port_unlock();

    if (out_disp) *out_disp = disp;
    ESP_LOGI(TAG, "ST77922 QSPI 480x320 LVGL display initialized");
    return ESP_OK;
}