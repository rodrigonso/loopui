if(NOT CMAKE_HOST_WIN32)
    message(FATAL_ERROR "The LoopUI Windows LLVM toolchain must run on Windows.")
endif()

if(NOT LOOPUI_ARCH STREQUAL "x64" AND NOT LOOPUI_ARCH STREQUAL "ARM64")
    message(FATAL_ERROR "LOOPUI_ARCH must be x64 or ARM64.")
endif()

set(CMAKE_SYSTEM_NAME Windows)
if(LOOPUI_ARCH STREQUAL "x64")
    set(CMAKE_SYSTEM_PROCESSOR AMD64)
    set(_loopui_target x86_64-pc-windows-msvc)
else()
    set(CMAKE_SYSTEM_PROCESSOR ARM64)
    set(_loopui_target aarch64-pc-windows-msvc)
endif()

set(LOOPUI_LLVM_ROOT "" CACHE PATH "Root of a complete LLVM installation")

set(_loopui_llvm_roots)
if(LOOPUI_LLVM_ROOT)
    list(APPEND _loopui_llvm_roots "${LOOPUI_LLVM_ROOT}")
endif()
if(DEFINED ENV{LOOPUI_LLVM_ROOT} AND NOT "$ENV{LOOPUI_LLVM_ROOT}" STREQUAL "")
    list(APPEND _loopui_llvm_roots "$ENV{LOOPUI_LLVM_ROOT}")
endif()
if(DEFINED ENV{ProgramFiles} AND NOT "$ENV{ProgramFiles}" STREQUAL "")
    list(APPEND _loopui_llvm_roots "$ENV{ProgramFiles}/LLVM")
    file(GLOB _loopui_vs_llvm_roots LIST_DIRECTORIES true
        "$ENV{ProgramFiles}/Microsoft Visual Studio/*/*/VC/Tools/Llvm/x64")
    list(APPEND _loopui_llvm_roots ${_loopui_vs_llvm_roots})
endif()

find_program(_loopui_path_clang_cl NAMES clang-cl NO_CACHE)
if(_loopui_path_clang_cl)
    get_filename_component(_loopui_path_llvm_bin "${_loopui_path_clang_cl}" DIRECTORY)
    get_filename_component(_loopui_path_llvm_root "${_loopui_path_llvm_bin}" DIRECTORY)
    list(APPEND _loopui_llvm_roots "${_loopui_path_llvm_root}")
endif()

set(_loopui_llvm_bin)
foreach(_loopui_llvm_root IN LISTS _loopui_llvm_roots)
    set(_loopui_candidate_bin "${_loopui_llvm_root}/bin")
    if(EXISTS "${_loopui_candidate_bin}/clang-cl.exe"
        AND EXISTS "${_loopui_candidate_bin}/lld-link.exe"
        AND EXISTS "${_loopui_candidate_bin}/llvm-lib.exe"
        AND EXISTS "${_loopui_candidate_bin}/llvm-rc.exe")
        set(_loopui_llvm_bin "${_loopui_candidate_bin}")
        break()
    endif()
endforeach()

if(NOT _loopui_llvm_bin)
    message(FATAL_ERROR
        "Could not find a complete LLVM installation containing clang-cl, "
        "lld-link, llvm-lib, and llvm-rc. Install LLVM under Program Files, "
        "add its bin directory to PATH, or set LOOPUI_LLVM_ROOT.")
endif()

set(_loopui_clang_cl "${_loopui_llvm_bin}/clang-cl.exe")
set(_loopui_lld_link "${_loopui_llvm_bin}/lld-link.exe")
set(_loopui_llvm_lib "${_loopui_llvm_bin}/llvm-lib.exe")
set(_loopui_llvm_rc "${_loopui_llvm_bin}/llvm-rc.exe")

set(CMAKE_CXX_COMPILER "${_loopui_clang_cl}" CACHE FILEPATH "" FORCE)
set(CMAKE_CXX_COMPILER_TARGET "${_loopui_target}" CACHE STRING "" FORCE)
set(CMAKE_LINKER "${_loopui_lld_link}" CACHE FILEPATH "" FORCE)
set(CMAKE_AR "${_loopui_llvm_lib}" CACHE FILEPATH "" FORCE)
set(CMAKE_RC_COMPILER "${_loopui_llvm_rc}" CACHE FILEPATH "" FORCE)
set(CMAKE_USER_MAKE_RULES_OVERRIDE_CXX
    "${CMAKE_CURRENT_LIST_DIR}/windows-llvm-cxx-rules.cmake")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES LOOPUI_ARCH LOOPUI_LLVM_ROOT)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)

unset(_loopui_vs_llvm_roots)
unset(_loopui_path_clang_cl)
unset(_loopui_path_llvm_bin)
unset(_loopui_path_llvm_root)
unset(_loopui_llvm_roots)
unset(_loopui_llvm_root)
unset(_loopui_candidate_bin)
unset(_loopui_llvm_bin)
unset(_loopui_clang_cl)
unset(_loopui_lld_link)
unset(_loopui_llvm_lib)
unset(_loopui_llvm_rc)
