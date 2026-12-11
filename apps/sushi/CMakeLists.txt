# PhageStudio EScreen app: sushi (game)
# Magic-Sushi-SDL1/SDL2.c are upstream SDL reference shells - not compiled;
# only Magic-Sushi-Engine.c is part of the embedded app.
#
# Single-app build:  cd apps/sushi && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)
    project(pgs_sushi C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(sushi)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_inc(src/Magic-Sushi)
pgs_app_def(_536x240)

pgs_app_src(
    src/sushi_app.c
    src/Magic-Sushi/Magic-Sushi-Engine.c
)