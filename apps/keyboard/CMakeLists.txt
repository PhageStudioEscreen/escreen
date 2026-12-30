# PhageStudio EScreen app: keyboard (virtual keyboard)
#
# Single-app build:  cd apps/keyboard && cmake -B build . && cmake --build build

cmake_minimum_required(VERSION 3.19)
if(NOT DEFINED PGS_CONFIG_INCLUDED)
    project(pgs_keyboard C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(keyboard)

pgs_app_inc(src)
pgs_app_src(main.c)

pgs_app_inc(src/widgets)
pgs_app_inc(../../modules/settings_client)

pgs_app_src(
    src/pgs_app_keyboard.c
    src/theme_preview.c
    src/theme_picker.c
    src/theme_restart.c
    src/keyboard_params.c
    src/keycode_params.c
    src/keycap_colors.c
    src/keyboard_hidraw.c
    src/keyboard_batch.c
    src/pgs_anim.c
)
pgs_app_src_glob("src/widgets/*.c")
pgs_app_src_glob("assets/*.c")
if(STAGING_DIR AND NOT PC_SIM)
    if(NOT TARGET pgs_settings)
        add_subdirectory(../../modules/settings_client "${CMAKE_BINARY_DIR}/settings-client")
    endif()
    target_link_libraries(pgs_keyboard pgs_settings)
endif()

# Host-only regression tests. Never add it to an app bundle or a device build.
if(PC_SIM)
    add_executable(test_keyboard_params EXCLUDE_FROM_ALL tests/test_params.c src/keyboard_params.c src/pgs_anim.c)
    target_include_directories(test_keyboard_params PRIVATE ${PGS_BASE_INCLUDES} src)
    target_compile_options(test_keyboard_params PRIVATE ${PGS_C_FLAGS} -UNDEBUG)
    target_link_libraries(test_keyboard_params PRIVATE $<TARGET_PROPERTY:pgs_keyboard,LINK_LIBRARIES>)

    # Replace only main() so the headless test can spawn exactly the same renderer.
    if(PGS_SIM_FFMPEG AND FFMPEG_FOUND)
        get_target_property(preview_sources pgs_keyboard SOURCES)
        list(FILTER preview_sources EXCLUDE REGEX "(^|/)main[.]c$")
        add_executable(test_keyboard_preview EXCLUDE_FROM_ALL tests/test_preview.c ${preview_sources})
        target_include_directories(test_keyboard_preview PRIVATE $<TARGET_PROPERTY:pgs_keyboard,INCLUDE_DIRECTORIES>)
        target_compile_options(test_keyboard_preview PRIVATE ${PGS_C_FLAGS} -UNDEBUG)
        target_link_libraries(test_keyboard_preview PRIVATE $<TARGET_PROPERTY:pgs_keyboard,LINK_LIBRARIES>)
    endif()

    # No transport is linked: exercise the same projection with a fake client.
    add_executable(test_keyboard_feed EXCLUDE_FROM_ALL
        tests/test_feed.c src/keyboard_hidraw.c src/keyboard_batch.c)
    target_include_directories(test_keyboard_feed PRIVATE src ../../modules/settings_client)
    target_compile_options(test_keyboard_feed PRIVATE -Wall -Wextra -Werror -UNDEBUG)
endif()
