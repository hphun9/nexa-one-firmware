cmake_minimum_required(VERSION 3.16)
project(nexa_one_sim C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT DEFINED LVGL_SRC_DIR)
    set(LVGL_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.toolchain/src/lvgl")
endif()
if(NOT DEFINED SDL2_PREFIX)
    set(SDL2_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/../.toolchain/sdl2")
endif()

set(LV_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE PATH "" FORCE)
set(LV_CONF_INCLUDE_SIMPLE ON CACHE BOOL "" FORCE)
add_definitions(-DLV_CONF_INCLUDE_SIMPLE)
add_subdirectory("${LVGL_SRC_DIR}" lvgl_build)
target_include_directories(lvgl PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${SDL2_PREFIX}/include/SDL2")

file(GLOB CORE_SRCS "${CMAKE_CURRENT_SOURCE_DIR}/../core/src/*.c")
file(GLOB UI_SRCS   "${CMAKE_CURRENT_SOURCE_DIR}/../ui/src/*.c")

add_executable(nexa_sim
    src/main_sim.c
    src/hal_sim.c
    src/png_writer.c
    ${CORE_SRCS}
    ${UI_SRCS}
)

target_include_directories(nexa_sim PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../core/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../ui/include"
    "${LVGL_SRC_DIR}"
    "${SDL2_PREFIX}/include/SDL2"
)

target_compile_options(nexa_sim PRIVATE -Wall -Wextra)

find_library(SDL2_LIB NAMES SDL2 PATHS "${SDL2_PREFIX}/lib" NO_DEFAULT_PATH REQUIRED)
find_package(ZLIB REQUIRED)

target_link_libraries(nexa_sim PRIVATE
    lvgl
    "${SDL2_LIB}"
    ZLIB::ZLIB
    m
)

if(APPLE)
    set_target_properties(nexa_sim PROPERTIES
        BUILD_RPATH "${SDL2_PREFIX}/lib"
        INSTALL_RPATH "${SDL2_PREFIX}/lib"
    )
endif()
