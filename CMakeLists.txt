cmake_minimum_required(VERSION 3.20)
project(FourSwordsRecomp VERSION 0.0.1 LANGUAGES C CXX)

# FourSwordsRecomp — native recompilation of The Legend of Zelda: Four Swords
# (from the USA "A Link to the Past & Four Swords" cartridge, AZLE), built on
# the GBARecomp framework. Layout follows the upstream game projects
# (MarioKartSuperCircuitRecomp / MinishCapRecomp).

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(ANDROID)
    set(_netplay_default OFF)
else()
    set(_netplay_default ON)
endif()
option(GBARECOMP_NETPLAY "Build online multiplayer (2-4 players)" ${_netplay_default})
option(GBAGAME_RECOMP_UI "Build the recomp-ui pre-boot launcher" ON)

set(GBARECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/gbarecomp"
    CACHE PATH "Path to this game's gbarecomp checkout")
set(RECOMP_UI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui"
    CACHE PATH "Path to the shared recomp-ui checkout")
# The in-game runtime UI comes from recomp-ui too; a headless build
# (GBAGAME_RECOMP_UI=OFF, e.g. CI or servers without SDL) leaves it out.
if(GBAGAME_RECOMP_UI)
    set(GBARECOMP_RUNTIME_UI_ROOT "${RECOMP_UI_ROOT}"
        CACHE PATH "recomp-ui root used by the live GBA runtime adapter")
else()
    set(GBARECOMP_RUNTIME_UI_ROOT "" CACHE PATH
        "recomp-ui root used by the live GBA runtime adapter" FORCE)
endif()
set(GBARECOMP_SELFHEAL_RECOMPILE_DEFAULT ON CACHE BOOL
    "Enable runtime self-heal sharding by default" FORCE)
set(GBARECOMP_ENABLE_MODS ON CACHE BOOL
    "Enable the mod catalog and GBA mod packages" FORCE)

if(NOT EXISTS "${GBARECOMP_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR
        "gbarecomp submodule missing. Run: git submodule update --init --recursive")
endif()
# Local engine patches waiting for upstream (patches/README.md).
file(READ "${GBARECOMP_ROOT}/src/runtime/runtime.h" _gbarecomp_runtime_h)
if(NOT _gbarecomp_runtime_h MATCHES "request_quit")
    message(FATAL_ERROR
        "gbarecomp lacks a local patch. Run: git -C gbarecomp apply "
        "../patches/gbarecomp/0001-runtime-request-quit.patch (see patches/README.md)")
endif()
file(READ "${GBARECOMP_ROOT}/src/gba/gba_link_hub.h" _gbarecomp_link_hub_h)
if(NOT _gbarecomp_link_hub_h MATCHES "set_multiplayer_transfer_cycles")
    message(FATAL_ERROR
        "gbarecomp lacks a local patch. Run: git -C gbarecomp apply "
        "../patches/gbarecomp/0002-link-hub-transfer-time-override.patch (see patches/README.md)")
endif()
file(READ "${GBARECOMP_ROOT}/src/runtime/host_window.h" _gbarecomp_host_window_h)
if(NOT _gbarecomp_host_window_h MATCHES "set_gamepad_enabled")
    message(FATAL_ERROR
        "gbarecomp lacks a local patch. Run: git -C gbarecomp apply "
        "../patches/gbarecomp/0003-host-window-gamepad-switch.patch (see patches/README.md)")
endif()
# 0007 is written on top of 0003, so it is checked after it.
if(NOT _gbarecomp_host_window_h MATCHES "set_host_ui")
    message(FATAL_ERROR
        "gbarecomp lacks a local patch. Run: git -C gbarecomp apply "
        "../patches/gbarecomp/0007-host-window-host-ui.patch (see patches/README.md)")
endif()
file(READ "${GBARECOMP_ROOT}/src/gba/gba_ppu.cpp" _gbarecomp_ppu_cpp)
if(NOT _gbarecomp_ppu_cpp MATCHES "no_candidate")
    message(FATAL_ERROR
        "gbarecomp lacks a local patch. Run: git -C gbarecomp apply "
        "../patches/gbarecomp/0005-ppu-wide-candidate-init.patch (see patches/README.md)")
endif()
# 0006 was written and measured on top of 0005, so it is checked after it.
if(NOT _gbarecomp_ppu_cpp MATCHES "by_tile_row")
    message(FATAL_ERROR
        "gbarecomp lacks a local patch. Run: git -C gbarecomp apply "
        "../patches/gbarecomp/0006-ppu-wide-bg-tile-rows.patch (see patches/README.md)")
endif()
file(READ "${GBARECOMP_ROOT}/src/runtime/runtime.h" _gbarecomp_runtime_h)
if(NOT _gbarecomp_runtime_h MATCHES "builtin_bios")
    message(FATAL_ERROR
        "gbarecomp lacks a local patch. Run: git -C gbarecomp apply "
        "../patches/gbarecomp/0008-runtime-builtin-bios.patch (see patches/README.md)")
endif()

# ── GBA BIOS (DESIGN section 8.2) ──
# Default: the recompiled code of a freely licensed replacement BIOS is linked
# and its image built into the program, so the player supplies only the ROM and
# no Nintendo code is in the executable. OFF is the reference build: it links
# the developer's own recompiled retail BIOS and asks for that file at run time.
# An executable from an OFF build must not be distributed.
option(FSR_FREE_BIOS "Build in the replacement BIOS (the player needs only the ROM)" ON)
set(FSR_BIOS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cultofgba_bios")
set(FSR_BIOS_GENERATED "${CMAKE_CURRENT_SOURCE_DIR}/generated_bios_open")
if(FSR_FREE_BIOS)
    if(NOT EXISTS "${FSR_BIOS_GENERATED}/bios_recompiled.cpp")
        message(FATAL_ERROR
            "No recompiled replacement BIOS in ${FSR_BIOS_GENERATED}. Build "
            "gba_recompile and run tools/regen_bios.ps1 (Windows) or tools/regen_bios.sh.")
    endif()
    set(GBARECOMP_GENERATED_BIOS_DIR "${FSR_BIOS_GENERATED}" CACHE PATH
        "Directory containing locally generated BIOS recompilation sources" FORCE)
    # The image goes into a header; it must be the one recompile.toml names.
    file(SHA1 "${FSR_BIOS_DIR}/bios.bin" _fsr_bios_sha1)
    if(NOT _fsr_bios_sha1 STREQUAL "756f7e25a6204d224b3cd5212f4db60c85d05889")
        message(FATAL_ERROR "${FSR_BIOS_DIR}/bios.bin is not the pinned image (SHA-1 ${_fsr_bios_sha1})")
    endif()
    file(READ "${FSR_BIOS_DIR}/bios.bin" _fsr_bios_hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _fsr_bios_bytes "${_fsr_bios_hex}")
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/fsr_generated/fsr_bios_data.h"
        CONTENT "// Generated from third_party/cultofgba_bios/bios.bin (MIT).
#pragma once
#include <cstdint>
namespace fsr { inline constexpr std::uint8_t kBiosImage[] = {@_fsr_bios_bytes@}; }
"
        @ONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FSR_BIOS_DIR}/bios.bin")
    message(STATUS "FourSwordsRecomp: replacement BIOS built in")
else()
    unset(GBARECOMP_GENERATED_BIOS_DIR CACHE)
    message(STATUS "FourSwordsRecomp: REFERENCE build with your own retail BIOS - do not distribute")
endif()

add_subdirectory("${GBARECOMP_ROOT}" gbarecomp_build EXCLUDE_FROM_ALL)

# ── Generated cartridge code (local only, derived from the player's ROM) ──
set(GBA_GAME_GENERATED_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/generated" CACHE PATH
    "Generated native corpus produced by tools/regen.ps1 / tools/regen.sh")
file(GLOB GAME_GENERATED_SOURCES CONFIGURE_DEPENDS
    "${GBA_GAME_GENERATED_ROOT}/*.c"
    "${GBA_GAME_GENERATED_ROOT}/*.cpp")
if(NOT GAME_GENERATED_SOURCES)
    message(FATAL_ERROR
        "No generated code in ${GBA_GAME_GENERATED_ROOT}. Put your ROM in roms/ "
        "and run tools/regen.ps1 (Windows) or tools/regen.sh first.")
endif()

# Generated code + game hooks, shared by the game and the M3 link probe.
add_library(fsr_game OBJECT
    src/fs_boot.cpp
    src/fs_save.cpp
    src/fs_wide.cpp
    src/fs_bios.cpp
    ${GAME_GENERATED_SOURCES})
if(FSR_FREE_BIOS)
    set_property(SOURCE src/fs_bios.cpp APPEND PROPERTY COMPILE_DEFINITIONS FSR_FREE_BIOS=1)
    set_property(SOURCE src/fs_bios.cpp APPEND PROPERTY
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/fsr_generated")
endif()
target_include_directories(fsr_game PUBLIC
    src
    "${GBARECOMP_ROOT}/src/armv4t"
    "${GBARECOMP_ROOT}/src/gba"
    "${GBARECOMP_ROOT}/src/runtime"
    "${GBARECOMP_ROOT}/src/debug")
# Compile-time usage requirements only; executables link the libraries.
target_link_libraries(fsr_game PRIVATE
    gbarecomp_runtime gbarecomp_debug gbarecomp_gba gbarecomp_armv4t)

add_executable(FourSwordsRecomp
    src/main.cpp
    src/fs_sysinfo.cpp
    src/fs_full_build.cpp
    $<TARGET_OBJECTS:fsr_game>)

# Keep the big generated shards cheap to compile.
set(GAME_RECOMPILED_SOURCES ${GAME_GENERATED_SOURCES})
list(FILTER GAME_RECOMPILED_SOURCES INCLUDE REGEX "/recompiled_[0-9]+\\.cpp$")
if(GAME_RECOMPILED_SOURCES)
    if(MSVC)
        set_source_files_properties(${GAME_RECOMPILED_SOURCES} PROPERTIES
            COMPILE_OPTIONS "/O1")
    else()
        set_source_files_properties(${GAME_RECOMPILED_SOURCES} PROPERTIES
            COMPILE_OPTIONS "-O1;-g0")
    endif()
endif()

target_include_directories(FourSwordsRecomp PRIVATE
    src
    "${GBARECOMP_ROOT}/src/armv4t"
    "${GBARECOMP_ROOT}/src/gba"
    "${GBARECOMP_ROOT}/src/runtime"
    "${GBARECOMP_ROOT}/src/debug")

# An icon for the executable (Explorer, title bar, taskbar): resource 1, which SDL's window class loads. Used only if
# assets/brand/pedestal.ico exists (made by tools/brand_render.py from the project's own logo, assets/brand/*.svg);
# the repository ships none yet, and the build is the same without it.
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/brand/pedestal.ico")
    if(NOT MSVC)
        enable_language(RC)
    endif()
    set(FSR_ICON_RC "${CMAKE_CURRENT_BINARY_DIR}/fsr_icon.rc")
    file(WRITE "${FSR_ICON_RC}.in" "1 ICON \"${CMAKE_CURRENT_SOURCE_DIR}/assets/brand/pedestal.ico\"\n")
    configure_file("${FSR_ICON_RC}.in" "${FSR_ICON_RC}" COPYONLY)
    target_sources(FourSwordsRecomp PRIVATE "${FSR_ICON_RC}")
    set_property(SOURCE "${FSR_ICON_RC}" PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/brand/pedestal.ico")
endif()

if(MSVC)
    target_link_libraries(FourSwordsRecomp PRIVATE
        gbarecomp_runtime gbarecomp_debug gbarecomp_gba gbarecomp_armv4t)
else()
    target_link_libraries(FourSwordsRecomp PRIVATE
        "-Wl,--start-group"
        gbarecomp_runtime gbarecomp_debug gbarecomp_gba gbarecomp_armv4t
        "-Wl,--end-group")
endif()

# The build's identity (commit, local changes, engine patches), regenerated
# on every build so the executable and its session logs always name the
# source they came from (cmake/fsr_revision.cmake, docs/PLAYTEST.md).
set(FSR_REVISION_HEADER "${CMAKE_CURRENT_BINARY_DIR}/fsr_generated/fsr_revision.h")
add_custom_target(fsr_revision ALL
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
        -DOUT=${FSR_REVISION_HEADER}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/fsr_revision.cmake
    BYPRODUCTS ${FSR_REVISION_HEADER}
    COMMENT "FourSwordsRecomp revision")
add_dependencies(FourSwordsRecomp fsr_revision)
target_include_directories(FourSwordsRecomp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/fsr_generated")

target_compile_definitions(FourSwordsRecomp PRIVATE
    FSR_VERSION="${PROJECT_VERSION}"
    GBARECOMP_DEFAULT_DEBUG_PORT=19890
    GBARECOMP_WINDOW_TITLE="FourSwordsRecomp"
    GBARECOMP_DEFAULT_GAME_CONFIG="game.toml")
# The replacement BIOS's licence travels with the executable.
if(FSR_FREE_BIOS)
    add_custom_command(TARGET FourSwordsRecomp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:FourSwordsRecomp>/licenses"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${FSR_BIOS_DIR}/LICENSE"
            "$<TARGET_FILE_DIR:FourSwordsRecomp>/licenses/cultofgba_bios.txt")
endif()

if(GBARECOMP_NETPLAY)
    target_link_libraries(FourSwordsRecomp PRIVATE gbarecomp_netplay)
    gbarecomp_target_netplay_identity(FourSwordsRecomp
        "${CMAKE_CURRENT_SOURCE_DIR}" "${GBA_GAME_GENERATED_ROOT}")
    set_property(SOURCE src/main.cpp APPEND PROPERTY
        COMPILE_DEFINITIONS GBAGAME_NETPLAY=1)
    # The 16:9 view's mirror PPU (multiplayer_view.cpp) is part of the netplay
    # library; without it local multiplayer keeps the 3:2 view.
    set_property(SOURCE src/fs_local.cpp APPEND PROPERTY
        COMPILE_DEFINITIONS FSR_WIDE_VIEW=1)
endif()

# ── Launcher (recomp-ui): ROM/BIOS picker with SHA-1 check, settings, netplay lobby ──
if(GBAGAME_RECOMP_UI)
    include(${RECOMP_UI_ROOT}/recomp_ui.cmake)
    # Local launcher patch waiting for upstream (patches/README.md).
    file(READ "${RECOMP_UI_ROOT}/src/common/launcher_backend.h" _recomp_ui_backend_h)
    if(NOT _recomp_ui_backend_h MATCHES "launcher_backend_browse_rom")
        message(FATAL_ERROR
            "recomp-ui lacks a local patch. Run: git -C recomp-ui apply "
            "../patches/recomp-ui/0001-launcher-host-ui.patch (see patches/README.md)")
    endif()
    if(NOT _recomp_ui_backend_h MATCHES "launcher_backend_gl_failed")
        message(FATAL_ERROR
            "recomp-ui lacks a local patch. Run: git -C recomp-ui apply "
            "../patches/recomp-ui/0002-launcher-gl-init-check.patch (see patches/README.md)")
    endif()
    # The file screen (section 8.1) and the launcher's Sala pages (section 12)
    # use the launcher's SDL2 + ImGui build.
    add_library(game_launcher_ui STATIC src/game_launcher_boot.cpp src/fs_slots_ui.cpp
        src/fs_sala.cpp src/fs_controls.cpp src/fs_motion.cpp src/fs_ui_prefs.cpp src/fs_volume.cpp
        src/fs_link_sprites.cpp src/fs_link_portraits.cpp src/fs_activity.cpp
        src/fs_gl_notice.cpp src/fs_prepare.cpp)
    target_include_directories(game_launcher_ui PRIVATE
        "${GBARECOMP_ROOT}/src/runtime" "${GBARECOMP_ROOT}/src/gba" src)
    target_compile_definitions(game_launcher_ui PRIVATE GBARECOMP_ENABLE_MODS=1)
    recomp_target_launcher_ui(game_launcher_ui CONSOLE gba)
    if(GBARECOMP_NETPLAY)
        gbarecomp_target_netplay_launcher(game_launcher_ui)
    endif()
    find_package(SDL2 REQUIRED)
    target_link_libraries(game_launcher_ui PUBLIC SDL2::SDL2)
    if(WIN32)
        target_link_libraries(game_launcher_ui PUBLIC opengl32)
    endif()
    target_link_libraries(FourSwordsRecomp PRIVATE game_launcher_ui)
    # Local split-screen multiplayer (section 10): SDL controllers + HostWindow.
    target_sources(FourSwordsRecomp PRIVATE src/fs_local.cpp src/fs_pads.cpp src/fs_prefs.cpp
        src/fs_pause.cpp)
    set_property(SOURCE src/main.cpp APPEND PROPERTY
        COMPILE_DEFINITIONS GBAGAME_RECOMP_UI)
endif()

# Host-side save model tests (no ROM needed): ctest --test-dir build -R fs_save
include(CTest)
if(BUILD_TESTING)
    add_executable(fs_save_test tests/fs_save_test.cpp src/fs_save.cpp)
    target_include_directories(fs_save_test PRIVATE src)
    add_test(NAME fs_save COMMAND fs_save_test)
    # Local multiplayer window layout and scaler: ctest --test-dir build -R fs_layout
    add_executable(fs_layout_test tests/fs_layout_test.cpp)
    target_include_directories(fs_layout_test PRIVATE src)
    add_test(NAME fs_layout COMMAND fs_layout_test)
    # Option-B preparation (pure parts): ctest --test-dir build -R fs_prepare
    add_executable(fs_prepare_test tests/fs_prepare_test.cpp src/fs_prepare.cpp src/fs_full_build.cpp)
    target_include_directories(fs_prepare_test PRIVATE src)
    add_test(NAME fs_prepare COMMAND fs_prepare_test)
    # Local page settings file: ctest --test-dir build -R fs_prefs
    add_executable(fs_prefs_test tests/fs_prefs_test.cpp src/fs_prefs.cpp)
    target_include_directories(fs_prefs_test PRIVATE src)
    add_test(NAME fs_prefs COMMAND fs_prefs_test)
    # The game volume shared with the pause menu: ctest --test-dir build -R fs_volume
    add_executable(fs_volume_test tests/fs_volume_test.cpp src/fs_volume.cpp)
    target_include_directories(fs_volume_test PRIVATE src)
    add_test(NAME fs_volume COMMAND fs_volume_test)
    # Launcher theme and language file: ctest --test-dir build -R fs_ui_prefs
    add_executable(fs_ui_prefs_test tests/fs_ui_prefs_test.cpp src/fs_ui_prefs.cpp)
    target_include_directories(fs_ui_prefs_test PRIVATE src)
    add_test(NAME fs_ui_prefs COMMAND fs_ui_prefs_test)
    # Timing of the launcher's transitions: ctest --test-dir build -R fs_tween
    add_executable(fs_tween_test tests/fs_tween_test.cpp)
    target_include_directories(fs_tween_test PRIVATE src)
    add_test(NAME fs_tween COMMAND fs_tween_test)
    # The Local page's pictures, read from an invented cartridge image:
    # ctest --test-dir build -R fs_link_portraits
    add_executable(fs_link_portraits_test tests/fs_link_portraits_test.cpp
        src/fs_link_portraits.cpp)
    target_include_directories(fs_link_portraits_test PRIVATE src)
    add_test(NAME fs_link_portraits COMMAND fs_link_portraits_test)
    # Controller assignment, with SDL virtual controllers: ctest --test-dir build -R fs_pads
    if(GBAGAME_RECOMP_UI)
        add_executable(fs_pads_test tests/fs_pads_test.cpp src/fs_pads.cpp src/fs_prefs.cpp)
        target_include_directories(fs_pads_test PRIVATE src)
        target_link_libraries(fs_pads_test PRIVATE SDL2::SDL2)
        add_test(NAME fs_pads COMMAND fs_pads_test)
        # The Local page's device indicators: ctest --test-dir build -R fs_activity
        add_executable(fs_activity_test tests/fs_activity_test.cpp src/fs_activity.cpp
            src/fs_pads.cpp src/fs_prefs.cpp)
        target_include_directories(fs_activity_test PRIVATE src)
        target_link_libraries(fs_activity_test PRIVATE SDL2::SDL2)
        add_test(NAME fs_activity COMMAND fs_activity_test)
        # The notice for a window without OpenGL 3.3: ctest --test-dir build -R fs_gl_notice
        add_executable(fs_gl_notice_test tests/fs_gl_notice_test.cpp src/fs_gl_notice.cpp
            src/fs_ui_prefs.cpp)
        target_include_directories(fs_gl_notice_test PRIVATE src)
        target_link_libraries(fs_gl_notice_test PRIVATE SDL2::SDL2)
        add_test(NAME fs_gl_notice COMMAND fs_gl_notice_test)
    endif()
endif()

# M3 link probe: 2-4 virtual GBAs on one GbaLinkHub cable in one process, no
# network or window (tools/link_probe.cpp). Not built by default:
#   ninja -C build FourSwordsLinkProbe
add_executable(FourSwordsLinkProbe EXCLUDE_FROM_ALL
    tools/link_probe.cpp
    src/fs_full_build.cpp
    $<TARGET_OBJECTS:fsr_game>)
target_include_directories(FourSwordsLinkProbe PRIVATE
    src
    "${GBARECOMP_ROOT}/src/armv4t"
    "${GBARECOMP_ROOT}/src/gba"
    "${GBARECOMP_ROOT}/src/runtime"
    "${GBARECOMP_ROOT}/src/debug")
if(MSVC)
    target_link_libraries(FourSwordsLinkProbe PRIVATE
        gbarecomp_runtime gbarecomp_debug gbarecomp_gba gbarecomp_armv4t)
else()
    target_link_libraries(FourSwordsLinkProbe PRIVATE
        "-Wl,--start-group"
        gbarecomp_runtime gbarecomp_debug gbarecomp_gba gbarecomp_armv4t
        "-Wl,--end-group")
endif()
# The runtime library references the in-game UI and netplay when built in.
if(GBARECOMP_NETPLAY)
    target_link_libraries(FourSwordsLinkProbe PRIVATE gbarecomp_netplay)
endif()
if(GBAGAME_RECOMP_UI)
    target_link_libraries(FourSwordsLinkProbe PRIVATE game_launcher_ui)
endif()

foreach(_exe FourSwordsRecomp FourSwordsLinkProbe)
    if(MSVC)
        target_link_options(${_exe} PRIVATE /STACK:16777216)
    elseif(MINGW OR WIN32)
        target_link_options(${_exe} PRIVATE -Wl,--stack,16777216)
    endif()
endforeach()
