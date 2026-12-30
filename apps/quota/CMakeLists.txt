# PhageStudio EScreen app: Quota
# Not in the default build.
#
# Single-app build:  cd apps/quota && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.19)
if(NOT DEFINED PGS_CONFIG_INCLUDED)
    project(pgs_quota C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(quota)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_src(src/pgs_app_quota.c)
pgs_app_src(src/source.c)
pgs_app_src(src/alert.c)
pgs_app_src(src/preferences.c)
pgs_app_src(src/panels.c)
