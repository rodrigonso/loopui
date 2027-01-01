cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED LOOPUI_SOURCE_DIR OR NOT EXISTS "${LOOPUI_SOURCE_DIR}/cmake/LoopUIConfig.cmake")
    message(FATAL_ERROR "test_sdk_hot_reload: LOOPUI_SOURCE_DIR is required")
endif()
if(NOT DEFINED LOOPUI_TEST_TMP_DIR OR "${LOOPUI_TEST_TMP_DIR}" STREQUAL "")
    message(FATAL_ERROR "test_sdk_hot_reload: LOOPUI_TEST_TMP_DIR is required")
endif()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
set(_src_dir "${LOOPUI_TEST_TMP_DIR}/src")
set(_build_dir "${LOOPUI_TEST_TMP_DIR}/build")
file(MAKE_DIRECTORY "${_src_dir}/src" "${_src_dir}/include" "${_src_dir}/helper")
file(TOUCH
    "${_src_dir}/src/app.cpp"
    "${_src_dir}/src/extra.cpp"
    "${_src_dir}/helper/helper.cpp"
    "${_src_dir}/src/version.rc"
    "${_src_dir}/src/extra.rc")

file(WRITE "${_src_dir}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.25)

project(SdkHotReloadTest LANGUAGES CXX)

find_package(LoopUI REQUIRED)

add_library(SdkHelper STATIC helper/helper.cpp)
target_include_directories(SdkHelper PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/helper")

add_custom_target(SdkGenDep)

loopui_add_app(SdkHotApp
    SOURCES
        src/app.cpp
        $<$<PLATFORM_ID:Windows>:src/version.rc>)

target_include_directories(SdkHotApp PRIVATE include)
target_compile_definitions(SdkHotApp PRIVATE SDK_HOT_DEFINE=42)
target_compile_options(SdkHotApp PRIVATE -DSDK_HOT_OPT=1)
target_compile_features(SdkHotApp PRIVATE cxx_std_20)
set_target_properties(SdkHotApp PROPERTIES CXX_STANDARD 20)
target_sources(SdkHotApp PRIVATE
    src/extra.cpp
    $<$<PLATFORM_ID:Windows>:src/extra.rc>)
target_link_libraries(SdkHotApp PRIVATE SdkHelper)
add_dependencies(SdkHotApp SdkGenDep)
if(WIN32)
    target_link_options(SdkHotApp PRIVATE
        /PDBALTPATH:%_PDB%
        "$<$<CONFIG:Debug>:/BREPRO>"
        /STACK:8388608
        /EXPORT:SdkHotDummy)
elseif(APPLE)
    target_link_options(SdkHotApp PRIVATE -Wl,-dead_strip)
endif()

function(_dump_verified_props)
    set(_lines "")
    foreach(_entry IN ITEMS
            "HOST_LINK_LIBRARIES:SdkHotApp:LINK_LIBRARIES"
            "HOST_LINK_OPTIONS:SdkHotApp:LINK_OPTIONS"
            "HOST_SOURCES:SdkHotApp:SOURCES"
            "MOD_INCLUDE_DIRECTORIES:SdkHotApp_module:INCLUDE_DIRECTORIES"
            "MOD_COMPILE_DEFINITIONS:SdkHotApp_module:COMPILE_DEFINITIONS"
            "MOD_COMPILE_OPTIONS:SdkHotApp_module:COMPILE_OPTIONS"
            "MOD_COMPILE_FEATURES:SdkHotApp_module:COMPILE_FEATURES"
            "MOD_CXX_STANDARD:SdkHotApp_module:CXX_STANDARD"
            "MOD_LINK_LIBRARIES:SdkHotApp_module:LINK_LIBRARIES"
            "MOD_LINK_OPTIONS:SdkHotApp_module:LINK_OPTIONS"
            "MOD_SOURCES:SdkHotApp_module:SOURCES"
            "MOD_DEPS:SdkHotApp_module:MANUALLY_ADDED_DEPENDENCIES")
        string(REPLACE ":" ";" _parts "${_entry}")
        list(GET _parts 0 _key)
        list(GET _parts 1 _tgt)
        list(GET _parts 2 _prop)
        get_target_property(_val ${_tgt} ${_prop})
        if("${_val}" STREQUAL "_val-NOTFOUND")
            set(_val "")
        endif()
        string(APPEND _lines "${_key}=${_val}\n")
    endforeach()
    file(WRITE "${CMAKE_BINARY_DIR}/verified_props.txt" "${_lines}")
endfunction()

cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _dump_verified_props)
]=])

set(_cfg_args
    -S "${_src_dir}"
    -B "${_build_dir}"
    -G "Ninja Multi-Config"
    "-DCMAKE_CONFIGURATION_TYPES=Debug\;Release"
    "-DCMAKE_MAKE_PROGRAM=${LOOPUI_MAKE_PROGRAM}"
    "-DLOOPUI_HOT_RELOAD=ON"
    "-DCMAKE_PREFIX_PATH=${LOOPUI_SOURCE_DIR}/cmake")

if(CMAKE_HOST_WIN32)
    list(APPEND _cfg_args
        "-DCMAKE_TOOLCHAIN_FILE=${LOOPUI_TOOLCHAIN_FILE}"
        "-DLOOPUI_ARCH=${LOOPUI_ARCH}")
    if(LOOPUI_LLVM_ROOT)
        list(APPEND _cfg_args "-DLOOPUI_LLVM_ROOT=${LOOPUI_LLVM_ROOT}")
    endif()
    if(LOOPUI_FXC)
        list(APPEND _cfg_args "-DLOOPUI_FXC=${LOOPUI_FXC}")
    endif()
elseif(CMAKE_HOST_APPLE)
    list(APPEND _cfg_args
        "-DCMAKE_CXX_COMPILER=${LOOPUI_CXX_COMPILER}"
        "-DCMAKE_OBJCXX_COMPILER=${LOOPUI_OBJCXX_COMPILER}"
        "-DCMAKE_OSX_ARCHITECTURES=${LOOPUI_OSX_ARCHITECTURES}"
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=${LOOPUI_OSX_DEPLOYMENT_TARGET}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" ${_cfg_args}
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _stdout
    ERROR_VARIABLE _stderr)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "test_sdk_hot_reload: configure failed:\n${_stdout}${_stderr}")
endif()
if(EXISTS "${_build_dir}/CMakeFiles/VerifyGlobs.cmake")
    message(FATAL_ERROR "An SDK app without header checks should not rescan the SDK on every build")
endif()

set(_props_file "${_build_dir}/verified_props.txt")
if(NOT EXISTS "${_props_file}")
    message(FATAL_ERROR "test_sdk_hot_reload: missing ${_props_file}")
endif()

file(STRINGS "${_props_file}" _lines)
foreach(_line IN LISTS _lines)
    if(_line MATCHES "^([A-Z_]+)=(.*)$")
        set("PROP_${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}")
    endif()
endforeach()

function(_expect_contains prop needle)
    string(FIND "${PROP_${prop}}" "${needle}" _pos)
    if(_pos EQUAL -1)
        message(FATAL_ERROR "test_sdk_hot_reload: expected ${prop} to contain '${needle}', got:\n  ${PROP_${prop}}")
    endif()
endfunction()

function(_expect_not_contains prop needle)
    string(FIND "${PROP_${prop}}" "${needle}" _pos)
    if(NOT _pos EQUAL -1)
        message(FATAL_ERROR "test_sdk_hot_reload: expected ${prop} NOT to contain '${needle}', got:\n  ${PROP_${prop}}")
    endif()
endfunction()

_expect_contains(HOST_LINK_LIBRARIES "LoopUI::LoopUI")
_expect_not_contains(HOST_LINK_LIBRARIES "SdkHelper")
_expect_contains(HOST_SOURCES "SdkHotApp.loopui_host.cpp")
_expect_not_contains(HOST_SOURCES "src/extra.cpp")

_expect_contains(MOD_INCLUDE_DIRECTORIES "/include")
_expect_contains(MOD_COMPILE_DEFINITIONS "SDK_HOT_DEFINE=42")
_expect_contains(MOD_COMPILE_OPTIONS "-DSDK_HOT_OPT=1")
_expect_contains(MOD_COMPILE_FEATURES "cxx_std_20")
if(NOT "${PROP_MOD_CXX_STANDARD}" STREQUAL "20")
    message(FATAL_ERROR "test_sdk_hot_reload: expected MOD_CXX_STANDARD=20, got '${PROP_MOD_CXX_STANDARD}'")
endif()
_expect_contains(MOD_LINK_LIBRARIES "LoopUI::LoopUI")
_expect_contains(MOD_LINK_LIBRARIES "SdkHelper")
_expect_contains(MOD_SOURCES "src/app.cpp")
_expect_contains(MOD_SOURCES "src/extra.cpp")
_expect_not_contains(MOD_SOURCES "SdkHotApp.loopui_host.cpp")
_expect_contains(MOD_DEPS "SdkGenDep")

if(CMAKE_HOST_WIN32)
    _expect_contains(MOD_COMPILE_OPTIONS "/W4")
    _expect_contains(MOD_COMPILE_OPTIONS "/WX")
    _expect_contains(MOD_COMPILE_OPTIONS "/clang:-Wshadow")
    _expect_contains(MOD_COMPILE_OPTIONS "/clang:-ftrivial-auto-var-init=pattern")
    _expect_contains(MOD_COMPILE_OPTIONS "-flto=full")

    _expect_contains(HOST_SOURCES "src/version.rc")
    _expect_contains(HOST_SOURCES "src/extra.rc")
    _expect_not_contains(MOD_SOURCES "version.rc")
    _expect_not_contains(MOD_SOURCES "extra.rc")

    _expect_contains(HOST_LINK_OPTIONS "/MANIFEST:NO")
    _expect_contains(HOST_LINK_OPTIONS "/STACK:8388608")
    _expect_contains(HOST_LINK_OPTIONS "/PDBALTPATH:%_PDB%")
    _expect_contains(HOST_LINK_OPTIONS "/BREPRO")
    _expect_not_contains(HOST_LINK_OPTIONS "/EXPORT:SdkHotDummy")
    _expect_not_contains(HOST_LINK_OPTIONS "/INCREMENTAL:NO")

    _expect_contains(MOD_LINK_OPTIONS "/INCREMENTAL:NO")
    _expect_contains(MOD_LINK_OPTIONS "/PDBALTPATH:%_PDB%")
    _expect_contains(MOD_LINK_OPTIONS "/BREPRO")
    _expect_contains(MOD_LINK_OPTIONS "/EXPORT:SdkHotDummy")
    _expect_not_contains(MOD_LINK_OPTIONS "/STACK:8388608")

    file(WRITE "${_build_dir}/loopui/loopshader/CMakeCache.txt"
        "CMAKE_HOME_DIRECTORY:INTERNAL=${LOOPUI_TEST_TMP_DIR}/previous-sdk/tools/loopshader\n")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${_build_dir}" --config Debug --target loopui/loopshader/loopshader.exe
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _stdout
        ERROR_VARIABLE _stderr)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "test_sdk_hot_reload: building after an SDK upgrade failed:\n${_stdout}${_stderr}")
    endif()
elseif(CMAKE_HOST_APPLE)
    _expect_contains(MOD_COMPILE_OPTIONS "-Wall")
    _expect_contains(MOD_COMPILE_OPTIONS "-Wextra")
    _expect_contains(MOD_COMPILE_OPTIONS "-Werror")
    _expect_contains(MOD_COMPILE_OPTIONS "-Wshadow")
    _expect_contains(MOD_COMPILE_OPTIONS "-ftrivial-auto-var-init=pattern")
    _expect_contains(MOD_COMPILE_OPTIONS "-flto=full")

    _expect_contains(MOD_LINK_OPTIONS "-Wl,-dead_strip")
    _expect_not_contains(HOST_LINK_OPTIONS "-Wl,-dead_strip")
endif()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
message(STATUS "test_sdk_hot_reload: OK")
