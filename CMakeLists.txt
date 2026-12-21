cmake_minimum_required(VERSION 3.25)

project(LoopUI VERSION 0.8.0 LANGUAGES CXX)
set(LOOPUI_VERSION_SUFFIX "-beta.10")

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
    loopui/platform/filesystem/filesystem.cpp
    loopui/platform/desktop/desktop.cpp
    loopui/platform/resources/resources.cpp
    loopui/platform/http/http.cpp
    loopui/platform/image/codec.cpp
    loopui/platform/input/drop.cpp
    loopui/platform/input/input.cpp
    loopui/platform/logging/logger.cpp)

set(LOOPUI_RUNTIME_SOURCES
    loopui/runtime/clipboard.cpp
    loopui/runtime/context.cpp
    loopui/runtime/desktop.cpp
    loopui/runtime/event_queue.cpp
    loopui/runtime/http.cpp
    loopui/runtime/tasks.cpp)

set(LOOPUI_HOST_SOURCES
    loopui/host/debug_overlay.cpp
    loopui/host/host.cpp
    loopui/host/settings.cpp)

set(LOOPUI_AUTOMATION_SOURCES
    loopui/automation/app.cpp
    loopui/automation/automation.cpp
    loopui/automation/command.cpp
    loopui/automation/live_frame.cpp)

set(LOOPUI_RENDERER_SOURCES
    loopui/renderer/commands.cpp
    loopui/renderer/draw_image.cpp
    loopui/renderer/family.cpp
    loopui/renderer/frame.cpp
    loopui/renderer/icons/icons.cpp
    loopui/renderer/image_registry.cpp
    loopui/renderer/shader.cpp
    loopui/renderer/internal/draw_list.cpp
    loopui/renderer/internal/glyph_atlas.cpp
    loopui/renderer/internal/image_cache.cpp
    loopui/renderer/internal/text.cpp
    loopui/renderer/path.cpp)

set(LOOPUI_UI_SOURCES
    loopui/ui/frame.cpp
    loopui/ui/ui.cpp
    loopui/ui/materials.cpp
    loopui/ui/focus.cpp
    loopui/ui/input_router.cpp
    loopui/ui/snapshot.cpp
    loopui/ui/input/actions.cpp
    loopui/ui/input/drop.cpp
    loopui/ui/input/keys.cpp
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
    loopui/ui/components/primitives/icon.cpp
    loopui/ui/components/primitives/image.cpp
    loopui/ui/components/primitives/shader.cpp
    loopui/ui/components/composites/internal/filter_core.cpp
    loopui/ui/components/composites/internal/grid_core.cpp
    loopui/ui/components/composites/internal/list_core.cpp
    loopui/ui/components/composites/collections/grid_view.cpp
    loopui/ui/components/composites/collections/list_view.cpp
    loopui/ui/components/composites/overlays/modal.cpp
    loopui/ui/components/component.cpp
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
    loopui/renderer/icons/win32/win32_icons.cpp
    loopui/platform/input/win32/win32_input.cpp
    loopui/platform/ipc/win32/win32_ipc.cpp
    loopui/platform/module/win32/win32_module.cpp
    loopui/platform/windowing/win32/win32_direct_manipulation.cpp
    loopui/platform/windowing/win32/win32_drop.cpp
    loopui/platform/windowing/win32/win32_windowing.cpp
    loopui/platform/tasks/win32/win32_tasks.cpp
    loopui/core/memory/win32/win32_memory.cpp
    loopui/platform/logging/win32/win32_logger.cpp
    loopui/platform/text/win32/win32_typography.cpp
    loopui/renderer/d3d11/d3d11_renderer.cpp
    loopui/renderer/d3d11/d3d11_text.cpp)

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
        "${CMAKE_CURRENT_SOURCE_DIR}/loopui/renderer/metal/*.mm")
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
        loopui/renderer/icons/macos/macos_icons.cpp
        ${LOOPUI_IMAGEIO_SOURCE}
        loopui/platform/input/macos/macos_input.mm
        loopui/platform/ipc/macos/macos_ipc.cpp
        loopui/platform/module/macos/macos_module.cpp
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

function(loopui_embed_binary input output symbol)
    cmake_path(ABSOLUTE_PATH input)
    set(_script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/cmake/embed_binary.cmake")
    add_custom_command(
        OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" "-DINPUT=${input}" "-DOUTPUT=${output}" "-DSYMBOL=${symbol}" ${ARGN} -P "${_script}"
        DEPENDS "${input}" "${_script}"
        VERBATIM)
endfunction()

if(PROJECT_IS_TOP_LEVEL)
    add_subdirectory(tools)
endif()

set(LOOPUI_SHADER_ABI_HEADER
    "${CMAKE_CURRENT_SOURCE_DIR}/loopui/renderer/internal/shader_abi.h")

option(LOOPUI_BUILD_TESTS "Build the LoopUI tests" ${PROJECT_IS_TOP_LEVEL})
if(LOOPUI_BUILD_TESTS)
    enable_testing()
endif()
if(WIN32)
    find_program(LOOPUI_FXC NAMES fxc REQUIRED)
    set(LOOPUI_SHADER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/shaders")
    set(_shader_extension hlsl)
    set(_shader_target hlsl)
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
    find_program(LOOPUI_XCRUN xcrun REQUIRED)
    set(LOOPUI_SHADER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/macos/$<CONFIG>/metal")
    set(_shader_extension metal)
    set(_shader_target msl)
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

function(loopui_fxc source stage name entry)
    set(_header "${LOOPUI_SHADER_OUTPUT_DIR}/${name}.h")
    add_custom_command(
        OUTPUT "${_header}"
        COMMAND "${LOOPUI_FXC}" /nologo /WX /E "${entry}" /T "${stage}_5_0" /O3
                /Fh "${_header}" /Vn "g_${name}" "${source}"
        DEPENDS "${source}"
        VERBATIM)
    set(_shader_outputs ${_shader_outputs} "${_header}" PARENT_SCOPE)
endfunction()

function(loopui_shader name stage entry)
    set(_dir "${CMAKE_CURRENT_SOURCE_DIR}/loopui/renderer/shaders")
    set(_stem "${name}_${stage}")
    set(_translated "${LOOPUI_SHADER_OUTPUT_DIR}/${_stem}.${_shader_extension}")
    set(_shared "${_shader_constants}" "${_dir}/clip.wgsl")
    foreach(_module IN LISTS ARGN)
        list(APPEND _shared "${_dir}/${_module}.wgsl")
    endforeach()
    if(_stem STREQUAL "quad_ps")
        list(APPEND _shared "${_dir}/quad_ps.wgsl")
        set(_sources "${_dir}/quad_dwrite.wgsl" ${_shared})
        set(_metal_sources "${_dir}/quad_coretext.wgsl" ${_shared})
    else()
        set(_sources "${_dir}/${_stem}.wgsl" ${_shared})
        set(_metal_sources ${_sources})
    endif()
    if(APPLE)
        set(_sources ${_metal_sources})
    elseif(LOOPUI_BUILD_TESTS)
        add_test(NAME LoopUIShaderMetal_${_stem} COMMAND "${_translator}" ${_metal_sources}
            --target msl -o "${_loopshader_build}/${_stem}.metal")
    endif()
    add_custom_command(
        OUTPUT "${_translated}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${LOOPUI_SHADER_OUTPUT_DIR}"
        COMMAND "${_translator}" ${_sources} --target ${_shader_target} -o "${_translated}"
        DEPENDS "${_translator}" ${_sources}
        VERBATIM)

    if(WIN32)
        loopui_fxc("${_translated}" ${stage} ${_stem} ${entry})
        if(_stem STREQUAL "quad_ps")
            loopui_fxc("${_translated}" ps quad_alpha_ps loopui_quad_alpha)
            loopui_fxc("${_translated}" ps quad_flat_ps loopui_quad_flat)
            loopui_fxc("${_translated}" ps quad_ring_ps loopui_quad_ring)
        endif()
    else()
        set(_air "${LOOPUI_SHADER_OUTPUT_DIR}/${_stem}.air")
        add_custom_command(
            OUTPUT "${_air}"
            COMMAND "${LOOPUI_XCRUN}" -sdk macosx metal -c
                    -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET} "${_translated}" -o "${_air}"
            DEPENDS "${_translated}"
            VERBATIM)
        list(APPEND _shader_outputs "${_air}")
    endif()
    set(_shader_outputs ${_shader_outputs} PARENT_SCOPE)
endfunction()

set(_shader_outputs)
loopui_shader(path vs loopui_path_vertex vertex)
loopui_shader(path ps loopui_path_fragment box coverage)
loopui_shader(quad vs loopui_quad_vertex vertex)
loopui_shader(quad ps loopui_quad_fragment box coverage fragment samplers contrast)

if(APPLE)
    set(_metallib "${LOOPUI_SHADER_OUTPUT_DIR}/LoopUI.metallib")
    add_custom_command(
        OUTPUT "${_metallib}"
        COMMAND "${LOOPUI_XCRUN}" -sdk macosx metallib ${_shader_outputs} -o "${_metallib}"
        DEPENDS ${_shader_outputs}
        VERBATIM)
    set(_shader_outputs "${LOOPUI_SHADER_OUTPUT_DIR}/loopui_metallib.h")
    loopui_embed_binary("${_metallib}" "${_shader_outputs}" g_loopui_metallib)
endif()
add_custom_target(loopui_shaders DEPENDS ${_shader_outputs})
set_target_properties(loopui_shaders PROPERTIES
    LOOPUI_TRANSLATOR "${_translator}"
    LOOPUI_CONSTANTS "${_shader_constants}")

option(LOOPUI_HOT_RELOAD "Build LoopUI as a shared library for app hot reload" OFF)
set(_loopui_lib_type STATIC)
if(LOOPUI_HOT_RELOAD)
    set(_loopui_lib_type SHARED)
endif()

add_library(LoopUI ${_loopui_lib_type}
    ${LOOPUI_CORE_SOURCES}
    ${LOOPUI_PLATFORM_SOURCES}
    ${LOOPUI_HOST_SOURCES}
    ${LOOPUI_AUTOMATION_SOURCES}
    ${LOOPUI_RUNTIME_SOURCES}
    ${LOOPUI_RENDERER_SOURCES}
    ${LOOPUI_UI_SOURCES})
add_library(LoopUI::LoopUI ALIAS LoopUI)
# Bump for incompatible changes to automation launch arguments or the wire protocol.
set_property(TARGET LoopUI PROPERTY LOOPUI_AUTOMATION_PROTOCOL 3)
target_compile_definitions(LoopUI PRIVATE
    "LOOPUI_AUTOMATION_PROTOCOL=$<TARGET_PROPERTY:LoopUI,LOOPUI_AUTOMATION_PROTOCOL>")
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
if(PROJECT_IS_TOP_LEVEL AND TARGET loopui_source_checks)
    add_dependencies(LoopUI loopui_source_checks)
endif()
target_precompile_headers(LoopUI PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch.h")
# Lower layers include only their own prerequisites, never the UI precompiled header.
set_source_files_properties(${LOOPUI_CORE_SOURCES} ${LOOPUI_PLATFORM_SOURCES}
    ${LOOPUI_RUNTIME_SOURCES} ${LOOPUI_RENDERER_SOURCES}
    loopui/core/memory/win32/win32_memory.cpp loopui/core/memory/macos/macos_memory.cpp
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(LoopUI PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(LoopUI PUBLIC cxx_std_20)
target_compile_definitions(LoopUI PUBLIC "$<$<CONFIG:Debug>:_DEBUG>")
if(WIN32)
    target_compile_definitions(LoopUI PUBLIC UNICODE _UNICODE)
endif()
loopui_configure_compilation(LoopUI)

function(loopui_add_backend target)
    # Private generated headers let CMake 3.28+ compile the core in parallel with shaders.
    if(POLICY CMP0154)
        cmake_policy(SET CMP0154 NEW)
    endif()
    add_library(${target} OBJECT ${ARGN})
    target_sources(${target} PRIVATE FILE_SET HEADERS BASE_DIRS "${LOOPUI_SHADER_OUTPUT_DIR}" FILES ${_shader_outputs})
    target_precompile_headers(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch_platform.h")
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE "$<$<CONFIG:Debug>:_DEBUG>")
    loopui_configure_compilation(${target})
    target_link_libraries(LoopUI PRIVATE ${target})
endfunction()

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
        bcrypt.lib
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

    loopui_add_backend(LoopUIWin32 ${LOOPUI_WINDOWS_BACKEND_SOURCES})
    target_precompile_headers(LoopUIWin32 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/loopui/win32.h")
    target_compile_definitions(LoopUIWin32 PRIVATE UNICODE _UNICODE)
elseif(APPLE)
    foreach(_framework IN ITEMS
            AppKit Foundation UniformTypeIdentifiers QuartzCore Metal IOSurface CoreText CoreGraphics ImageIO)
        find_library(LOOPUI_${_framework}_LIBRARY "${_framework}" REQUIRED)
        list(APPEND LOOPUI_MACOS_LIBRARIES "${LOOPUI_${_framework}_LIBRARY}")
    endforeach()

    loopui_add_backend(LoopUIMacOS ${LOOPUI_MACOS_BACKEND_SOURCES})
    set_target_properties(LoopUIMacOS PROPERTIES
        OBJCXX_STANDARD 20
        OBJCXX_STANDARD_REQUIRED YES
        OBJCXX_EXTENSIONS NO)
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

add_library(LoopUIEntry OBJECT loopui/entry.cpp)
target_link_libraries(LoopUIEntry PRIVATE LoopUI::LoopUI)
if(LOOPUI_HOT_RELOAD)
    target_compile_definitions(LoopUIEntry PRIVATE LOOPUI_HOT_RELOAD=1)
endif()
target_precompile_headers(LoopUIEntry PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch.h")
loopui_configure_compilation(LoopUIEntry)

add_library(LoopUIHeadlessEntry OBJECT loopui/entry.cpp)
target_link_libraries(LoopUIHeadlessEntry PRIVATE LoopUI::LoopUI)
target_compile_definitions(LoopUIHeadlessEntry PRIVATE LOOPUI_HEADLESS_ENTRY=1)
target_precompile_headers(LoopUIHeadlessEntry PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/loopui/pch.h")
loopui_configure_compilation(LoopUIHeadlessEntry)

include(cmake/LoopUIApp.cmake)

loopui_add_shader(LoopUI LoopUIBlur loopui/ui/effects/blur.wgsl MODULES loopui/ui/effects/kawase.wgsl)
loopui_add_shader(LoopUI LoopUIDownsample loopui/ui/effects/downsample.wgsl MODULES loopui/ui/effects/kawase.wgsl)
loopui_add_shader(LoopUI LoopUIWideBlur loopui/ui/effects/wide_blur.wgsl MODULES loopui/ui/effects/kawase.wgsl)
loopui_add_shader(LoopUI LoopUIFrost loopui/ui/effects/frost.wgsl MODULES loopui/ui/effects/kawase.wgsl loopui/renderer/shaders/contrast.wgsl)
loopui_add_shader(LoopUI LoopUIGrain loopui/ui/effects/grain.wgsl)
loopui_add_shader(LoopUI LoopUIGlass loopui/ui/effects/glass.wgsl MODULES loopui/renderer/shaders/contrast.wgsl)
loopui_add_shader(LoopUI LoopUIGlassInk loopui/ui/effects/glass_ink.wgsl MODULES loopui/renderer/shaders/contrast.wgsl)
loopui_add_shader(LoopUI LoopUISolid loopui/ui/effects/solid.wgsl)

add_subdirectory(harness)
if(LOOPUI_BUILD_TESTS)
    add_subdirectory(tests)
endif()
