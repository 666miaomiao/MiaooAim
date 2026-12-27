if(NOT IDF_TARGET STREQUAL "esp32s3")
    message(FATAL_ERROR
        "This firmware targets ESP32-S3 only. Current IDF_TARGET='${IDF_TARGET}'. "
        "Run: idf.py fullclean && idf.py set-target esp32s3")
endif()

# generate_http_assets.py embeds these public resources as single gzip payloads.
set(MSP_HTTP_GZIP_FILES
    "${PROJECT_DIR}/src/web/index.html"
    "${PROJECT_DIR}/src/web/config.html"
    "${PROJECT_DIR}/src/web/gallery.html"
    "${PROJECT_DIR}/src/web/weather.html"
    "${PROJECT_DIR}/src/web/weather_regions.json"
    "${PROJECT_DIR}/src/web/clock.html"
    "${PROJECT_DIR}/src/web/calendar.html"
    "${PROJECT_DIR}/src/web/message.html"
    "${PROJECT_DIR}/src/web/timetable.html"
    "${PROJECT_DIR}/src/web/todo.html"
    "${PROJECT_DIR}/src/web/countdown.html"
    "${PROJECT_DIR}/src/web/board.html"
    "${PROJECT_DIR}/src/web/ui.css"
    "${PROJECT_DIR}/src/web/ui-shell.css"
    "${PROJECT_DIR}/src/web/ui-mobile.css"
    "${PROJECT_DIR}/src/web/ui.js"
    "${PROJECT_DIR}/src/web/feature_help.js"
    "${PROJECT_DIR}/src/web/image_processor.js"
    "${PROJECT_DIR}/src/web/opendisplay_dither.js"
)

idf_component_register(
    SRCS
        "app_main.c"
        "device_diagnostics.c"
        "ota_boot.c"
        "network_resources.c"
        "device_identity.c"
        "device_usage.c"
        "wifi_manager.c"
        "spiffs_mount.c"
        "http_app.c"
        "http_auth.c"
        "http_async.c"
        "http_static.c"
        "http_receive.c"
        "gallery_store.c"
        "content_store.c"
        "content_http.c"
        "image_convert.c"
        "image_png_decode.c"
        "epd_stub.c"
        "lodepng.c"
        "time_sync.c"
        "scheduler.c"
        "fb_render.c"
        "font_ext.c"
        "ui_theme.c"
        "ui_miaoyue_pages.c"
        "ui426_font.c"
        "ui_color_theme.c"
        "welcome_config.c"
        "ui_crisp_font.c"
        "weather.c"
        "weather_cache.c"
        "weather_layout.c"
        "weather_icons_qw.c"
        "clock_display.c"
        "display_policy.c"
        "display_service.c"
        "message_board.c"
        "lunar.c"
        "calendar_display.c"
        "almanac.c"
        "almanac_draw.c"
        "almanac_scene.c"
        "timetable.c"
        "todo.c"
        "button.c"
        "power_mgr.c"
        "cpu_freq_config.c"
        "countdown.c"
        "nvs_utils.c"
        "http_gallery.c"
        "http_features.c"
        "http_canvas.c"
        "canvas_board.c"
        "display_mode.c"
        "battery_mon.c"
        "service_status.c"
    INCLUDE_DIRS "."
    EMBED_FILES
        "${PROJECT_DIR}/src/web/miaooaim-mark.png"
    PRIV_REQUIRES
        mbedtls
        espressif__zlib
        esp_pm
        esp_hw_support
        esp_partition
        nvs_flash
        esp_wifi
        esp_event
        esp_netif
        esp_http_server
        lwip
        spiffs
        json
        esp_driver_gpio
        esp_driver_spi
        app_update
        esp_http_client
        esp-tls
        esp_timer
        espcoredump
        esp_adc
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    MSP_BUILD_NUMBER=${MSP_BUILD_NUMBER}
    MSP_ROTATION_42=1
    LODEPNG_NO_COMPILE_ENCODER=1
    LODEPNG_NO_COMPILE_DISK=1
    LODEPNG_NO_COMPILE_ANCILLARY_CHUNKS=1
    LODEPNG_NO_COMPILE_CPP=1
)

if(MSP_EDITION STREQUAL "msp42")
    set(msp42_ids 0 26 27 35 36 37 38 40 41)
    if(NOT CONFIG_MIAOOAIM_DEFAULT_PANEL_ID IN_LIST msp42_ids)
        message(FATAL_ERROR "Select a supported 4.2 inch panel in menuconfig or use the all-screen edition")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MSP_EDITION_42=1)
elseif(NOT MSP_EDITION STREQUAL "all")
    message(FATAL_ERROR "Missing or invalid MSP edition")
endif()

option(MSP_ID37_REFRESH_LAB "Enable opt-in L04 refresh tests on /epd_test" OFF)
if(MSP_ID37_REFRESH_LAB)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MSP_ID37_REFRESH_LAB=1)
endif()

option(MSP_ID37_USB_LUT_LAB "Enable the physical USB ID37 waveform lab bridge" OFF)
if(MSP_ID37_USB_LUT_LAB)
    if(NOT CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED)
        message(FATAL_ERROR "The ID37 USB waveform lab requires USB-Serial/JTAG console support")
    endif()
    target_sources(${COMPONENT_LIB} PRIVATE "jd37_usb_lab.c")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MSP_ID37_USB_LUT_LAB=1)
    target_link_libraries(${COMPONENT_LIB} PRIVATE idf::esp_driver_usb_serial_jtag)
endif()

# Under -Os (CONFIG_COMPILER_OPTIMIZATION_SIZE) GCC's stricter static analysis
# emits false-positive -Wformat-truncation/-Wformat-overflow on snprintf calls
# whose runtime values are bounded (e.g. struct tm month/day) but unknown to the
# compiler. Demote these two diagnostics from fatal (-Werror) back to plain
# warnings for our own app component only; IDF components keep their full
# warnings-as-errors integrity.
target_compile_options(${COMPONENT_LIB} PRIVATE
    -Wno-error=format-truncation
    -Wno-error=format-overflow
)

# Generated registry files are committed. Configuration only checks them;
# ordinary firmware builds never rewrite source files or require host GCC/WSL.
idf_build_get_property(EPD_CATALOG_PYTHON PYTHON)
foreach(MSP_GENERATOR IN ITEMS generate_panel_catalog.py generate_canvas_icons.py)
    execute_process(
        COMMAND ${EPD_CATALOG_PYTHON} "${PROJECT_DIR}/src/tools/${MSP_GENERATOR}" --check
        WORKING_DIRECTORY "${PROJECT_DIR}/src"
        RESULT_VARIABLE MSP_GENERATED_CHECK_RESULT
        OUTPUT_VARIABLE MSP_GENERATED_CHECK_OUTPUT
        ERROR_VARIABLE MSP_GENERATED_CHECK_ERROR
    )
    if(NOT MSP_GENERATED_CHECK_RESULT EQUAL 0)
        message(FATAL_ERROR "Generated registry is stale (${MSP_GENERATOR}): ${MSP_GENERATED_CHECK_ERROR}")
    endif()
endforeach()
file(GLOB EPD_CATALOG_GENERATED CONFIGURE_DEPENDS "${PROJECT_DIR}/src/main/epd/generated/*.inc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_DIR}/src/config/panels.json"
    "${PROJECT_DIR}/src/tools/generate_panel_catalog.py"
    "${PROJECT_DIR}/src/tools/epd_sources.py"
    "${PROJECT_DIR}/src/config/canvas_icons.json"
    "${PROJECT_DIR}/src/tools/generate_canvas_icons.py"
    "${PROJECT_DIR}/src/main/canvas_icons.h"
    "${PROJECT_DIR}/src/web/board.html"
    "${PROJECT_DIR}/src/web/ui.js"
    "${PROJECT_DIR}/src/web/image_processor.js"
    "${PROJECT_DIR}/src/main/epd.h"
    "${PROJECT_DIR}/src/main/Kconfig.projbuild"
    "${PROJECT_DIR}/src/web/config.html"
    ${EPD_CATALOG_GENERATED}
)

