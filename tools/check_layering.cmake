cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED LOOPUI_REPO_ROOT)
    get_filename_component(LOOPUI_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()
cmake_path(ABSOLUTE_PATH LOOPUI_REPO_ROOT NORMALIZE)
set(_loopui_dir "${LOOPUI_REPO_ROOT}/loopui")
if(NOT IS_DIRECTORY "${_loopui_dir}")
    message(FATAL_ERROR "check_layering: cannot find ${_loopui_dir}")
endif()

set(_violations)
set(_checked 0)

macro(_loopui_violation path line subject why text)
    list(APPEND _violations
        "${path}(${line}): error LOOPUI001: LAYERING VIOLATION: ${subject} ${why}. ${text}")
endmacro()

# Foundations may not grow native implementation directories.
file(GLOB_RECURSE _core_entries LIST_DIRECTORIES true "${_loopui_dir}/core/*")
foreach(_entry IN LISTS _core_entries)
    if(IS_DIRECTORY "${_entry}")
        get_filename_component(_name "${_entry}" NAME)
        string(TOLOWER "${_name}" _name)
        if(_name MATCHES "^(win32|macos|d3d11|metal|winhttp|nsurlsession|wic|imageio)$")
            _loopui_violation("${_entry}" 1 "core/"
                "must contain no platform backend. Promote the capability to its own subsystem, or make it portable"
                "directory '${_name}'")
        endif()
    endif()
endforeach()

# platform/ contains capability directories, never loose files or platform buckets.
file(GLOB _platform_entries LIST_DIRECTORIES true "${_loopui_dir}/platform/*")
foreach(_entry IN LISTS _platform_entries)
    get_filename_component(_name "${_entry}" NAME)
    string(TOLOWER "${_name}" _name_lower)
    if(NOT IS_DIRECTORY "${_entry}"
       OR _name_lower MATCHES "^(win32|macos|d3d11|metal|winhttp|nsurlsession|wic|imageio)$")
        _loopui_violation("${_entry}" 1 "platform/"
            "must contain only capability directories"
            "${_name}")
    endif()
endforeach()

file(GLOB_RECURSE _sources LIST_DIRECTORIES false
    "${_loopui_dir}/*.c"
    "${_loopui_dir}/*.cc"
    "${_loopui_dir}/*.cpp"
    "${_loopui_dir}/*.h"
    "${_loopui_dir}/*.hpp"
    "${_loopui_dir}/*.m"
    "${_loopui_dir}/*.mm")

set(_backend_path_re
    "/(win32|macos)/|/renderer/(d3d11|metal)/|/http/(winhttp|nsurlsession)/|/image/(wic|imageio)/")
set(_backend_include_re
    "(^|/)(win32|macos)/|(^|/)(win32|macos)\\.h$|(^|/)renderer/(d3d11|metal)/|(^|/)http/(winhttp|nsurlsession)/|(^|/)image/(wic|imageio)/")
set(_native_header_re
    "^(windows|windowsx|winhttp|wincodec|imm|dwmapi|d3d11[^/]*|d3dcompiler|dxgi[^/]*|dwrite[^/]*|d2d1[^/]*|dcomp|presentation|intrin|shellapi|shlwapi|combaseapi|objbase)\\.h$|^(appkit|foundation|corefoundation|quartzcore|metal|coretext|coregraphics|imageio|os|objc|dispatch)/")

foreach(_path IN LISTS _sources)
    file(TO_CMAKE_PATH "${_path}" _normalized_path)
    file(RELATIVE_PATH _relative "${LOOPUI_REPO_ROOT}" "${_path}")
    file(TO_CMAKE_PATH "${_relative}" _relative)
    string(TOLOWER "${_normalized_path}" _lower_path)

    file(STRINGS "${_path}" _lines)

    # Capabilities cannot include the UI layer, including from native backends.
    if(_lower_path MATCHES "/loopui/platform/")
        set(_line_no 0)
        foreach(_line IN LISTS _lines)
            math(EXPR _line_no "${_line_no} + 1")
            string(STRIP "${_line}" _trimmed)
            if(_trimmed MATCHES "^//")
                continue()
            endif()
            string(TOLOWER "${_trimmed}" _lower_line)
            if(_lower_line MATCHES "#[ \t]*include[ \t]*[<\"][^>\"]*loopui/ui/[^>\"]*[>\"]")
                _loopui_violation("${_path}" "${_line_no}" "platform/"
                    "includes a UI header. A capability is called by the UI layer, not the other way round"
                    "${_trimmed}")
            endif()
        endforeach()
    endif()

    set(_is_backend false)
    if(_lower_path MATCHES "${_backend_path_re}"
       OR _lower_path MATCHES "/layering_check\\.cpp$"
       OR _lower_path MATCHES "/win32\\.h$"
       OR _lower_path MATCHES "/macos\\.h$"
       OR _lower_path MATCHES "/runtime/entry\\.cpp$"
       OR _lower_path MATCHES "/core/compiler\\.h$")
        set(_is_backend true)
    endif()
    if(_is_backend)
        continue()
    endif()

    math(EXPR _checked "${_checked} + 1")
    set(_line_no 0)
    foreach(_line IN LISTS _lines)
        math(EXPR _line_no "${_line_no} + 1")
        string(STRIP "${_line}" _trimmed)
        if(_trimmed MATCHES "^//")
            continue()
        endif()
        if(_trimmed MATCHES "#[ \t]*include[ \t]*[<\"]([^>\"]+)[>\"]")
            set(_include "${CMAKE_MATCH_1}")
            string(TOLOWER "${_include}" _include_lower)
            if(_include_lower MATCHES "${_native_header_re}")
                _loopui_violation("${_path}" "${_line_no}" "portable code"
                    "includes the platform header '${_include}'"
                    "${_trimmed}")
            elseif(_include_lower MATCHES "${_backend_include_re}")
                _loopui_violation("${_path}" "${_line_no}" "portable code"
                    "includes a backend header from '${_include}'"
                    "${_trimmed}")
            endif()
        endif()
    endforeach()
endforeach()

list(LENGTH _violations _violation_count)
if(_violation_count EQUAL 0)
    message(STATUS "check_layering: OK - ${_checked} portable files, no platform headers.")
    return()
endif()

foreach(_violation IN LISTS _violations)
    message("${_violation}")
endforeach()
message(FATAL_ERROR
    "Portable code must use portable subsystem contracts. Move native code into the owning subsystem's backend directory.")
