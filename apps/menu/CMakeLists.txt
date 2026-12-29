# PhageStudio EScreen app: menu (launcher / desktop)
#
# Single-app build:  cd apps/menu && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.19)
if(NOT DEFINED PGS_CONFIG_INCLUDED)
    project(pgs_menu C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(menu)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_src(src/menu.c)
pgs_app_src(src/launch.c)
pgs_app_src_glob("assets/*.c")
