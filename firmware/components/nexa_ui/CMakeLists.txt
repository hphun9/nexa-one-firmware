file(GLOB NEXA_UI_SRCS "../../../ui/src/*.c")

idf_component_register(
    SRCS ${NEXA_UI_SRCS}
    INCLUDE_DIRS "../../../ui/include"
    REQUIRES nexa_core lvgl__lvgl
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
