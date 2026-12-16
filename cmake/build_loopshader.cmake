# A standalone host build keeps the app's cross target and no-exceptions
# Release flags out of the compiler, including in source SDK projects.
if(HOST_ARCH MATCHES "^(ARM64|arm64|aarch64)$")
    set(host ARM64)
else()
    set(host x64)
endif()
if(NOT host STREQUAL TARGET_ARCH)
    string(REGEX REPLACE "([/\\\\])([Aa][Rr][Mm]64|[Xx]64)(;|$)" "\\1${host}\\3" host_lib "$ENV{LIB}")
    set(ENV{LIB} "${host_lib}")
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${ROOT}/tools/loopshader" -B "${BUILD}" -G Ninja
        "-DCMAKE_MAKE_PROGRAM=${NINJA}" "-DCMAKE_TOOLCHAIN_FILE=${ROOT}/cmake/toolchains/windows-llvm.cmake"
        "-DLOOPUI_LLVM_ROOT=${LLVM}" "-DLOOPUI_ARCH=${host}" -DCMAKE_BUILD_TYPE=Release
        "-DBUILD_TESTING=${TESTS}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${BUILD}" COMMAND_ERROR_IS_FATAL ANY)
