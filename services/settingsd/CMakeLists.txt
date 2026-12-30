cmake_minimum_required(VERSION 3.19)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(pgs_settingsd C)
    enable_testing()
endif()
get_filename_component(root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(client "${root}/modules/settings_client")
set(app "${root}/apps/setting")
if(NOT TARGET pgs_settings_wire)
    add_subdirectory("${client}" "${CMAKE_BINARY_DIR}/settings-client")
endif()

set(xml "${client}/com.pgs.Settings1.xml")
set(template "${app}/resources/defaults.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${xml}" "${template}")
file(READ "${xml}" interface)
string(REPLACE "\"" "\\\"" interface "${interface}")
string(REPLACE "\n" "" interface "${interface}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/interface.h" "#define SETTINGS_XML \"${interface}\"\n")
file(READ "${template}" defaults)
string(JSON defaults SET "${defaults}" schema_version 1)
string(JSON defaults SET "${defaults}" display dim_timeout 30)
string(JSON defaults SET "${defaults}" display off_timeout 300)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/defaults.json" "${defaults}\n")

add_executable(pgs-settingsd dbus/server.c config/config.c config/store.c
    "${root}/utils/pgs_mount.c" "${root}/utils/pgs_wake.c" display/panel.c display/activity.c display/monitor.c display/display.c display/guard.c
    keyboard/keyboard.c keyboard/stream.c "${app}/src/backend/common/hid_reports.c"
    "${app}/src/backend/common/uart_hid.c" "${app}/src/backend/common/hid_transport.c"
    "${app}/src/core/battery_config.c" "${app}/src/core/mic_config.c")
target_include_directories(pgs-settingsd PRIVATE config display keyboard "${root}/utils" "${app}/src" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(pgs-settingsd PRIVATE pgs_settings_wire)
target_compile_options(pgs-settingsd PRIVATE -Wall -Wextra -Werror)
if(STAGING_DIR)
    target_include_directories(pgs-settingsd PRIVATE "${STAGING_DIR}/usr/include/cjson")
    target_link_libraries(pgs-settingsd PRIVATE cjson)
    install(TARGETS pgs-settingsd DESTINATION sbin COMPONENT settingsd)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/defaults.json" DESTINATION /etc/pgs COMPONENT settingsd)
    install(FILES "${app}/resources/config.json" DESTINATION /etc/pgs RENAME hardware.json COMPONENT settingsd)
    install(FILES dbus/com.pgs.Settings1.conf DESTINATION /etc/dbus-1/system.d COMPONENT settingsd)
    install(PROGRAMS S31pgs-settingsd DESTINATION /etc/init.d COMPONENT settingsd)
else()
    target_include_directories(pgs-settingsd PRIVATE "${root}/modules/cjson")
    target_sources(pgs-settingsd PRIVATE "${root}/modules/cjson/cJSON.c")
    target_link_libraries(pgs-settingsd PRIVATE m)
endif()

if(NOT STAGING_DIR AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_test(NAME proxy_transport COMMAND /usr/bin/python3 -I -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_proxy_transport.py")
    file(GLOB_RECURSE controllers CONFIGURE_DEPENDS "${app}/src/menus/page.c" "${app}/src/menus/controller.c")
    file(GLOB common CONFIGURE_DEPENDS "${app}/src/backend/common/*.c")
    add_executable(test_device tests/test_device.c "${app}/src/settings_model.c"
        "${app}/src/core/catalog.c" "${app}/src/core/ipv4.c" "${app}/src/backend/device/device.c" "${app}/src/backend/device/about.c"
        ${common} ${controllers} "${root}/modules/cjson/cJSON.c" "${root}/utils/pgs_paths.c")
    target_include_directories(test_device PRIVATE "${app}/src" "${root}/utils" "${root}/modules/cjson")
    target_compile_definitions(test_device PRIVATE PGS_SETTING_TESTS_ONLY=1 PC_SIM=1)
    target_compile_options(test_device PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(test_device PRIVATE pgs_settings m pthread)
    add_executable(test_keyboard_live tests/test_keyboard_live.c "${root}/utils/pgs_wake.c"
        "${root}/apps/keyboard/src/keyboard_hidraw.c" "${root}/apps/keyboard/src/keyboard_batch.c")
    target_include_directories(test_keyboard_live PRIVATE "${root}/utils" "${root}/apps/keyboard/src")
    target_compile_options(test_keyboard_live PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(test_keyboard_live PRIVATE pgs_settings)
    add_test(NAME settings_service COMMAND dbus-run-session -- python3
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.py" "$<TARGET_FILE:pgs-settingsd>" "$<TARGET_FILE:test_device>"
        "${CMAKE_CURRENT_BINARY_DIR}/defaults.json" "${app}/resources/config.json")
    set_tests_properties(settings_service PROPERTIES TIMEOUT 120)
    add_executable(test_display tests/test_display.c display/display.c display/panel.c display/activity.c display/monitor.c
        "${app}/src/backend/common/hid_reports.c"
        "${app}/src/backend/device/about.c" "${app}/src/backend/common/storage.c"
        "${root}/utils/pgs_mount.c" "${root}/utils/pgs_wake.c" "${root}/utils/pgs_paths.c" "${root}/modules/cjson/cJSON.c")
    target_include_directories(test_display PRIVATE config display "${app}/src" "${root}/utils" "${root}/modules/cjson")
    target_compile_definitions(test_display PRIVATE PGS_SETTING_TESTS_ONLY=1 PC_SIM=1)
    target_compile_options(test_display PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(test_display PRIVATE pgs_settings_wire m)
    add_test(NAME display_contract COMMAND test_display)
    add_executable(test_keyboard tests/test_keyboard.c keyboard/stream.c "${root}/utils/pgs_wake.c")
    target_include_directories(test_keyboard PRIVATE keyboard "${root}/utils")
    target_compile_options(test_keyboard PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(test_keyboard PRIVATE pgs_settings_wire)
    add_test(NAME keyboard_contract COMMAND test_keyboard)
endif()

# Explicit, non-installed test utility: BusyBox images do not ship gdbus,
# and dbus-send cannot construct the Apply dictionary of variants.
add_executable(settings-probe EXCLUDE_FROM_ALL tests/probe.c)
target_link_libraries(settings-probe PRIVATE pgs_settings)
target_compile_options(settings-probe PRIVATE -Wall -Wextra -Werror)

# Deliberately not installed; only the 191 can run the nonzero step test.
add_executable(settings-panel-check EXCLUDE_FROM_ALL tests/panel_check.c display/panel.c)
target_include_directories(settings-panel-check PRIVATE display)
target_link_libraries(settings-panel-check PRIVATE pgs_settings_wire)
target_compile_options(settings-panel-check PRIVATE -Wall -Wextra -Werror)
if(STAGING_DIR)
    target_include_directories(settings-panel-check PRIVATE "${STAGING_DIR}/usr/include/cjson")
    target_link_libraries(settings-panel-check PRIVATE cjson)
else()
    target_include_directories(settings-panel-check PRIVATE "${root}/modules/cjson")
    target_sources(settings-panel-check PRIVATE "${root}/modules/cjson/cJSON.c")
    target_link_libraries(settings-panel-check PRIVATE m)
endif()

if(TARGET test_display)
    add_dependencies(test_display settings-panel-check)
endif()
