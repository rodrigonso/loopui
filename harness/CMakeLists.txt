get_filename_component(_loopui_root "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

if(WIN32)
    set(_harness_platform win32/win32_platform.cpp)
elseif(APPLE)
    set(_harness_platform macos/macos_platform.cpp)
else()
    message(FATAL_ERROR "The LoopUI harness does not support this platform.")
endif()
set_source_files_properties(${_harness_platform} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

# The automation engine that drives an app in an offscreen host, the wire protocol, the reader of
# crash reports, and the operating-system services the harness and the CLI share. C++ tests link it to drive apps the way the CLI does.
add_library(LoopUIAutomation STATIC automation/automation.cpp automation/command.cpp crash.cpp diagnostics.cpp live_frame.cpp protocol.cpp ${_harness_platform})
add_library(LoopUI::Automation ALIAS LoopUIAutomation)
target_link_libraries(LoopUIAutomation PUBLIC LoopUI::LoopUI)
if(WIN32)
    target_link_libraries(LoopUIAutomation PRIVATE bcrypt.lib)
endif()
target_precompile_headers(LoopUIAutomation PRIVATE "${_loopui_root}/loopui/pch.h")
loopui_configure_compilation(LoopUIAutomation)

# Linked into apps declared with loopui_add_app(... HARNESS): the app's entry point, which serves
# the CLI when it launches the app and otherwise runs the app in a window.
add_library(LoopUIHarness OBJECT app/app.cpp)
add_library(LoopUI::Harness ALIAS LoopUIHarness)
target_link_libraries(LoopUIHarness PUBLIC LoopUI::Automation)
if(LOOPUI_HOT_RELOAD)
    target_compile_definitions(LoopUIHarness PRIVATE LOOPUI_HOT_RELOAD=1)
endif()
target_precompile_headers(LoopUIHarness PRIVATE "${_loopui_root}/loopui/pch.h")
loopui_configure_compilation(LoopUIHarness)

# The loopui CLI. Built when LoopUI is top-level (or when opted in with LOOPUI_BUILD_CLI=ON).
# SDK-based apps use the globally installed `loopui` CLI, so they skip linking it.
set(_loopui_cli_directory "${CMAKE_BINARY_DIR}/harness")
option(LOOPUI_BUILD_CLI "Build the loopui CLI executable" ${PROJECT_IS_TOP_LEVEL})
if(LOOPUI_BUILD_CLI OR LOOPUI_BUILD_TESTS)
    add_library(LoopUIGalleryShaders INTERFACE)
    set(_gallery_shaders cli/gallery/shaders/Photo.wgsl cli/gallery/shaders/Spectrum.wgsl)
    foreach(_file IN LISTS _gallery_shaders)
        cmake_path(GET _file STEM _shader)
        loopui_add_shader(LoopUIGalleryShaders ${_shader} "${_file}")
    endforeach()
endif()

if(LOOPUI_BUILD_CLI)
    set(_generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
    loopui_embed_binary(cli/gallery/gallery.png "${_generated}/loopui_gallery_icon.h" g_loopui_gallery_icon_png)
    loopui_embed_binary(cli/gallery/st_mary_lake.jpg "${_generated}/st_mary_lake.h" g_st_mary_lake)
    add_library(LoopUIGallery STATIC
        "${_generated}/loopui_gallery_icon.h"
        "${_generated}/st_mary_lake.h"
        cli/gallery/app.cpp
        cli/gallery/desktop.cpp
        cli/gallery/foundations.cpp
        cli/gallery/controls.cpp
        cli/gallery/feedback.cpp
        cli/gallery/inputs.cpp
        cli/gallery/layout.cpp
        cli/gallery/overlays.cpp
        cli/gallery/overview.cpp
        cli/gallery/pickers.cpp
        cli/gallery/shaders.cpp)
    foreach(_file IN LISTS _gallery_shaders ITEMS
        "${_loopui_root}/loopui/ui/effects/liquid_glass.wgsl"
        "${_loopui_root}/loopui/ui/effects/blur.wgsl"
        "${_loopui_root}/loopui/ui/effects/kawase.wgsl")
        cmake_path(GET _file STEM _shader)
        loopui_embed_binary("${_file}" "${_generated}/source_${_shader}.h" "g_source_${_shader}")
        target_sources(LoopUIGallery PRIVATE "${_generated}/source_${_shader}.h")
    endforeach()
    target_link_libraries(LoopUIGallery PUBLIC LoopUI::LoopUI PRIVATE LoopUIGalleryShaders)
    target_compile_definitions(LoopUIGallery PRIVATE "LOOPUI_GALLERY_VERSION=\"${PROJECT_VERSION}\"")
    target_precompile_headers(LoopUIGallery PRIVATE "${_loopui_root}/loopui/pch.h")
    loopui_configure_compilation(LoopUIGallery)
    target_include_directories(LoopUIGallery PRIVATE "${_generated}")

    add_executable(LoopUICli
        cli/cli.cpp
        cli/activity.cpp
        cli/build.cpp
        cli/doctor.cpp
        cli/gallery.cpp
        cli/new.cpp
        cli/script.cpp
        cli/sdk.cpp
        cli/session.cpp
        cli/start.cpp
        cli/test.cpp
        cli/view.cpp
        cli/view/activity.cpp
        cli/view/canvas.cpp
        cli/view/preview.cpp
        cli/view/log.cpp)
    target_link_libraries(LoopUICli PRIVATE LoopUI::Automation LoopUIGallery)
    target_compile_definitions(LoopUICli PRIVATE "LOOPUI_VERSION=\"${LoopUI_VERSION}\"")
    target_precompile_headers(LoopUICli PRIVATE "${_loopui_root}/loopui/pch.h")
    set_target_properties(LoopUICli PROPERTIES
        OUTPUT_NAME loopui
        RUNTIME_OUTPUT_DIRECTORY "${_loopui_cli_directory}/$<CONFIG>")
    loopui_configure_compilation(LoopUICli)
    if(WIN32)
        set(_cli_manifest "${_loopui_root}/cmake/windows/LoopUIApp.manifest")
        file(REAL_PATH "${_cli_manifest}" _cli_manifest)
        string(REPLACE "\\" "/" _cli_manifest_rc "${_cli_manifest}")
        set(_cli_view_icon "${CMAKE_CURRENT_SOURCE_DIR}/cli/view/view.ico")
        file(REAL_PATH "${_cli_view_icon}" _cli_view_icon)
        string(REPLACE "\\" "/" _cli_view_icon_rc "${_cli_view_icon}")
        set(_cli_gallery_icon "${CMAKE_CURRENT_SOURCE_DIR}/cli/gallery/gallery.ico")
        file(REAL_PATH "${_cli_gallery_icon}" _cli_gallery_icon)
        string(REPLACE "\\" "/" _cli_gallery_icon_rc "${_cli_gallery_icon}")
        set(_cli_rc "${CMAKE_CURRENT_BINARY_DIR}/LoopUICli.manifest.rc")
        file(CONFIGURE OUTPUT "${_cli_rc}" CONTENT "1 24 \"${_cli_manifest_rc}\"\nLOOPUI_APP_ICON ICON \"${_cli_view_icon_rc}\"\nLOOPUI_GALLERY_ICON ICON \"${_cli_gallery_icon_rc}\"\n")
        set_source_files_properties("${_cli_rc}" PROPERTIES OBJECT_DEPENDS "${_cli_manifest};${_cli_view_icon};${_cli_gallery_icon}")
        target_sources(LoopUICli PRIVATE "${_cli_rc}")
        target_link_options(LoopUICli PRIVATE /MANIFEST:NO /DEBUG:FULL "$<$<CONFIG:Debug>:/DEBUG:GHASH>" "$<$<CONFIG:Release>:/OPT:REF;/OPT:ICF>")
    elseif(APPLE)
        loopui_embed_binary(cli/view/view.png "${_generated}/loopui_view_icon.h" g_loopui_view_icon_png)
        target_sources(LoopUICli PRIVATE "${_generated}/loopui_view_icon.h")
        target_include_directories(LoopUICli PRIVATE "${_generated}")
    endif()
    if(LOOPUI_HOT_RELOAD)
        if(APPLE)
            set_target_properties(LoopUICli PROPERTIES BUILD_RPATH "@loader_path")
        endif()
        add_custom_command(TARGET LoopUICli POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:LoopUI::LoopUI>" "$<TARGET_FILE_DIR:LoopUICli>"
            VERBATIM)
    endif()
endif()

# Describes the build tree next to the CLI: every harness app's executable and source
# directory, so `loopui start Controls` finds the app, rebuilds it when needed, and knows
# when to: the command that builds a target, the framework's source directories, and the
# build directory, which lies inside a source directory and is not source.
# The framework's root is where `loopui new` finds the app template and the commit to pin.
function(_loopui_json_escape value out_var)
    string(REPLACE "\\" "\\\\" _escaped "${value}")
    string(REPLACE "\"" "\\\"" _escaped "${_escaped}")
    set(${out_var} "${_escaped}" PARENT_SCOPE)
endfunction()

function(_loopui_write_app_manifest)
    get_property(_apps GLOBAL PROPERTY LOOPUI_HARNESS_APPS)
    get_property(_directory GLOBAL PROPERTY LOOPUI_CLI_BINARY_DIR)
    get_property(_root GLOBAL PROPERTY LOOPUI_HARNESS_ROOT)
    # Whether this configuration's HARNESS apps have the harness: see loopui_add_app.
    if(LOOPUI_RELEASE_HARNESS)
        set(_harness true)
    else()
        set(_harness "$<IF:$<CONFIG:Release>,false,true>")
    endif()
    set(_entries "")
    foreach(_app IN LISTS _apps)
        if(_entries)
            string(APPEND _entries ",")
        endif()
        set(_hot_json "")
        get_target_property(_hot_mod ${_app} LOOPUI_HOT_MODULE)
        if(_hot_mod)
            set(_hot_json ",\"hotModule\":\"${_hot_mod}\",\"hotLibrary\":\"$<TARGET_FILE:${_hot_mod}>\"")
        endif()
        set(_res_json "")
        get_target_property(_res_files ${_app} LOOPUI_RESOURCES)
        if(_res_files)
            set(_res_escaped "")
            foreach(_res IN LISTS _res_files)
                _loopui_json_escape("${_res}" _res)
                list(APPEND _res_escaped "\"${_res}\"")
            endforeach()
            list(JOIN _res_escaped "," _res_list)
            set(_res_json ",\"resources\":[${_res_list}]")
        endif()
        string(APPEND _entries
            "\"${_app}\":{\"executable\":\"$<TARGET_FILE:${_app}>\",\"sources\":\"$<TARGET_PROPERTY:${_app},SOURCE_DIR>\",\"harness\":${_harness}${_hot_json}${_res_json}}")
    endforeach()

    set(_env_json "")
    set(_build "${CMAKE_MAKE_PROGRAM}" -C "${CMAKE_BINARY_DIR}" -f "build-$<CONFIG>.ninja")
    if(WIN32)
        foreach(_var IN ITEMS INCLUDE LIB)
            if(DEFINED ENV{${_var}} AND NOT "$ENV{${_var}}" STREQUAL "")
                set(LOOPUI_BUILD_${_var} "$ENV{${_var}}" CACHE INTERNAL "" FORCE)
            endif()
        endforeach()
        if(LOOPUI_BUILD_INCLUDE AND LOOPUI_BUILD_LIB)
            _loopui_json_escape("${LOOPUI_BUILD_INCLUDE}" _inc_val)
            _loopui_json_escape("${LOOPUI_BUILD_LIB}" _lib_val)
            set(_env_json ",\"env\":{\"INCLUDE\":\"${_inc_val}\",\"LIB\":\"${_lib_val}\"}")
        else()
            find_program(LOOPUI_POWERSHELL NAMES pwsh powershell)
            if(LOOPUI_POWERSHELL)
                set(_build "${LOOPUI_POWERSHELL}" -NoProfile -File "${_root}/tools/build.ps1"
                    -Architecture "${LOOPUI_ARCH}" -Configuration "$<CONFIG>"
                    -SourceDirectory "${CMAKE_SOURCE_DIR}")
                if(LOOPUI_RELEASE_HARNESS)
                    list(APPEND _build -ReleaseHarness)
                endif()
                list(APPEND _build -Target)
            endif()
        endif()
    endif()

    set(_build_escaped "")
    foreach(_arg IN LISTS _build)
        _loopui_json_escape("${_arg}" _arg)
        list(APPEND _build_escaped "\"${_arg}\"")
    endforeach()
    list(JOIN _build_escaped "," _build)

    _loopui_json_escape("${_root}" _root_json)
    _loopui_json_escape("${CMAKE_BINARY_DIR}" _bin_json)

    # Skip scanning immutable installed SDKs (under .../sdk/vX.Y.Z) on every start/dev staleness check.
    if("${_root}" MATCHES "/sdk/v[0-9]")
        set(_sources_json "")
    else()
        set(_sources_json "\"${_root_json}/loopui\",\"${_root_json}/harness\"")
    endif()

    file(GENERATE OUTPUT "${_directory}/$<CONFIG>/loopui-apps.json"
        CONTENT "{\"apps\":{${_entries}},\"build\":[${_build}]${_env_json},\"sources\":[${_sources_json}],\"binaryDir\":\"${_bin_json}\",\"root\":\"${_root_json}\"}\n")
endfunction()
set_property(GLOBAL PROPERTY LOOPUI_CLI_BINARY_DIR "${_loopui_cli_directory}")
set_property(GLOBAL PROPERTY LOOPUI_HARNESS_ROOT "${_loopui_root}")
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _loopui_write_app_manifest)