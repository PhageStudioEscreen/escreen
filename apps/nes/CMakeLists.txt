# PhageStudio EScreen app: nes (NES emulator)
#
# Single-app build:  cd apps/nes && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)
    project(pgs_nes C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(nes)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_inc(nes_lib assets)

pgs_app_def(
    LV_USE_100ASK_NES=1
    LV_100ASK_NES_PLATFORM_POSIX=1
    LV_COLOR_DEPTH=32
)

# app code + compiled-in icons
pgs_app_src(src/nes_app.c)
pgs_app_src_glob("assets/*.c")

# NES emulator core (upstream InfoNES sources)
pgs_app_src_glob("nes_lib/*.c")
pgs_app_src_glob("nes_lib/mapper/*.c")