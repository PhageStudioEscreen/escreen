# PhageStudio EScreen app: helloworld (media player demo)
#
# Single-app build:  cd apps/helloworld && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)
    project(pgs_helloworld C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(helloworld)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_src(src/audio_player.c src/audio_spectrum.c src/spectrum_view.c)
if(PC_SIM)
    target_link_libraries(pgs_helloworld swresample)
endif()
