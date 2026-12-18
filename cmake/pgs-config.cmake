# =============================================================================
#  pgs-config.cmake - PhageStudio EScreen build configuration & entry points
#
#  Included from:
#    * the top-level CMakeLists.txt (unified build), and
#    * every apps/<app>/CMakeLists.txt when configured STANDALONE
#      (cd apps/<app> && cmake -B build .), which then builds a single app.
#
#  What it does:
#    1. loads the generic helper functions from cmake/cmake-ext.cmake
#    2. locates STAGING_DIR (cross libraries/headers) and sets the compile
#       flags + external library superset
#    3. processes modules/ and utils/ CMakeLists.txt so those directories
#       declare their OWN sources via pgs_core_*() (global registry)
#    4. provides the entry-point functions used by the rest of the tree:
#
#       pgs_core_create(<group-representative-app> [DEMOS])
#           instantiate the static core library for one LVGL configuration
#           group: registry sources + LVGL tree (+ demos if DEMOS) compiled
#           with apps/<app>/src on the include path.
#
#       pgs_app(<name>)
#           call as the FIRST line of an apps/<name>/CMakeLists.txt; creates
#           the EMPTY pgs_<name> executable, links the core (own one when
#           building standalone), and adds the install rules.  The app file
#           then adds its own sources explicitly, e.g.
#               pgs_app_src(main.c)
#               pgs_app_inc(src)
# =============================================================================

if(DEFINED PGS_CONFIG_INCLUDED)
    return()
endif()
set(PGS_CONFIG_INCLUDED TRUE)

# ---- load helper functions ----------------------------------------------------
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")
include(cmake-ext)

# ---- tree root ------------------------------------------------------------------
set(PGS_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")

# ---- C standard and output layout -----------------------------------------------
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---- staging dir: target libraries/headers for cross builds ---------------------
# Normally passed via -DSTAGING_DIR=... (Buildroot); may also come from the
# STAGING_DIR environment variable.
if(NOT STAGING_DIR)
    set(STAGING_DIR "$ENV{STAGING_DIR}")
endif()

set(PGS_STAGING_INCLUDES)
set(PGS_STAGING_LINK_DIR)
if(STAGING_DIR)
    list(APPEND PGS_STAGING_INCLUDES
        "${STAGING_DIR}/usr/include/freetype2"
        "${STAGING_DIR}/usr/include/libdrm"
        "${STAGING_DIR}/usr/include/libkms"
        "${STAGING_DIR}/usr/include/cjson"
        "${STAGING_DIR}/usr/include/dbus-1.0/dbus"
        "${STAGING_DIR}/usr/include/dbus-1.0"
        "${STAGING_DIR}/usr/lib/dbus-1.0/include"
        "${STAGING_DIR}/usr/include")
    list(APPEND PGS_STAGING_LINK_DIR "${STAGING_DIR}/usr/lib")
else()
    # =====================================================================
    #  PC simulator build (no STAGING_DIR): the tree builds natively for the
    #  host with LVGL's SDL2 window driver instead of DRM. Useful for quick
    #  UI iteration without flashing. See apps/lv_conf.h (PC_SIM switches
    #  LV_USE_SDL on / LV_USE_LINUX_DRM off) and utils/pgs_lvgl_base.c.
    #
    #  Caveat: apps whose sources need host libraries that are not installed
    #  (ffmpeg for keyboard/sushi) must be excluded:  make PGS_APPS="menu"
    # =====================================================================
    message(STATUS "pgs: STAGING_DIR not set - configuring HOST (PC simulator) build with SDL2")
    set(PC_SIM ON)
endif()

# ---- compiler flags (replicate the historical Makefile settings) ----------------
set(PGS_C_FLAGS
    -Wall -Wshadow -Wundef -Wmissing-prototypes -Wno-discarded-qualifiers -Wextra
    -Wno-unused-function -Wno-error=strict-prototypes -Wpointer-arith
    -fno-strict-aliasing -Wno-error=cpp -Wuninitialized -Wmaybe-uninitialized
    -Wno-unused-parameter -Wno-missing-field-initializers -Wtype-limits
    -Wsizeof-pointer-memaccess -Wno-format-nonliteral -Wno-cast-qual -Wunreachable-code
    -Wno-switch-default -Wreturn-type -Wmultichar -Wformat-security
    -Wno-ignored-qualifiers -Wno-error=pedantic -Wno-sign-compare
    -Wno-error=missing-prototypes -Wdouble-promotion -Wclobbered -Wdeprecated
    -Wempty-body -Wshift-negative-value -Wstack-usage=2048 -Wno-unused-value
    -O3 -g0)

# PC simulator definition (must come AFTER the set() above, which replaces the
# list wholesale). apps/lv_conf.h switches LV_USE_SDL on / DRM+libinput off.
if(PC_SIM)
    list(APPEND PGS_C_FLAGS -DPC_SIM=1)
endif()

# Link option: discard shared libraries whose symbols are all unused, so the
# PGS_EXTERNAL_LIBS superset does not inflate each binary's DT_NEEDED list
# (and avoid loading ~16 .so files + their transitive deps at startup).
# NOTE: -Wl,--print-memory-usage (used by the n32h4_sdk toolchain) only prints
# something when a linker script defines MEMORY regions (MCU builds); on this
# Linux target it would emit an empty header, so the post-build size table in
# the Makefile reports text/data/bss via the toolchain's `size` instead.
set(PGS_LINK_OPTIONS -Wl,--as-needed)

# ---- PC simulator: SDL2/dbus/freetype via pkg-config, vendored cJSON ----------
# Must be evaluated BEFORE PGS_EXTERNAL_LIBS below, because the PC library
# list references ${SDL2_LIBRARIES} (expanded at set() time).
# NOTE: CMake's pkg_check_modules keeps -I paths out of *_CFLAGS_OTHER, so
# include ROOTS are appended via *_INCLUDE_DIRS instead (sources use
# <dbus/dbus.h>, so the root under /usr/include matters).
if(PC_SIM)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED sdl2)
    pkg_check_modules(DBUS REQUIRED dbus-1)
    pkg_check_modules(FREETYPE2 REQUIRED freetype2)
    # Enables the menu video background (LV_USE_FFMPEG in apps/lv_conf.h).
    # Host without libav*-dev still builds; the menu then shows the plain
    # black container as background. Install with:
    #   sudo apt install libavcodec-dev libavformat-dev libswscale-dev
    # libavutil is listed explicitly: lv_ffmpeg.c uses av_strerror from it and
    # modern --as-needed linkers require the depending lib on the command line.
    #
    # DEFAULT ON: the menu background is the looping aurora gradient video
    # (LVGL ffmpeg player). The old host-ffmpeg heap corruption (glibc
    # "corrupted double-linked list" from avcodec_flush_buffers, ffmpeg 4.4 on
    # Ubuntu 22.04) is worked around by the lvgl submodule's built-in software
    # YUV420P->BGR0 converter used when PGS_SIM_FFMPEG is defined (see the
    # lvgl bump in commit baa93bf; verified 60 s under MALLOC_CHECK_=3 and
    # clean under ASan across several loop restarts). Set OFF to opt out:
    #   cmake -DPGS_SIM_FFMPEG=OFF ...
    option(PGS_SIM_FFMPEG "Enable the LVGL ffmpeg video background in the PC simulator" ON)
    if(PGS_SIM_FFMPEG)
        pkg_check_modules(FFMPEG libavcodec libavformat libswscale libavutil)
        if(FFMPEG_FOUND)
            message(STATUS "pgs: PGS_SIM_FFMPEG=ON - PC_SIM video background enabled")
            list(APPEND PGS_C_FLAGS -DPGS_SIM_FFMPEG=1)
        else()
            message(WARNING "pgs: PGS_SIM_FFMPEG=ON but ffmpeg dev libraries were not found")
        endif()
    endif()
    list(APPEND PGS_BASE_INCLUDES ${SDL2_INCLUDE_DIRS})
    list(APPEND PGS_BASE_INCLUDES ${DBUS_INCLUDE_DIRS})
    list(APPEND PGS_BASE_INCLUDES ${FREETYPE2_INCLUDE_DIRS})
endif()

# ---- external libraries (superset; unused ones are dropped automatically) -------
# On the cross target this is a fixed superset of Buildroot staging libs; the
# linker drops the unused ones (-Wl,--as-needed). On a PC simulator build the
# set must match what is ACTUALLY installed on the host (no ffmpeg/cjson dev
# packages assumed), SDL2 comes from pkg-config.
if(NOT PC_SIM)
    set(PGS_EXTERNAL_LIBS
        m z drm input xkbcommon
        avformat avcodec avutil swscale swresample
        pthread dbus-1 png jpeg cjson freetype asound)
else()
    # vendor cJSON (modules/cjson) is compiled into the core instead of -lcjson.
    # input/drm/xkbcommon are intentionally absent: their code paths are
    # disabled by PC_SIM in lv_conf.h (SDL provides window + input) and the
    # host may not carry their -dev packages.
    set(PGS_EXTERNAL_LIBS
        m z pthread dbus-1 png jpeg freetype asound ${SDL2_LIBRARIES} ${FFMPEG_LIBRARIES})
endif()

# ---- include paths shared by every target ---------------------------------------
set(PGS_BASE_INCLUDES
    "${PGS_ROOT}"
    "${PGS_ROOT}/lvgl"
    "${PGS_ROOT}/modules"
    "${PGS_ROOT}/utils"
    ${PGS_STAGING_INCLUDES}
    ${SDL2_INCLUDE_DIRS}
    ${DBUS_INCLUDE_DIRS}
    ${FREETYPE2_INCLUDE_DIRS}
    ${FFMPEG_INCLUDE_DIRS})

if(PC_SIM)
    list(APPEND PGS_BASE_INCLUDES "${PGS_ROOT}/modules/cjson")
    # Standalone applications configure from apps/<name>, not PGS_ROOT.
    pgs_core_inc("${PGS_ROOT}/modules/cjson")
    pgs_core_src("${PGS_ROOT}/modules/cjson/cJSON.c")
endif()

# ---- collect shared sources: let modules/ and utils/ declare their own files ----
add_subdirectory("${PGS_ROOT}/modules" "${CMAKE_BINARY_DIR}/modules")
add_subdirectory("${PGS_ROOT}/utils" "${CMAKE_BINARY_DIR}/utils")

# LVGL itself is a git submodule (no CMakeLists inside) - its sources are
# recorded into the registry here.
file(GLOB_RECURSE _lvgl_all "${PGS_ROOT}/lvgl/src/*.c")
pgs_core_src(${_lvgl_all})

# Pull the registries into plain variables for core creation below.
get_property(PGS_REG_SRCS GLOBAL PROPERTY PGS_REG_SRCS)
get_property(PGS_REG_INCS GLOBAL PROPERTY PGS_REG_INCS)
get_property(PGS_REG_DEFS GLOBAL PROPERTY PGS_REG_DEFS)
get_property(PGS_REG_OPTS GLOBAL PROPERTY PGS_REG_OPTS)

# =============================================================================
#  pgs_core_create(<app> [DEMOS] [STATIC])
#
#  Creates the core library `pgs_core_<app>` for the LVGL configuration
#  represented by apps/<app> (its src/lv_conf_self.h on the include path).
#  Apps sharing a byte-identical lv_conf_self.h share one core library; the
#  top level calls this once per unique configuration.
#
#  Default is SHARED: LVGL lives in one libpgs_core_<app>.so per configuration
#  instead of being copied into every executable - less disk, and on target
#  the code pages are shared by all processes using that configuration.
#
#  With STATIC the core is linked directly into the executables instead -
#  use this for groups with only ONE app (no sharing benefit, and a
#  self-contained single binary).
# =============================================================================
function(pgs_core_create app)
    cmake_parse_arguments(ARG "DEMOS;STATIC" "" "" ${ARGN})
    if(TARGET pgs_core_${app})
        return()
    endif()

    set(_srcs ${PGS_REG_SRCS})
    if(ARG_DEMOS)
        # apps calling lv_demo_widgets() need the LVGL demo suite
        file(GLOB_RECURSE _demos "${PGS_ROOT}/lvgl/demos/*.c")
        list(APPEND _srcs ${_demos})
    endif()

    if(ARG_STATIC)
        add_library(pgs_core_${app} STATIC ${_srcs})
    else()
        add_library(pgs_core_${app} SHARED ${_srcs})
    endif()
    target_include_directories(pgs_core_${app} PRIVATE
        ${PGS_REG_INCS}
        ${PGS_BASE_INCLUDES}
        "${PGS_ROOT}/apps/${app}/src")
    if(PGS_REG_DEFS)
        target_compile_definitions(pgs_core_${app} PRIVATE ${PGS_REG_DEFS})
    endif()
    if(PGS_REG_OPTS)
        target_compile_options(pgs_core_${app} PRIVATE ${PGS_REG_OPTS})
    endif()
    target_compile_options(pgs_core_${app} PRIVATE ${PGS_C_FLAGS})

    # The library carries its own external-library dependencies (LVGL's ffmpeg
    # backend, png bridge, dbus modules ... live inside it), so the libraries
    # must be linked HERE, not only in the executables - otherwise their
    # symbols would be unresolved at runtime.
    target_link_directories(pgs_core_${app} PRIVATE ${PGS_STAGING_LINK_DIR})
    target_link_options(pgs_core_${app} PRIVATE ${PGS_LINK_OPTIONS})
    target_link_libraries(pgs_core_${app} ${PGS_EXTERNAL_LIBS})

    if(ARG_STATIC)
        # nothing to install: the core is linked into the executables
    else()
        # Install next to the executables: libpgs_core_<group>.so -> /usr/lib
        install(TARGETS pgs_core_${app} LIBRARY DESTINATION lib)
    endif()
endfunction()

# =============================================================================
#  pgs_app(<name>)
#
#  First line of every apps/<name>/CMakeLists.txt.  Creates the EMPTY
#  executable `pgs_<name>`: the app file must add its own main.c and include
#  paths explicitly, e.g.
#      pgs_app_src(main.c)
#      pgs_app_inc(src)
#  followed by any further pgs_app_*() decoration of the target.
#
#  Feature switches: an app file may `set(PGS_DEMOS_NEEDED 1)` right before
#  calling pgs_app() to request the LVGL demo suite inside its core library.
#
#  Unified build:   the parent sets PGS_CORE_LIB_FOR_APP to the name of the
#                   core library for this app's configuration group, plus
#                   PGS_CORE_STATIC_FOR_APP when that group has a single app
#                   (core linked directly, no .so).  Core libraries are
#                   created after all app directories have been processed,
#                   and linking by name is resolved at generate time.
#                   Demos requests are collected globally.
#  Standalone:      this function creates the core library immediately.
# =============================================================================
function(pgs_app app)
    set(app_dir "${PGS_ROOT}/apps/${app}")

    set(PGS_APP_TARGET "pgs_${app}")
    set_property(GLOBAL PROPERTY PGS_CURRENT_APP_TARGET "${PGS_APP_TARGET}")
    # empty target: main.c and include dirs are declared explicitly by the
    # app's own CMakeLists via pgs_app_src()/pgs_app_inc()
    add_executable(${PGS_APP_TARGET} "")

    target_include_directories(${PGS_APP_TARGET} PRIVATE
        ${PGS_BASE_INCLUDES})
    target_compile_options(${PGS_APP_TARGET} PRIVATE ${PGS_C_FLAGS})
    target_link_options(${PGS_APP_TARGET} PRIVATE ${PGS_LINK_OPTIONS})
    target_link_directories(${PGS_APP_TARGET} PRIVATE ${PGS_STAGING_LINK_DIR})

    if(DEFINED PGS_DEMOS_NEEDED AND PGS_DEMOS_NEEDED)
        # record so the unified-build core creation can include lvgl/demos/
        set_property(GLOBAL APPEND PROPERTY PGS_DEMOS_APPS "${app}")
    endif()

    if(DEFINED PGS_CORE_LIB_FOR_APP)
        # unified build: link by name (core target created right after this).
        # Static groups need the target resolved explicitly ($<TARGET_NAME:...>)
        # - a bare "pgs_core_x" string would otherwise become a -lpgs_core_x
        # linker flag and fail, because no such shared/static file is named
        # libpgs_core_x at link time.
        if(DEFINED PGS_CORE_STATIC_FOR_APP AND PGS_CORE_STATIC_FOR_APP)
            target_link_libraries(${PGS_APP_TARGET}
                "$<TARGET_NAME:${PGS_CORE_LIB_FOR_APP}>" ${PGS_EXTERNAL_LIBS})
        else()
            target_link_libraries(${PGS_APP_TARGET}
                ${PGS_CORE_LIB_FOR_APP} ${PGS_EXTERNAL_LIBS})
        endif()
    else()
        # standalone build: create this app's core now (only this app compiles)
        if(DEFINED PGS_DEMOS_NEEDED AND PGS_DEMOS_NEEDED)
            pgs_core_create("${app}" DEMOS)
        else()
            pgs_core_create("${app}")
        endif()
        target_link_libraries(${PGS_APP_TARGET}
            "pgs_core_${app}" ${PGS_EXTERNAL_LIBS})
    endif()

    # ---- install rules ---------------------------------------------------------
    install(TARGETS ${PGS_APP_TARGET} RUNTIME DESTINATION bin)

    if(EXISTS "${app_dir}/base/com.pgsapp.${app}.service")
        install(FILES "${app_dir}/base/com.pgsapp.${app}.service"
                DESTINATION share/dbus-1/services)
    endif()

    if(app STREQUAL "menu")
        set(_app_share "share/pgs/menu")
    else()
        set(_app_share "share/pgs/apps/${app}")
    endif()

    set(_install_files)
    if(EXISTS "${app_dir}/base/icon.png")
        list(APPEND _install_files "${app_dir}/base/icon.png")
    endif()
    if(EXISTS "${app_dir}/base/info.json")
        list(APPEND _install_files "${app_dir}/base/info.json")
    endif()
    if(_install_files)
        install(FILES ${_install_files} DESTINATION "${_app_share}")
    endif()
    if(IS_DIRECTORY "${app_dir}/resources")
        install(DIRECTORY "${app_dir}/resources" DESTINATION "${_app_share}")
    endif()
endfunction()
