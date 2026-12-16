if(NOT DEFINED LOOPUI_ARCH_BIN OR NOT EXISTS "${LOOPUI_ARCH_BIN}")
    message(FATAL_ERROR "test_loopui_arch: LOOPUI_ARCH_BIN is missing: '${LOOPUI_ARCH_BIN}'")
endif()
if(NOT DEFINED LOOPUI_REPO_ROOT OR NOT EXISTS "${LOOPUI_REPO_ROOT}")
    message(FATAL_ERROR "test_loopui_arch: LOOPUI_REPO_ROOT is missing: '${LOOPUI_REPO_ROOT}'")
endif()
if(NOT DEFINED LOOPUI_TEST_TMP_DIR)
    set(LOOPUI_TEST_TMP_DIR "${CMAKE_CURRENT_BINARY_DIR}/loopui_arch_test_tmp")
endif()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
file(MAKE_DIRECTORY "${LOOPUI_TEST_TMP_DIR}")

set(_base_cache "${LOOPUI_TEST_TMP_DIR}/base.json")
file(WRITE "${_base_cache}" [[{
  "edges": [
    ["loopui/host/context.cpp", 10, 5, "usr:btn", "Host", "call"],
    ["loopui/ui/components/controls/button.cpp", 20, 5, "usr:rend", "UI", "call"],
    ["loopui/platform/renderer/renderer.cpp", 30, 5, "usr:arena", "Renderer", "type"]
  ],
  "owners": {
    "usr:btn": ["loopui/ui/components/controls/button.h", "UI", "Button", true],
    "usr:rend": ["loopui/platform/renderer/renderer.h", "Renderer", "Draw", true],
    "usr:arena": ["loopui/core/types/arena.h", "Core", "Arena", true]
  },
  "api": {
    "usr:ctx": ["loopui/host/context.h", "Host", "Step", "fn", "void (int)"],
    "usr:rend": ["loopui/platform/renderer/renderer.h", "Renderer", "Draw", "fn", "void ()"]
  }
}]])

set(_cur_cache "${LOOPUI_TEST_TMP_DIR}/cur.json")
file(WRITE "${_cur_cache}" [[{
  "edges": [
    ["loopui/host/context.cpp", 10, 5, "usr:btn", "Host", "call"],
    ["loopui/ui/components/controls/button.cpp", 20, 5, "usr:rend", "UI", "call"],
    ["loopui/platform/renderer/renderer.cpp", 30, 5, "usr:arena", "Renderer", "type"],
    ["loopui/platform/renderer/renderer.cpp", 40, 5, "usr:ctx", "Renderer", "call"]
  ],
  "owners": {
    "usr:ctx": ["loopui/host/context.h", "Host", "Step", true],
    "usr:rend": ["loopui/platform/renderer/renderer.h", "Renderer", "Draw", true],
    "usr:arena": ["loopui/core/types/arena.h", "Core", "Arena", true],
    "usr:btn": ["loopui/ui/components/controls/button.h", "UI", "Button", true]
  },
  "api": {
    "usr:ctx": ["loopui/host/context.h", "Host", "Step", "fn", "bool (int, float)"],
    "usr:rend": ["loopui/platform/renderer/renderer.h", "Renderer", "Draw", "fn", "void ()"],
    "usr:btn": ["loopui/ui/components/controls/button.h", "UI", "Button", "fn", "bool ()"],
    "usr:btn_res": ["loopui/ui/components/controls/button.h", "UI", "IconButtonResult", "struct", ": ElementResult { void CaptureData(const Data &data, SArena *arena) }"],
    "usr:arr_make": ["loopui/core/types/sarray.h", "", "SArray_Make", "fn", "template <typename T> SArray<T> (SArena *arena, u32 capacity = 16)"]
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

_run_arch("query-summary" 0 "\"total_leaf_edges\": 3" query summary --cache "${_base_cache}")
_run_arch("query-deps" 0 "\"node\": \"host/context\"" query deps context --cache "${_base_cache}")
_run_arch("query-api" 0 "Host::Step" query api host/context --cache "${_base_cache}")
_run_arch("query-impact" 0 "\"direct_dependent_count\": 1" query impact platform/renderer --cache "${_base_cache}")
_run_arch("query-cycles-clean" 0 "\"cycle_count\": 0" query cycles --level top --cache "${_base_cache}")
_run_arch("query-cycles-detected" 0 "\"cycle_count\": 1" query cycles --level top --cache "${_cur_cache}")

_run_arch("check-pass" 0 "\"ok\": true" check --cache "${_base_cache}" --repo-root "${LOOPUI_REPO_ROOT}")
_run_arch("check-fail" 1 "\"rule\": \"layer_order\"" check --cache "${_cur_cache}" --repo-root "${LOOPUI_REPO_ROOT}")

set(_entry_cache "${LOOPUI_TEST_TMP_DIR}/entry.json")
file(WRITE "${_entry_cache}" [[{
  "edges": [
    ["loopui/automation/app.cpp", 12, 5, "usr:run", "Automation", "call"]
  ],
  "owners": {
    "usr:run": ["loopui/entry_internal.h", "Entry", "Run", true]
  },
  "api": {}
}]])
_run_arch("automation-cannot-call-entry" 1 "\"rule\": \"layer_order\"" check --cache "${_entry_cache}" --repo-root "${LOOPUI_REPO_ROOT}")

set(_split_def_cache "${LOOPUI_TEST_TMP_DIR}/split_def.json")
file(WRITE "${_split_def_cache}" [[{
  "edges": [
    ["loopui/core/time.cpp", 12, 5, "usr:cheat", "Time", "call"]
  ],
  "owners": {
    "usr:cheat": ["loopui/core/time.h", "Time", "Cheat", true, "loopui/platform/tasks/tasks.cpp"]
  },
  "api": {}
}]])
_run_arch("check-split-def-layer-violation" 1 "\"rule\": \"layer_order\"" check --cache "${_split_def_cache}" --repo-root "${LOOPUI_REPO_ROOT}")

set(_app_internal_cache "${LOOPUI_TEST_TMP_DIR}/app_internal.json")
file(WRITE "${_app_internal_cache}" [[{
  "edges": [
    ["examples/Gallery/src/app.cpp", 15, 5, "usr:win_int", "Gallery", "call"]
  ],
  "owners": {
    "usr:win_int": ["loopui/platform/windowing/windowing_internal.h", "Windowing::Internal", "Secret", true]
  },
  "api": {}
}]])
_run_arch("check-app-internal-violation" 1 "\"rule\": \"forbid_app_internals\"" check --cache "${_app_internal_cache}" --repo-root "${LOOPUI_REPO_ROOT}")

set(_host_comp_internal_cache "${LOOPUI_TEST_TMP_DIR}/host_comp_internal.json")
file(WRITE "${_host_comp_internal_cache}" [[{
  "edges": [
    ["loopui/host/host.cpp", 20, 5, "usr:btn", "Host", "call"],
    ["loopui/host/host.cpp", 22, 5, "usr:tc", "Host", "call"]
  ],
  "owners": {
    "usr:btn": ["loopui/ui/components/controls/button.h", "UI", "Button", true],
    "usr:tc": ["loopui/ui/components/internal/text_core.h", "UI::TextCore", "Edit", true]
  },
  "api": {}
}]])
_run_arch("check-host-comp-internal-violation" 1 "\"rule\": \"forbid_edges\"" check --cache "${_host_comp_internal_cache}" --repo-root "${LOOPUI_REPO_ROOT}")

set(_umbrella_repo "${LOOPUI_TEST_TMP_DIR}/umbrella_repo")
file(MAKE_DIRECTORY "${_umbrella_repo}/loopui/core")
file(WRITE "${_umbrella_repo}/loopui/core/pub.h" "#pragma once\n")
file(WRITE "${_umbrella_repo}/loopui/core/priv_internal.h" "#pragma once\n")
file(WRITE "${_umbrella_repo}/loopui/loopui.h" "#pragma once\n#include \"loopui/core/pub.h\"\n")
_run_arch("check-umbrella-pass" 0 "\"ok\": true" check --cache "${_base_cache}" --repo-root "${_umbrella_repo}")

file(WRITE "${_umbrella_repo}/loopui/loopui.h"
    "#pragma once\n#include \"loopui/core/pub.h\"\n#include \"loopui/core/priv_internal.h\"\n")
_run_arch("check-umbrella-internal" 1 "must not include non-public header 'loopui/core/priv_internal.h'"
    check --cache "${_base_cache}" --repo-root "${_umbrella_repo}")

file(WRITE "${_umbrella_repo}/loopui/loopui.h" "#pragma once\n#include \"loopui/core/pub.h\"\n")
file(WRITE "${_umbrella_repo}/loopui/core/pub.h" "#pragma once\n#include \"loopui/core/priv_internal.h\"\n")
_run_arch("check-umbrella-transitive" 1 "Public header 'loopui/core/pub.h' reachable from 'loopui/loopui.h' must not include non-public header 'loopui/core/priv_internal.h'"
    check --cache "${_base_cache}" --repo-root "${_umbrella_repo}")
file(WRITE "${_umbrella_repo}/loopui/core/pub.h" "#pragma once\n#include <loopui/core/priv_internal.h>\n")
_run_arch("check-umbrella-transitive-angled" 1 "Public header 'loopui/core/pub.h' reachable from 'loopui/loopui.h' must not include non-public header 'loopui/core/priv_internal.h'"
    check --cache "${_base_cache}" --repo-root "${_umbrella_repo}")
file(WRITE "${_umbrella_repo}/loopui/core/pub.h" "#pragma once\n")

file(WRITE "${_umbrella_repo}/loopui/loopui.h"
    "#pragma once\n#include <cmath>\n#include \"loopui/core/pub.h\"\n")
_run_arch("check-umbrella-system" 1 "must not include system header <cmath>"
    check --cache "${_base_cache}" --repo-root "${_umbrella_repo}")

file(WRITE "${_umbrella_repo}/loopui/core/unlisted.h" "#pragma once\n")
file(WRITE "${_umbrella_repo}/loopui/loopui.h" "#pragma once\n#include \"loopui/core/pub.h\"\n")
_run_arch("check-umbrella-missing" 1 "is missing public header 'loopui/core/unlisted.h'"
    check --cache "${_base_cache}" --repo-root "${_umbrella_repo}")

set(_empty_root "${LOOPUI_TEST_TMP_DIR}/not_a_repo")
file(MAKE_DIRECTORY "${_empty_root}")
_run_arch("check-umbrella-outside-repo" 1 "Cannot verify umbrella header 'loopui/loopui.h'"
    check --cache "${_base_cache}" --repo-root "${_empty_root}")

_run_arch("diff-breaking" 1 "\"changed_api\": 1" diff "${_base_cache}" --cache "${_cur_cache}" --fail-on-breaking)

set(_diff_html "${LOOPUI_TEST_TMP_DIR}/diff.html")
_run_arch("render-html-diff" 0 "Wrote" render html --cache "${_cur_cache}" --diff "${_base_cache}" --out "${_diff_html}")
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

set(_api_md "${LOOPUI_TEST_TMP_DIR}/api.md")
_run_arch("render-api" 0 "Wrote" render api --cache "${_cur_cache}" --out "${_api_md}")
if(NOT EXISTS "${_api_md}")
    message(FATAL_ERROR "test_loopui_arch: api.md not written")
endif()
file(READ "${_api_md}" _api_content)
foreach(_expected IN ITEMS
    "## Index"
    "## Button (`loopui/ui/components/controls/button.h`)"
    "#include \"loopui/ui/components/controls/button.h\""
    "bool Button();"
    "struct IconButtonResult : ElementResult {};"
    "template <typename T> SArray<T> SArray_Make(SArena *arena, u32 capacity = 16);"
    "bool Step(int, float);")
    string(FIND "${_api_content}" "${_expected}" _api_pos)
    if(_api_pos EQUAL -1)
        message(FATAL_ERROR "test_loopui_arch: api.md missing '${_expected}'\n${_api_content}")
    endif()
endforeach()
string(FIND "${_api_content}" "CaptureData" _cd_pos)
if(NOT _cd_pos EQUAL -1)
    message(FATAL_ERROR "test_loopui_arch: api.md should elide internal CaptureData method")
endif()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
message(STATUS "test_loopui_arch: OK - all query, diff, check, and render cases passed.")
