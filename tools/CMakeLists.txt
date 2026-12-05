# Standalone native developer tools (top-level LoopUI builds only).

string(TOLOWER "${CMAKE_HOST_SYSTEM_PROCESSOR}" _loopui_host_arch)
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _loopui_target_arch)
string(REPLACE "x86_64" "amd64" _loopui_host_arch "${_loopui_host_arch}")
string(REPLACE "aarch64" "arm64" _loopui_host_arch "${_loopui_host_arch}")
string(REPLACE "x86_64" "amd64" _loopui_target_arch "${_loopui_target_arch}")
string(REPLACE "aarch64" "arm64" _loopui_target_arch "${_loopui_target_arch}")

if(NOT _loopui_host_arch STREQUAL _loopui_target_arch)
    return()
endif()

# ── loopui_check: fast lexical layering & convention checker ──────────────────
add_executable(loopui_check check/main.cpp)
target_compile_features(loopui_check PRIVATE cxx_std_20)
target_compile_definitions(loopui_check PRIVATE "$<$<CONFIG:Debug>:_DEBUG>")
if(WIN32)
    target_compile_definitions(loopui_check PRIVATE UNICODE _UNICODE)
endif()
loopui_configure_compilation(loopui_check)

set(_loopui_check_globs "${PROJECT_SOURCE_DIR}/loopui/*")
foreach(_dir IN ITEMS harness examples tests templates/app/src)
    foreach(_ext IN ITEMS c cc cpp h hpp m mm)
        list(APPEND _loopui_check_globs "${PROJECT_SOURCE_DIR}/${_dir}/*.${_ext}")
    endforeach()
endforeach()
file(GLOB_RECURSE LOOPUI_CHECK_INPUTS CONFIGURE_DEPENDS ${_loopui_check_globs})

set(LOOPUI_CHECK_STAMP "${PROJECT_BINARY_DIR}/loopui_check.stamp")
add_custom_command(
    OUTPUT "${LOOPUI_CHECK_STAMP}"
    COMMAND $<TARGET_FILE:loopui_check> "${PROJECT_SOURCE_DIR}" --since "${LOOPUI_CHECK_STAMP}"
    COMMAND "${CMAKE_COMMAND}" -E touch "${LOOPUI_CHECK_STAMP}"
    DEPENDS loopui_check ${LOOPUI_CHECK_INPUTS}
    VERBATIM)
add_custom_target(loopui_source_checks DEPENDS "${LOOPUI_CHECK_STAMP}")

# ── loopui_arch: libclang AST architecture graph, diff & rule checker ─────────
set(_loopui_arch_gen_dir "${PROJECT_BINARY_DIR}/generated/arch")
set(_loopui_arch_viewer_hdr "${_loopui_arch_gen_dir}/arch_viewer_html.h")
add_custom_command(
    OUTPUT "${_loopui_arch_viewer_hdr}"
    COMMAND "${CMAKE_COMMAND}"
        "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/arch/viewer.html"
        "-DOUTPUT=${_loopui_arch_viewer_hdr}"
        "-DSYMBOL=ArchViewerHtml"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/arch/embed_viewer.cmake"
    DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/arch/viewer.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/arch/embed_viewer.cmake"
    VERBATIM)

add_executable(loopui_arch
    arch/main.cpp
    arch/extract.cpp
    arch/graph.cpp
    "${_loopui_arch_viewer_hdr}")
target_compile_features(loopui_arch PRIVATE cxx_std_20)
target_include_directories(loopui_arch PRIVATE
    "${PROJECT_SOURCE_DIR}"
    "${_loopui_arch_gen_dir}")
target_compile_definitions(loopui_arch PRIVATE "$<$<CONFIG:Debug>:_DEBUG>")
if(WIN32)
    target_compile_definitions(loopui_arch PRIVATE UNICODE _UNICODE NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
    target_link_libraries(loopui_arch PRIVATE ${CMAKE_DL_LIBS})
endif()
loopui_configure_compilation(loopui_arch)
