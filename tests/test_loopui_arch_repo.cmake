if(NOT DEFINED LOOPUI_ARCH_BIN OR NOT EXISTS "${LOOPUI_ARCH_BIN}")
    message(FATAL_ERROR "test_loopui_arch_repo: LOOPUI_ARCH_BIN is missing: '${LOOPUI_ARCH_BIN}'")
endif()
if(NOT DEFINED LOOPUI_REPO_ROOT OR NOT EXISTS "${LOOPUI_REPO_ROOT}/loopui")
    message(FATAL_ERROR "test_loopui_arch_repo: LOOPUI_REPO_ROOT is invalid: '${LOOPUI_REPO_ROOT}'")
endif()
if(NOT DEFINED LOOPUI_BUILD_DIR OR NOT EXISTS "${LOOPUI_BUILD_DIR}")
    message(FATAL_ERROR "test_loopui_arch_repo: LOOPUI_BUILD_DIR is invalid: '${LOOPUI_BUILD_DIR}'")
endif()
if(NOT DEFINED LOOPUI_BUILD_CONFIG)
    set(LOOPUI_BUILD_CONFIG "Debug")
endif()
if(NOT DEFINED LOOPUI_TEST_TMP_DIR)
    set(LOOPUI_TEST_TMP_DIR "${CMAKE_CURRENT_BINARY_DIR}/loopui_arch_repo_tmp")
endif()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
file(MAKE_DIRECTORY "${LOOPUI_TEST_TMP_DIR}")
set(_cache "${LOOPUI_TEST_TMP_DIR}/arch_cache.json")

execute_process(
    COMMAND "${LOOPUI_ARCH_BIN}" extract
        --repo-root "${LOOPUI_REPO_ROOT}"
        --build-dir "${LOOPUI_BUILD_DIR}"
        --config "${LOOPUI_BUILD_CONFIG}"
        --cache "${_cache}"
    RESULT_VARIABLE _extract_rc
    OUTPUT_VARIABLE _extract_out
    ERROR_VARIABLE _extract_err)
if(NOT _extract_rc EQUAL 0)
    message(FATAL_ERROR "test_loopui_arch_repo [extract]: failed (rc=${_extract_rc})\nstdout:\n${_extract_out}\nstderr:\n${_extract_err}")
endif()

execute_process(
    COMMAND "${LOOPUI_ARCH_BIN}" check
        --cache "${_cache}"
        --repo-root "${LOOPUI_REPO_ROOT}"
    RESULT_VARIABLE _check_rc
    OUTPUT_VARIABLE _check_out
    ERROR_VARIABLE _check_err)
if(NOT _check_rc EQUAL 0)
    message(FATAL_ERROR "test_loopui_arch_repo [check]: architecture violations found (rc=${_check_rc})\nstdout:\n${_check_out}\nstderr:\n${_check_err}")
endif()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
message(STATUS "test_loopui_arch_repo: OK - real-repo architecture and umbrella checks passed.")
