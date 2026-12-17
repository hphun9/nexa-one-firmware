file(GLOB NEXA_CORE_SRCS "../../../core/src/*.c")

idf_component_register(
    SRCS ${NEXA_CORE_SRCS}
    INCLUDE_DIRS "../../../core/include"
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
