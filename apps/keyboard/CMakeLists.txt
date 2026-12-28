# PhageStudio EScreen app: keyboard (virtual keyboard)
#
# Single-app build:  cd apps/keyboard && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.19)
if(NOT DEFINED PGS_CONFIG_INCLUDED)
    project(pgs_keyboard C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(keyboard)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_inc(src/widgets)

pgs_app_src(
    src/pgs_app_keyboard.c
    src/keyboard_params.c
    src/keycode_params.c
    src/keycap_colors.c
    src/keyboard_hidraw.c
    src/keyboard_batch.c
    src/pgs_anim.c
)
pgs_app_src_glob("src/widgets/*.c")
pgs_app_src_glob("assets/*.c")
if(STAGING_DIR AND NOT PC_SIM)
    if(NOT TARGET pgs_settings)
        add_subdirectory(../../modules/settings_client "${CMAKE_BINARY_DIR}/settings-client")
    endif()
    pgs_app_inc(../setting/src)
    pgs_app_src(../setting/src/backend/common/uart_hid.c ../setting/src/backend/common/hid_reports.c
                ../setting/src/backend/common/hid_transport.c)
    target_link_libraries(pgs_keyboard pgs_settings)
endif()

# Host-only regression tests. Never add it to an app bundle or a device build.
if(PC_SIM)
    add_executable(test_keyboard_params EXCLUDE_FROM_ALL tests/test_params.c src/keyboard_params.c src/pgs_anim.c)
    target_include_directories(test_keyboard_params PRIVATE ${PGS_BASE_INCLUDES} src)
    target_compile_options(test_keyboard_params PRIVATE ${PGS_C_FLAGS} -UNDEBUG)
    target_link_libraries(test_keyboard_params PRIVATE $<TARGET_PROPERTY:pgs_keyboard,LINK_LIBRARIES>)

    # Exercise the device reader with packet sockets and a fake settings client.
    # Do not link either real transport or require GLib for normal PC builds.
    pkg_check_modules(KEYBOARD_GLIB QUIET IMPORTED_TARGET glib-2.0)
    if(KEYBOARD_GLIB_FOUND)
        add_executable(test_keyboard_feed EXCLUDE_FROM_ALL
            tests/test_feed.c src/keyboard_hidraw.c src/keyboard_batch.c)
        target_include_directories(test_keyboard_feed PRIVATE
            src ../setting/src ../../utils ../../modules/settings_client)
        target_compile_options(test_keyboard_feed PRIVATE -Wall -Wextra -Werror -UNDEBUG)
        target_link_libraries(test_keyboard_feed PRIVATE PkgConfig::KEYBOARD_GLIB)
    endif()
endif()
