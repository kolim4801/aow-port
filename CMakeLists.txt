# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(aow-port VERSION 1.0.1 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
include(GNUInstallDirs)
option(AOW_USE_FFMPEG "Enable FFmpeg video playback" ON)
find_package(PkgConfig QUIET)
if(AOW_USE_FFMPEG AND PkgConfig_FOUND)
    pkg_check_modules(FFMPEG QUIET IMPORTED_TARGET "libavformat>=59.0.100" "libavcodec>=59.0.100" "libswscale>=6.0.100" "libavutil>=57.0.100")
endif()

option(AOW_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(AOW_BUILD_TESTS "Build tests" ON)
option(AOW_BUILD_INSTALLER "Build 1-Click Setup Wizard" ON)
option(AOW_LTO "Enable link-time optimization" OFF)
option(AOW_ANALYZER "Enable GCC static analysis" OFF)
option(AOW_WERROR "Treat compiler warnings as errors" OFF)

if(AOW_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT aow_ipo_supported OUTPUT aow_ipo_error LANGUAGES C)
    if(NOT aow_ipo_supported)
        message(FATAL_ERROR "AOW_LTO is unavailable: ${aow_ipo_error}")
    endif()
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
endif()

set(AOW_SDL2_INCLUDE_DIR "" CACHE PATH "Directory containing SDL.h")
set(AOW_SDL2_LIBRARY "" CACHE FILEPATH "SDL2 library for the target")
set(AOW_ZLIB_INCLUDE_DIR "" CACHE PATH "Directory containing zlib.h")
set(AOW_ZLIB_LIBRARY "" CACHE FILEPATH "zlib library for the target")

if(AOW_SDL2_INCLUDE_DIR OR AOW_SDL2_LIBRARY)
    if(NOT AOW_SDL2_INCLUDE_DIR OR NOT AOW_SDL2_LIBRARY)
        message(FATAL_ERROR "Set both AOW_SDL2_INCLUDE_DIR and AOW_SDL2_LIBRARY")
    endif()
    add_library(aow_sdl2 UNKNOWN IMPORTED)
    set_target_properties(aow_sdl2 PROPERTIES
        IMPORTED_LOCATION "${AOW_SDL2_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${AOW_SDL2_INCLUDE_DIR}")
    set(aow_sdl2_target aow_sdl2)
else()
    find_package(SDL2 CONFIG QUIET)
    if(TARGET SDL2::SDL2)
        set(aow_sdl2_target SDL2::SDL2)
    elseif(TARGET SDL2::SDL2-static)
        set(aow_sdl2_target SDL2::SDL2-static)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
        set(aow_sdl2_target PkgConfig::SDL2)
    endif()
endif()

if(AOW_ZLIB_INCLUDE_DIR OR AOW_ZLIB_LIBRARY)
    if(NOT AOW_ZLIB_INCLUDE_DIR OR NOT AOW_ZLIB_LIBRARY)
        message(FATAL_ERROR "Set both AOW_ZLIB_INCLUDE_DIR and AOW_ZLIB_LIBRARY")
    endif()
    add_library(ZLIB::ZLIB UNKNOWN IMPORTED)
    set_target_properties(ZLIB::ZLIB PROPERTIES
        IMPORTED_LOCATION "${AOW_ZLIB_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${AOW_ZLIB_INCLUDE_DIR}")
else()
    find_package(ZLIB REQUIRED)
endif()

add_library(aow_warnings INTERFACE)
if(MSVC)
    target_compile_options(aow_warnings INTERFACE /W4)
elseif(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
    target_compile_options(aow_warnings INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
endif()

if(AOW_WERROR)
    if(MSVC)
        target_compile_options(aow_warnings INTERFACE /WX)
    else()
        target_compile_options(aow_warnings INTERFACE -Werror)
    endif()
endif()
if(AOW_ANALYZER AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_compile_options(aow_warnings INTERFACE -fanalyzer)
endif()

add_library(aow_sanitizers INTERFACE)
if(AOW_SANITIZE)
    include(CheckCSourceCompiles)
    include(CMakePushCheckState)
    cmake_push_check_state(RESET)
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=address,undefined -fno-omit-frame-pointer")
    set(CMAKE_REQUIRED_LINK_OPTIONS -fsanitize=address,undefined -fno-omit-frame-pointer)
    check_c_source_compiles("int main(void) { return 0; }" aow_sanitizers_supported)
    cmake_pop_check_state()
    if(NOT aow_sanitizers_supported)
        message(FATAL_ERROR "AOW_SANITIZE requires address and undefined behavior sanitizer support")
    endif()
    target_compile_options(aow_sanitizers INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(aow_sanitizers INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
endif()

add_library(aow_core STATIC
    src/core/version.c
    src/core/log.c
    src/core/mem.c
    src/core/stream.c
    src/core/sha256.c
    src/core/crc32.c
    src/core/rng.c
    src/core/hashmap.c
    src/core/options.c)
target_include_directories(aow_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(aow_core PUBLIC
    AOW_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    AOW_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    AOW_VERSION_PATCH=${PROJECT_VERSION_PATCH})
target_link_libraries(aow_core PUBLIC aow_sanitizers PRIVATE aow_warnings)

function(aow_module name)
    add_library(${name} STATIC ${ARGN})
    target_link_libraries(${name} PRIVATE aow_warnings)
endfunction()

aow_module(aow_platform src/platform/platform.c)
target_compile_definitions(aow_platform PUBLIC SDL_MAIN_HANDLED)
target_link_libraries(aow_platform PUBLIC aow_core ${aow_sdl2_target})

aow_module(aow_vfs src/vfs/vfs.c src/vfs/manifest.c src/vfs/zip_reader.c)
target_link_libraries(aow_vfs PUBLIC aow_platform PRIVATE ZLIB::ZLIB)

aow_module(aow_fmt
    src/fmt/campaign_cam.c src/fmt/cfs.c src/fmt/ilb.c src/fmt/map_hsm.c
    src/fmt/mld.c src/fmt/png_io.c src/fmt/save_sav.c src/fmt/storage_stream.c src/fmt/wav.c)
target_link_libraries(aow_fmt PUBLIC aow_platform PRIVATE ZLIB::ZLIB)

aow_module(aow_rules
    src/rules/bugfix_parity.c src/rules/combat_math.c src/rules/economy_rules.c
    src/rules/movement_rules.c src/rules/ruleset_load.c)
target_link_libraries(aow_rules PUBLIC aow_fmt aow_vfs)
if(NOT WIN32)
    target_link_libraries(aow_rules PUBLIC m)
endif()

aow_module(aow_input
    src/input/controller.c src/input/input.c src/input/radial_menu.c src/input/script.c
    src/input/touch.c)
target_link_libraries(aow_input PUBLIC aow_platform)
if(NOT WIN32)
    target_link_libraries(aow_input PRIVATE m)
endif()

aow_module(aow_sim
    src/sim/sim_campaign.c src/sim/sim_combat.c src/sim/sim_pathfind.c src/sim/sim_turn.c
    src/sim/sim_world.c)
target_link_libraries(aow_sim PUBLIC aow_rules aow_input)

aow_module(aow_rmg src/rmg/rmg_gen.c src/rmg/rmg_noise.c src/rmg/rmg_validate.c)
target_link_libraries(aow_rmg PUBLIC aow_rules)

aow_module(aow_ai src/ai/ai_classic.c src/ai/ai_dispatch.c src/ai/ai_smart.c)
target_link_libraries(aow_ai PUBLIC aow_sim)

aow_module(aow_render
    src/render/camera.c src/render/gles2.c src/render/hex_render.c src/render/render.c
    src/render/shaders.c src/render/soft.c)
target_link_libraries(aow_render PUBLIC aow_fmt aow_vfs)
if(NOT WIN32)
    target_link_libraries(aow_render PRIVATE m)
endif()
if(WIN32)
    target_link_libraries(aow_render PRIVATE psapi)
endif()

aow_module(aow_audio src/audio/audio.c src/audio/it_decoder.c src/audio/mp3_stream.c)
target_link_libraries(aow_audio PUBLIC aow_fmt aow_vfs PRIVATE ${CMAKE_DL_LIBS})
if(NOT WIN32)
    target_link_libraries(aow_audio PRIVATE m)
endif()

aow_module(aow_editor src/editor/editor_export.c src/editor/editor_map.c src/editor/editor_rules.c)
target_link_libraries(aow_editor PUBLIC aow_rules PRIVATE ZLIB::ZLIB)

aow_module(aow_net src/net/aes256.c src/net/lan.c src/net/pbem.c src/net/sync.c)
target_link_libraries(aow_net PUBLIC aow_platform PRIVATE ZLIB::ZLIB)
if(WIN32)
    target_link_libraries(aow_net PRIVATE ws2_32 bcrypt)
endif()

aow_module(aow_ui
    src/ui/ui_editor.c src/ui/ui_screens.c src/ui/ui_session.c src/ui/ui_strategic.c
    src/ui/ui_tactical.c src/ui/ui_video.c src/ui/ui_widgets.c)
target_link_libraries(aow_ui PUBLIC aow_audio aow_editor aow_net aow_render aow_rmg aow_sim)
if(TARGET PkgConfig::FFMPEG)
    target_compile_definitions(aow_ui PRIVATE AOW_HAVE_FFMPEG=1)
    target_include_directories(aow_ui SYSTEM PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(aow_ui PRIVATE PkgConfig::FFMPEG)
endif()
if(NOT WIN32)
    target_link_libraries(aow_ui PRIVATE m)
endif()

aow_module(aow_setup_core installer/aow_setup_core.c installer/aow_setup_files.c)
target_link_libraries(aow_setup_core PUBLIC aow_vfs)

add_executable(aow-port src/main.c)
target_link_libraries(aow-port PRIVATE
    aow_ui aow_ai aow_core aow_platform aow_vfs aow_fmt aow_rules aow_sim aow_rmg
    aow_render aow_audio aow_input aow_editor aow_net aow_warnings)

add_executable(aow-install installer/aow_setup_cli.c)
add_executable(aow-setup-gui installer/aow_setup_gui.c)
add_executable(aow-launcher installer/aow_launcher.c)
foreach(target IN ITEMS aow-install aow-setup-gui aow-launcher)
    target_link_libraries(${target} PRIVATE aow_setup_core aow_warnings)
endforeach()

if(AOW_BUILD_INSTALLER)
    add_executable(aow-setup-wizard installer/aow_setup_spec.c
        installer/gogsetup/gogsetup_core.c installer/gogsetup/gogsetup_ui.c
        installer/gogsetup/gogsetup_wizard.c)
    target_include_directories(aow-setup-wizard PRIVATE installer/gogsetup)
    target_compile_definitions(aow-setup-wizard PRIVATE SDL_MAIN_HANDLED)
    target_link_libraries(aow-setup-wizard PRIVATE ${aow_sdl2_target} aow_sanitizers)
    if(MSVC)
        target_compile_options(aow-setup-wizard PRIVATE /W4 /WX)
    else()
        target_compile_options(aow-setup-wizard PRIVATE -Wall -Wextra -Werror)
    endif()
    if(WIN32)
        set_target_properties(aow-setup-wizard PROPERTIES WIN32_EXECUTABLE TRUE)
        if(MSVC)
            target_link_options(aow-setup-wizard PRIVATE /ENTRY:mainCRTStartup)
        elseif(MINGW)
            target_link_options(aow-setup-wizard PRIVATE -Wl,-e,mainCRTStartup)
        endif()
        target_link_libraries(aow-setup-wizard PRIVATE ole32 shell32 uuid comdlg32 shlwapi)
    else()
        target_link_libraries(aow-setup-wizard PRIVATE m)
    endif()
endif()

add_executable(aow_inspect tools/aow_inspect.c)
target_link_libraries(aow_inspect PRIVATE aow_fmt aow_warnings)

add_executable(aow-bench tools/aow_bench.c)
target_link_libraries(aow-bench PRIVATE
    aow_ui aow_ai aow_sim aow_render aow_fmt aow_rules aow_vfs aow_platform aow_core aow_warnings)

install(TARGETS aow-port aow-install aow-setup-gui aow-launcher
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES manifests/aow_v1.36.sha256.txt manifests/mod-archives.sha256.txt
    DESTINATION ${CMAKE_INSTALL_DATADIR}/aow-port/manifests)

if(AOW_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

add_custom_target(check-clean
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tools/check-clean.sh" "${CMAKE_CURRENT_SOURCE_DIR}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    VERBATIM)
