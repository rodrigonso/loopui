cmake_minimum_required(VERSION 3.25)

project(LoopUI VERSION 0.7.0 LANGUAGES CXX)

set(CMAKE_OPTIMIZE_DEPENDENCIES ON)

if(WIN32)
    enable_language(RC)
elseif(APPLE)
    enable_language(OBJCXX)
else()
    message(FATAL_ERROR "LoopUI's CMake build supports Windows and macOS only.")
endif()

if(NOT CMAKE_GENERATOR STREQUAL "Ninja Multi-Config")
    message(FATAL_ERROR "LoopUI requires the Ninja Multi-Config generator.")
endif()

option(LOOPUI_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
set(_loopui_extra_warnings
    -Wshadow
    -Wundef
    -Wimplicit-fallthrough
    -Wunreachable-code
    -Wunreachable-code-return
    -Wunreachable-code-break
    -Wconditional-uninitialized
    -Wunused-macros
    -Wcomma
    -Wformat=2
    -Wnon-virtual-dtor
    -Wsuggest-override)

if(WIN32)
    get_filename_component(_loopui_cxx_compiler "${CMAKE_CXX_COMPILER}" NAME)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
       OR NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
       OR NOT _loopui_cxx_compiler MATCHES "^clang-cl(\\.exe)?$")
        message(FATAL_ERROR "LoopUI requires LLVM clang-cl; cl.exe and other compilers are unsupported.")
    endif()

    foreach(_tool_var IN ITEMS CMAKE_LINKER CMAKE_AR CMAKE_RC_COMPILER)
        get_filename_component(_tool_name "${${_tool_var}}" NAME)
        if(_tool_var STREQUAL "CMAKE_LINKER" AND NOT _tool_name MATCHES "^lld-link(\\.exe)?$")
            message(FATAL_ERROR "LoopUI requires lld-link.")
        elseif(_tool_var STREQUAL "CMAKE_AR" AND NOT _tool_name MATCHES "^llvm-lib(\\.exe)?$")
            message(FATAL_ERROR "LoopUI requires llvm-lib.")
        elseif(_tool_var STREQUAL "CMAKE_RC_COMPILER" AND NOT _tool_name MATCHES "^llvm-rc(\\.exe)?$")
            message(FATAL_ERROR "LoopUI requires llvm-rc.")
        endif()
    endforeach()

    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

    # CMake's MSVC defaults enable exceptions globally and use /Ob2 in Release. Keep
    # Debug's exception model, but express the optimized Release contract without
    # contradictory flags later on each target.
    string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(APPEND CMAKE_CXX_FLAGS_DEBUG " /EHsc")
    string(REPLACE "/Ob2" "/Ob3" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
    string(APPEND CMAKE_CXX_FLAGS_RELEASE " /EHs-c-")

    list(TRANSFORM _loopui_extra_warnings PREPEND "/clang:")
    set(_loopui_common_compile_options
        /W4
        /GS
        /permissive-
        ${_loopui_extra_warnings}
        "$<$<CONFIG:Debug>:/clang:-gcodeview-ghash>"
        "$<$<CONFIG:Debug>:/clang:-ftrivial-auto-var-init=pattern>")
    if(LOOPUI_WARNINGS_AS_ERRORS)
        list(APPEND _loopui_common_compile_options /WX)
    endif()
    # Fast math, with two exceptions that keep Release giving the values Debug does. NaN and
    # infinity stay real values: under finite-math-only the compiler may assume no double is
    # either, which folds every isnan and isfinite to a constant. And a division stays a division:
    # reciprocal math turns x / 1000 into x * 0.001, which is a bit off, so a value rounded to
    # 0.291 reads as 0.29100000000000004 and no longer equals 0.291.
    set(_loopui_release_compile_options
        /Gw
        /fp:fast
        /clang:-fno-finite-math-only
        /clang:-fno-reciprocal-math
        -flto=full)
elseif(APPLE)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang"
       OR NOT CMAKE_OBJCXX_COMPILER_ID STREQUAL "AppleClang")
        message(FATAL_ERROR "LoopUI requires AppleClang for C++ and Objective-C++ on macOS.")
    endif()
    if(NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
        message(FATAL_ERROR "LoopUI's macOS build requires CMAKE_OSX_ARCHITECTURES=arm64.")
    endif()
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET STREQUAL "14.0")
        message(FATAL_ERROR "LoopUI's macOS build requires CMAKE_OSX_DEPLOYMENT_TARGET=14.0.")
    endif()

    set(_loopui_common_compile_options
        -Wall
        -Wextra
        ${_loopui_extra_warnings}
        "$<$<CONFIG:Debug>:-ftrivial-auto-var-init=pattern>")
    if(LOOPUI_WARNINGS_AS_ERRORS)
        list(APPEND _loopui_common_compile_options -Werror)
    endif()
    # As on Windows: fast math, with NaN and infinity kept and divisions exact.
    set(_loopui_release_compile_options
        -ffast-math
        -fno-finite-math-only
        -fno-reciprocal-math
        -g
        -flto=full)
endif()

set_property(GLOBAL PROPERTY _LOOPUI_COMMON_COMPILE_OPTIONS ${_loopui_common_compile_options})
set_property(GLOBAL PROPERTY _LOOPUI_RELEASE_COMPILE_OPTIONS ${_loopui_release_compile_options})
unset(_loopui_extra_warnings)
unset(_loopui_common_compile_options)
unset(_loopui_release_compile_options)

function(loopui_configure_compilation target)
    get_property(_loopui_common_options GLOBAL PROPERTY _LOOPUI_COMMON_COMPILE_OPTIONS)
    get_property(_loopui_release_options GLOBAL PROPERTY _LOOPUI_RELEASE_COMPILE_OPTIONS)
    if(WIN32)
        set_property(TARGET ${target} PROPERTY
            MSVC_DEBUG_INFORMATION_FORMAT ProgramDatabase)
    endif()
    target_compile_options(${target} PRIVATE
        ${_loopui_common_options}
        "$<$<CONFIG:Release>:${_loopui_release_options}>"
        "$<$<AND:$<BOOL:${APPLE}>,$<COMPILE_LANGUAGE:OBJCXX>>:-fobjc-arc>")
    if(APPLE)
        get_target_property(_loopui_target_type ${target} TYPE)
        if(_loopui_target_type STREQUAL "EXECUTABLE"
           OR _loopui_target_type STREQUAL "SHARED_LIBRARY"
           OR _loopui_target_type STREQUAL "MODULE_LIBRARY")
            target_link_options(${target} PRIVATE "$<$<CONFIG:Release>:-flto=full>")
        endif()
    endif()
endfunction()

set(LOOPUI_CORE_SOURCES
    loopui/core/crash.cpp
    loopui/core/json.cpp
    loopui/core/perf.cpp
    loopui/core/time.cpp
    loopui/core/types/arena.cpp
    loopui/core/types/schar.cpp
    loopui/core/types/spool.cpp
    loopui/core/types/synchronization.cpp)

set(LOOPUI_PLATFORM_SOURCES
    loopui/platform/crash/crash.cpp
    loopui/platform/event_queue/event_queue.cpp
    loopui/platform/filesystem/filesystem.cpp
    loopui/platform/clipboard/clipboard.cpp
    loopui/platform/desktop/desktop.cpp
    loopui/platform/resources/resources.cpp
    loopui/platform/http/http.cpp
    loopui/platform/icons/icons.cpp
    loopui/platform/text/family.cpp
    loopui/platform/input/drop.cpp
    loopui/platform/input/input.cpp
    loopui/platform/logging/logger.cpp
    loopui/platform/tasks/tasks.cpp)

set(LOOPUI_HOST_SOURCES
    loopui/host/host.cpp)

set(LOOPUI_IMAGE_SOURCES
    loopui/platform/image/image_internal.cpp)

set(LOOPUI_RENDERER_SOURCES
    loopui/platform/renderer/commands.cpp
    loopui/platform/renderer/image.cpp
    loopui/platform/renderer/internal/draw_list.cpp
    loopui/platform/renderer/internal/glyph_atlas.cpp
    loopui/platform/renderer/internal/image_cache.cpp
    loopui/platform/renderer/internal/material.cpp
    loopui/platform/renderer/path.cpp
    loopui/platform/renderer/text.cpp)

set(LOOPUI_UI_SOURCES
    loopui/ui/frame.cpp
    loopui/ui/ui.cpp
    loopui/ui/input_router.cpp
    loopui/ui/snapshot.cpp
    loopui/ui/input/actions.cpp
    loopui/ui/layout.cpp
    loopui/ui/animations.cpp
    loopui/ui/settings.cpp
    loopui/ui/theme.cpp
    loopui/ui/components/controls/app_bar.cpp
    loopui/ui/components/controls/badge.cpp
    loopui/ui/components/controls/button.cpp
    loopui/ui/components/controls/checkbox.cpp
    loopui/ui/components/primitives/container.cpp
    loopui/ui/components/primitives/divider.cpp
    loopui/ui/components/composites/collections/command_palette.cpp
    loopui/ui/components/composites/collections/filterable_list_view.cpp
    loopui/ui/components/composites/pickers/combo_box.cpp
    loopui/ui/components/composites/overlays/dropdown_menu.cpp
    loopui/ui/components/composites/overlays/menu_bar.cpp
    loopui/ui/components/composites/overlays/overlay.cpp
    loopui/ui/components/primitives/grid.cpp
    loopui/ui/components/primitives/icon.cpp
    loopui/ui/components/primitives/image.cpp
    loopui/ui/components/composites/internal/filter_core.cpp
    loopui/ui/components/composites/internal/grid_core.cpp
    loopui/ui/components/composites/internal/list_core.cpp
    loopui/ui/components/composites/collections/list_view.cpp
    loopui/ui/components/composites/overlays/modal.cpp
    loopui/ui/components/internal/component.cpp
    loopui/ui/components/internal/scroll_core.cpp
    loopui/ui/components/internal/reorder_core.cpp
    loopui/ui/components/primitives/scrollbar.cpp
    loopui/ui/components/controls/segmented_button.cpp
    loopui/ui/components/primitives/spinner.cpp
    loopui/ui/components/composites/collections/table_view.cpp
    loopui/ui/components/composites/tabs/tabs.cpp
    loopui/ui/components/primitives/text.cpp
    loopui/ui/components/internal/text_core.cpp
    loopui/ui/components/controls/text_editor.cpp
    loopui/ui/components/controls/text_input.cpp
    loopui/ui/components/controls/toggle.cpp
    loopui/ui/components/internal/type_ahead.cpp
    loopui/ui/components/composites/overlays/tooltip.cpp
    loopui/ui/components/composites/overlays/popover.cpp
    loopui/ui/components/composites/overlays/toast.cpp
    loopui/ui/components/composites/overlays/sheet.cpp
    loopui/ui/components/controls/slider.cpp
    loopui/ui/components/controls/radio_group.cpp
    loopui/ui/components/composites/fields/number_field.cpp
    loopui/ui/components/controls/split_view.cpp
    loopui/ui/components/controls/accordion.cpp
    loopui/ui/components/controls/card.cpp
    loopui/ui/components/controls/toolbar.cpp
    loopui/ui/components/controls/breadcrumb.cpp
    loopui/ui/components/controls/link.cpp
    loopui/ui/components/controls/rich_text.cpp
    loopui/ui/components/primitives/progress.cpp
    loopui/ui/components/controls/alert.cpp
    loopui/ui/components/controls/avatar.cpp
    loopui/ui/components/controls/empty_state.cpp
    loopui/ui/components/controls/chip.cpp
    loopui/ui/components/composites/fields/tag_input.cpp
    loopui/ui/components/controls/calendar.cpp
    loopui/ui/components/controls/file_drop_zone.cpp
    loopui/ui/components/controls/form_field.cpp
    loopui/ui/components/controls/pagination.cpp
    loopui/ui/components/controls/stepper.cpp
    loopui/ui/components/composites/pickers/date_picker.cpp
    loopui/ui/components/composites/pickers/multi_select.cpp
    loopui/ui/components/composites/pickers/time_picker.cpp
    loopui/ui/components/composites/pickers/tree_select.cpp
    loopui/ui/components/composites/pickers/color_picker.cpp
    loopui/ui/components/composites/internal/picker_core.cpp
    loopui/ui/components/composites/internal/selection_core.cpp
    loopui/ui/components/composites/collections/tree_view.cpp)

set(LOOPUI_WINDOWS_BACKEND_SOURCES
    loopui/platform/crash/win32/win32_crash.cpp
    loopui/platform/filesystem/win32/win32_filesystem.cpp
    loopui/platform/clipboard/win32/win32_clipboard.cpp
    loopui/platform/desktop/win32/win32_desktop.cpp
    loopui/platform/http/winhttp/winhttp_http.cpp
    loopui/platform/resources/win32/win32_resources.cpp
    loopui/platform/image/wic/wic_image.cpp
    loopui/platform/icons/win32/win32_icons.cpp
    loopui/platform/input/win32/win32_input.cpp
    loopui/platform/windowing/win32/win32_direct_manipulation.cpp
    loopui/platform/windowing/win32/win32_drop.cpp
    loopui/platform/windowing/win32/win32_windowing.cpp
    loopui/platform/tasks/win32/win32_tasks.cpp
    loopui/core/memory/win32/win32_memory.cpp
    loopui/platform/logging/win32/win32_logger.cpp
    loopui/platform/text/win32/win32_typography.cpp
    loopui/platform/renderer/d3d11/d3d11_material.cpp
    loopui/platform/renderer/d3d11/d3d11_renderer.cpp
    loopui/platform/renderer/d3d11/d3d11_text.cpp)

if(APPLE)
    function(_loopui_select_apple_source output)
        foreach(_candidate IN LISTS ARGN)
            if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_candidate}")
                set(${output} "${_candidate}" PARENT_SCOPE)
                return()
            endif()
        endforeach()
        list(JOIN ARGN " or " _expected)
        message(FATAL_ERROR "LoopUI's macOS backend is missing ${_expected}.")
    endfunction()

    _loopui_select_apple_source(LOOPUI_IMAGEIO_SOURCE
        loopui/platform/image/imageio/imageio_image.mm
        loopui/platform/image/imageio/imageio_image.cpp)
    _loopui_select_apple_source(LOOPUI_MACOS_TYPOGRAPHY_SOURCE
        loopui/platform/text/macos/macos_typography.mm
        loopui/platform/text/macos/macos_typography.cpp)
    file(GLOB LOOPUI_METAL_BACKEND_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/loopui/platform/renderer/metal/*.mm")
    if(NOT LOOPUI_METAL_BACKEND_SOURCES)
        message(FATAL_ERROR "LoopUI's macOS backend has no renderer/metal/*.mm sources.")
    endif()

    set(LOOPUI_MACOS_BACKEND_SOURCES
        loopui/platform/crash/macos/macos_crash.cpp
        loopui/platform/filesystem/macos/macos_filesystem.mm
        loopui/platform/clipboard/macos/macos_clipboard.mm
        loopui/platform/desktop/macos/macos_desktop.mm
        loopui/platform/http/nsurlsession/nsurlsession_http.mm
        loopui/platform/resources/macos/macos_resources.mm
        loopui/platform/icons/macos/macos_icons.cpp
        ${LOOPUI_IMAGEIO_SOURCE}
        loopui/platform/input/macos/macos_input.mm
        loopui/platform/windowing/macos/macos_windowing.mm
        loopui/platform/tasks/macos/macos_tasks.mm
        loopui/core/memory/macos/macos_memory.cpp
        loopui/platform/logging/macos/macos_logger.cpp
        ${LOOPUI_MACOS_TYPOGRAPHY_SOURCE}
        ${LOOPUI_METAL_BACKEND_SOURCES})
endif()

# Every portable header, auto-discovered and compiled alone in a generated translation unit
# below (with PCH disabled, LOOPUI_NO_SHORT_NAMES, and layering_assertions.h).
#
# This proves every portable header is self-contained and cannot transitively pull OS headers
# into the portable layer without tripping a compile error.
file(GLOB_RECURSE LOOPUI_PORTABLE_HEADERS CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/loopui/*.h")
list(FILTER LOOPUI_PORTABLE_HEADERS EXCLUDE REGEX
    "^loopui/(win32|macos|layering_assertions)\\.h$|/(win32|macos|d3d11|metal|winhttp|nsurlsession|wic|imageio)/")
list(SORT LOOPUI_PORTABLE_HEADERS)

option(LOOPUI_BUILD_HEADER_CHECKS "Compile each portable header on its own" ${PROJECT_IS_TOP_LEVEL})
set(LOOPUI_SELF_CONTAINED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/self_contained")
set(LOOPUI_SELF_CONTAINED_SOURCES "")
if(LOOPUI_BUILD_HEADER_CHECKS)
    foreach(_header IN LISTS LOOPUI_PORTABLE_HEADERS)
        string(REGEX REPLACE "[/.]" "_" _stem "${_header}")
        set(_generated "${LOOPUI_SELF_CONTAINED_DIR}/${_stem}.cpp")
        file(GENERATE OUTPUT "${_generated}" CONTENT
"// Generated by CMakeLists.txt — do not edit.
//
// Compiles ${_header} with nothing included before it. A failure here means the header is
// not self-contained: add the include it depends on rather than relying on include order.
#include \"${_header}\"
#include \"loopui/layering_assertions.h\"
namespace LoopUISelfContained { inline constexpr int ${_stem} = 1; }
")
        list(APPEND LOOPUI_SELF_CONTAINED_SOURCES "${_generated}")
    endforeach()
endif()

if(PROJECT_IS_TOP_LEVEL)
    add_subdirectory(tools)
endif()

set(LOOPUI_SHADER_ABI_HEADER
    "${CMAKE_CURRENT_SOURCE_DIR}/loopui/platform/renderer/internal/shader_abi.h")

option(LOOPUI_BUILD_TESTS "Build the LoopUI tests" ${PROJECT_IS_TOP_LEVEL})
if(LOOPUI_BUILD_TESTS)
    enable_testing()
endif()
if(WIN32)
    set(LOOPUI_SHADER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/shaders")
    set(_shader_extension hlsl)
    set(_loopshader_build "${CMAKE_CURRENT_BINARY_DIR}/loopshader")
    set(_translator "${_loopshader_build}/loopshader.exe")
    file(GLOB _loopshader_inputs CONFIGURE_DEPENDS
        "tools/loopshader/src/*.cpp" "tools/loopshader/src/*.h" "tools/loopshader/include/*.h")
    set(_loopshader_outputs "${_translator}")
    if(LOOPUI_BUILD_TESTS)
        list(APPEND _loopshader_inputs tools/loopshader/tests/tests.cpp)
        list(APPEND _loopshader_outputs "${_loopshader_build}/loopshader_tests.exe")
        add_test(NAME loopshader_tests COMMAND "${_loopshader_build}/loopshader_tests.exe")
    endif()
    add_custom_command(
        OUTPUT ${_loopshader_outputs}
        COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" "-DBUILD=${_loopshader_build}"
            "-DNINJA=${CMAKE_MAKE_PROGRAM}" "-DLLVM=${LOOPUI_LLVM_ROOT}" "-DTARGET_ARCH=${LOOPUI_ARCH}"
            "-DHOST_ARCH=${CMAKE_HOST_SYSTEM_PROCESSOR}" "-DTESTS=${LOOPUI_BUILD_TESTS}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_loopshader.cmake"
        DEPENDS ${_loopshader_inputs} tools/loopshader/CMakeLists.txt cmake/build_loopshader.cmake cmake/toolchains/windows-llvm.cmake
        VERBATIM)
else()
    set(LOOPUI_SHADER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/macos/$<CONFIG>/metal")
    set(_shader_extension metal)
    set(LOOPSHADER_BUILD_TESTS ${LOOPUI_BUILD_TESTS})
    add_subdirectory(tools/loopshader)
    loopui_configure_compilation(loopshader_lib)
    loopui_configure_compilation(loopshader)
    if(LOOPUI_BUILD_TESTS)
        loopui_configure_compilation(loopshader_tests)
    endif()
    set(_translator loopshader)
endif()

set(_shader_constants "${LOOPUI_SHADER_OUTPUT_DIR}/constants.wgsl")
add_custom_command(
    OUTPUT "${_shader_constants}"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${LOOPUI_SHADER_ABI_HEADER}" "-DOUTPUT=${_shader_constants}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/shader_constants.cmake"
    DEPENDS "${LOOPUI_SHADER_ABI_HEADER}" cmake/shader_constants.cmake
    VERBATIM)

function(loopui_translate_shader name)
    set(_dir "${CMAKE_CURRENT_SOURCE_DIR}/loopui/platform/renderer/shaders")
    set(_translated "${LOOPUI_SHADER_OUTPUT_DIR}/${name}.${_shader_extension}")
    set(_shared)
    set(_hlsl_args --target hlsl)
    set(_metal_args --target msl)
    if(name MATCHES "_cs$")
        # Metal shares one texture slot space; D3D11 separates SRVs and UAVs.
        list(APPEND _hlsl_args --bind 0:1=0 --bind 0:2=0 --bind 0:3=0)
        list(APPEND _metal_args --bind 0:1=0 --bind 0:2=1 --bind 0:3=0)
    else()
        list(APPEND _metal_args --bind 1:0=2 --bind 1:4=3)
        list(APPEND _shared "${_shader_constants}" "${_dir}/clip.wgsl")
    endif()
    foreach(_module IN LISTS ARGN)
        list(APPEND _shared "${_dir}/${_module}.wgsl")
    endforeach()
    if(name STREQUAL "quad_ps")
        list(APPEND _shared "${_dir}/quad_ps.wgsl")
        set(_hlsl_sources "${_dir}/quad_dwrite.wgsl" ${_shared})
        set(_metal_sources "${_dir}/quad_coretext.wgsl" ${_shared})
    else()
        set(_hlsl_sources "${_dir}/${name}.wgsl" ${_shared})
        set(_metal_sources ${_hlsl_sources})
    endif()
    if(WIN32)
        set(_sources ${_hlsl_sources})
        set(_args ${_hlsl_args})
        if(LOOPUI_BUILD_TESTS)
            add_test(NAME LoopUIShaderMetal_${name} COMMAND "${_translator}" ${_metal_sources}
                ${_metal_args} -o "${_loopshader_build}/${name}.metal")
        endif()
    else()
        set(_sources ${_metal_sources})
        set(_args ${_metal_args})
    endif()
    add_custom_command(
        OUTPUT "${_translated}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${LOOPUI_SHADER_OUTPUT_DIR}"
        COMMAND "${_translator}" ${_sources} ${_args} -o "${_translated}"
        DEPENDS "${_translator}" ${_sources}
        VERBATIM)
    set(_translated_shaders ${_translated_shaders} "${_translated}" PARENT_SCOPE)
endfunction()

set(_translated_shaders)
loopui_translate_shader(kawase_blur_cs)
loopui_translate_shader(compose_cs)
loopui_translate_shader(downscale_cs)
loopui_translate_shader(path_vs vertex)
loopui_translate_shader(path_ps box coverage)
loopui_translate_shader(quad_vs vertex)
loopui_translate_shader(quad_ps box coverage)

if(WIN32)
    find_program(LOOPUI_FXC NAMES fxc REQUIRED)

    function(loopui_compile_shader filename profile entry)
        set(_source "${LOOPUI_SHADER_OUTPUT_DIR}/${filename}.hlsl")
        if(ARGC GREATER 3)
            set(_source "${LOOPUI_SHADER_OUTPUT_DIR}/${ARGV3}.hlsl")
        endif()
        set(_header "${LOOPUI_SHADER_OUTPUT_DIR}/${filename}.h")
        add_custom_command(
            OUTPUT "${_header}"
            COMMAND "${LOOPUI_FXC}" /nologo /WX /E "${entry}" /T "${profile}" /O3
                    /Fh "${_header}" /Vn "g_${filename}" "${_source}"
            DEPENDS "${_source}"
            VERBATIM)
        set(LOOPUI_SHADER_OUTPUTS ${LOOPUI_SHADER_OUTPUTS} "${_header}" PARENT_SCOPE)
    endfunction()

    set(LOOPUI_SHADER_OUTPUTS)
    loopui_compile_shader(quad_vs vs_5_0 loopui_quad_vertex)
    loopui_compile_shader(quad_ps ps_5_0 loopui_quad_fragment)
    loopui_compile_shader(quad_alpha_ps ps_5_0 loopui_quad_alpha quad_ps)
    loopui_compile_shader(quad_flat_ps ps_5_0 loopui_quad_flat quad_ps)
    loopui_compile_shader(path_vs vs_5_0 loopui_path_vertex)
    loopui_compile_shader(path_ps ps_5_0 loopui_path_fragment)
    loopui_compile_shader(kawase_blur_cs cs_5_0 loopui_kawase_blur)
    loopui_compile_shader(compose_cs cs_5_0 loopui_compose)
    loopui_compile_shader(downscale_cs cs_5_0 loopui_downscale)
    set(LOOPUI_LIBRARY_SHADER_SOURCES ${LOOPUI_SHADER_OUTPUTS})
elseif(APPLE)
    find_program(LOOPUI_XCRUN xcrun REQUIRED)
    set(_loopui_air_outputs)
    foreach(_source IN LISTS _translated_shaders)
        cmake_path(REPLACE_EXTENSION _source .air OUTPUT_VARIABLE _air)
        add_custom_command(
            OUTPUT "${_air}"
            COMMAND "${LOOPUI_XCRUN}" -sdk macosx metal -c
                    -mmacosx-version-min=14.0 "${_source}" -o "${_air}"
            DEPENDS "${_source}"
            VERBATIM)
        list(APPEND _loopui_air_outputs "${_air}")
    endforeach()
    set(LOOPUI_METALLIB "${LOOPUI_SHADER_OUTPUT_DIR}/LoopUI.metallib")
    add_custom_command(
        OUTPUT "${LOOPUI_METALLIB}"
        COMMAND "${LOOPUI_XCRUN}" -sdk macosx metallib
                ${_loopui_air_outputs} -o "${LOOPUI_METALLIB}"
        DEPENDS ${_loopui_air_outputs}
        VERBATIM)
    set(LOOPUI_METALLIB_HEADER "${LOOPUI_SHADER_OUTPUT_DIR}/loopui_metallib.h")
    add_custom_command(
        OUTPUT "${LOOPUI_METALLIB_HEADER}"
        COMMAND "${CMAKE_COMMAND}"
                "-DINPUT=${LOOPUI_METALLIB}"
                "-DOUTPUT=${LOOPUI_METALLIB_HEADER}"
                "-DSYMBOL=g_loopui_metallib"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_binary.cmake"
        DEPENDS "${LOOPUI_METALLIB}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_binary.cmake"
        VERBATIM)
    set(LOOPUI_SHADER_OUTPUTS "${LOOPUI_METALLIB}" "${LOOPUI_METALLIB_HEADER}")
    set(LOOPUI_LIBRARY_SHADER_SOURCES "${LOOPUI_METALLIB_HEADER}")
endif()
add_custom_target(loopui_shaders DEPENDS ${LOOPUI_SHADER_OUTPUTS})
if(APPLE)
    set_property(TARGET loopui_shaders PROPERTY
        LOOPUI_METALLIB_FILE "${LOOPUI_METALLIB}")
endif()

option(LOOPUI_HOT_RELOAD "Build LoopUI as a shared library for app hot reload" OFF)
set(_loopui_lib_type STATIC)
if(LOOPUI_HOT_RELOAD)
    set(_loopui_lib_type SHARED)
endif()

add_library(LoopUI ${_loopui_lib_type}
    ${LOOPUI_CORE_SOURCES}
    ${LOOPUI_PLATFORM_SOURCES}
    ${LOOPUI_HOST_SOURCES}
    ${LOOPUI_IMAGE_SOURCES}
    ${LOOPUI_RENDERER_SOURCES}
    ${LOOPUI_UI_SOURCES}
    ${LOOPUI_LIBRARY_SHADER_SOURCES})
add_library(LoopUI::LoopUI ALIAS LoopUI)
if(LOOPUI_HOT_RELOAD)
    set_target_properties(LoopUI PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
    if(WIN32)
        target_link_options(LoopUI PRIVATE /DEBUG:FULL "$<$<CONFIG:Debug>:/DEBUG:GHASH>")
        target_link_libraries(LoopUI PRIVATE user32.lib gdi32.lib shell32.lib ole32.lib advapi32.lib uuid.lib shlwapi.lib)
    elseif(APPLE)
        set_target_properties(LoopUI PROPERTIES
            BUILD_WITH_INSTALL_RPATH ON
            INSTALL_RPATH "@loader_path"
            INSTALL_NAME_DIR "@rpath")
    endif()
endif()
add_dependencies(LoopUI loopui_shaders)
if(PROJECT_IS_TOP_LEVEL)
    if(TARGET loopui_source_checks)
        add_dependencies(LoopUI loopui_source_checks)
    endif()
endif()
target_precompile_headers(LoopUI PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch.h")
target_include_directories(LoopUI
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE "${LOOPUI_SHADER_OUTPUT_DIR}")
target_compile_features(LoopUI PUBLIC cxx_std_20)
target_compile_definitions(LoopUI PUBLIC "$<$<CONFIG:Debug>:_DEBUG>")
if(WIN32)
    target_compile_definitions(LoopUI PUBLIC UNICODE _UNICODE)
endif()
loopui_configure_compilation(LoopUI)
if(WIN32)
    target_link_libraries(LoopUI PUBLIC
        d3d11.lib
        dxgi.lib
        dwrite.lib
        d2d1.lib
        dcomp.lib
        mincore.lib
        dxguid.lib
        imm32.lib
        dwmapi.lib
        comctl32.lib
        winhttp.lib
        windowscodecs.lib
        delayimp.lib)
    target_link_options(LoopUI PUBLIC
        /DELAYLOAD:comctl32.dll
        /DELAYLOAD:winhttp.dll
        /DELAYLOAD:d2d1.dll
        /DELAYLOAD:ole32.dll
        /DELAYLOAD:shell32.dll
        /DELAYLOAD:windowscodecs.dll
        /DELAYLOAD:imm32.dll
        /IGNORE:4199)

    # The Windows backend set, as its own target. Linking the object library folds its
    # objects into LoopUI.lib while allowing it to carry the native Windows PCH.
    add_library(LoopUIWin32 OBJECT ${LOOPUI_WINDOWS_BACKEND_SOURCES})
    add_dependencies(LoopUIWin32 loopui_shaders)
    target_precompile_headers(LoopUIWin32 PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch_platform.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/loopui/win32.h")
    target_include_directories(LoopUIWin32 PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${LOOPUI_SHADER_OUTPUT_DIR}")
    target_compile_features(LoopUIWin32 PRIVATE cxx_std_20)
    target_compile_definitions(LoopUIWin32 PRIVATE
        UNICODE
        _UNICODE
        "$<$<CONFIG:Debug>:_DEBUG>")
    loopui_configure_compilation(LoopUIWin32)
    target_link_libraries(LoopUI PRIVATE LoopUIWin32)
elseif(APPLE)
    foreach(_framework IN ITEMS
            AppKit Foundation UniformTypeIdentifiers QuartzCore Metal IOSurface CoreText CoreGraphics ImageIO)
        find_library(LOOPUI_${_framework}_LIBRARY "${_framework}" REQUIRED)
        list(APPEND LOOPUI_MACOS_LIBRARIES "${LOOPUI_${_framework}_LIBRARY}")
    endforeach()

    add_library(LoopUIMacOS OBJECT ${LOOPUI_MACOS_BACKEND_SOURCES})
    add_dependencies(LoopUIMacOS loopui_shaders)
    target_precompile_headers(LoopUIMacOS PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch_platform.h")
    target_include_directories(LoopUIMacOS PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${LOOPUI_SHADER_OUTPUT_DIR}")
    target_compile_features(LoopUIMacOS PRIVATE cxx_std_20)
    set_target_properties(LoopUIMacOS PROPERTIES
        OBJCXX_STANDARD 20
        OBJCXX_STANDARD_REQUIRED YES
        OBJCXX_EXTENSIONS NO)
    target_compile_definitions(LoopUIMacOS PRIVATE "$<$<CONFIG:Debug>:_DEBUG>")
    loopui_configure_compilation(LoopUIMacOS)
    target_link_libraries(LoopUI PRIVATE LoopUIMacOS)
    target_link_libraries(LoopUI PUBLIC ${LOOPUI_MACOS_LIBRARIES})
endif()

# Self-containment checks. A separate object library so these single-include translation
# units stay out of LoopUI.lib, and never precompiled — the PCH would define everything the
# headers are being asked to declare for themselves. They guard LoopUI's own headers, so an
# app that builds LoopUI as a subproject skips them by default.
if(LOOPUI_BUILD_HEADER_CHECKS)
    add_library(LoopUIHeaderChecks OBJECT ${LOOPUI_SELF_CONTAINED_SOURCES})
    set_target_properties(LoopUIHeaderChecks PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)
    target_include_directories(LoopUIHeaderChecks PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_features(LoopUIHeaderChecks PRIVATE cxx_std_20)
    target_compile_definitions(LoopUIHeaderChecks PRIVATE LOOPUI_NO_SHORT_NAMES "$<$<CONFIG:Debug>:_DEBUG>")
    if(WIN32)
        target_compile_definitions(LoopUIHeaderChecks PRIVATE UNICODE _UNICODE)
    endif()
    loopui_configure_compilation(LoopUIHeaderChecks)
    add_dependencies(LoopUI LoopUIHeaderChecks)
endif()

add_library(LoopUIEntry OBJECT loopui/host/entry.cpp)
target_link_libraries(LoopUIEntry PRIVATE LoopUI::LoopUI)
target_precompile_headers(LoopUIEntry PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch.h")
loopui_configure_compilation(LoopUIEntry)

add_library(LoopUIHeadlessEntry OBJECT loopui/host/entry.cpp)
target_link_libraries(LoopUIHeadlessEntry PRIVATE LoopUI::LoopUI)
target_compile_definitions(LoopUIHeadlessEntry PRIVATE LOOPUI_HEADLESS_ENTRY=1)
target_precompile_headers(LoopUIHeadlessEntry PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch.h")
loopui_configure_compilation(LoopUIHeadlessEntry)

option(LOOPUI_RELEASE_HARNESS
    "Link the harness into Release builds of HARNESS apps, so the loopui CLI can drive them" OFF)
include(cmake/LoopUIApp.cmake)
add_subdirectory(harness)
if(LOOPUI_BUILD_TESTS)
    add_subdirectory(tests)
endif()
