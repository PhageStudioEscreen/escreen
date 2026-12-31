# PhageStudio EScreen: system settings
cmake_minimum_required(VERSION 3.19)
if(NOT DEFINED PGS_CONFIG_INCLUDED)
    project(pgs_setting C)
    option(PGS_SETTING_TESTS_ONLY "Build headless settings tests without LVGL" OFF)
    if(NOT PGS_SETTING_TESTS_ONLY)
        list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
        include(pgs-config)
    endif()
endif()

# A single link-time provider. Do not recursively collect other backends.
set(PGS_SETTING_BACKEND_DIR "" CACHE PATH "Optional settings backend override (empty selects by platform)")
set(backend "${PGS_SETTING_BACKEND_DIR}")
if(NOT backend)
    if(STAGING_DIR AND NOT PC_SIM AND NOT PGS_SETTING_TESTS_ONLY)
        set(backend "${CMAKE_CURRENT_SOURCE_DIR}/src/backend/device")
    else()
        set(backend "${CMAKE_CURRENT_SOURCE_DIR}/src/backend/mock")
    endif()
endif()
file(GLOB setting_provider CONFIGURE_DEPENDS "${backend}/*.c")
if(NOT setting_provider)
    message(FATAL_ERROR "No settings backend in ${backend}")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/developer-registry.cmake")
setting_developer_registry(registry_c)
list(APPEND setting_provider "${registry_c}")
if(backend STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/src/backend/device" OR
   backend STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/src/backend/mock")
    file(GLOB setting_common CONFIGURE_DEPENDS "src/backend/common/*.c")
    list(REMOVE_ITEM setting_common "${CMAKE_CURRENT_SOURCE_DIR}/src/backend/common/clock_job.c")
    list(APPEND setting_provider ${setting_common} ../../utils/pgs_mount.c)
endif()
file(GLOB_RECURSE setting_pages CONFIGURE_DEPENDS
    "src/menus/page.c" "src/menus/controller.c")
set(setting_model src/backend/common/clock_job.c src/settings_model.c src/core/catalog.c src/core/ipv4.c ${setting_pages})

# The simulator shares just the canonical validator; it never links a bus client.
if(PGS_SETTING_TESTS_ONLY OR backend STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/src/backend/mock")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PROXY_GIO REQUIRED IMPORTED_TARGET gio-2.0)
    add_library(setting_proxy_validation STATIC ../../modules/settings_client/proxy_wire.c)
    target_include_directories(setting_proxy_validation PUBLIC ../../modules/settings_client)
    target_link_libraries(setting_proxy_validation PRIVATE PkgConfig::PROXY_GIO)
endif()

if(PGS_SETTING_TESTS_ONLY AND NOT DEFINED PGS_CONFIG_INCLUDED)
    enable_testing()
    add_compile_definitions(PGS_SETTING_TESTS_ONLY=1)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET glib-2.0)
    pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
    add_executable(test_setting_bluez tests/test_bluez.c src/backend/device/bluetooth.c
        src/backend/device/bluez.c src/backend/device/bluez_pair.c src/backend/device/bluez_profile.c
        src/backend/device/bluez_retry.c src/backend/device/bluez_input.c
        src/backend/device/radio_client.c ${setting_model})
    target_compile_definitions(test_setting_bluez PRIVATE PGS_BT_FIXTURE=1)
    target_link_libraries(test_setting_bluez PRIVATE PkgConfig::GIO)
    add_executable(test_setting_wlan tests/test_wlan.c src/backend/device/wlan.c
        src/backend/device/wlan_results.c src/backend/device/wlan_station.c
        src/backend/device/wlan_param.c tests/wlan_link_fixture.c ${setting_model})
    target_compile_definitions(test_setting_wlan PRIVATE PGS_WLAN_FIXTURE=1)
    target_link_libraries(test_setting_wlan PRIVATE PkgConfig::GLIB crypto)
    add_executable(test_setting ../../sim/tools/test_setting.c ${setting_model} ${setting_provider})
    add_executable(test_setting_system ../../sim/tools/test_setting_system.c ${setting_model} ${setting_provider})
    add_executable(test_setting_battery ../../sim/tools/test_setting_battery.c
        src/core/battery_config.c ${setting_model} ${setting_provider})
    add_executable(test_uart_hid ../../sim/tools/test_uart_hid.c src/backend/common/uart_hid.c
        src/backend/common/hid_reports.c src/backend/common/hid_transport.c)
    target_include_directories(test_uart_hid PRIVATE ../../utils)
    add_executable(test_setting_bluetooth ../../sim/tools/test_setting_bluetooth.c ${setting_model} ${setting_provider})
    add_executable(test_setting_usb ../../sim/tools/test_setting_usb.c ${setting_model} ${setting_provider})
    add_executable(test_setting_usb_info tests/test_usb_info.c src/backend/device/usb_info.c ${setting_model} ${setting_provider})
    target_link_libraries(test_setting_usb_info PRIVATE PkgConfig::GLIB)
    add_executable(test_setting_usb_control tests/test_usb_control.c ${setting_model} ${setting_provider})
    target_compile_definitions(test_setting_usb_control PRIVATE PC_SIM=1)
    add_executable(test_setting_proxy tests/test_proxy.c ${setting_model} ${setting_provider})
    add_executable(test_setting_clock tests/test_clock.c src/backend/device/clock_info.c
        ${setting_model} ${setting_provider})
    target_compile_definitions(test_setting_clock PRIVATE PC_SIM=1)
    target_link_libraries(test_setting_clock PRIVATE PkgConfig::GLIB)
    add_executable(test_setting_capture tests/test_capture.c src/backend/device/capture.c
        ${setting_model} ${setting_provider})
    add_executable(test_setting_feedback tests/test_feedback.c src/menus/audio/feedback/samples.c src/menus/audio/feedback/stream.c
        ${setting_model} ${setting_provider})
    add_executable(test_setting_playback tests/test_playback.c src/backend/device/playback.c
        ${setting_model} ${setting_provider})
    add_executable(test_setting_audio tests/test_audio_inventory.c src/backend/device/audio_inventory.c
        src/core/mic_config.c ${setting_model} ${setting_provider})
    target_link_libraries(test_setting_audio PRIVATE PkgConfig::GLIB)
    add_executable(test_setting_microphone ../../sim/tools/test_setting_microphone.c
        src/core/mic_config.c ${setting_model} ${setting_provider})
    add_library(setting_test_support STATIC ../../modules/cjson/cJSON.c ../../utils/pgs_paths.c)
    target_compile_definitions(setting_test_support PRIVATE PC_SIM=1)
    target_include_directories(setting_test_support PUBLIC ../../modules/cjson ../../utils)
    add_executable(test_setting_apps ../../sim/tools/test_setting_apps.c ${setting_model} ${setting_provider})
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(setting_package_driver tests/package_driver.c "${registry_c}"
        src/backend/common/apps.c src/backend/common/storage.c src/backend/common/packages.c
        src/backend/common/deploy.c src/backend/common/install_confirm.c src/backend/common/package_run.c ../../utils/pgs_mount.c)
    target_include_directories(setting_package_driver PRIVATE src ../../modules/settings_client)
    target_compile_definitions(setting_package_driver PRIVATE PC_SIM=1)
    target_compile_options(setting_package_driver PRIVATE -std=gnu99 -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(setting_package_driver PRIVATE setting_test_support m pthread)
    add_test(NAME test_setting_package_flow COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_package_flow.py" $<TARGET_FILE:setting_package_driver>)
    set_tests_properties(test_setting_package_flow PROPERTIES SKIP_RETURN_CODE 77
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../.." TIMEOUT 180)
    add_executable(setting_backup_ui tests/backup_ui.c ${setting_model} ${setting_provider})
    target_include_directories(setting_backup_ui PRIVATE src)
    target_compile_options(setting_backup_ui PRIVATE -std=gnu99 -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(setting_backup_ui PRIVATE setting_test_support setting_proxy_validation m pthread)
    add_test(NAME test_setting_backup_ui COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_backup_ui.py" $<TARGET_FILE:setting_backup_ui>)
    set_tests_properties(test_setting_backup_ui PROPERTIES TIMEOUT 30 WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../..")
    add_executable(setting_ota_ui tests/ota_ui.c ${setting_model} ${setting_provider})
    target_include_directories(setting_ota_ui PRIVATE src)
    target_compile_options(setting_ota_ui PRIVATE -std=gnu99 -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(setting_ota_ui PRIVATE setting_test_support setting_proxy_validation m pthread)
    add_test(NAME test_setting_ota_ui COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ota_ui.py" $<TARGET_FILE:setting_ota_ui>)
    set_tests_properties(test_setting_ota_ui PROPERTIES TIMEOUT 30 WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../..")
    add_executable(setting_package_ui tests/package_ui.c ${setting_model} ${setting_provider})
    target_compile_definitions(setting_package_ui PRIVATE PC_SIM=1)
    target_include_directories(setting_package_ui PRIVATE src)
    target_compile_options(setting_package_ui PRIVATE -std=gnu99 -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(setting_package_ui PRIVATE setting_test_support setting_proxy_validation m pthread)
    add_test(NAME test_setting_package_ui COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_package_ui.py" $<TARGET_FILE:setting_package_ui>)
    add_executable(test_pgs_paths ../../sim/tools/test_pgs_paths.c)
    # Intentionally link a second implementation, without any mock objects.
    add_executable(test_setting_backend ../../sim/tools/test_setting_backend.c ${setting_model})
    target_link_libraries(test_setting_backend PRIVATE pthread)
    foreach(test IN ITEMS test_setting test_setting_bluez test_setting_wlan test_setting_system test_setting_bluetooth test_setting_usb
                          test_setting_backend test_setting_usb_info test_setting_usb_control test_setting_proxy test_setting_clock test_setting_capture test_setting_feedback test_setting_playback test_setting_audio test_setting_microphone test_setting_battery test_uart_hid test_setting_apps test_pgs_paths)
        if(NOT test STREQUAL "test_setting_backend")
            target_link_libraries(${test} PRIVATE setting_test_support m pthread)
        endif()
        target_link_libraries(${test} PRIVATE setting_proxy_validation)
        target_include_directories(${test} PRIVATE src)
        target_compile_options(${test} PRIVATE -std=gnu99 -Wall -Wextra -Werror -UNDEBUG)
        add_test(NAME ${test} COMMAND ${test})
    endforeach()
    add_test(NAME test_setting_bluez_audio COMMAND test_setting_bluez --audio)
    add_test(NAME test_setting_bluez_rockchip COMMAND test_setting_bluez --rockchip)
    add_test(NAME test_setting_bluez_retry COMMAND test_setting_bluez --retry)
    add_test(NAME test_setting_bluez_retry_rockchip COMMAND test_setting_bluez --retry-rockchip)
    set_tests_properties(test_setting_bluez test_setting_bluez_audio test_setting_bluez_rockchip test_setting_bluez_retry test_setting_bluez_retry_rockchip
        PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../..")
    set_tests_properties(test_setting_bluetooth test_setting_audio test_setting_microphone PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(test_setting_apps test_setting_battery test_setting_system test_setting_clock test_setting_usb_control test_pgs_paths
        PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../..")
    return()
endif()

file(GLOB_RECURSE setting_views CONFIGURE_DEPENDS "src/ui/*.c" "src/menus/view.c")
pgs_app(setting)
if(STAGING_DIR AND NOT PC_SIM)
    # Only the device executable may request a reboot. Host tools and tests
    # must never invoke the development machine's power commands.
    target_compile_definitions(pgs_setting PRIVATE PGS_SETTING_DEVICE_POWER=1)
endif()
pgs_app_inc(src ../../modules/settings_client)
if(TARGET setting_proxy_validation)
    target_link_libraries(pgs_setting setting_proxy_validation)
endif()
pgs_app_src(main.c src/menus/audio/feedback/samples.c src/menus/audio/feedback/player.c src/menus/audio/feedback/stream.c
    src/pgs_app_setting.c src/core/mic_config.c src/core/battery_config.c
    ${setting_model} ${setting_provider} ${setting_views})

if(backend STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/src/backend/device")
    # Never probe host networking, including PC builds with a backend override.
    if(STAGING_DIR AND NOT PC_SIM)
        target_compile_definitions(pgs_setting PRIVATE PGS_SETTING_DEVICE_WLAN=1)
    endif()
    if(NOT TARGET pgs_settings)
        add_subdirectory(../../modules/settings_client "${CMAKE_BINARY_DIR}/settings-client")
    endif()
    target_link_libraries(pgs_setting pgs_settings crypto)
endif()
