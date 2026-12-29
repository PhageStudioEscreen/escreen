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
