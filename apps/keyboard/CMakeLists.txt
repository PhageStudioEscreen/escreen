# PhageStudio EScreen app: keyboard (virtual keyboard)
#
# Single-app build:  cd apps/keyboard && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)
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
    src/pgs_anim.c
)
pgs_app_src_glob("src/widgets/*.c")
pgs_app_src_glob("assets/*.c")