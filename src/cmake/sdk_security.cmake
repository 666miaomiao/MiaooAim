# Apply the audited upstream DHCP bounds fix to this build only.
if(CONFIG_LWIP_DHCPS)
    get_filename_component(msp_src_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
    idf_build_get_property(msp_sdk_python PYTHON)
    set(msp_dhcp_overlay "${CMAKE_BINARY_DIR}/msp-sdk-fixes/dhcpserver.c")
    execute_process(
        COMMAND "${msp_sdk_python}" "${msp_src_root}/tools/sdk_security.py"
            --idf "$ENV{IDF_PATH}" --output "${msp_dhcp_overlay}"
        RESULT_VARIABLE msp_sdk_check_result OUTPUT_VARIABLE msp_sdk_check_output
        ERROR_VARIABLE msp_sdk_check_error OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT msp_sdk_check_result EQUAL 0)
        message(FATAL_ERROR "${msp_sdk_check_output}\n${msp_sdk_check_error}")
    endif()
    if(NOT msp_sdk_check_output STREQUAL "project-overlay" AND
       NOT msp_sdk_check_output STREQUAL "sdk-already-fixed")
        message(FATAL_ERROR "Unexpected DHCP security result: ${msp_sdk_check_output}")
    endif()
    # Always check the source actually selected by lwIP, including when the
    # installed SDK already contains the fix. An override component may differ.
    idf_component_get_property(msp_lwip_library lwip COMPONENT_LIB)
    get_target_property(msp_lwip_sources ${msp_lwip_library} SOURCES)
    get_target_property(msp_lwip_source_root ${msp_lwip_library} SOURCE_DIR)
    get_filename_component(msp_expected_dhcp "$ENV{IDF_PATH}/components/lwip/apps/dhcpserver/dhcpserver.c" REALPATH)
    set(msp_lwip_updated "")
    set(msp_dhcp_matches 0)
    foreach(msp_source IN LISTS msp_lwip_sources)
        string(REPLACE "\\" "/" msp_normalized_source "${msp_source}")
        if(msp_normalized_source MATCHES "(^|/)apps/dhcpserver/dhcpserver\\.c$")
            get_filename_component(msp_actual_dhcp "${msp_source}" REALPATH BASE_DIR "${msp_lwip_source_root}")
            if(NOT msp_actual_dhcp STREQUAL msp_expected_dhcp)
                message(FATAL_ERROR "Custom DHCP source requires a separate security review")
            endif()
            if(msp_sdk_check_output STREQUAL "project-overlay")
                list(APPEND msp_lwip_updated "${msp_dhcp_overlay}")
            else()
                list(APPEND msp_lwip_updated "${msp_source}")
            endif()
            math(EXPR msp_dhcp_matches "${msp_dhcp_matches}+1")
        else()
            list(APPEND msp_lwip_updated "${msp_source}")
        endif()
    endforeach()
    if(NOT msp_dhcp_matches EQUAL 1)
        message(FATAL_ERROR "Cannot identify exactly one lwIP DHCP source to verify the security fix")
    endif()
    if(msp_sdk_check_output STREQUAL "project-overlay")
        set_property(TARGET ${msp_lwip_library} PROPERTY SOURCES "${msp_lwip_updated}")
    endif()
    message(STATUS "MSP DHCP security: ${msp_sdk_check_output}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${msp_src_root}/tools/sdk_security.py"
        "${msp_src_root}/vendor/patches/esp-idf-dhcp.json"
        "${msp_src_root}/vendor/patches/esp-idf-5.5-dhcp-bounds.patch"
        "$ENV{IDF_PATH}/components/lwip/apps/dhcpserver/dhcpserver.c")
endif()
