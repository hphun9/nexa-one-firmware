file(GLOB NEXA_UI_SRCS "../../../ui/src/*.c")
list(FILTER NEXA_UI_SRCS EXCLUDE REGEX "/screen_(bt|calculator|device|focus|games|gpio|gps|iot|radxa|serial|torch|weather)[.]c$")

idf_component_register(
    SRCS ${NEXA_UI_SRCS}
    INCLUDE_DIRS "../../../ui/include"
    REQUIRES nexa_core lvgl__lvgl
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)