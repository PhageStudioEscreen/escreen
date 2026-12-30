# =============================================================================
#  PhageStudio EScreen - unified CMake build
#
#  Helper functions live in cmake/cmake-ext.cmake, environment/project setup
#  in cmake/pgs-config.cmake.  Each app has its own apps/<app>/CMakeLists.txt
#  which declares its own sources; shared code lives in modules/ and utils/,
#  each directory declaring its own sources too.
#
#  Building a single application:
#    * via the wrapper:   make nes            (configures only `nes`)
#    * cmake target:      cmake --build build --target pgs_nes
#    * fully standalone:  cd apps/nes && cmake -B build . && cmake --build build
#
#  Cross build (what the Buildroot package / wrapper Makefile does):
#    make CC=<cross-gcc> STAGING_DIR=<buildroot staging> PREFIX=/usr
# =============================================================================

cmake_minimum_required(VERSION 3.19)
project(pgs_escreen C)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(pgs-config)

option(PGS_BUILD_SETTINGSD "Build the system settings daemon separately from app bundles" OFF)
if(PGS_BUILD_SETTINGSD)
    add_subdirectory(services/settingsd)
    add_subdirectory(services/session)
    add_subdirectory(services/radio)
endif()

# Firmware selection is independent of the CI/release catalog and of
# explicit single-app builds. Never cache the resolved manifest contents.
option(PGS_PREINSTALL "Build the firmware apps selected by preinstall.json" OFF)
if(PGS_PREINSTALL)
    include(pgs-preinstall)
    pgs_preinstall_apps(PGS_APPS)
else()
    set(PGS_APPS "menu;helloworld;keyboard;setting;flappybird;sushi;nes"
        CACHE STRING "Applications to build (space-separated names)")
    string(REPLACE " " ";" PGS_APPS "${PGS_APPS}")
endif()

# Each app requests its own exact version and LVGL profile. The first consumer
# creates that shared target; later consumers link the identical target.
foreach(app IN LISTS PGS_APPS)
    add_subdirectory("apps/${app}")
endforeach()

# The built-in publisher's public key is part of the system, not an app
# resource or a file retrieved from the release that it authenticates.
install(PROGRAMS tools/pgs-pkg DESTINATION bin)
install(DIRECTORY tools/pgs_pkg DESTINATION lib/pgs/tools FILES_MATCHING PATTERN "*.py"
        PATTERN "__pycache__" EXCLUDE)
install(FILES tools/pgs_pkg/official.pub DESTINATION lib/pgs/tools/pgs_pkg
        PERMISSIONS OWNER_READ GROUP_READ WORLD_READ)

# ---- X11 keyboard layout data ----------------------------------------------------
if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/xkb")
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/xkb" DESTINATION share/X11)
endif()

# ---- configure-time summary -------------------------------------------------------
message(STATUS "pgs_escreen:")
message(STATUS "  STAGING_DIR      = ${STAGING_DIR}")
message(STATUS "  apps to build    = ${PGS_APPS}")
