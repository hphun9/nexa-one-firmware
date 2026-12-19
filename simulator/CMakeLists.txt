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

option(NEXA_HEADLESS "Build screenshot and input tests without the SDL2 development files" OFF)
if(NEXA_HEADLESS)
    add_compile_definitions(NEXA_HEADLESS=1)
endif()
set(LV_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE PATH "" FORCE)
set(LV_CONF_INCLUDE_SIMPLE ON CACHE BOOL "" FORCE)
add_definitions(-DLV_CONF_INCLUDE_SIMPLE)
add_subdirectory("${LVGL_SRC_DIR}" lvgl_build)
target_include_directories(lvgl PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${SDL2_PREFIX}/include/SDL2")

file(GLOB CORE_SRCS "${CMAKE_CURRENT_SOURCE_DIR}/../core/src/*.c")
file(GLOB UI_SRCS   "${CMAKE_CURRENT_SOURCE_DIR}/../ui/src/*.c")
list(FILTER UI_SRCS EXCLUDE REGEX "/screen_(bt|calculator|device|focus|games|gpio|gps|iot|radxa|serial|torch|weather)[.]c$")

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

if(NOT NEXA_HEADLESS)
    find_library(SDL2_LIB NAMES SDL2 HINTS "${SDL2_PREFIX}/lib" REQUIRED)
    find_path(SDL2_INCLUDE_DIR SDL.h HINTS "${SDL2_PREFIX}/include/SDL2" PATH_SUFFIXES SDL2 REQUIRED)
    target_include_directories(lvgl PUBLIC "${SDL2_INCLUDE_DIR}")
endif()
find_package(ZLIB REQUIRED)

target_link_libraries(nexa_sim PRIVATE
    lvgl
    ZLIB::ZLIB
    m
)

if(NOT NEXA_HEADLESS)
    target_link_libraries(nexa_sim PRIVATE "${SDL2_LIB}")
endif()

if(APPLE)
    set_target_properties(nexa_sim PROPERTIES
        BUILD_RPATH "${SDL2_PREFIX}/lib"
        INSTALL_RPATH "${SDL2_PREFIX}/lib"
    )
endif()