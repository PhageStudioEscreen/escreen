# PhageStudio EScreen app: benchmark (LVGL performance test)
# Not in the default build.  The lv_font_benchmark_*.c.c files are LVGL v6
# relics, unreferenced - skipped.
#
# Single-app build:  cd apps/benchmark && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)
    project(pgs_benchmark C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

# This app calls lv_demo_widgets()/lv_demo_widgets_start_slideshow(), so its
# core library must include the LVGL demo suite (lvgl/demos/).
set(PGS_DEMOS_NEEDED 1)

pgs_app(benchmark)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_src(src/pgs_benchmark.c)
pgs_app_src_glob("assets/img_*.c")