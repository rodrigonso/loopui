cmake_minimum_required(VERSION 3.25)

project(LoopUI VERSION 0.4.0 LANGUAGES CXX)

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
    loopui/core/types/basictypes.cpp
    loopui/core/types/schar.cpp
    loopui/core/types/spool.cpp
    loopui/core/types/synchronization.cpp)

set(LOOPUI_PLATFORM_SOURCES
    loopui/platform/app_resources/app_resources.cpp
    loopui/platform/crash/crash.cpp
    loopui/platform/event_queue/event_queue.cpp
    loopui/platform/filesystem/filesystem.cpp
    loopui/platform/http/http.cpp
    loopui/platform/icons/icons.cpp
    loopui/platform/input/drop.cpp
    loopui/platform/input/input.cpp
    loopui/platform/logging/logger.cpp
    loopui/platform/tasks/tasks.cpp)

set(LOOPUI_HOST_SOURCES
    loopui/host/context.cpp
    loopui/host/debug_overlay.cpp
    loopui/host/host.cpp
    loopui/host/offscreen.cpp
    loopui/host/settings.cpp)

set(LOOPUI_IMAGE_SOURCES
    loopui/platform/image/image_internal.cpp)

set(LOOPUI_RENDERER_SOURCES
    loopui/platform/renderer/commands.cpp
    loopui/platform/renderer/internal/draw_list.cpp
    loopui/platform/renderer/internal/glyph_atlas.cpp
    loopui/platform/renderer/internal/image_cache.cpp
    loopui/platform/renderer/internal/material.cpp
    loopui/platform/renderer/path.cpp
    loopui/platform/renderer/internal/text_shaper.cpp
    loopui/platform/renderer/text_draw.cpp
    loopui/platform/renderer/internal/text_policy.cpp)

set(LOOPUI_UI_SOURCES
    loopui/ui/frame.cpp
    loopui/ui/ui.cpp
    loopui/ui/input_router.cpp
    loopui/ui/touch.cpp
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
    loopui/ui/components/composites/internal/grid_core.cpp
    loopui/ui/components/composites/internal/list_core.cpp
    loopui/ui/components/composites/collections/list_view.cpp
    loopui/ui/components/composites/internal/selection_core.cpp
    loopui/ui/components/composites/overlays/modal.cpp
    loopui/ui/components/internal/scroll_core.cpp
    loopui/ui/components/internal/reorder_core.cpp
    loopui/ui/components/primitives/scrollbar.cpp
    loopui/ui/components/controls/segmented_button.cpp
    loopui/ui/components/primitives/spinner.cpp
    loopui/ui/components/composites/collections/table_view.cpp
    loopui/ui/components/composites/tabs/tabs.cpp
    loopui/ui/components/composites/tabs/tabs_bar.cpp
    loopui/ui/components/composites/tabs/tabs_coverstrip.cpp
    loopui/ui/components/primitives/text.cpp
    loopui/ui/components/internal/text_core.cpp
    loopui/ui/components/internal/text_core_edit.cpp
    loopui/ui/components/internal/text_core_layout.cpp
    loopui/ui/components/internal/text_edit.cpp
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
    loopui/ui/components/primitives/progress.cpp
    loopui/ui/components/controls/alert.cpp
    loopui/ui/components/controls/avatar.cpp
    loopui/ui/components/controls/empty_state.cpp
    loopui/ui/components/controls/chip.cpp
    loopui/ui/components/composites/fields/tag_input.cpp
    loopui/ui/components/controls/calendar.cpp
    loopui/ui/components/composites/pickers/date_picker.cpp
    loopui/ui/components/composites/pickers/time_picker.cpp
    loopui/ui/components/composites/pickers/color_picker.cpp
    loopui/ui/components/composites/internal/picker_core.cpp
    loopui/ui/components/composites/collections/tree_view.cpp)

set(LOOPUI_WINDOWS_BACKEND_SOURCES
    loopui/platform/app_resources/win32/win32_app_resources.cpp
    loopui/platform/crash/win32/win32_crash.cpp
    loopui/platform/filesystem/win32/win32_filesystem.cpp
    loopui/platform/http/winhttp/winhttp_http.cpp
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
    loopui/platform/renderer/d3d11/d3d11_image.cpp
    loopui/platform/renderer/d3d11/d3d11_material.cpp
    loopui/platform/renderer/d3d11/d3d11_path.cpp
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
        loopui/platform/app_resources/macos/macos_app_resources.mm
        loopui/platform/crash/macos/macos_crash.cpp
        loopui/platform/filesystem/macos/macos_filesystem.mm
        loopui/platform/http/nsurlsession/nsurlsession_http.mm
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

# Every portable header, each compiled alone in a generated translation unit below.
#
# This is what proves a header is self-contained. layering_check.cpp includes the same set
# in one TU, which catches transitive platform leakage but cannot catch a missing include:
# once schar.h has been seen, every later header can use SChar without asking for it. Only
# a TU that includes exactly one header can tell.
#
# A header added here must compile with nothing else included first.
set(LOOPUI_PORTABLE_HEADERS
    loopui/loopui.h
    loopui/core/compiler.h
    loopui/core/crash.h
    loopui/core/crash_internal.h
    loopui/core/emoji_internal.h
    loopui/core/json.h
    loopui/core/memory/memory_internal.h
    loopui/core/perf_internal.h
    loopui/core/time.h
    loopui/core/time_internal.h
    loopui/core/utils.h
    loopui/core/types/arena.h
    loopui/core/types/arena_internal.h
    loopui/core/types/basictypes.h
    loopui/core/types/sarray.h
    loopui/core/types/ssparseset.h
    loopui/core/types/schar.h
    loopui/core/types/spool.h
    loopui/core/types/sstring.h
    loopui/core/types/synchronization.h
    loopui/platform/app_resources/app_resources.h
    loopui/platform/app_resources/app_resources_internal.h
    loopui/platform/crash/crash_internal.h
    loopui/platform/filesystem/filesystem.h
    loopui/platform/http/http.h
    loopui/platform/http/http_internal.h
    loopui/platform/icons/icons.h
    loopui/platform/icons/icons_internal.h
    loopui/platform/image/image.h
    loopui/platform/image/image_internal.h
    loopui/platform/input/drop.h
    loopui/platform/input/drop_internal.h
    loopui/platform/event_queue/event_queue.h
    loopui/platform/event_queue/event_queue_internal.h
    loopui/platform/input/input.h
    loopui/platform/input/input_internal.h
    loopui/platform/logging/logger.h
    loopui/platform/logging/logger_internal.h
    loopui/platform/renderer/internal/glyph_atlas.h
    loopui/platform/renderer/internal/draw_list.h
    loopui/platform/renderer/internal/image_cache.h
    loopui/platform/renderer/internal/material.h
    loopui/platform/renderer/path.h
    loopui/platform/renderer/path_internal.h
    loopui/platform/renderer/internal/text_cache.h
    loopui/platform/renderer/internal/text_policy.h
    loopui/platform/renderer/internal/text_shaper.h
    loopui/platform/renderer/renderer.h
    loopui/platform/renderer/renderer_internal.h
    loopui/platform/renderer/shaped_text_internal.h
    loopui/platform/renderer/internal/shader_abi.h
    loopui/platform/renderer/types.h
    loopui/host/app.h
    loopui/host/context_internal.h
    loopui/host/debug_overlay_internal.h
    loopui/host/host.h
    loopui/host/offscreen_internal.h
    loopui/host/settings.h
    loopui/host/settings_internal.h
    loopui/platform/tasks/tasks.h
    loopui/platform/tasks/tasks_internal.h
    loopui/platform/text/text.h
    loopui/ui/action_types.h
    loopui/ui/frame.h
    loopui/ui/frame_internal.h
    loopui/ui/settings.h
    loopui/ui/settings_internal.h
    loopui/ui/input/actions.h
    loopui/ui/input/actions_internal.h
    loopui/ui/layout.h
    loopui/ui/theme.h
    loopui/ui/theme_internal.h
    loopui/ui/ui.h
    loopui/ui/ui_internal.h
    loopui/ui/animations.h
    loopui/ui/components/internal/component.h
    loopui/platform/windowing/windowing.h
    loopui/platform/windowing/windowing_internal.h
    loopui/ui/components/controls/app_bar.h
    loopui/ui/components/controls/badge.h
    loopui/ui/components/controls/button.h
    loopui/ui/components/controls/checkbox.h
    loopui/ui/components/primitives/container.h
    loopui/ui/components/primitives/divider.h
    loopui/ui/components/composites/collections/command_palette.h
    loopui/ui/components/composites/collections/filterable_list_view.h
    loopui/ui/components/composites/collections/filterable_list_view_internal.h
    loopui/ui/components/primitives/grid.h
    loopui/ui/components/primitives/icon.h
    loopui/ui/components/primitives/image.h
    loopui/ui/components/composites/collections/collections.h
    loopui/ui/components/composites/internal/collection_data.h
    loopui/ui/components/composites/internal/grid_core.h
    loopui/ui/components/composites/internal/list_core.h
    loopui/ui/components/composites/collections/list_view.h
    loopui/ui/components/composites/internal/selection_core.h
    loopui/ui/components/composites/overlays/modal.h
    loopui/ui/components/internal/scroll_core.h
    loopui/ui/components/internal/reorder_core.h
    loopui/ui/components/primitives/scrollbar.h
    loopui/ui/components/controls/segmented_button.h
    loopui/ui/components/primitives/spinner.h
    loopui/ui/components/composites/collections/table_view.h
    loopui/ui/components/composites/tabs/tabs.h
    loopui/ui/components/composites/tabs/tabs_internal.h
    loopui/ui/components/primitives/text.h
    loopui/ui/components/primitives/text_internal.h
    loopui/ui/components/internal/id_table.h
    loopui/ui/components/internal/text_core.h
    loopui/ui/components/internal/text_core_internal.h
    loopui/ui/components/internal/text_edit.h
    loopui/ui/components/controls/text_editor.h
    loopui/ui/components/controls/text_input.h
    loopui/ui/components/controls/toggle.h
    loopui/ui/components/internal/type_ahead.h
    loopui/ui/components/composites/collections/tree_view.h
    loopui/ui/components/composites/pickers/combo_box.h
    loopui/ui/components/composites/overlays/dropdown_menu.h
    loopui/ui/components/composites/overlays/menu_bar.h
    loopui/ui/components/composites/overlays/tooltip.h
    loopui/ui/components/composites/overlays/popover.h
    loopui/ui/components/composites/overlays/toast.h
    loopui/ui/components/composites/overlays/sheet.h
    loopui/ui/components/composites/overlays/overlay.h
    loopui/ui/components/composites/overlays/overlay_internal.h
    loopui/ui/components/controls/slider.h
    loopui/ui/components/controls/radio_group.h
    loopui/ui/components/composites/fields/number_field.h
    loopui/ui/components/controls/split_view.h
    loopui/ui/components/controls/accordion.h
    loopui/ui/components/controls/card.h
    loopui/ui/components/controls/toolbar.h
    loopui/ui/components/controls/breadcrumb.h
    loopui/ui/components/controls/link.h
    loopui/ui/components/primitives/progress.h
    loopui/ui/components/controls/alert.h
    loopui/ui/components/controls/avatar.h
    loopui/ui/components/controls/empty_state.h
    loopui/ui/components/controls/chip.h
    loopui/ui/components/composites/fields/tag_input.h
    loopui/ui/components/controls/calendar.h
    loopui/ui/components/composites/pickers/date_picker.h
    loopui/ui/components/composites/pickers/time_picker.h
    loopui/ui/components/composites/pickers/color_picker.h
    loopui/ui/components/composites/internal/picker_core.h)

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
    list(APPEND LOOPUI_CORE_SOURCES loopui/layering_check.cpp)
    add_subdirectory(tools)
endif()

set(LOOPUI_SHADER_ABI_HEADER
    "${CMAKE_CURRENT_SOURCE_DIR}/loopui/platform/renderer/internal/shader_abi.h")

if(WIN32)
    find_program(LOOPUI_FXC NAMES fxc REQUIRED)
    set(LOOPUI_SHADER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/shaders")

    function(loopui_compile_shader filename profile)
        cmake_parse_arguments(SHADER "" "SOURCE;DEFINE" "" ${ARGN})
        if(NOT SHADER_SOURCE)
            set(SHADER_SOURCE "${filename}")
        endif()
        set(_extra_defs)
        if(SHADER_DEFINE)
            set(_extra_defs /D "${SHADER_DEFINE}")
        endif()
        set(_source "${CMAKE_CURRENT_SOURCE_DIR}/loopui/platform/renderer/d3d11/shaders/${SHADER_SOURCE}.hlsl")
        set(_header "${LOOPUI_SHADER_OUTPUT_DIR}/${filename}.h")
        add_custom_command(
            OUTPUT "${_header}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${LOOPUI_SHADER_OUTPUT_DIR}"
            # FXC offers no way to tell HLSL apart from MSL or C++ inside the shared
            # ABI header, so the build says which language is compiling.
            COMMAND "${LOOPUI_FXC}" /nologo /E main /T "${profile}" /O3
                    /I "${CMAKE_CURRENT_SOURCE_DIR}" /D LOOPUI_HLSL=1 ${_extra_defs}
                    /Fh "${_header}" /Vn "g_${filename}" "${_source}"
            DEPENDS "${_source}" "${LOOPUI_SHADER_ABI_HEADER}"
            VERBATIM)
        set_property(GLOBAL APPEND PROPERTY LOOPUI_SHADER_OUTPUTS "${_header}")
    endfunction()

    loopui_compile_shader(quad_vs vs_5_0)
    loopui_compile_shader(quad_ps ps_5_0)
    loopui_compile_shader(quad_alpha_ps ps_5_0 SOURCE quad_ps DEFINE LOOPUI_SINGLE_SOURCE=1)
    loopui_compile_shader(quad_opaque_ps ps_5_0 SOURCE quad_ps DEFINE LOOPUI_OPAQUE=1)
    loopui_compile_shader(path_vs vs_5_0)
    loopui_compile_shader(path_ps ps_5_0)
    loopui_compile_shader(kawase_blur_cs cs_5_0)
    loopui_compile_shader(compose_cs cs_5_0)
    loopui_compile_shader(downscale_cs cs_5_0)
    get_property(LOOPUI_SHADER_OUTPUTS GLOBAL PROPERTY LOOPUI_SHADER_OUTPUTS)
    set(LOOPUI_LIBRARY_SHADER_SOURCES ${LOOPUI_SHADER_OUTPUTS})
elseif(APPLE)
    find_program(LOOPUI_XCRUN xcrun REQUIRED)
    set(LOOPUI_SHADER_OUTPUT_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/generated/macos/$<CONFIG>/metal")
    set(_loopui_metal_shader_names
        quad_vs
        quad_ps
        path_vs
        path_ps
        kawase_blur_cs
        compose_cs
        downscale_cs)
    set(_loopui_air_outputs)
    foreach(_shader IN LISTS _loopui_metal_shader_names)
        set(_source
            "${CMAKE_CURRENT_SOURCE_DIR}/loopui/platform/renderer/metal/shaders/${_shader}.metal")
        set(_air "${LOOPUI_SHADER_OUTPUT_DIR}/${_shader}.air")
        add_custom_command(
            OUTPUT "${_air}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${LOOPUI_SHADER_OUTPUT_DIR}"
            COMMAND "${LOOPUI_XCRUN}" -sdk macosx metal -c
                    -mmacosx-version-min=14.0 "${_source}" -o "${_air}"
            DEPENDS "${_source}" "${LOOPUI_SHADER_ABI_HEADER}"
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
    set(LOOPUI_SHADER_OUTPUTS "${LOOPUI_METALLIB}")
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
    set_source_files_properties(loopui/layering_check.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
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
        winhttp.lib
        windowscodecs.lib
        delayimp.lib)
    target_link_options(LoopUI PUBLIC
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
            AppKit Foundation QuartzCore Metal CoreText CoreGraphics ImageIO)
        find_library(LOOPUI_${_framework}_LIBRARY "${_framework}" REQUIRED)
        list(APPEND LOOPUI_MACOS_LIBRARIES "${LOOPUI_${_framework}_LIBRARY}")
    endforeach()

    add_library(LoopUIMacOS OBJECT ${LOOPUI_MACOS_BACKEND_SOURCES})
    add_dependencies(LoopUIMacOS loopui_shaders)
    target_precompile_headers(LoopUIMacOS PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch_platform.h")
    target_include_directories(LoopUIMacOS PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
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
option(LOOPUI_BUILD_EXAMPLES "Build the LoopUI example applications" ${PROJECT_IS_TOP_LEVEL})
if(LOOPUI_BUILD_EXAMPLES)
    add_subdirectory(examples/Gallery)
endif()
# After the examples: LoopUIGalleryTests runs the Gallery's tests, and LoopUITemplateTests the
# app template's.
option(LOOPUI_BUILD_TESTS "Build the LoopUI tests" ${PROJECT_IS_TOP_LEVEL})
if(LOOPUI_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
