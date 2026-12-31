cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED LOOPUI_CHECK_BIN)
    message(FATAL_ERROR "test_loopui_check: LOOPUI_CHECK_BIN is required")
endif()
if(NOT EXISTS "${LOOPUI_CHECK_BIN}")
    message(FATAL_ERROR "test_loopui_check: missing ${LOOPUI_CHECK_BIN}")
endif()
if(NOT DEFINED LOOPUI_TEST_TMP_DIR)
    set(LOOPUI_TEST_TMP_DIR "${CMAKE_CURRENT_BINARY_DIR}/loopui_check_test_tmp")
endif()

function(_run_check root out_rc out_out)
    execute_process(
        COMMAND "${LOOPUI_CHECK_BIN}" "${root}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _stdout
        ERROR_VARIABLE _stderr)
    set(${out_rc} "${_rc}" PARENT_SCOPE)
    set(${out_out} "${_stdout}${_stderr}" PARENT_SCOPE)
endfunction()

function(_expect_fail case_name root expected_substring)
    _run_check("${root}" _rc _out)
    if(_rc EQUAL 0)
        message(FATAL_ERROR "test_loopui_check [${case_name}]: expected failure containing '${expected_substring}', but check passed.\n${_out}")
    endif()
    string(FIND "${_out}" "${expected_substring}" _pos)
    if(_pos EQUAL -1)
        message(FATAL_ERROR "test_loopui_check [${case_name}]: output did not contain '${expected_substring}'.\nActual output:\n${_out}")
    endif()
endfunction()

function(_expect_pass case_name root)
    _run_check("${root}" _rc _out)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "test_loopui_check [${case_name}]: expected pass, but failed (rc=${_rc}).\n${_out}")
    endif()
endfunction()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
file(MAKE_DIRECTORY "${LOOPUI_TEST_TMP_DIR}")

set(_clean "${LOOPUI_TEST_TMP_DIR}/clean")
file(MAKE_DIRECTORY
    "${_clean}/loopui/core/types"
    "${_clean}/loopui/automation"
    "${_clean}/loopui/platform/crash/win32"
    "${_clean}/loopui/platform/logging/win32"
    "${_clean}/loopui/platform/windowing/win32"
    "${_clean}/loopui/platform/http/nsurlsession"
    "${_clean}/examples/App")

file(WRITE "${_clean}/loopui/core/clean.cpp"
"// Comments mentioning new, delete, malloc(4), try, catch, throw, assert(x), printf(\"hi\"), wchar_t, L\"hi\", std::vector, #include <windows.h>
/* Multi-line block comment:
   #include <windows.h>
   malloc(16);
   delete ptr;
   throw 1;
   assert(false);
   #if 0
*/
struct NoCopy {
    NoCopy(const NoCopy&) = delete;
    void operator delete(void*) noexcept;
};
#if 0 == FOO
void Clean(void* mem)
{
    const char* s = \"malloc(4) delete x std::vector assert(0) printf(1) try throw https://----\";
    const char* raw = R\"raw(
        malloc(8);
        #include <vector>
        throw 1;
    )raw\";
    int* placed = new (mem) int(42);
    int entry = 1;
    (void)s; (void)raw; (void)placed; (void)entry;
}
#endif
")

file(WRITE "${_clean}/loopui/core/time.cpp" "#include <chrono>\n")
file(WRITE "${_clean}/loopui/core/types/synchronization.cpp" "#include <mutex>\n#include <chrono>\n")
file(WRITE "${_clean}/loopui/entry.cpp" "#include <windows.h>\n#include \"loopui/entry_internal.h\"\n")
file(WRITE "${_clean}/loopui/entry_internal.h" "#include \"loopui/automation/app_internal.h\"\n")
file(WRITE "${_clean}/loopui/platform/crash/win32/win32_crash.cpp" "#include <windows.h>\nvoid f() { __debugbreak(); }\n")
file(WRITE "${_clean}/loopui/platform/logging/win32/win32_logger.cpp" "void f(const char* s) { ::OutputDebugStringA(s); }\n")
file(WRITE "${_clean}/loopui/platform/windowing/win32/win32_window.cpp" "#include <windows.h>\nconst wchar_t* k = L\"OK\";\n")
file(WRITE "${_clean}/loopui/platform/http/nsurlsession/nsurlsession_http.mm" "#include <Foundation/Foundation.h>\nvoid f() { @try {} @catch (id e) {} }\n")
file(WRITE "${_clean}/examples/App/app.cpp" "#include \"loopui/loopui.h\"\n#include <vector>\n#include <cstdio>\nvoid f() { printf(\"ok\"); }\n")

_expect_pass("clean-and-exemptions" "${_clean}")

macro(_test_case name rel_path content expected_substring)
    set(_dir "${LOOPUI_TEST_TMP_DIR}/case_${name}")
    file(MAKE_DIRECTORY "${_dir}/loopui")
    get_filename_component(_parent "${_dir}/${rel_path}" DIRECTORY)
    file(MAKE_DIRECTORY "${_parent}")
    file(WRITE "${_dir}/${rel_path}" "${content}")
    _expect_fail("${name}" "${_dir}" "${expected_substring}")
endmacro()

set(_dir_core_backend "${LOOPUI_TEST_TMP_DIR}/case_core_backend_dir")
file(MAKE_DIRECTORY "${_dir_core_backend}/loopui/core/win32")
_expect_fail("core_backend_dir" "${_dir_core_backend}" ": error LOOPUI001:")

set(_dir_plat_bucket "${LOOPUI_TEST_TMP_DIR}/case_platform_bucket")
file(MAKE_DIRECTORY "${_dir_plat_bucket}/loopui/platform/win32")
_expect_fail("platform_bucket" "${_dir_plat_bucket}" ": error LOOPUI001:")

_test_case(platform_includes_ui "loopui/platform/input/win32/win32_input.cpp"
    "// line 1\n#include \"loopui/ui/ui.h\"\n"
    "win32_input.cpp(2): error LOOPUI001:")

_test_case(portable_includes_windows "loopui/ui/bad.cpp"
    "// line 1\n\n#include <windows.h>\n"
    "bad.cpp(3): error LOOPUI001:")

_test_case(portable_includes_backend "loopui/ui/bad.cpp"
    "#include \"loopui/platform/input/win32/win32_input_internal.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(framework_includes_umbrella "loopui/ui/bad.cpp"
    "#include \"loopui/loopui.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(framework_includes_umbrella_relative "loopui/ui/bad.cpp"
    "#include \"../loopui.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(core_includes_platform "loopui/core/bad.cpp"
    "#include \"loopui/platform/logging/logger.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(platform_includes_host "loopui/platform/http/bad.cpp"
    "#include \"loopui/host/host.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(platform_includes_runtime "loopui/platform/input/bad.cpp"
    "#include \"../../runtime/event_queue.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(platform_includes_renderer "loopui/platform/image/bad.cpp"
    "#include \"loopui/platform/../renderer/image.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(runtime_includes_renderer "loopui/runtime/bad.cpp"
    "#include \"loopui/renderer/renderer.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(renderer_includes_runtime "loopui/renderer/metal/metal_bad.mm"
    "#include \"loopui/runtime/tasks.h\"\n"
    "metal_bad.mm(1): error LOOPUI001:")

_test_case(renderer_includes_ui_pch "loopui/renderer/bad.cpp"
    "#include \"loopui/pch.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(ui_includes_host "loopui/ui/bad.cpp"
    "#include \"loopui/host/host.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(host_includes_automation "loopui/host/bad.cpp"
    "#include \"loopui/automation/automation_internal.h\"\n"
    "bad.cpp(1): error LOOPUI001:")

_test_case(automation_includes_entry "loopui/automation/app.cpp"
    "#include \"../entry_internal.h\"\n"
    "app.cpp(1): error LOOPUI001:")

_test_case(automation_entry_is_portable "loopui/automation/entry.cpp"
    "#include <windows.h>\n"
    "entry.cpp(1): error LOOPUI001:")

_test_case(stl_header "loopui/ui/bad.cpp"
    "// line 1\n\n#include <vector>\n"
    "bad.cpp(3): error LOOPUI010:")

_test_case(stl_symbol "loopui/ui/bad.cpp"
    "void f() {\n\n    int a = 1; std::string s; int b = 2;\n}\n"
    "bad.cpp(3): error LOOPUI010:")

_test_case(stl_chrono_outside_time "loopui/ui/bad.cpp"
    "#include <chrono>\n"
    "bad.cpp(1): error LOOPUI010:")

_test_case(stl_chrono_symbol "loopui/ui/bad.cpp"
    "void f() { auto t = std::chrono::steady_clock::now(); }\n"
    "bad.cpp(1): error LOOPUI010:")

_test_case(heap_malloc "loopui/ui/bad.cpp"
    "void f() {\n\n    void* p = malloc(16); free(p);\n}\n"
    "bad.cpp(3): error LOOPUI011:")

_test_case(digit_separator_before_malloc "loopui/ui/bad.cpp"
    "void f() {\n    int n = 1'000; void* p = malloc(n);\n}\n"
    "bad.cpp(2): error LOOPUI011:")

_test_case(heap_new "loopui/ui/bad.cpp"
    "void f() {\n    int* p = new int(5);\n}\n"
    "bad.cpp(2): error LOOPUI011:")

_test_case(heap_delete "loopui/ui/bad.cpp"
    "void f(int* p) {\n    delete p;\n}\n"
    "bad.cpp(2): error LOOPUI011:")

_test_case(wchar_portable "loopui/ui/bad.cpp"
    "const wchar_t* s = nullptr;\n"
    "bad.cpp(1): error LOOPUI012:")

_test_case(wide_literal_portable "loopui/ui/bad.cpp"
    "const void* s = L\"hello\";\n"
    "bad.cpp(1): error LOOPUI012:")

_test_case(wide_char_portable "loopui/ui/bad.cpp"
    "int c = L'x';\n"
    "bad.cpp(1): error LOOPUI012:")

_test_case(cpp_exception "loopui/ui/bad.cpp"
    "void f() {\n    try { throw 1; } catch (...) {}\n}\n"
    "bad.cpp(2): error LOOPUI013:")

_test_case(fail_bypass "loopui/ui/bad.cpp"
    "void f(int x) {\n    assert(x > 0);\n}\n"
    "bad.cpp(2): error LOOPUI020:")

_test_case(debug_print "loopui/ui/bad.cpp"
    "void f() {\n    printf(\"debug\");\n}\n"
    "bad.cpp(2): error LOOPUI021:")

_test_case(manual_scaling "loopui/ui/components/controls/bad.cpp"
    "i32 f(u16 size) {\n    return (i32)(size * UI::GetScale());\n}\n"
    "bad.cpp(2): error LOOPUI022:")

_test_case(stub_todo "examples/Gallery/bad.cpp"
    "// TODO: finish this later\n"
    "bad.cpp(1): error LOOPUI030:")

_test_case(stub_not_impl "loopui/ui/bad.cpp"
    "const char* msg = \"Not implemented yet\";\n"
    "bad.cpp(1): error LOOPUI030:")

_test_case(banner_noise "examples/Gallery/bad.cpp"
    "// ======== Helpers ========\n"
    "bad.cpp(1): error LOOPUI031:")

_test_case(emoji_noise "loopui/ui/bad.cpp"
    "// ✅ Fixed layout bug\n"
    "bad.cpp(1): error LOOPUI031:")

_test_case(dead_if0 "harness/bad.cpp"
    "#if 0\nint old = 1;\n#endif\n"
    "bad.cpp(1): error LOOPUI032:")

_test_case(header_using_std "examples/Gallery/bad.h"
    "#pragma once\nusing namespace std;\n"
    "bad.h(2): error LOOPUI032:")

_test_case(backend_naming "loopui/platform/windowing/win32/helper.cpp"
    "int x = 1;\n"
    "helper.cpp(1): error LOOPUI040:")

_test_case(fromcstr_literal "examples/Gallery/bad.cpp"
    "void f(SArena* a) {\n    SString_FromCStr(a, S(\"Hello\"));\n}\n"
    "bad.cpp(2): error LOOPUI041:")

set(_inc_dir "${LOOPUI_TEST_TMP_DIR}/case_incremental")
set(_inc_stamp "${_inc_dir}/check.stamp")
file(MAKE_DIRECTORY "${_inc_dir}/loopui/ui")
file(WRITE "${_inc_dir}/loopui/ui/ok.cpp" "int ok = 1;\n")
execute_process(
    COMMAND "${LOOPUI_CHECK_BIN}" "${_inc_dir}" --since "${_inc_stamp}"
    RESULT_VARIABLE _inc_rc1
    OUTPUT_VARIABLE _inc_out1
    ERROR_VARIABLE _inc_err1)
if(NOT _inc_rc1 EQUAL 0)
    message(FATAL_ERROR "test_loopui_check [incremental-initial]: expected pass.\n${_inc_out1}${_inc_err1}")
endif()
file(TOUCH "${_inc_stamp}")
file(WRITE "${_inc_dir}/loopui/ui/ok.cpp" "#include <vector>\n")
execute_process(
    COMMAND "${LOOPUI_CHECK_BIN}" "${_inc_dir}" --since "${_inc_stamp}"
    RESULT_VARIABLE _inc_rc2
    OUTPUT_VARIABLE _inc_out2
    ERROR_VARIABLE _inc_err2)
if(_inc_rc2 EQUAL 0)
    message(FATAL_ERROR "test_loopui_check [incremental-edit]: expected LOOPUI010 failure after edit.\n${_inc_out2}${_inc_err2}")
endif()
string(FIND "${_inc_out2}${_inc_err2}" "ok.cpp(1): error LOOPUI010:" _inc_pos)
if(_inc_pos EQUAL -1)
    message(FATAL_ERROR "test_loopui_check [incremental-edit]: missing expected diagnostic.\n${_inc_out2}${_inc_err2}")
endif()

file(REMOVE_RECURSE "${LOOPUI_TEST_TMP_DIR}")
message(STATUS "test_loopui_check: OK - all layering and slop cases passed.")
