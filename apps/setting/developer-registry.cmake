function(setting_developer_registry out)
    # This is a display directory, not a source of package trust. Ship the reviewed
    # snapshot inside Setting; never read identity claims from an app or the network.
    set(registry_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../..")
    set(registry_c "${CMAKE_CURRENT_BINARY_DIR}/developers.c")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${registry_root}/developers/registry.json" "${registry_root}/tools/developer_registry.py"
        "${registry_root}/tools/pgs_pkg/official.pub" "${registry_root}/tools/pgs_pkg/sources.py"
        "${registry_root}/tools/pgs_pkg/formats.py")
    execute_process(COMMAND python3 -B "${registry_root}/tools/developer_registry.py" render
        OUTPUT_VARIABLE registry_source COMMAND_ERROR_IS_FATAL ANY)
    file(GENERATE OUTPUT "${registry_c}" CONTENT "${registry_source}")
    set("${out}" "${registry_c}" PARENT_SCOPE)
endfunction()
