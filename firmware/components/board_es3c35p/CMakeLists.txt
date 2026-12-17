idf_component_register(
    SRCS
        "src/es3c35p_board.c"
        "src/es3c35p_display.c"
        "src/es3c35p_touch.c"
        "src/es3c35p_sd.c"
        "src/es3c35p_audio.c"
        "src/es3c35p_led.c"
        "src/es3c35p_wifi.c"
        "src/es3c35p_ble.c"
        "src/es3c35p_net.c"
        "src/es3c35p_uart_gpio.c"
    INCLUDE_DIRS "include"
    REQUIRES
        nexa_core
        driver
        esp_lcd
        esp_lcd_st77922
        esp_lvgl_port
        esp_codec_dev
        led_strip
        fatfs
        sdmmc
        esp_wifi
        esp_netif
        esp_event
        esp_http_server
        esp_http_client
        esp-tls
        mbedtls
        mqtt
        esp_adc
        esp_driver_uart
        lwip
        bt
    )

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
