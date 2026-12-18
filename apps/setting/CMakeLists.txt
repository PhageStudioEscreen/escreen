# PhageStudio EScreen: system settings
cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)
    project(pgs_setting C)
    option(PGS_SETTING_TESTS_ONLY "Build headless settings tests without LVGL" OFF)
    if(NOT PGS_SETTING_TESTS_ONLY)
        list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
        include(pgs-config)
    endif()
endif()

# A single link-time provider. Do not recursively collect other backends.
set(PGS_SETTING_BACKEND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/backend/mock"
    CACHE PATH "Directory containing the settings backend implementation")
file(GLOB setting_provider CONFIGURE_DEPENDS "${PGS_SETTING_BACKEND_DIR}/*.c")
if(NOT setting_provider)
    message(FATAL_ERROR "No settings backend in ${PGS_SETTING_BACKEND_DIR}")
endif()
file(GLOB_RECURSE setting_pages CONFIGURE_DEPENDS
    "src/menus/page.c" "src/menus/controller.c")
set(setting_model src/settings_model.c src/core/catalog.c src/core/ipv4.c ${setting_pages})

if(PGS_SETTING_TESTS_ONLY AND NOT DEFINED PGS_CORE_LIB_FOR_APP)
    enable_testing()
    add_executable(test_setting ../../sim/tools/test_setting.c ${setting_model} ${setting_provider})
    add_executable(test_setting_bluetooth ../../sim/tools/test_setting_bluetooth.c ${setting_model} ${setting_provider})
    add_executable(test_setting_usb ../../sim/tools/test_setting_usb.c ${setting_model} ${setting_provider})
    # Intentionally link a second implementation, without any mock objects.
    add_executable(test_setting_backend ../../sim/tools/test_setting_backend.c ${setting_model})
    foreach(test IN ITEMS test_setting test_setting_bluetooth test_setting_usb test_setting_backend)
        target_include_directories(${test} PRIVATE src)
        target_compile_options(${test} PRIVATE -std=gnu99 -Wall -Wextra -Werror -UNDEBUG)
        add_test(NAME ${test} COMMAND ${test})
    endforeach()
    set_tests_properties(test_setting_bluetooth PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    return()
endif()

file(GLOB_RECURSE setting_views CONFIGURE_DEPENDS "src/ui/*.c" "src/menus/view.c")
pgs_app(setting)
pgs_app_inc(src)
pgs_app_src(main.c src/pgs_app_setting.c ${setting_model} ${setting_provider} ${setting_views})
