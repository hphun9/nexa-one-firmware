idf_component_register(
    SRCS
        "main.c"
        "mirror_rx.c"
        "bot_wire.c"
        "bot_https.c"
        "hal_esp32s3.c"
    INCLUDE_DIRS "."
    REQUIRES
        nexa_core
        nexa_ui
        board_es3c35p
        nvs_flash
        esp_pm
        esp_timer
        esp_rom
        json
        mbedtls
        esp_http_client
        spi_flash
        esp_lvgl_port
        esp_driver_usb_serial_jtag
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)