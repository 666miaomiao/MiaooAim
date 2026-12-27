cmake_minimum_required(VERSION 3.19)

# 在仓库根目录运行 idf.py build，生成融合版固件。
# 启动代码在 src/main/app_main.c，设备网页在 src/web/。
# version.json 的 version 决定固件版本，详细步骤见 docs/RELEASE.md。
# 构建输出 build/epaper_uploader.bin 是应用分段，不能当作整包写到 0x0。
set(msp_edition_file "${CMAKE_CURRENT_LIST_DIR}/src/config/edition.txt")
file(READ "${msp_edition_file}" MSP_EDITION)
string(STRIP "${MSP_EDITION}" MSP_EDITION)
if(NOT MSP_EDITION STREQUAL "all")
    message(FATAL_ERROR "Use the matching community branch for this panel catalog")
endif()
set(msp_version_file "${CMAKE_CURRENT_LIST_DIR}/version.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${msp_version_file}")
file(READ "${msp_version_file}" msp_manifest)
string(JSON PROJECT_VER GET "${msp_manifest}" version)
if(NOT PROJECT_VER MATCHES "^([1-9][0-9]?)[.](0|[1-9][0-9]?)[.](0|[1-9][0-9]?)$")
    message(FATAL_ERROR "version.json requires major.minor.patch (major 1..99, minor/patch 0..99, no leading zeros)")
endif()
math(EXPR MSP_BUILD_NUMBER "200000001+${CMAKE_MATCH_1}*1000000+${CMAKE_MATCH_2}*10000+${CMAKE_MATCH_3}*100")

# Fresh source archives do not include the local sdkconfig file. Without an
# explicit target, ESP-IDF defaults to esp32 and then S3-only GPIO/USB headers
# fail later during compilation.
if(NOT DEFINED IDF_TARGET)
    set(IDF_TARGET "esp32s3")
endif()

set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/src/main")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
message(STATUS "MiaooAim community panels=${MSP_EDITION} update=USB version=${PROJECT_VER} build=${MSP_BUILD_NUMBER}")
idf_build_set_property(DEPENDENCIES_LOCK "src/config/dependencies.lock")
project(epaper_uploader)
idf_build_get_property(msp_app_version PROJECT_VER)
if(CONFIG_APP_EXCLUDE_PROJECT_VER_VAR OR NOT msp_app_version STREQUAL PROJECT_VER)
    message(FATAL_ERROR "ESP-IDF application version must match ${PROJECT_VER}. Disable CONFIG_APP_PROJECT_VER_FROM_CONFIG and CONFIG_APP_EXCLUDE_PROJECT_VER_VAR in menuconfig.")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${msp_edition_file}")
include("${PROJECT_DIR}/src/cmake/sdk_security.cmake")

# Generate compressed representations and their identity validators from the Web sources.
idf_build_get_property(msp_http_python PYTHON)
set(msp_http_generated_dir "${CMAKE_BINARY_DIR}/generated-http")
execute_process(
    COMMAND "${msp_http_python}" "${PROJECT_DIR}/src/tools/generate_http_assets.py"
        --out "${msp_http_generated_dir}/http_static_generated.inc"
    RESULT_VARIABLE msp_http_asset_result
    OUTPUT_QUIET ERROR_VARIABLE msp_http_asset_error)
if(NOT msp_http_asset_result EQUAL 0)
    message(FATAL_ERROR "HTTP asset generation failed: ${msp_http_asset_error}")
endif()
idf_component_get_property(msp_http_main main COMPONENT_LIB)
target_include_directories(${msp_http_main} BEFORE PRIVATE "${msp_http_generated_dir}")
file(GLOB msp_http_asset_inputs CONFIGURE_DEPENDS
    "${PROJECT_DIR}/src/web/*.html" "${PROJECT_DIR}/src/web/*.js"
    "${PROJECT_DIR}/src/web/*.css" "${PROJECT_DIR}/src/web/*.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_DIR}/src/tools/generate_http_assets.py"
    "${PROJECT_DIR}/src/main/CMakeLists.txt" ${msp_http_asset_inputs})

set(FONTFS_DIR "${PROJECT_DIR}/src/spiffs_image")
set(OPEN_FONT_DIR "${PROJECT_DIR}/src/tools/fonts/noto")
set(OPEN_FONT_READY "${OPEN_FONT_DIR}/.fonts-ready")
set(FONTFS_FONT24 "${FONTFS_DIR}/fonts/cjk24.mef")
set(FONTFS_FONT32 "${FONTFS_DIR}/fonts/cjk32.mef")
set(ALMANAC_DIR "${PROJECT_DIR}/src/tools/almanac")
set(ALMANAC_FONT_DIR "${PROJECT_DIR}/src/tools/fonts/almanac")
set(ALMANAC_STATIC_FONT "${ALMANAC_FONT_DIR}/AlmanacSans700.ttf")
idf_build_get_property(python PYTHON)
add_custom_command(
    OUTPUT "${ALMANAC_STATIC_FONT}" "${ALMANAC_FONT_DIR}/NotoSansSC-VF.ttf"
           "${ALMANAC_FONT_DIR}/OFL.txt" "${ALMANAC_FONT_DIR}/font-source.json"
    COMMAND ${python} "${PROJECT_DIR}/src/tools/fetch_almanac_font.py" --out-dir "${ALMANAC_FONT_DIR}"
    DEPENDS "${PROJECT_DIR}/src/tools/fetch_almanac_font.py" "${PROJECT_DIR}/src/tools/gen_ext_font.py"
            "${ALMANAC_DIR}/characters.txt" "${ALMANAC_DIR}/native-characters.txt"
    WORKING_DIRECTORY "${PROJECT_DIR}"
    COMMENT "Preparing pinned OFL Noto Sans SC 700 almanac-only subset"
)
add_custom_command(
    OUTPUT "${OPEN_FONT_READY}"
    COMMAND ${python} "${PROJECT_DIR}/src/tools/fetch_open_fonts.py"
            --out-dir "${OPEN_FONT_DIR}"
    DEPENDS
        "${PROJECT_DIR}/src/tools/fetch_open_fonts.py"
    WORKING_DIRECTORY "${PROJECT_DIR}"
    COMMENT "Fetching OFL-licensed fonts for bitmap generation"
)
add_custom_command(
    OUTPUT "${FONTFS_FONT24}" "${FONTFS_FONT32}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${FONTFS_DIR}/fonts"
    COMMAND ${CMAKE_COMMAND} -E rm -f "${FONTFS_DIR}/fonts/cjk16.mef"
    COMMAND ${CMAKE_COMMAND} -E rm -f "${FONTFS_DIR}/fonts/cjk48.mef"
    COMMAND ${python} "${PROJECT_DIR}/src/tools/gen_ext_font.py"
            --size 24
            --out "${FONTFS_FONT24}"
            --set gb2312
            --extra-file "${ALMANAC_DIR}/characters.txt"
            --require-open-fonts
            --threshold 110
            --cjk-stroke 0
            --quiet
    COMMAND ${python} "${PROJECT_DIR}/src/tools/gen_ext_font.py"
            --size 32
            --out "${FONTFS_FONT32}"
            --set gb2312
            --extra-file "${ALMANAC_DIR}/characters.txt"
            --require-open-fonts
            --threshold 118
            --cjk-stroke 0
            --quiet
    DEPENDS
        "${OPEN_FONT_READY}"
        "${PROJECT_DIR}/src/tools/gen_ext_font.py"
        "${PROJECT_DIR}/src/tools/gen_font.py"
        "${PROJECT_DIR}/src/tools/font_extra_chars.txt"
        "${ALMANAC_DIR}/characters.txt"
    WORKING_DIRECTORY "${PROJECT_DIR}"
    COMMENT "Generating 24/32px LXGW 975 Yuan CJK fonts for fontfs"
)
add_custom_command(
    OUTPUT "${FONTFS_DIR}/fonts/almanac16.mef" "${FONTFS_DIR}/fonts/almanac48.mef"
    COMMAND ${python} "${PROJECT_DIR}/src/tools/gen_ext_font.py"
            --size 16 --chars-file "${ALMANAC_DIR}/characters.txt"
            --extra-file "${ALMANAC_DIR}/native-characters.txt"
            --out "${FONTFS_DIR}/fonts/almanac16.mef" --require-open-fonts --threshold 110 --quiet
    COMMAND ${python} "${PROJECT_DIR}/src/tools/gen_ext_font.py"
            --size 48 --chars-file "${ALMANAC_DIR}/large-characters.txt"
            --out "${FONTFS_DIR}/fonts/almanac48.mef" --require-open-fonts --threshold 118 --quiet
    DEPENDS "${OPEN_FONT_READY}" "${PROJECT_DIR}/src/tools/gen_ext_font.py"
            "${ALMANAC_DIR}/characters.txt" "${ALMANAC_DIR}/large-characters.txt"
            "${ALMANAC_DIR}/native-characters.txt"
    WORKING_DIRECTORY "${PROJECT_DIR}"
)
add_custom_command(
    OUTPUT "${FONTFS_DIR}/almanac.bin"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ALMANAC_DIR}/almanac.bin" "${FONTFS_DIR}/almanac.bin"
    DEPENDS "${ALMANAC_DIR}/almanac.bin"
)
add_custom_target(fontfs_font DEPENDS
    "${FONTFS_FONT24}"
    "${FONTFS_FONT32}"
    "${FONTFS_DIR}/fonts/almanac16.mef" "${FONTFS_DIR}/fonts/almanac48.mef"
    "${FONTFS_DIR}/almanac.bin"
    "${FONTFS_DIR}/fonts/alm16.mef" "${FONTFS_DIR}/fonts/alm24.mef"
    "${FONTFS_DIR}/fonts/alm32.mef" "${FONTFS_DIR}/fonts/alm48.mef"
    "${FONTFS_DIR}/fonts/almanac84.mef"
    "${FONTFS_DIR}/fonts/almanac-preview.ttf"
    "${FONTFS_DIR}/fonts/almanac-metrics.json"
    "${FONTFS_DIR}/fonts/almanac-manifest.json"
    "${FONTFS_DIR}/fonts/alm-OFL.txt"
)
add_custom_command(
    OUTPUT "${FONTFS_DIR}/fonts/alm16.mef" "${FONTFS_DIR}/fonts/alm24.mef"
           "${FONTFS_DIR}/fonts/alm32.mef" "${FONTFS_DIR}/fonts/alm48.mef"
           "${FONTFS_DIR}/fonts/almanac84.mef" "${FONTFS_DIR}/fonts/almanac-preview.ttf"
           "${FONTFS_DIR}/fonts/almanac-metrics.json"
           "${FONTFS_DIR}/fonts/almanac-manifest.json"
           "${FONTFS_DIR}/fonts/alm-OFL.txt"
    COMMAND ${python} "${PROJECT_DIR}/src/tools/gen_almanac_assets.py" --out "${FONTFS_DIR}/fonts"
    DEPENDS "${ALMANAC_STATIC_FONT}" "${ALMANAC_FONT_DIR}/OFL.txt"
            "${ALMANAC_FONT_DIR}/font-source.json" "${PROJECT_DIR}/src/tools/gen_almanac_assets.py"
            "${PROJECT_DIR}/src/tools/fetch_almanac_font.py" "${ALMANAC_DIR}/characters.txt"
            "${ALMANAC_DIR}/native-characters.txt"
    WORKING_DIRECTORY "${PROJECT_DIR}"
)
spiffs_create_partition_image(fontfs "${FONTFS_DIR}"
    FLASH_IN_PROJECT
    DEPENDS fontfs_font
)
