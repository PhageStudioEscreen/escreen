# PhageStudio EScreen app: template (starter template for new apps)
# Not in the default build.
#
# Single-app build:  cd apps/template && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)
    project(pgs_template C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(template)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_src(src/pgs_app_template.c)