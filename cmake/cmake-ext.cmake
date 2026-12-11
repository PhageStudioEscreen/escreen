# =============================================================================
#  cmake-ext.cmake - PhageStudio EScreen CMake helper functions
#
#  Style follows the n32h4_sdk cmake-ext.cmake: tiny functions that ADD one
#  thing at a time (source file, include path, macro definition, compile
#  option), with relative paths resolved against the CURRENT source
#  directory, plus feature-switch variants (<name>_ifdef / <name>_ifndef).
#
#  Two audiences:
#
#  1) Shared "core" code (lvgl + modules + utils).  Core libraries do not
#     exist yet when module CMakeLists run, so these functions just RECORD
#     into global registries; cmake/pgs-config.cmake later instantiates one
#     `pgs_core_<group>` static library per unique LVGL configuration from
#     the registries.
#
#       pgs_core_src(a.c b.c)                      add source file(s)
#       pgs_core_src_glob("dir/**/*.c")            add sources by glob pattern
#       pgs_core_inc(inc sub/inc)                  add include path(s)
#       pgs_core_def(-DFOO=1)                      add preprocessor definition(s)
#       pgs_core_opt(-Wno-unused)                  add compile option(s)
#
#  2) Application code.  These act directly on the executable target created
#     by pgs_app() (the app directory calls pgs_app(<name>) first):
#
#       pgs_app_src(main.c src/foo.c)              add source file(s)
#       pgs_app_src_glob("src/**/*.c")             add sources by glob pattern
#       pgs_app_inc(src widgets)                   add include path(s)
#       pgs_app_def(LV_USE_X=1)                    add preprocessor definition(s)
#       pgs_app_opt(-Wno-multichar)                add compile option(s)
#
#  Every function has a feature-switch variant; e.g.
#
#       pgs_app_src_ifdef(CONFIG_FOO foo.c)        add only if CONFIG_FOO
#       pgs_app_src_ifndef(CONFIG_FOO compat.c)    add only if CONFIG_FOO unset/0
#
#  with <name> in {src, src_glob, inc, def, opt}.  A feature is "enabled"
#  when it is defined and not equal to 0.
# =============================================================================

if(DEFINED PGS_CMAKE_EXT_INCLUDED)
    return()
endif()
set(PGS_CMAKE_EXT_INCLUDED TRUE)

# Resolve argument paths: absolute pass through, relative resolve against
# the current source directory.
function(pgs_resolve_paths out)
    set(_paths)
    foreach(p ${ARGN})
        if(IS_ABSOLUTE "${p}")
            list(APPEND _paths "${p}")
        else()
            list(APPEND _paths "${CMAKE_CURRENT_SOURCE_DIR}/${p}")
        endif()
    endforeach()
    set(${out} ${_paths} PARENT_SCOPE)
endfunction()

# -----------------------------------------------------------------------------
# Core library registry (recorded now, consumed by pgs_core_create())
# -----------------------------------------------------------------------------

# Add source files to the shared core
#
# Example: pgs_core_src(backlist/pgs_backlist.c)
#
# :param SRC: source files to record for every core library @public
function(pgs_core_src)
    pgs_resolve_paths(_files ${ARGN})
    set_property(GLOBAL APPEND PROPERTY PGS_REG_SRCS ${_files})
endfunction()

# Add sources to the shared core by glob patterns
#
# Example: pgs_core_src_glob("lv_font_*.c")
#
# :param GLOB: glob patterns (relative to current source dir) @public
function(pgs_core_src_glob)
    set(_files)
    foreach(g ${ARGN})
        if(NOT IS_ABSOLUTE "${g}")
            set(g "${CMAKE_CURRENT_SOURCE_DIR}/${g}")
        endif()
        file(GLOB_RECURSE _hit "${g}")
        list(APPEND _files ${_hit})
    endforeach()
    pgs_core_src(${_files})
endfunction()

# Add include paths to the shared core
#
# Example: pgs_core_inc(.) pgs_core_inc(utils)
#
# :param INC: include directories to record @public
function(pgs_core_inc)
    pgs_resolve_paths(_dirs ${ARGN})
    set_property(GLOBAL APPEND PROPERTY PGS_REG_INCS ${_dirs})
endfunction()

# Add preprocessor definitions to the shared core
#
# Example: pgs_core_def(LV_COLOR_DEPTH=32)
#
# :param DEF: definitions to record @public
function(pgs_core_def)
    set_property(GLOBAL APPEND PROPERTY PGS_REG_DEFS ${ARGN})
endfunction()

# Add compile options to the shared core
#
# Example: pgs_core_opt(-Wno-cast-qual)
#
# :param OPT: compile options to record @public
function(pgs_core_opt)
    set_property(GLOBAL APPEND PROPERTY PGS_REG_OPTS ${ARGN})
endfunction()

# -----------------------------------------------------------------------------
# Application target (acts on the target recorded by pgs_app() in the global
# property PGS_CURRENT_APP_TARGET, so it works across function scopes)
# -----------------------------------------------------------------------------

# Add source files to the current application
#
# Example: pgs_app_src(src/main_page.c) pgs_app_src(src/a.c src/b.c)
#
# :param SRC: source files, relative to the current (app) source dir @public
function(pgs_app_src)
    get_property(_target GLOBAL PROPERTY PGS_CURRENT_APP_TARGET)
    pgs_resolve_paths(_files ${ARGN})
    target_sources(${_target} PRIVATE ${_files})
endfunction()

# Add source files to the current application by glob patterns
#
# Example: pgs_app_src_glob("nes_lib/*.c") pgs_app_src_glob("assets/*.c")
#
# :param GLOB: glob patterns (relative to the current app source dir) @public
function(pgs_app_src_glob)
    set(_files)
    foreach(g ${ARGN})
        if(NOT IS_ABSOLUTE "${g}")
            set(g "${CMAKE_CURRENT_SOURCE_DIR}/${g}")
        endif()
        file(GLOB_RECURSE _hit "${g}")
        list(APPEND _files ${_hit})
    endforeach()
    pgs_app_src(${_files})
endfunction()

# Add include paths to the current application
#
# Example: pgs_app_inc(src) pgs_app_inc(src/widgets nes_lib)
#
# :param INC: include directories, relative to the app source dir @public
function(pgs_app_inc)
    get_property(_target GLOBAL PROPERTY PGS_CURRENT_APP_TARGET)
    pgs_resolve_paths(_dirs ${ARGN})
    target_include_directories(${_target} PRIVATE ${_dirs})
endfunction()

# Add preprocessor definitions to the current application
#
# Example: pgs_app_def(LV_USE_100ASK_NES=1)
#
# :param DEF: definitions (without -D prefix) @public
function(pgs_app_def)
    get_property(_target GLOBAL PROPERTY PGS_CURRENT_APP_TARGET)
    target_compile_definitions(${_target} PRIVATE ${ARGN})
endfunction()

# Add compile options to the current application
#
# Example: pgs_app_opt(-Wno-multichar)
#
# :param OPT: compile options @public
function(pgs_app_opt)
    get_property(_target GLOBAL PROPERTY PGS_CURRENT_APP_TARGET)
    target_compile_options(${_target} PRIVATE ${ARGN})
endfunction()

# -----------------------------------------------------------------------------
# Feature-switch variants.  A feature is enabled when defined and != 0.
# -----------------------------------------------------------------------------

# core variants
function(pgs_core_src_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_core_src(${ARGN})
    endif()
endfunction()
function(pgs_core_src_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_core_src(${ARGN})
    endif()
endfunction()

function(pgs_core_src_glob_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_core_src_glob(${ARGN})
    endif()
endfunction()
function(pgs_core_src_glob_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_core_src_glob(${ARGN})
    endif()
endfunction()

function(pgs_core_inc_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_core_inc(${ARGN})
    endif()
endfunction()
function(pgs_core_inc_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_core_inc(${ARGN})
    endif()
endfunction()

function(pgs_core_def_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_core_def(${ARGN})
    endif()
endfunction()
function(pgs_core_def_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_core_def(${ARGN})
    endif()
endfunction()

function(pgs_core_opt_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_core_opt(${ARGN})
    endif()
endfunction()
function(pgs_core_opt_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_core_opt(${ARGN})
    endif()
endfunction()

# app variants
function(pgs_app_src_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_app_src(${ARGN})
    endif()
endfunction()
function(pgs_app_src_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_app_src(${ARGN})
    endif()
endfunction()

function(pgs_app_src_glob_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_app_src_glob(${ARGN})
    endif()
endfunction()
function(pgs_app_src_glob_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_app_src_glob(${ARGN})
    endif()
endfunction()

function(pgs_app_inc_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_app_inc(${ARGN})
    endif()
endfunction()
function(pgs_app_inc_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_app_inc(${ARGN})
    endif()
endfunction()

function(pgs_app_def_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_app_def(${ARGN})
    endif()
endfunction()
function(pgs_app_def_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_app_def(${ARGN})
    endif()
endfunction()

function(pgs_app_opt_ifdef feature)
    if(DEFINED ${feature} AND NOT "${${feature}}" EQUAL 0)
        pgs_app_opt(${ARGN})
    endif()
endfunction()
function(pgs_app_opt_ifndef feature)
    if(NOT DEFINED ${feature} OR "${${feature}}" EQUAL 0)
        pgs_app_opt(${ARGN})
    endif()
endfunction()