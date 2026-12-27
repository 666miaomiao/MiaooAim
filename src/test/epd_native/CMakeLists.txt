cmake_minimum_required(VERSION 3.16)
project(epd_native_chart C)
enable_testing()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(GLOB_RECURSE EPD_PRIVATE_SOURCES CONFIGURE_DEPENDS ../../main/epd/*.inc ../../main/epd/*.h)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/production_chart.inc"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/extract_chart.py"
        "${CMAKE_CURRENT_BINARY_DIR}/production_chart.inc"
    DEPENDS extract_chart.py ../../main/epd_stub.c ../../tools/epd_test_extract.py ../../tools/epd_sources.py ${EPD_PRIVATE_SOURCES})
add_executable(ed057tc1_native probe.c "${CMAKE_CURRENT_BINARY_DIR}/production_chart.inc"
    ../../main/fb_render.c ../../main/ui_theme.c ../../main/ui_crisp_font.c ../../main/font_ext.c)
target_include_directories(ed057tc1_native PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    ../calendar/include ../almanac/include ../startup/host/stubs ../epd/include ../../main)
target_compile_definitions(ed057tc1_native PRIVATE _POSIX_C_SOURCE=200809L
    FONT_EXT_BASE_PATH="spiffs_image/fonts")
target_compile_options(ed057tc1_native PRIVATE -Wall -Wextra -Wno-unused-parameter
    -Werror=implicit-function-declaration -ffunction-sections -fdata-sections
    -fsanitize=address,undefined -fno-omit-frame-pointer -g)
target_link_options(ed057tc1_native PRIVATE -Wl,--gc-sections -fsanitize=address,undefined -pthread)
add_test(NAME ed057tc1_native COMMAND ed057tc1_native "${CMAKE_CURRENT_BINARY_DIR}")
set_tests_properties(ed057tc1_native PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../..")
add_test(NAME ac057tc1_native COMMAND ed057tc1_native "${CMAKE_CURRENT_BINARY_DIR}" 58)
set_tests_properties(ac057tc1_native PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../..")
