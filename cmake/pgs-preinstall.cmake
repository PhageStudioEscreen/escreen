# The desktop is firmware infrastructure. It must always be built first,
# and must never be distributed as an independently installable application.
function(pgs_preinstall_apps output)
    set(root "${CMAKE_CURRENT_SOURCE_DIR}")
    set(checker "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/ci/release_manifest.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${root}/release.json" "${root}/preinstall.json" "${checker}")
    file(GLOB inputs CONFIGURE_DEPENDS "${root}/apps/*" "${root}/apps/*/base/info.json"
        "${root}/apps/*/CMakeLists.txt")
    if(IS_SYMLINK "${root}/apps/menu" OR NOT EXISTS "${root}/apps/menu/CMakeLists.txt"
       OR NOT EXISTS "${root}/apps/menu/base/info.json")
        message(FATAL_ERROR "Missing firmware launcher apps/menu")
    endif()
    execute_process(COMMAND python3 -I -B "${checker}" --preinstall
        WORKING_DIRECTORY "${root}" OUTPUT_VARIABLE selected OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
    set(apps menu)
    list(APPEND apps ${selected})
    set(${output} "${apps}" PARENT_SCOPE)
endfunction()
