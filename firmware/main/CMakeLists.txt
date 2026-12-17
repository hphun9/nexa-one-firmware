idf_component_register(
    SRCS
        "main.c"
        "hal_esp32s3.c"
    INCLUDE_DIRS "."
    REQUIRES
        nexa_core
        nexa_ui
        board_es3c35p
        nvs_flash
        esp_timer
        spi_flash
        esp_lvgl_port
        esp_driver_usb_serial_jtag
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
