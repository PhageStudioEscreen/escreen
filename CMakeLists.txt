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

cmake_minimum_required(VERSION 3.13)
project(pgs_escreen C)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(pgs-config)

# ---- applications to build (override with -DPGS_APPS="nes sushi") -------------
set(PGS_APPS "menu;helloworld;keyboard;setting;flappybird;sushi;nes"
    CACHE STRING "Applications to build (space-separated names)")
string(REPLACE " " ";" PGS_APPS "${PGS_APPS}")
set(PGS_APPS "${PGS_APPS}" CACHE STRING "" FORCE)

# ---- group apps by the content of their lv_conf_self.h -------------------------
# Each distinct configuration gets one representative app (the first seen);
# apps with a byte-identical lv_conf_self.h share one core library.
foreach(app IN LISTS PGS_APPS)
    set(_conf "${CMAKE_CURRENT_SOURCE_DIR}/apps/${app}/src/lv_conf_self.h")
    if(EXISTS "${_conf}")
        file(READ "${_conf}" _content)
    else()
        set(_content "")
    endif()
    string(MD5 _md5 "${_content}")
    set(PGS_APP_MD5_${app} "${_md5}")
    if(NOT DEFINED PGS_CORE_REP_${_md5})
        set(PGS_CORE_REP_${_md5} "${app}")
        list(APPEND PGS_CORE_MD5S "${_md5}")
    endif()
endforeach()

# ---- process all selected applications -----------------------------------------
# Each app declares its own sources and links against its group's core library.
# A group with only ONE app gets a STATIC core (no benefit from sharing, and
# the result is a self-contained single binary); shared groups get a .so.
foreach(app IN LISTS PGS_APPS)
    set(_rep "${PGS_CORE_REP_${PGS_APP_MD5_${app}}}")
    set(PGS_CORE_LIB_FOR_APP "pgs_core_${_rep}")
    set(PGS_CORE_STATIC_FOR_APP 0)
    # count how many built apps belong to this configuration group
    set(_members 0)
    foreach(other IN LISTS PGS_APPS)
        if(PGS_APP_MD5_${other} STREQUAL PGS_APP_MD5_${app})
            math(EXPR _members "${_members} + 1")
        endif()
    endforeach()
    if(_members EQUAL 1)
        set(PGS_CORE_STATIC_FOR_APP 1)
    endif()
    add_subdirectory("apps/${app}")
endforeach()

# ---- one core library per unique LVGL configuration ----------------------------
get_property(PGS_DEMOS_APPS GLOBAL PROPERTY PGS_DEMOS_APPS)
foreach(_md5 IN LISTS PGS_CORE_MD5S)
    set(_rep "${PGS_CORE_REP_${_md5}}")
    set(_demos)
    set(_static)
    set(_count 0)
    foreach(app IN LISTS PGS_APPS)
        if(PGS_APP_MD5_${app} STREQUAL _md5)
            math(EXPR _count "${_count} + 1")
            if(app IN_LIST PGS_DEMOS_APPS)
                set(_demos DEMOS)
            endif()
        endif()
    endforeach()
    if(_count EQUAL 1)
        set(_static STATIC)
    endif()
    pgs_core_create("${_rep}" ${_demos} ${_static})
endforeach()

# ---- X11 keyboard layout data ----------------------------------------------------
if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/xkb")
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/xkb" DESTINATION share/X11)
endif()

# ---- configure-time summary -------------------------------------------------------
message(STATUS "pgs_escreen:")
message(STATUS "  STAGING_DIR      = ${STAGING_DIR}")
message(STATUS "  apps to build    = ${PGS_APPS}")
foreach(_md5 IN LISTS PGS_CORE_MD5S)
    set(_rep "${PGS_CORE_REP_${_md5}}")
    set(_members)
    foreach(app IN LISTS PGS_APPS)
        if(PGS_APP_MD5_${app} STREQUAL _md5)
            list(APPEND _members "${app}")
        endif()
    endforeach()
    message(STATUS "  core pgs_core_${_rep} (rep=${_rep}) <- ${_members}")
endforeach()