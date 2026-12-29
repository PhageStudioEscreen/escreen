# Release of the core sources in this tree, independent of the app releases.
# Never compile these sources under a different name to satisfy an old pin.
set(PGS_CORE_VERSION "0.1.1")
set(PGS_CORE_ARCHIVE "" CACHE PATH "Previous releases: <root>/pgs_core/<version>/<soname>")
add_custom_target(pgs_libs)

function(pgs_link_core target app version)
    string(LENGTH "${version}" _length)
    if(_length GREATER 32 OR NOT version MATCHES "^(0|[1-9][0-9]*)[.](0|[1-9][0-9]*)[.](0|[1-9][0-9]*)(-dev)?$")
        message(FATAL_ERROR "${app}: dependencies.pgs_core.version must be x.y.z or x.y.z-dev")
    endif()

    # The same app must request the same SONAME in a subset, full image or
    # standalone build. In particular it must not depend on who was built first.
    set(_local "${PGS_ROOT}/apps/${app}/src/lv_conf_self.h")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_local}" "${PGS_ROOT}/apps/lv_conf.h")
    file(SHA256 "${PGS_ROOT}/apps/lv_conf.h" _base)
    file(SHA256 "${_local}" _overrides)
    set(_flavor normal)
    if(PGS_DEMOS_NEEDED)
        set(_flavor demos)
    endif()
    string(SHA256 _profile "${_base}:${_overrides}:${_flavor}")
    string(SUBSTRING "${_profile}" 0 16 _profile)
    set(_name "pgs_core_${_profile}")
    set(_core "${_name}_${version}")
    set(_soname "lib${_name}.so.${version}")
    set(_slot "pgs_core/${version}")
    set(_install "${PGS_INSTALL_ROOT}/libs/${_slot}")

    if(NOT TARGET ${_core})
        if(version STREQUAL PGS_CORE_VERSION)
            set(_srcs ${PGS_REG_SRCS})
            if(PGS_DEMOS_NEEDED)
                file(GLOB_RECURSE _demos "${PGS_ROOT}/lvgl/demos/*.c")
                list(APPEND _srcs ${_demos})
            endif()
            add_library(${_core} SHARED ${_srcs})
            set_target_properties(${_core} PROPERTIES
                OUTPUT_NAME "${_name}" VERSION "${version}" SOVERSION "${version}"
                LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/libs/${_slot}")
            target_include_directories(${_core} PRIVATE
                ${PGS_REG_INCS} ${PGS_BASE_INCLUDES} "${PGS_ROOT}/apps/${app}/src")
            target_compile_definitions(${_core} PRIVATE ${PGS_REG_DEFS}
                PGS_DEFAULT_SHARE_DIR="${CMAKE_INSTALL_PREFIX}/${PGS_INSTALL_ROOT}"
                PGS_CORE_VERSION="${version}" PGS_CORE_SONAME="${_soname}")
            target_compile_options(${_core} PRIVATE ${PGS_REG_OPTS} ${PGS_C_FLAGS})
            target_link_directories(${_core} PRIVATE ${PGS_STAGING_LINK_DIR})
            target_link_options(${_core} PRIVATE ${PGS_LINK_OPTIONS})
            if(NOT PC_SIM)
                target_link_options(${_core} PRIVATE "LINKER:--wrap=libinput_get_event")
            endif()
            target_link_libraries(${_core} ${PGS_EXTERNAL_LIBS})
            add_dependencies(pgs_libs ${_core})
            install(TARGETS ${_core} LIBRARY DESTINATION "${_install}" COMPONENT pgs_libs NAMELINK_SKIP)
        else()
            set(_file "${PGS_CORE_ARCHIVE}/${_slot}/${_soname}")
            if(NOT PGS_CORE_ARCHIVE OR NOT EXISTS "${_file}" OR IS_SYMLINK "${_file}")
                message(FATAL_ERROR "${app} requires ${_slot}/${_soname}; supply that release via PGS_CORE_ARCHIVE")
            endif()
            execute_process(COMMAND "${CMAKE_COMMAND}" -E env LC_ALL=C "${CMAKE_READELF}" -d "${_file}"
                RESULT_VARIABLE _status OUTPUT_VARIABLE _dynamic)
            string(FIND "${_dynamic}" "Library soname: [${_soname}]" _match)
            if(_status OR _match EQUAL -1)
                message(FATAL_ERROR "${app}: incorrect SONAME in ${_file}")
            endif()
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_file}")
            add_library(${_core} SHARED IMPORTED GLOBAL)
            set_target_properties(${_core} PROPERTIES IMPORTED_LOCATION "${_file}" IMPORTED_SONAME "${_soname}")
            install(FILES "${_file}" DESTINATION "${_install}" COMPONENT pgs_libs)
        endif()
    endif()

    target_link_libraries(${target} ${_core} ${PGS_EXTERNAL_LIBS})
    set_target_properties(${target} PROPERTIES PGS_CORE_SONAME "${_soname}"
        INSTALL_RPATH "$ORIGIN/../../libs/${_slot}" INSTALL_RPATH_USE_LINK_PATH FALSE)
    message(STATUS "pgs: ${app} -> ${_slot}/${_soname}")
endfunction()
