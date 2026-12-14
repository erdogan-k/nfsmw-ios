# =============================================================================
#  NFSMW Recompiled - iOS app (arm64, iOS 26+)
#
#  Configure with the preset in ios/CMakePresets.json, not by hand:
#      cmake --preset ios
#      cmake --build --preset ios                 the app
#      cmake --build --preset ios --target ipa    ios/build/NFSMW.ipa, for LiveContainer
#
#  The build folder is ~/Library/Caches/nfsmw-ios/build, OUTSIDE the
#  repository: when ~/Documents is in iCloud Drive, the file provider tags
#  everything with extended attributes (com.apple.fileprovider.fpfs#P), puts
#  them back if removed, and codesign refuses to sign a bundle carrying them
#  ("resource fork, Finder information, or similar detritus not allowed").
#
#  Like Android (android/app/src/main/cpp/CMakeLists.txt), it builds:
#
#    librexruntime.dylib     the patched SDK (tools/ios/prepare_sdk.py)
#    librexgpu-xenos.dylib   the GPU plugin, which the SDK loads with dlopen
#    NFSMW                   the app executable
#
#  and packages them into NFSMW.app with MoltenVK.framework:
#
#    NFSMW.app/
#      NFSMW, Info.plist
#      Frameworks/librexruntime.dylib
#      Frameworks/librexgpu-xenos.dylib
#      Frameworks/MoltenVK.framework
#
#  All in Frameworks/ because that is where the SDK looks on iOS
#  (tools/ios/patch_ios_paths.py) and what LiveContainer signs.
#
#  TWO MODES, depending on whether there is generated code:
#
#    with the game   ios/generated/default/sources.cmake exists (your own
#                    default.xex and tools/ios/generate_code.py). The app runs
#                    the game when it finds an ISO in Documents/, and the probe
#                    otherwise.
#    probe only      no generated code: the app only carries the Vulkan probe.
#
#  THE APP WITH THE GAME CARRIES THE GAME'S TRANSLATED CODE. Like nfsmw.exe and
#  the APK: for your own devices, NOT to be shared.
# =============================================================================

cmake_minimum_required(VERSION 3.25)
project(nfsmw_ios LANGUAGES C CXX OBJC OBJCXX ASM)

if(NOT IOS)
    message(FATAL_ERROR "This is for iOS: configure with  cmake --preset ios  (see ios/README.md)")
endif()

set(NFSMW_REPO "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "NFSMW Recompiled repository root")
set(NFSMW_SDK "${NFSMW_REPO}/../rexglue-sdk-ios" CACHE PATH
    "ReXGlue SDK prepared for iOS (tools/ios/prepare_sdk.py)")
set(NFSMW_BUNDLE_ID "com.bep1s.nfsmwios" CACHE STRING "App bundle identifier")
set(NFSMW_GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/generated/default" CACHE PATH
    "Generated code for iOS (tools/ios/generate_code.py)")
# How many GENERATED files compile at once. Each is a huge block of C++ and
# clang can take more than 2 GB for one: with 16 GB of RAM and eight at once
# the Mac runs out of memory (the same limit as Android). The rest of the SDK
# has no limit.
set(NFSMW_JOBS_RECOMP "4" CACHE STRING "Generated files compiled at once")
get_filename_component(NFSMW_REPO "${NFSMW_REPO}" ABSOLUTE)
get_filename_component(NFSMW_SDK "${NFSMW_SDK}" ABSOLUTE)

# The SDK must be prepared for iOS, not just cloned: without REX_PLATFORM_IOS
# the libraries would be looked for next to LiveContainer's executable.
set(_mvk_marker "${NFSMW_SDK}/.nfsmw-ios/MoltenVK/v1.4.1.ready")
if(NOT EXISTS "${_mvk_marker}")
    message(FATAL_ERROR
        "No SDK prepared for iOS in:\n  ${NFSMW_SDK}\n"
        "Run first:  python3 tools/ios/prepare_sdk.py")
endif()
file(READ "${NFSMW_SDK}/include/rex/platform.h" _platform_h)
if(NOT _platform_h MATCHES "REX_PLATFORM_IOS")
    message(FATAL_ERROR "The SDK lacks the iOS patches. Run: python3 tools/ios/prepare_sdk.py")
endif()
# Multiplayer stays isolated from the controls SDK/build. Fail before compiling
# if the selected SDK is shared, unpatched, or has diverged from the LAN patch.
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "NFSMW_SDK=${NFSMW_SDK}"
            python3 "${NFSMW_REPO}/tools/ios/patch_ios_multiplayer.py" --status
    RESULT_VARIABLE _lan_status
    OUTPUT_VARIABLE _lan_patch OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT _lan_status EQUAL 0 OR NOT _lan_patch STREQUAL "[multiplayer] applied")
    message(FATAL_ERROR "Multiplayer needs its isolated, patched SDK. See docs/DEVELOPMENT_PROGRESS.md.")
endif()
file(STRINGS "${_mvk_marker}" _mvk_rel LIMIT_COUNT 1)
set(NFSMW_MOLTENVK_FW "${NFSMW_SDK}/.nfsmw-ios/MoltenVK/${_mvk_rel}/ios-arm64/MoltenVK.framework")
if(NOT EXISTS "${NFSMW_MOLTENVK_FW}/MoltenVK")
    message(FATAL_ERROR "Cannot find ${NFSMW_MOLTENVK_FW}/MoltenVK")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# Library paths are relative from the start (@rpath, @loader_path), not the
# build folder's: the app gets copied to the device.
set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)

set(REXGLUE_ENABLE_TRACY OFF CACHE BOOL "" FORCE)
set(REXGLUE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(REXGLUE_USE_VULKAN ON CACHE BOOL "" FORCE)
set(REXGLUE_USE_D3D12 OFF CACHE BOOL "" FORCE)
set(REXGLUE_ENABLE_DESKTOP_SDL_BACKENDS OFF CACHE BOOL "" FORCE)

# The presenter's FSR 1.0 and CAS, as on Android (see there for why). Across
# the whole tree except the generated code.
add_compile_definitions(
    $<$<NOT:$<BOOL:$<TARGET_PROPERTY:NFSMW_IS_RECOMP>>>:REX_HAS_FIDELITYFX_SDK=1>)

add_subdirectory("${NFSMW_SDK}" rexglue-sdk)

# Include paths only, as on Android: rexui and rexcore are OBJECT libraries and
# linking them would duplicate global state (the cvar registry).
add_library(nfsmw_headers INTERFACE)
target_include_directories(nfsmw_headers INTERFACE
    $<TARGET_PROPERTY:imgui,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(nfsmw_headers INTERFACE
    renderdoc
    Vulkan::Headers
    GPUOpen::VulkanMemoryAllocator
    spirv-tools-headers)

# -----------------------------------------------------------------------------
#  Generated game code, if any (single edition or multi-edition)
# -----------------------------------------------------------------------------
set(NFSMW_WITH_GAME OFF)
set(NFSMW_MULTI_EDITION OFF)
set(_edition_gen_roots "")
file(GLOB _multi_candidates LIST_DIRECTORIES true
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/editions/*")
foreach(_cand IN LISTS _multi_candidates)
    if(EXISTS "${_cand}/default/sources.cmake" AND EXISTS "${_cand}/edicion.json")
        list(APPEND _edition_gen_roots "${_cand}")
    endif()
endforeach()
list(SORT _edition_gen_roots)

if(_edition_gen_roots)
    set(NFSMW_WITH_GAME ON)
    set(NFSMW_MULTI_EDITION ON)
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS recomp=${NFSMW_JOBS_RECOMP})
    message(STATUS "NFSMW: multi-edition build (${_edition_gen_roots})")
elseif(EXISTS "${NFSMW_GEN_DIR}/sources.cmake")
    set(NFSMW_WITH_GAME ON)
    include("${NFSMW_GEN_DIR}/sources.cmake")

    add_library(nfsmw_recomp STATIC ${GENERATED_SOURCES})
    set_target_properties(nfsmw_recomp PROPERTIES NFSMW_IS_RECOMP ON)
    target_include_directories(nfsmw_recomp PRIVATE
        "${NFSMW_REPO}/app"
        "${NFSMW_REPO}/common/src"
        "${NFSMW_GEN_DIR}")
    target_link_libraries(nfsmw_recomp PUBLIC rex::runtime nfsmw_headers)
    rexglue_apply_target_settings(nfsmw_recomp)
    # As on desktop and Android: PCH, and line tables only for debug info,
    # which matters with a million generated lines.
    target_precompile_headers(nfsmw_recomp PRIVATE "${NFSMW_GEN_DIR}/nfsmw_pch.h")
    target_compile_options(nfsmw_recomp PRIVATE -gline-tables-only -Wno-unused-variable)
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS recomp=${NFSMW_JOBS_RECOMP})
    set_target_properties(nfsmw_recomp PROPERTIES JOB_POOL_COMPILE recomp)
    message(STATUS "NFSMW: with the game (${NFSMW_GEN_DIR})")
else()
    message(STATUS "NFSMW: no generated code in ${NFSMW_GEN_DIR}: probe only. "
                   "For the game: python3 tools/ios/generate_code.py")
endif()

# -----------------------------------------------------------------------------
#  The app
# -----------------------------------------------------------------------------
set(NFSMW_VERSION "0.6.2")
set(NFSMW_VERSION_CODE "13")
# The name under the icon: the full title does not fit on the home screen.
set(NFSMW_DISPLAY_NAME "NFS Most Wanted")
set(NFSMW_IOS_MIN "${CMAKE_OSX_DEPLOYMENT_TARGET}")
set(NFSMW_EXECUTABLE "NFSMW")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
               "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" @ONLY)

add_executable(nfsmw MACOSX_BUNDLE
    src/ios_main.mm
    src/iso_edition.cpp
    src/hud_upscale.mm
    src/ui_texture_prep.mm
    src/launcher.mm
    src/external_display.mm
    src/settings_catalog.mm
    src/settings_ui.mm
    src/hud_editor.mm
    src/save_manager.mm
    src/save_import.cpp
    src/save_convert.cpp
    src/multiplayer/red_lan.cpp
    src/multiplayer/servidor_ea.cpp
    src/multiplayer/pc_gateway.cpp
    src/multiplayer/lan_session.cpp
    src/multiplayer/lan_setup.mm
    src/boot_trace.cpp
    src/probe.cpp
    src/probe_apple.mm
    src/probe_memory.cpp)
set_target_properties(nfsmw PROPERTIES
    OUTPUT_NAME "${NFSMW_EXECUTABLE}"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
    # @loader_path, not @executable_path: inside LiveContainer the process
    # executable is LiveContainer's, and @executable_path would point at ITS
    # bundle. For the app's own executable, in a normal launch, they match.
    INSTALL_RPATH "@loader_path/Frameworks")
target_compile_options(nfsmw PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
target_include_directories(nfsmw PRIVATE "${NFSMW_SDK}/include"
    "${NFSMW_SDK}/thirdparty/inja/third_party/include")
target_link_libraries(nfsmw PRIVATE rex::runtime nfsmw_headers
    "-framework Foundation" "-framework UIKit" "-framework Metal" "-framework MetalFX" "-framework QuartzCore" "-framework CoreImage"
    "-framework CoreML" "-framework ImageIO"
    "-framework UniformTypeIdentifiers" z)
# The Xbox 360 language and country of the edition. With the game, from
# ios/generated/edicion.json (tools/ios/generate_code.py); without it, USA's,
# the edition this port targets (tools/ediciones/ediciones.json).
set(NFSMW_GAME_LANGUAGE "1")
set(NFSMW_GAME_COUNTRY "103")
get_filename_component(NFSMW_GENERATED "${NFSMW_GEN_DIR}/.." ABSOLUTE)
set(NFSMW_EDITION "")
if(NFSMW_WITH_GAME AND EXISTS "${NFSMW_GENERATED}/edicion.json")
    file(READ "${NFSMW_GENERATED}/edicion.json" _edition)
    string(JSON NFSMW_GAME_LANGUAGE GET "${_edition}" idioma)
    string(JSON NFSMW_GAME_COUNTRY GET "${_edition}" pais)
    string(JSON _is_reference GET "${_edition}" referencia)
    if(NOT _is_reference)
        string(JSON NFSMW_EDITION GET "${_edition}" tabla)
    endif()
endif()
target_compile_definitions(nfsmw PRIVATE
    REXGLUE_BUILD_CONFIG="$<CONFIG>"
    NFSMW_WITH_GAME=$<BOOL:${NFSMW_WITH_GAME}>
    NFSMW_MULTI_EDITION=$<BOOL:${NFSMW_MULTI_EDITION}>
    NFSMW_GAME_LANGUAGE="${NFSMW_GAME_LANGUAGE}"
    NFSMW_GAME_COUNTRY="${NFSMW_GAME_COUNTRY}")

set(_edition_plugin_targets "")
set(_edition_plugin_copy_cmds "")
set(_edition_plugin_sign_cmds "")

function(nfsmw_attach_edition _target _recomp_target _gen_root _is_plugin)
    set(_gen_dir "${_gen_root}/default")
    set(_ed_json "${_gen_root}/edicion.json")
    set(_ed_name "")
    if(EXISTS "${_ed_json}")
        file(READ "${_ed_json}" _ed_content)
        string(JSON _ed_is_ref GET "${_ed_content}" referencia)
        if(NOT _ed_is_ref)
            string(JSON _ed_name GET "${_ed_content}" tabla)
        endif()
    endif()

    set(_game_sources
        "${CMAKE_CURRENT_SOURCE_DIR}/src/game_app.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/game_hooks.cpp"
        "${NFSMW_REPO}/common/src/render_targets.cpp"
        "${NFSMW_REPO}/common/src/nfsmw_menu.cpp")

    if(_ed_name)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        set(_translated "${_gen_root}/edicion/src")
        file(GLOB _headers CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h" "${NFSMW_REPO}/common/src/*.h")
        # Private to the USA-only native_register_batches.cpp below. These are
        # already-USA return PCs, not reference-edition hook addresses to map.
        list(REMOVE_ITEM _headers "${CMAKE_CURRENT_SOURCE_DIR}/src/native_register_batch.h")
        set(_sources "")
        set(_outputs "")
        foreach(_origin IN LISTS _game_sources _headers)
            get_filename_component(_name "${_origin}" NAME)
            list(APPEND _outputs "${_translated}/${_name}")
            if(_origin IN_LIST _game_sources)
                list(APPEND _sources "${_translated}/${_name}")
            endif()
        endforeach()
        add_custom_command(
            OUTPUT ${_outputs}
            COMMAND Python3::Interpreter "${NFSMW_REPO}/tools/ediciones/ediciones.py"
                    fuentes "${_ed_name}" "${_translated}"
                    ${_game_sources} ${_headers}
            DEPENDS ${_game_sources} ${_headers}
                    "${NFSMW_REPO}/tools/ediciones/ediciones.py"
                    "${NFSMW_REPO}/tools/ediciones/${_ed_name}/direcciones.tsv"
            COMMENT "NFSMW: hook addresses to the '${_ed_name}' edition"
            VERBATIM)
        target_sources(${_target} PRIVATE ${_outputs})
        target_include_directories(${_target} PRIVATE "${_translated}")
        set(_game_sources ${_sources})
        message(STATUS "NFSMW: edition '${_ed_name}', hooks translated in ${_translated}")
    else()
        message(STATUS "NFSMW: reference edition (PAL Spain)")
    endif()

    if(_ed_name STREQUAL "usa" OR _ed_name STREQUAL "pal_eu")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env "NFSMW_SDK=${NFSMW_SDK}"
                "${Python3_EXECUTABLE}" "${NFSMW_REPO}/tools/ios/patch_ios_register_batches.py" --status
            RESULT_VARIABLE _register_batches_result
            OUTPUT_VARIABLE _register_batches_status)
        if(NOT _register_batches_result EQUAL 0 OR NOT _register_batches_status MATCHES "3 of 3 blocks applied")
            message(FATAL_ERROR "SDK lacks ordered register-batch consumer. Run NFSMW_SDK=${NFSMW_SDK} python3 tools/ios/patch_ios_register_batches.py")
        endif()
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env "NFSMW_EDITION_JSON=${_ed_json}"
                "${Python3_EXECUTABLE}" "${NFSMW_REPO}/tools/ios/patch_game_pool.py" --dir "${_gen_dir}" --status
            OUTPUT_VARIABLE _pool OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT _pool MATCHES "^\\[pool\\] applied")
            message(FATAL_ERROR "NFSMW (${_ed_name}): the generated code lacks the record pool edits "
                "(${_pool}). Run: python3 tools/ios/patch_game_pool.py --dir ${_gen_dir}")
        endif()
        set(_usa_sources src/game_pool.cpp src/game_save_id.cpp src/multiplayer/game_lan.cpp src/multiplayer/game_lan_roster.cpp src/multiplayer/game_pc_udp.cpp src/multiplayer/game_pc_race.cpp src/multiplayer/game_pc_car.cpp)
        message(STATUS "NFSMW (${_ed_name}): ${_pool}")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env "NFSMW_EDITION_JSON=${_ed_json}"
                "${Python3_EXECUTABLE}" "${NFSMW_REPO}/tools/ios/patch_game_extra_options.py"
                --dir "${_gen_dir}" --status
            OUTPUT_VARIABLE _extra OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT _extra MATCHES "^\\[extra-options\\] applied")
            message(FATAL_ERROR "NFSMW (${_ed_name}): the generated code lacks the Extra Options edits "
                "(${_extra}). Run: python3 tools/ios/patch_game_extra_options.py --dir ${_gen_dir}")
        endif()
        list(APPEND _usa_sources src/game_extra_options.cpp src/render_probe.cpp
            src/game_scene_size.cpp src/game_state.cpp src/keyboard_context.cpp src/keyboard_prompts.mm src/camera_look.cpp src/game_job_wait.cpp src/game_handoff_wait.cpp src/game_audio_budget.cpp src/game_gpr_helpers.cpp src/adaptive_qos.cpp src/frame_clock.cpp src/native_draw_census.cpp src/game_pass_cadence.cpp src/game_queue_wait.cpp
            src/native_metal_probe.mm src/native_renderer.mm src/native_register_batches.cpp src/game_constant_descriptors.cpp)
        message(STATUS "NFSMW (${_ed_name}): ${_extra}")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env "NFSMW_EDITION_JSON=${_ed_json}"
                "${Python3_EXECUTABLE}" "${NFSMW_REPO}/tools/ios/patch_game_constant_copies.py"
                --dir "${_gen_dir}" --status
            RESULT_VARIABLE _copies_result
            OUTPUT_VARIABLE _copies OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT _copies_result EQUAL 0 OR NOT _copies MATCHES "^\\[constant-copies\\] applied")
            message(FATAL_ERROR "NFSMW (${_ed_name}): generated code lacks native constant copy edits. "
                "Run: python3 tools/ios/patch_game_constant_copies.py --dir ${_gen_dir}")
        endif()
        message(STATUS "NFSMW (${_ed_name}): ${_copies}")
        target_sources(${_recomp_target} PRIVATE src/game_constant_copies.h)
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env "NFSMW_EDITION_JSON=${_ed_json}"
                "${Python3_EXECUTABLE}" "${NFSMW_REPO}/tools/ios/patch_game_constant_descriptors.py"
                --dir "${_gen_dir}" --status
            RESULT_VARIABLE _descriptors_result
            OUTPUT_VARIABLE _descriptors OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT _descriptors_result EQUAL 0 OR NOT _descriptors MATCHES "^\\[descriptor-runs\\] applied")
            message(FATAL_ERROR "NFSMW (${_ed_name}): generated code lacks descriptor-run trial. Run: python3 tools/ios/patch_game_constant_descriptors.py --dir ${_gen_dir}")
        endif()
        target_sources(${_recomp_target} PRIVATE src/game_constant_descriptors.h)
        message(STATUS "NFSMW (${_ed_name}): ${_descriptors}")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env "NFSMW_EDITION_JSON=${_ed_json}"
                "${Python3_EXECUTABLE}" "${NFSMW_REPO}/tools/ios/patch_game_transform_copies.py"
                --dir "${_gen_dir}" --status
            RESULT_VARIABLE _transforms_result
            OUTPUT_VARIABLE _transforms OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT _transforms_result EQUAL 0 OR NOT _transforms MATCHES "^\\[transform-copies\\] applied")
            message(FATAL_ERROR "NFSMW (${_ed_name}): generated code lacks native transform copy edits. "
                "Run: python3 tools/ios/patch_game_transform_copies.py --dir ${_gen_dir}")
        endif()
        message(STATUS "NFSMW (${_ed_name}): ${_transforms}")
        target_sources(${_recomp_target} PRIVATE src/game_transform_copies.h)
        set(_renderer "src/native_renderer.mm")
        if(_ed_name STREQUAL "pal_eu")
            set(_from_usa "${_gen_root}/edicion/src_usa")
            list(TRANSFORM _usa_sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
            set(_usa_headers "${CMAKE_CURRENT_SOURCE_DIR}/src/native_register_batch.h")
            set(_copies "")
            set(_copy_outputs "")
            foreach(_origin IN LISTS _usa_sources _usa_headers)
                get_filename_component(_name "${_origin}" NAME)
                list(APPEND _copy_outputs "${_from_usa}/${_name}")
                if(_origin IN_LIST _usa_sources)
                    list(APPEND _copies "${_from_usa}/${_name}")
                endif()
            endforeach()
            add_custom_command(
                OUTPUT ${_copy_outputs}
                COMMAND Python3::Interpreter "${NFSMW_REPO}/tools/ediciones/ediciones.py"
                        fuentes pal_eu --desde usa "${_from_usa}" ${_usa_sources} ${_usa_headers}
                DEPENDS ${_usa_sources} ${_usa_headers}
                        "${NFSMW_REPO}/tools/ediciones/ediciones.py"
                        "${NFSMW_REPO}/tools/ediciones/pal_eu/desde_usa.tsv"
                COMMENT "NFSMW: USA addresses of the USA features to the 'pal_eu' edition"
                VERBATIM)
            # Translated USA headers (native_register_batch.h) and multiplayer
            # neighbour headers take precedence for the translated copies.
            set_source_files_properties(${_copies} PROPERTIES
                INCLUDE_DIRECTORIES "${_from_usa};${CMAKE_CURRENT_SOURCE_DIR}/src/multiplayer")
            target_sources(${_target} PRIVATE ${_copy_outputs})
            set(_usa_sources ${_copies})
            set(_renderer "${_from_usa}/native_renderer.mm")
        endif()
        target_sources(${_target} PRIVATE ${_usa_sources})
        set_source_files_properties(${_renderer} PROPERTIES COMPILE_OPTIONS -gline-tables-only)
    else()
        message(WARNING "NFSMW (${_ed_name}): no larger record pool for this edition; with Black "
            "Edition on (--black_edition), starting the career may freeze")
    endif()

    target_sources(${_target} PRIVATE
        ${_game_sources}
        src/ingame_options.mm
        src/touch_controls.mm
        "${NFSMW_SDK}/src/ui/rex_app.cpp")
    if(NOT _is_plugin)
        target_sources(${_target} PRIVATE
            src/audio/coreaudio_driver.mm
            src/achievements_export.cpp
            src/battery.mm
            src/gpu_capture.mm
            src/display_rate.mm
            src/metal_display_pacer.mm
            src/lifecycle.mm
            src/memory_report.mm)
    endif()
    target_include_directories(${_target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${NFSMW_REPO}/common/src"
        "${_gen_dir}"
        "${NFSMW_SDK}/src/ui")
    target_link_libraries(${_target} PRIVATE ${_recomp_target}
        "-framework AudioToolbox" "-framework AVFoundation" "-framework GameController"
        "-framework Metal" "-framework MetalFX" "-framework QuartzCore" "-framework CoreImage"
        "-framework Foundation" "-framework UIKit")
endfunction()

if(NFSMW_WITH_GAME)
    if(NFSMW_MULTI_EDITION)
        # Shared host services live in the main NFSMW executable and are
        # resolved by the dynamically loaded libnfsmw_<edition>.dylib plugins.
        target_sources(nfsmw PRIVATE
            src/audio/coreaudio_driver.mm
            src/achievements_export.cpp
            src/battery.mm
            src/gpu_capture.mm
            src/display_rate.mm
            src/metal_display_pacer.mm
            src/lifecycle.mm
            src/memory_report.mm)
        target_include_directories(nfsmw PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            "${NFSMW_REPO}/common/src")
        target_link_libraries(nfsmw PRIVATE
            "-framework AudioToolbox" "-framework AVFoundation" "-framework GameController")
        target_link_options(nfsmw PRIVATE -Wl,-export_dynamic)

        foreach(_ed_root IN LISTS _edition_gen_roots)
            get_filename_component(_ed_dir_name "${_ed_root}" NAME)
            set(_ed_gen_dir "${_ed_root}/default")
            set(GENERATED_SOURCES "")
            include("${_ed_gen_dir}/sources.cmake")

            set(_recomp_tgt "nfsmw_recomp_${_ed_dir_name}")
            add_library(${_recomp_tgt} STATIC ${GENERATED_SOURCES})
            set_target_properties(${_recomp_tgt} PROPERTIES
                NFSMW_IS_RECOMP ON
                JOB_POOL_COMPILE recomp)
            target_include_directories(${_recomp_tgt} PRIVATE
                "${NFSMW_REPO}/app"
                "${NFSMW_REPO}/common/src"
                "${_ed_gen_dir}")
            target_link_libraries(${_recomp_tgt} PUBLIC rex::runtime nfsmw_headers)
            rexglue_apply_target_settings(${_recomp_tgt})
            target_precompile_headers(${_recomp_tgt} PRIVATE "${_ed_gen_dir}/nfsmw_pch.h")
            target_compile_options(${_recomp_tgt} PRIVATE -gline-tables-only -Wno-unused-variable)

            set(_plugin_tgt "nfsmw_edition_${_ed_dir_name}")
            add_library(${_plugin_tgt} SHARED)
            set_target_properties(${_plugin_tgt} PROPERTIES
                OUTPUT_NAME "nfsmw_${_ed_dir_name}"
                INSTALL_RPATH "@loader_path")
            target_compile_options(${_plugin_tgt} PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
            target_compile_definitions(${_plugin_tgt} PRIVATE
                REXGLUE_BUILD_CONFIG="$<CONFIG>"
                NFSMW_WITH_GAME=1
                NFSMW_MULTI_EDITION=1
                NFSMW_EDITION_PLUGIN=1)
            target_include_directories(${_plugin_tgt} PRIVATE
                "${NFSMW_SDK}/include"
                "${NFSMW_SDK}/thirdparty/inja/third_party/include")
            target_link_libraries(${_plugin_tgt} PRIVATE rex::runtime nfsmw_headers z)
            target_link_options(${_plugin_tgt} PRIVATE -Wl,-undefined,dynamic_lookup)

            nfsmw_attach_edition(${_plugin_tgt} ${_recomp_tgt} "${_ed_root}" TRUE)
            list(APPEND _edition_plugin_targets ${_plugin_tgt})
        endforeach()
    else()
        nfsmw_attach_edition(nfsmw nfsmw_recomp "${NFSMW_GENERATED}" FALSE)
    endif()
endif()

# The plugin is not linked: the SDK loads it with dlopen. Building it is enough.
add_dependencies(nfsmw rexgpu-xenos)

# -----------------------------------------------------------------------------
#  Packaging: the libraries into Frameworks/, and signing
#
#  Ad-hoc signature (no certificate): LiveContainer re-signs with its own on
#  install. Inside LiveContainer the entitlements that count are
#  LiveContainer's, not the app's; nfsmw.entitlements is applied anyway in
#  case the app is installed on its own.
# -----------------------------------------------------------------------------
#
#  A target of its own that runs on every build, not a POST_BUILD of nfsmw: a
#  POST_BUILD runs only when the executable relinks, so a change only in the
#  SDK (librexgpu-xenos, librexruntime) shipped the old library.
# -----------------------------------------------------------------------------
set(NFSMW_NATIVE_SHADERS_DIR "" CACHE PATH
    "Native renderer bring-up: folder of .metallib shaders to bundle (local test builds only)")
set(NFSMW_NATIVE_PIPELINE_KEYS "" CACHE FILEPATH
    "Optional local known-state pipeline catalog for preparation on fresh installs")
if(NFSMW_NATIVE_PIPELINE_KEYS AND NOT EXISTS "${NFSMW_NATIVE_PIPELINE_KEYS}")
    message(FATAL_ERROR "NFSMW_NATIVE_PIPELINE_KEYS does not exist: ${NFSMW_NATIVE_PIPELINE_KEYS}")
endif()
# Sharp HUD: the HUD texture upscaler (Real-ESRGAN x4 anime 6B, BSD-3,
# converted by tools/ml/convert_realesrgan.py), compiled into the app when
# present. Not in git (a converted model file).
set(NFSMW_HUD_UPSCALE_MODEL "$ENV{HOME}/Library/Caches/nfsmw-ios/ml-model/HudUpscale.mlpackage" CACHE PATH
    "Core ML package of the HUD texture upscaler (empty or missing: none)")
set(_hud_model_ok FALSE)
if(NFSMW_HUD_UPSCALE_MODEL AND EXISTS "${NFSMW_HUD_UPSCALE_MODEL}")
    set(_hud_model_ok TRUE)
endif()
set(_app "$<TARGET_BUNDLE_DIR:nfsmw>")
set(_fw "${_app}/Frameworks")
foreach(_plugin_tgt IN LISTS _edition_plugin_targets)
    list(APPEND _edition_plugin_copy_cmds
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${_plugin_tgt}>" "${_fw}/")
    list(APPEND _edition_plugin_sign_cmds
        COMMAND codesign --force --sign - --timestamp=none "${_fw}/$<TARGET_FILE_NAME:${_plugin_tgt}>")
endforeach()
add_custom_target(nfsmw_package ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_fw}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:rexruntime>" "$<TARGET_FILE:rexgpu-xenos>" "${_fw}/"
    ${_edition_plugin_copy_cmds}
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${NFSMW_MOLTENVK_FW}" "${_fw}/MoltenVK.framework"
    # The app icon: the asset catalog compiled into Assets.car and the
    # AppIcon*.png files that LiveContainer and the home screen show. Its
    # Info.plist keys are already in Info.plist.in.
    COMMAND xcrun actool "${CMAKE_CURRENT_SOURCE_DIR}/resources/Assets.xcassets"
            --compile "${_app}" --platform iphoneos
            --minimum-deployment-target "${CMAKE_OSX_DEPLOYMENT_TARGET}"
            --target-device iphone --target-device ipad --app-icon AppIcon
            --output-partial-info-plist "${CMAKE_CURRENT_BINARY_DIR}/actool-partial.plist"
            --output-format human-readable-text --errors --warnings
    # Native renderer bring-up: the Metal shader libraries built by
    # tools/native/build_shaders.sh from your own game files, for local test
    # builds only (-DNFSMW_NATIVE_SHADERS_DIR=...; empty: none).
    COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:${NFSMW_NATIVE_SHADERS_DIR}>,copy_directory,true>
            ${NFSMW_NATIVE_SHADERS_DIR} "${_app}/NativeShaders"
    # Metadata remains local/ignored, just like the translated shaders.
    # Remove a previous seed when the option is cleared in an existing build.
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_app}/NativeShaders"
    COMMAND ${CMAKE_COMMAND} -E rm -f "${_app}/NativeShaders/pipeline_keys.bin"
    COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:${NFSMW_NATIVE_PIPELINE_KEYS}>,copy_if_different,true>
            "${NFSMW_NATIVE_PIPELINE_KEYS}" "${_app}/NativeShaders/pipeline_keys.bin"
    # The HUD texture upscaler's model, compiled (.mlmodelc) into the app.
    COMMAND $<IF:$<BOOL:${_hud_model_ok}>,xcrun,true> $<$<BOOL:${_hud_model_ok}>:coremlcompiler>
            $<$<BOOL:${_hud_model_ok}>:compile> $<$<BOOL:${_hud_model_ok}>:${NFSMW_HUD_UPSCALE_MODEL}>
            $<$<BOOL:${_hud_model_ok}>:${_app}>
    # codesign will not sign files with extended attributes ("resource fork,
    # Finder information, or similar detritus"): the MoltenVK tar and macOS'
    # provenance tagging bring them.
    COMMAND xattr -cr "${_app}"
    COMMAND codesign --force --sign - --timestamp=none "${_fw}/MoltenVK.framework"
    COMMAND codesign --force --sign - --timestamp=none
            "${_fw}/$<TARGET_FILE_NAME:rexruntime>" "${_fw}/$<TARGET_FILE_NAME:rexgpu-xenos>"
    ${_edition_plugin_sign_cmds}
    COMMAND codesign --force --sign - --timestamp=none
            --entitlements "${CMAKE_CURRENT_SOURCE_DIR}/nfsmw.entitlements" "${_app}"
    COMMENT "NFSMW: packaging and signing NFSMW.app"
    VERBATIM)
add_dependencies(nfsmw_package nfsmw rexruntime rexgpu-xenos ${_edition_plugin_targets})

# The .ipa: Payload/NFSMW.app zipped. This is what gets imported into
# LiveContainer (or SideStore).
add_custom_target(ipa
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${CMAKE_CURRENT_BINARY_DIR}/ipa"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/ipa/Payload"
    COMMAND ditto "${_app}" "${CMAKE_CURRENT_BINARY_DIR}/ipa/Payload/NFSMW.app"
    COMMAND ${CMAKE_COMMAND} -E rm -f "${CMAKE_CURRENT_BINARY_DIR}/NFSMW.ipa"
    COMMAND ${CMAKE_COMMAND} -E chdir "${CMAKE_CURRENT_BINARY_DIR}/ipa"
            ditto -c -k --sequesterRsrc --keepParent Payload "${CMAKE_CURRENT_BINARY_DIR}/NFSMW.ipa"
    # A handy copy in the repository (ios/build/ is in .gitignore). It is a zip
    # already signed inside: iCloud's attributes do not affect it.
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_SOURCE_DIR}/build"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_BINARY_DIR}/NFSMW.ipa"
            "${CMAKE_CURRENT_SOURCE_DIR}/build/NFSMW.ipa"
    COMMENT "NFSMW: NFSMW.ipa"
    VERBATIM)
add_dependencies(ipa nfsmw_package)
