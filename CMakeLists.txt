cmake_minimum_required(VERSION 3.20)
project(EmeraldRecomp VERSION 0.1.8 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ─────────────────────────────────────────────────────────────────────
# EmeraldRecomp — static recompilation of Pokémon Emerald (GBA).
#
# Single-game repo, but built with the same per-variant scaffold as the
# FRLG / Ruby-Sapphire repos (Sonic3AndKnucklesRecomp pattern) so the
# layout is uniform across the Gen3 line. Per-variant data lives under
# variants/<name>/ (game.toml + config/ + symbols/ + generated/ + roms/).
#
#   Target          Game               ROM       Debug port
#   EmeraldRecomp   Pokémon Emerald    f3ae0881  19892
# ─────────────────────────────────────────────────────────────────────

set(GBARECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/gbarecomp"
    CACHE PATH "Path to the gbarecomp platform-core checkout")
if(ANDROID)
    set(_netplay_default OFF)
else()
    set(_netplay_default ON)
endif()
option(GBARECOMP_NETPLAY "Build desktop link-cable netplay" ${_netplay_default})
option(EMERALD_DEVTOOLS
    "Build the developer-only teleport/diagnostics commands (never ship this)"
    OFF)
set(RECOMP_UI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui"
    CACHE PATH "Path to the shared recomp-ui checkout")
set(GBARECOMP_RUNTIME_UI_ROOT "${RECOMP_UI_ROOT}"
    CACHE PATH "recomp-ui root used by the live GBA runtime adapter")
set(GBARECOMP_ENABLE_MODS ON CACHE BOOL
    "Build Emerald's built-in mod catalog and trusted-plugin runtime" FORCE)

if(NOT EXISTS "${GBARECOMP_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR
        "GBARECOMP_ROOT does not point to a gbarecomp checkout:\n"
        "  ${GBARECOMP_ROOT}\n"
        "Point it at the engine checkout (default ../gbarecomp) or pass\n"
        "-DGBARECOMP_ROOT=<path> at configure time.")
endif()

add_subdirectory("${GBARECOMP_ROOT}" gbarecomp_build EXCLUDE_FROM_ALL)

add_executable(verify_rom_hash tools/verify_rom_hash/main.cpp)

enable_testing()
add_executable(emerald_extended_view_test
    tests/extended_view_test.cpp src/emerald_extended_view.cpp src/emerald_object_view.cpp src/emerald_ui_view.cpp)
target_include_directories(emerald_extended_view_test PRIVATE src "${GBARECOMP_ROOT}/src/gba")
add_test(NAME emerald_extended_view_test COMMAND emerald_extended_view_test)
add_executable(emerald_hotkeys_test tests/hotkeys_test.cpp)
target_include_directories(emerald_hotkeys_test PRIVATE src "${GBARECOMP_ROOT}/src/runtime")
add_test(NAME emerald_hotkeys_test COMMAND emerald_hotkeys_test)
add_executable(emerald_settings_test tests/settings_test.cpp)
target_include_directories(emerald_settings_test PRIVATE src)
# Run from the project root so the test can read the shipped mod manifest and
# check that every option id and value the pad writes is a real choice.
add_test(NAME emerald_settings_test COMMAND emerald_settings_test
         WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
add_executable(emerald_hp_readout_test
    tests/a11y_hp_readout_test.cpp src/accessibility/emerald_text_filter.cpp)
target_include_directories(emerald_hp_readout_test PRIVATE src)
add_test(NAME emerald_hp_readout_test COMMAND emerald_hp_readout_test)
# Interaction result cues (ok / fail) as behaviour: the real cue layer against a
# recording sink. The regression is a cue dropped by the rate limiter and never
# retried, which is silent even though the cue exists and the sink works.
add_executable(emerald_cue_retry_test
    tests/cue_retry_test.cpp src/accessibility/emerald_cues.cpp)
target_include_directories(emerald_cue_retry_test PRIVATE src)
add_test(NAME emerald_cue_retry_test COMMAND emerald_cue_retry_test)
# The cue layer under sustained load: 12,000 frames of requests, asserting that
# every accepted cue reaches the sink exactly once with its own asset, that the
# cooldowns and the global gap still hold, that a caller-side retry lands inside
# one gap window, and that every cue class is emittable.
add_executable(emerald_cue_stress_test
    tests/cue_stress_test.cpp src/accessibility/emerald_cues.cpp)
target_include_directories(emerald_cue_stress_test PRIVATE src)
add_test(NAME emerald_cue_stress_test COMMAND emerald_cue_stress_test)
# The device-side player (A11yCues) compiled unchanged against recording Android
# stubs: decode ordering, fallback tones, the stream class and budget, and
# sustained requests. Needs only a JDK; the script exits 2 when none is found,
# which CTest reports as skipped rather than failed.
add_test(NAME emerald_cue_player_test
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/jvm/run.sh)
set_tests_properties(emerald_cue_player_test PROPERTIES SKIP_RETURN_CODE 2)
# The spoken layer driven through the real emerald_a11y.cpp and a synthetic
# guest image. One entry per regression, so each fails independently against
# the pre-fix source: PC box read/bounds, the null frame, the save-state sheet,
# the restore cache reset, the battle move-reorder screen, options, trainer
# card, party egg, Pokédex, summary (including held item/contest), and battle
# text fallback.
add_executable(emerald_pc_box_speech_test
    tests/pc_box_speech_test.cpp
    src/accessibility/emerald_a11y.cpp
    src/accessibility/emerald_text_filter.cpp
    src/accessibility/emerald_cues.cpp
    src/accessibility/emerald_nav.cpp
    src/accessibility/emerald_puzzle.cpp
    src/accessibility/emerald_map_names.cpp
    src/accessibility/emerald_sprites.cpp
    src/accessibility/emerald_terrain.cpp
    src/accessibility/emerald_trick_house.cpp)
target_include_directories(emerald_pc_box_speech_test PRIVATE
    src
    "${GBARECOMP_ROOT}/src/armv4t"
    "${GBARECOMP_ROOT}/src/gba"
    "${GBARECOMP_ROOT}/src/runtime"
    "${GBARECOMP_ROOT}/src/debug"
    $<TARGET_PROPERTY:gbarecomp_runtime,INTERFACE_INCLUDE_DIRECTORIES>)
add_test(NAME emerald_pc_box_read_test COMMAND emerald_pc_box_speech_test read)
add_test(NAME emerald_pc_box_bounds_test COMMAND emerald_pc_box_speech_test bounds)
add_test(NAME emerald_a11y_null_frame_test COMMAND emerald_pc_box_speech_test null)
# The save-state sheet is the only surface opened by a gesture; these pin its
# ordering, its availability check and its dialogue gate, plus the cache reset
# a state restore needs.
add_test(NAME emerald_save_sheet_input_test COMMAND emerald_pc_box_speech_test sheet)
add_test(NAME emerald_state_restore_reset_test COMMAND emerald_pc_box_speech_test restore)
add_test(NAME emerald_battle_move_switch_test COMMAND emerald_pc_box_speech_test move_switch)
add_test(NAME emerald_options_readout_test COMMAND emerald_pc_box_speech_test options)
add_test(NAME emerald_trainer_card_readout_test COMMAND emerald_pc_box_speech_test trainer_card)
add_test(NAME emerald_party_egg_readout_test COMMAND emerald_pc_box_speech_test party_egg)
add_test(NAME emerald_pokedex_readout_test COMMAND emerald_pc_box_speech_test pokedex)
add_test(NAME emerald_summary_readout_test COMMAND emerald_pc_box_speech_test summary)
add_test(NAME emerald_summary_item_contest_test COMMAND emerald_pc_box_speech_test summary_extra)
add_test(NAME emerald_battle_text_fallback_test COMMAND emerald_pc_box_speech_test battle_fallback)
add_test(NAME emerald_long_text_utf8_test COMMAND emerald_pc_box_speech_test long_text)
add_executable(emerald_terrain_test
    tests/emerald_terrain_test.cpp src/accessibility/emerald_terrain.cpp)
target_include_directories(emerald_terrain_test PRIVATE src)
add_test(NAME emerald_terrain_test COMMAND emerald_terrain_test)
add_executable(emerald_trick_house_test
    tests/emerald_trick_house_test.cpp src/accessibility/emerald_trick_house.cpp)
target_include_directories(emerald_trick_house_test PRIVATE src)
add_test(NAME emerald_trick_house_test COMMAND emerald_trick_house_test)
add_executable(emerald_state_slots_test tests/state_slots_test.cpp)
target_include_directories(emerald_state_slots_test PRIVATE src)
add_test(NAME emerald_state_slots_test COMMAND emerald_state_slots_test)
add_executable(emerald_a11y_text_test tests/text_decode_test.cpp)
target_include_directories(emerald_a11y_text_test PRIVATE src)
add_test(NAME emerald_a11y_text_test COMMAND emerald_a11y_text_test)
# The navigation and puzzle layers as behaviour: the real .cpp files against a
# synthetic guest memory image. tests/stubs holds the four engine headers those
# translation units include (see the note in tests/nav_puzzle_test.cpp); the
# shipped target still compiles against the engine itself.
add_executable(emerald_nav_puzzle_test
    tests/nav_puzzle_test.cpp
    src/accessibility/emerald_nav.cpp
    src/accessibility/emerald_puzzle.cpp
    src/accessibility/emerald_cues.cpp
    src/accessibility/emerald_map_names.cpp
    src/accessibility/emerald_sprites.cpp
    src/accessibility/emerald_terrain.cpp
    src/accessibility/emerald_trick_house.cpp)
target_include_directories(emerald_nav_puzzle_test PRIVATE src tests/stubs)
add_test(NAME emerald_nav_puzzle_test COMMAND emerald_nav_puzzle_test)
add_executable(emerald_view_capture_check
    tools/widescreen_capture_check.cpp src/emerald_extended_view.cpp src/emerald_object_view.cpp)
target_include_directories(emerald_view_capture_check PRIVATE src "${GBARECOMP_ROOT}/src/gba")
target_link_libraries(emerald_view_capture_check PRIVATE gbarecomp_gba)

# add_gba_variant(<target> <name> <port> <win_title> <game_name> <sha1>
#                  <crc32>)
function(add_gba_variant TARGET NAME PORT WIN_TITLE GAME_NAME ROM_SHA1 ROM_CRC32)
    set(VARIANT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/variants/${NAME}")
    set(GBA_GAME_GENERATED_ROOT "" CACHE PATH "Optional independently generated native corpus for qualification")
    set(VARIANT_GENERATED_DIR "${VARIANT_DIR}/generated")
    if(GBA_GAME_GENERATED_ROOT)
        set(VARIANT_GENERATED_DIR "${GBA_GAME_GENERATED_ROOT}")
    endif()
    if(EXISTS "${VARIANT_GENERATED_DIR}/recompiled.cpp")
        message(FATAL_ERROR
            "${NAME}: stale monolithic generated/recompiled.cpp found. "
            "Regenerate with the current gba_recompile before building.")
    endif()
    file(GLOB VARIANT_GENERATED CONFIGURE_DEPENDS
        "${VARIANT_GENERATED_DIR}/*.c"
        "${VARIANT_GENERATED_DIR}/*.cpp")

    set(VARIANT_GAME_SOURCES src/main.cpp)
    if(GBARECOMP_ENABLE_MODS)
        list(APPEND VARIANT_GAME_SOURCES
            src/emerald_extended_view.cpp
            src/emerald_object_view.cpp
            src/mods/emerald_adaptive_view_plugin.cpp
            src/emerald_ui_view.cpp
            src/mods/emerald_absolute_rtc_plugin.cpp
            src/accessibility/emerald_a11y.cpp
            src/accessibility/emerald_text_filter.cpp
            src/accessibility/emerald_cues.cpp
            src/accessibility/emerald_map_names.cpp
            src/accessibility/emerald_nav.cpp
            src/accessibility/emerald_puzzle.cpp
            src/accessibility/emerald_terrain.cpp
            src/accessibility/emerald_sprites.cpp
            src/accessibility/emerald_trick_house.cpp
            src/mods/emerald_accessibility_plugin.cpp
            src/touch/emerald_scene.cpp
            src/touch/emerald_touch.cpp
            src/touch/emerald_touch_menus.cpp
            src/touch/emerald_touch_battle.cpp
            src/touch/emerald_touch_field.cpp)
        if(EMERALD_DEVTOOLS)
            # Developer-only: warps the running game to a map tile through the
            # game's own map load, and exposes field diagnostics over TCP.
            # Not part of any player-facing build.
            list(APPEND VARIANT_GAME_SOURCES src/dev/emerald_devtools.cpp)
        endif()
    endif()
    if(ANDROID)
        # SDLActivity loads libmain.so; the shared gbarecomp Android shell
        # (gbarecomp/platform/android) builds this target as `main`.
        add_library(${TARGET} SHARED
            ${VARIANT_GAME_SOURCES}
            src/accessibility/emerald_a11y_android.cpp
            ${VARIANT_GENERATED})
    else()
        add_executable(${TARGET}
            ${VARIANT_GAME_SOURCES}
            ${VARIANT_GENERATED})
    endif()

    # Keep generated guest translation units at a bounded optimization and
    # debug-info cost. gba_recompile emits stable recompiled_NNN.cpp shards.
    set(VARIANT_RECOMPILED_SOURCES ${VARIANT_GENERATED})
    list(FILTER VARIANT_RECOMPILED_SOURCES INCLUDE REGEX
        "/recompiled_[0-9]+\\.cpp$")
    set(EMERALD_GENERATED_OPTIMIZATION "O2" CACHE STRING "Generated CPU optimization: O1 or O2")
    set_property(CACHE EMERALD_GENERATED_OPTIMIZATION PROPERTY STRINGS O1 O2)
    if(NOT EMERALD_GENERATED_OPTIMIZATION MATCHES "^(O1|O2)$")
        message(FATAL_ERROR "EMERALD_GENERATED_OPTIMIZATION must be O1 or O2")
    endif()
    if(VARIANT_RECOMPILED_SOURCES)
        set_source_files_properties(${VARIANT_RECOMPILED_SOURCES} PROPERTIES
            COMPILE_OPTIONS "-${EMERALD_GENERATED_OPTIMIZATION};-g0")
    endif()

    target_include_directories(${TARGET} PRIVATE
        "${GBARECOMP_ROOT}/src/armv4t"
        "${GBARECOMP_ROOT}/src/gba"
        "${GBARECOMP_ROOT}/src/runtime"
        "${GBARECOMP_ROOT}/src/debug"
        src)

    target_link_libraries(${TARGET} PRIVATE
        "-Wl,--start-group"
        gbarecomp_runtime
        gbarecomp_debug
        gbarecomp_gba
        gbarecomp_armv4t
        "-Wl,--end-group")

    if(ANDROID)
        # The spoken-UI bridge reaches Android TextToSpeech and the activity
        # through SDL, which the shared Android shell provides.
        if(NOT TARGET SDL2::SDL2)
            find_package(SDL2 REQUIRED)
        endif()
        target_link_libraries(${TARGET} PRIVATE SDL2::SDL2)
    endif()

    target_compile_definitions(${TARGET} PRIVATE
        GBARECOMP_GAME_VERSION="${PROJECT_VERSION}"
        GBARECOMP_DEFAULT_DEBUG_PORT=${PORT}
        GBARECOMP_WINDOW_TITLE="${WIN_TITLE}"
        GBARECOMP_DEFAULT_GAME_CONFIG="variants/${NAME}/game.toml"
        GBARECOMP_BUILTIN_NAME="${GAME_NAME}"
        GBARECOMP_BUILTIN_SHA1="${ROM_SHA1}"
        GBARECOMP_BUILTIN_CRC32=${ROM_CRC32}
        GBARECOMP_BUILTIN_REGION="USA")
    if(EMERALD_DEVTOOLS)
        target_compile_definitions(${TARGET} PRIVATE EMERALD_DEVTOOLS=1)
    endif()

    if(GBARECOMP_NETPLAY)
        target_link_libraries(${TARGET} PRIVATE gbarecomp_netplay)
        gbarecomp_target_netplay_identity(${TARGET} "${CMAKE_CURRENT_SOURCE_DIR}" "${VARIANT_GENERATED_DIR}")
        set_property(SOURCE src/main.cpp APPEND PROPERTY COMPILE_DEFINITIONS GBAGAME_NETPLAY=1)
    endif()

    if(GBAGAME_RECOMP_UI)
        target_link_libraries(${TARGET} PRIVATE game_launcher_ui)
        # Per-variant box art: variants share one build dir, so each stages
        # its own file and points its exe at it (RunOptions.launcher_boxart).
        set(VARIANT_BOXART "${VARIANT_DIR}/launcher/boxart.tga")
        if(EXISTS "${VARIANT_BOXART}")
            add_custom_command(TARGET ${TARGET} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory
                    $<TARGET_FILE_DIR:${TARGET}>/assets/img
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${VARIANT_BOXART}"
                    $<TARGET_FILE_DIR:${TARGET}>/assets/img/boxart_${NAME}.tga
                VERBATIM)
            target_compile_definitions(${TARGET} PRIVATE
                GBARECOMP_BOXART="assets/img/boxart_${NAME}.tga")
        endif()
    endif()

    # 256 MB stack reserve — see FireRedRecomp/CMakeLists.txt rationale
    # (Win64 SEH unwind table scales with ~90k recompiled functions).
    if(MSVC)
        target_link_options(${TARGET} PRIVATE /STACK:268435456)
    elseif(MINGW OR WIN32)
        target_link_options(${TARGET} PRIVATE -Wl,--stack,268435456)
    endif()
endfunction()

# ─────────────────────────────────────────────────────────────────────
# recomp-ui pre-boot launcher (Dear ImGui), consumed as a git submodule
# (junctioned locally to the shared checkout). Isolated in its own
# static lib so recomp-ui's sources + RECOMP_LAUNCHER define never
# touch the giant generated/*.c TU flags — only main.cpp (gated on
# GBAGAME_RECOMP_UI) and launcher_boot.cpp know the launcher exists.
# ─────────────────────────────────────────────────────────────────────
option(GBAGAME_RECOMP_UI "Build the recomp-ui pre-boot launcher" ON)
if(GBAGAME_RECOMP_UI)
    include(${RECOMP_UI_ROOT}/recomp_ui.cmake)
    add_library(game_launcher_ui STATIC src/game_launcher_boot.cpp)
    target_include_directories(game_launcher_ui PRIVATE
        "${GBARECOMP_ROOT}/src/runtime"   # launcher_seam.h + runtime.h
        "${GBARECOMP_ROOT}/src/gba"
        src
    )
    if(GBARECOMP_ENABLE_MODS)
        target_compile_definitions(game_launcher_ui PRIVATE
            GBARECOMP_ENABLE_MODS=1)
    endif()
    recomp_target_launcher_ui(game_launcher_ui CONSOLE gba)
    if(GBARECOMP_NETPLAY)
        gbarecomp_target_netplay_launcher(game_launcher_ui)
    endif()
    set_target_properties(game_launcher_ui PROPERTIES POSITION_INDEPENDENT_CODE ON)
    # Android builds provide SDL2 from the shared shell's SDL subproject.
    if(NOT TARGET SDL2::SDL2)
        find_package(SDL2 REQUIRED)
    endif()
    target_link_libraries(game_launcher_ui PUBLIC SDL2::SDL2)
    if(WIN32)
        target_link_libraries(game_launcher_ui PUBLIC opengl32)
    endif()
    set_property(SOURCE src/main.cpp APPEND PROPERTY COMPILE_DEFINITIONS GBAGAME_RECOMP_UI)
endif()

# Emerald — USA, sha1 f3ae0881…
if(ANDROID)
    set(EMERALD_TARGET main)
else()
    set(EMERALD_TARGET EmeraldRecomp)
endif()
add_gba_variant(${EMERALD_TARGET} emerald 19892 "EmeraldRecomp"
    "Pokemon Emerald (USA)" "f3ae088181bf583e55daf962a92bb46f4f1d07b7" 0x1F1C08FB)
if(GBARECOMP_NETPLAY AND NOT ANDROID)
    gbarecomp_target_netplay_view_probe(${EMERALD_TARGET} tests/netplay_view_probe.cpp)
endif()

# Ship the game-owned mod catalog; fresh profiles enable adaptive widescreen.
# (Android packages the catalog into the app payload instead.)
set(EMERALD_PRELOADED_MODS "${CMAKE_CURRENT_SOURCE_DIR}/mods/preloaded")
if(NOT ANDROID AND EXISTS "${EMERALD_PRELOADED_MODS}/packages")
    add_custom_command(TARGET EmeraldRecomp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${EMERALD_PRELOADED_MODS}"
            "$<TARGET_FILE_DIR:EmeraldRecomp>/mods"
        COMMENT "Preloading the Emerald mod catalog")
endif()
