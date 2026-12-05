if(NOT DEFINED LOOPUI_ARCH_BIN OR NOT EXISTS "${LOOPUI_ARCH_BIN}")
    message(FATAL_ERROR "test_loopui_arch: LOOPUI_ARCH_BIN is missing: '${LOOPUI_ARCH_BIN}'")
endif()
if(NOT DEFINED LOOPUI_TEST_TMP_DIR)
    set(LOOPUI_TEST_TMP_DIR "${CMAKE_CURRENT_BINARY_DIR}/loopui_arch_test_tmp")
endif()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
file(MAKE_DIRECTORY "${LOOPUI_TEST_TMP_DIR}")

# Synthetic baseline cache: clean layering (ui -> runtime -> platform/renderer -> core)
set(_base_cache "${LOOPUI_TEST_TMP_DIR}/base.json")
file(WRITE "${_base_cache}" [[{
  "edges": [
    ["loopui/ui/components/button.cpp", 10, 5, "usr:ctx", "UI", "call"],
    ["loopui/runtime/context.cpp", 20, 5, "usr:rend", "Runtime", "call"],
    ["loopui/platform/renderer/renderer.cpp", 30, 5, "usr:arena", "Renderer", "type"]
  ],
  "owners": {
    "usr:ctx": ["loopui/runtime/context.h", "Runtime", "Step", true],
    "usr:rend": ["loopui/platform/renderer/renderer.h", "Renderer", "Draw", true],
    "usr:arena": ["loopui/core/types/arena.h", "Core", "Arena", true]
  },
  "api": {
    "usr:ctx": ["loopui/runtime/context.h", "Runtime", "Step", "fn", "void (int)"],
    "usr:rend": ["loopui/platform/renderer/renderer.h", "Renderer", "Draw", "fn", "void ()"]
  }
}]])

# Synthetic current cache: modified signature + new node + layer violation (platform -> ui)
set(_cur_cache "${LOOPUI_TEST_TMP_DIR}/cur.json")
file(WRITE "${_cur_cache}" [[{
  "edges": [
    ["loopui/ui/components/button.cpp", 10, 5, "usr:ctx", "UI", "call"],
    ["loopui/runtime/context.cpp", 20, 5, "usr:rend", "Runtime", "call"],
    ["loopui/platform/renderer/renderer.cpp", 30, 5, "usr:arena", "Renderer", "type"],
    ["loopui/platform/renderer/renderer.cpp", 40, 5, "usr:btn", "Renderer", "call"]
  ],
  "owners": {
    "usr:ctx": ["loopui/runtime/context.h", "Runtime", "Step", true],
    "usr:rend": ["loopui/platform/renderer/renderer.h", "Renderer", "Draw", true],
    "usr:arena": ["loopui/core/types/arena.h", "Core", "Arena", true],
    "usr:btn": ["loopui/ui/components/button.h", "UI", "Button", true]
  },
  "api": {
    "usr:ctx": ["loopui/runtime/context.h", "Runtime", "Step", "fn", "bool (int, float)"],
    "usr:rend": ["loopui/platform/renderer/renderer.h", "Renderer", "Draw", "fn", "void ()"],
    "usr:btn": ["loopui/ui/components/button.h", "UI", "Button", "fn", "bool ()"]
  }
}]])

function(_run_arch case_name expected_rc expected_sub)
    execute_process(
        COMMAND "${LOOPUI_ARCH_BIN}" ${ARGN}
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err)
    if(NOT _rc EQUAL ${expected_rc})
        message(FATAL_ERROR "test_loopui_arch [${case_name}]: expected rc=${expected_rc}, got ${_rc}\nstdout:\n${_out}\nstderr:\n${_err}")
    endif()
    set(_combined "${_out}\n${_err}")
    string(FIND "${_combined}" "${expected_sub}" _pos)
    if(_pos EQUAL -1)
        message(FATAL_ERROR "test_loopui_arch [${case_name}]: output missing '${expected_sub}'\n${_combined}")
    endif()
endfunction()

# 1. query summary / deps / api / impact / cycles
_run_arch("query-summary" 0 "\"total_leaf_edges\": 3" query summary --cache "${_base_cache}")
_run_arch("query-deps" 0 "\"node\": \"runtime/context\"" query deps context --cache "${_base_cache}")
_run_arch("query-api" 0 "Runtime::Step" query api runtime/context --cache "${_base_cache}")
_run_arch("query-impact" 0 "\"direct_dependent_count\": 1" query impact runtime/context --cache "${_base_cache}")
_run_arch("query-cycles-clean" 0 "\"cycle_count\": 0" query cycles --level top --cache "${_base_cache}")
_run_arch("query-cycles-detected" 0 "\"cycle_count\": 1" query cycles --level top --cache "${_cur_cache}")

# 2. check rules: base passes, cur fails on layer_order + cycle
_run_arch("check-pass" 0 "\"ok\": true" check --cache "${_base_cache}")
_run_arch("check-fail" 1 "\"rule\": \"layer_order\"" check --cache "${_cur_cache}")

# 3. diff: detects API change + new cycle and exits 1 with --fail-on-breaking
_run_arch("diff-breaking" 1 "\"changed_api\": 1" diff "${_base_cache}" --cache "${_cur_cache}" --fail-on-breaking)

# 4. html: generates standalone HTML with embedded payload & SRI ELK tag
set(_diff_html "${LOOPUI_TEST_TMP_DIR}/diff.html")
_run_arch("html-diff" 0 "Wrote" html --cache "${_cur_cache}" --diff "${_base_cache}" --out "${_diff_html}")
if(NOT EXISTS "${_diff_html}")
    message(FATAL_ERROR "test_loopui_arch: diff.html not written")
endif()
file(READ "${_diff_html}" _html_content)
string(FIND "${_html_content}" "integrity=\"sha384-" _sri_pos)
if(_sri_pos EQUAL -1)
    message(FATAL_ERROR "test_loopui_arch: diff.html missing ELK SRI hash")
endif()
string(FIND "${_html_content}" "\"nodeStatus\":{" _ns_pos)
if(_ns_pos EQUAL -1)
    message(FATAL_ERROR "test_loopui_arch: diff.html missing nodeStatus diff payload")
endif()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
message(STATUS "test_loopui_arch: OK - all query, diff, check, and html cases passed.")
