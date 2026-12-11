# PhageStudio EScreen app: flappybird (game)
# src/FlapPyBird/ is the upstream Python reference and contributes nothing.
#
# Single-app build:  cd apps/flappybird && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)
    project(pgs_flappybird C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(flappybird)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_src(src/flappybird_app.c)