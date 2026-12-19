cmake_minimum_required(VERSION 3.16)
project(nexa_core_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(nexa_core_tests
    test_nexa_core.c
    ../core/src/vietnam_map.c
    ../core/src/focus_timer.c
    ../core/src/calc_engine.c
    ../core/src/settings_store.c
    ../core/src/file_browser.c
    ../core/src/recorder_ctrl.c
    ../core/src/companion.c
    ../core/src/backend_stub.c
    ../core/src/wifi_ctrl.c
    ../core/src/ble_ctrl.c
    ../core/src/radxa_proto.c
    ../core/src/clock_alarm.c
    ../core/src/games_engine.c
    ../core/src/iot_rules.c
    ../core/src/power_mgr.c
    ../core/src/gps_nmea.c
    ../core/src/osm_tiles.c
    ../core/src/ai_actions.c
)

target_include_directories(nexa_core_tests PRIVATE ../core/include)
target_compile_options(nexa_core_tests PRIVATE -Wall -Wextra -Werror)
target_link_libraries(nexa_core_tests PRIVATE m)
