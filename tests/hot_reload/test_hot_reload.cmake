cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED LOOPUI_CLI OR NOT EXISTS "${LOOPUI_CLI}")
    message(FATAL_ERROR "test_hot_reload: LOOPUI_CLI is required")
endif()
if(NOT DEFINED LOOPUI_APP_SOURCE OR NOT EXISTS "${LOOPUI_APP_SOURCE}")
    message(FATAL_ERROR "test_hot_reload: LOOPUI_APP_SOURCE is required")
endif()
if(NOT DEFINED LOOPUI_HOT_APP_SOURCE OR NOT EXISTS "${LOOPUI_HOT_APP_SOURCE}")
    message(FATAL_ERROR "test_hot_reload: LOOPUI_HOT_APP_SOURCE is required")
endif()

set(_session "ctest-hot-reload")

function(_stop_session)
    execute_process(
        COMMAND "${LOOPUI_CLI}" stop --session "${_session}"
        OUTPUT_QUIET ERROR_QUIET)
endfunction()

function(_expect_cli out_text label)
    execute_process(
        COMMAND "${LOOPUI_CLI}" ${ARGN} --session "${_session}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _stdout
        ERROR_VARIABLE _stderr)
    set(_text "${_stdout}${_stderr}")
    if(NOT _rc EQUAL 0)
        _stop_session()
        message(FATAL_ERROR "test_hot_reload: ${label} failed:\n${_text}")
    endif()
    set(${out_text} "${_text}" PARENT_SCOPE)
endfunction()

function(_extract_pid text label out_pid)
    if(NOT text MATCHES "\"pid\":([0-9]+)")
        _stop_session()
        message(FATAL_ERROR "test_hot_reload: could not read ${label} pid:\n${text}")
    endif()
    set(${out_pid} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

_stop_session()

_expect_cli(_out1 "initial start" start LoopUITemplateApp --scale 1.5 --clock 2026-01-15)
_extract_pid("${_out1}" "initial" _pid1)

if(CMAKE_HOST_APPLE)
    execute_process(COMMAND xcrun swift -e "
        import AppKit
        guard let app = NSRunningApplication(processIdentifier: ${_pid1}),
              app.activationPolicy == .prohibited, !app.isActive,
              let bundleURL = app.bundleURL,
              Bundle(url: bundleURL)?.object(forInfoDictionaryKey: \"LSUIElement\") as? Bool == true else { exit(1) }
    " RESULT_VARIABLE _policy_rc)
    if(NOT _policy_rc EQUAL 0)
        _stop_session()
        message(FATAL_ERROR "Expected offscreen app ${_pid1} to declare LSUIElement and run inactive with activation prohibited")
    endif()
endif()

file(TOUCH "${LOOPUI_APP_SOURCE}")
_expect_cli(_out2 "hot reload start" start LoopUITemplateApp --scale 1.50 --clock 2026-01-15T00:00:00)
_extract_pid("${_out2}" "reloaded" _pid2)
if(NOT _pid1 STREQUAL _pid2)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: expected same pid ${_pid1}, got ${_pid2}:\n${_out2}")
endif()
string(FIND "${_out2}" "\"reloaded\":true" _rel_pos)
if(_rel_pos EQUAL -1)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: expected reloaded:true:\n${_out2}")
endif()

_expect_cli(_unused "post-reload assert" assert count.text == 0)

_expect_cli(_changed "changed scale" start LoopUITemplateApp --scale 1.25)
_extract_pid("${_changed}" "changed scale" _changed_pid)
if(_changed_pid STREQUAL _pid2)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: changed scale should restart the app:\n${_changed}")
endif()

_expect_cli(_out4 "--restart start" start LoopUITemplateApp --restart)
_stop_session()
_extract_pid("${_out4}" "restarted" _pid3)
if(_changed_pid STREQUAL _pid3)
    message(FATAL_ERROR "test_hot_reload: expected --restart to launch a new pid, still ${_pid3}:\n${_out4}")
endif()
string(FIND "${_out4}" "\"reloaded\":true" _rel_pos2)
if(NOT _rel_pos2 EQUAL -1)
    message(FATAL_ERROR "test_hot_reload: expected --restart not to report reloaded:true:\n${_out4}")
endif()

set(_invalid "${CMAKE_CURRENT_BINARY_DIR}/template-preflight.test")
string(REPEAT "assert count.text == 0\n" 3000 _commands)
file(WRITE "${_invalid}" "test \"late syntax error\"\n${_commands}click --unknown-option\n")
execute_process(
    COMMAND "${LOOPUI_CLI}" test LoopUITemplateApp "${_invalid}" --session "${_session}" --no-build
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
file(REMOVE "${_invalid}")
if(NOT _rc EQUAL 2 OR NOT _out MATCHES "\"code\":\"invalid_test\"" OR NOT _out MATCHES "\"line\":3002[,}]" OR
        NOT _out MATCHES "template-preflight.test")
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: expected the invalid command's file and line:\n${_out}${_err}")
endif()

_expect_cli(_out5 "HotReloadApp initial start" start HotReloadApp)
_extract_pid("${_out5}" "HotReloadApp" _hot_pid1)
_expect_cli(_unused "HotReloadApp summary" assert summary.text == inc-ok:149)
if(LOOPUI_IS_WIN32)
    _expect_cli(_unused "HotReloadApp VERSIONINFO" assert exe_version.text == 9.8.7.6)
    _expect_cli(_unused "HotReloadApp extra .rc" assert exe_extra_rc.text == rc-extra-ok)
endif()

file(TOUCH "${LOOPUI_HOT_APP_SOURCE}")
_expect_cli(_out6 "HotReloadApp hot reload" start HotReloadApp)
_extract_pid("${_out6}" "HotReloadApp reloaded" _hot_pid2)
if(NOT _hot_pid1 STREQUAL _hot_pid2)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: expected HotReloadApp same pid ${_hot_pid1}, got ${_hot_pid2}:\n${_out6}")
endif()
string(FIND "${_out6}" "\"reloaded\":true" _rel_pos3)
if(_rel_pos3 EQUAL -1)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: expected HotReloadApp reloaded:true:\n${_out6}")
endif()

_expect_cli(_unused "HotReloadApp post-reload summary" assert summary.text == inc-ok:149)
if(LOOPUI_IS_WIN32)
    _expect_cli(_unused "HotReloadApp post-reload VERSIONINFO" assert exe_version.text == 9.8.7.6)
endif()

function(_expect_reload_crash label expected_substring)
    execute_process(
        COMMAND "${LOOPUI_CLI}" reload --session "${_session}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err)
    set(_text "${_out}${_err}")
    _stop_session()
    if(NOT _rc EQUAL 2)
        message(FATAL_ERROR "test_hot_reload: expected exit code 2 for ${label}, got ${_rc}:\n${_text}")
    endif()
    string(FIND "${_text}" "${expected_substring}" _pos)
    if(_pos EQUAL -1)
        message(FATAL_ERROR "test_hot_reload: expected '${expected_substring}' in ${label}:\n${_text}")
    endif()
endfunction()

_expect_cli(_out7 "HotReloadApp reload cmd" reload)
_extract_pid("${_out7}" "HotReloadApp reload cmd" _hot_pid3)
if(NOT _hot_pid1 STREQUAL _hot_pid3)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: expected reload cmd same pid ${_hot_pid1}, got ${_hot_pid3}:\n${_out7}")
endif()
string(FIND "${_out7}" "\"moduleReloaded\":true" _mod_rel_pos)
if(_mod_rel_pos EQUAL -1)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: expected reload cmd moduleReloaded:true:\n${_out7}")
endif()
_expect_cli(_logs "HotReloadApp logs" logs --tail 200)
string(FIND "${_logs}" "registered more than once" _dup_icon_pos)
if(NOT _dup_icon_pos EQUAL -1)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: unexpected duplicate icon catalog warning after reload:\n${_logs}")
endif()

_expect_cli(_unused "HotReloadApp click leak_arena" click leak_arena)
_expect_reload_crash("leaked arena on reload" "leaked_hot_arena")

_expect_cli(_unused "HotReloadApp restart for dangling_call" start HotReloadApp)
_expect_cli(_unused "HotReloadApp click dangling_call" click dangling_call)
_expect_reload_crash("dangling EventQueue::Call on reload" "EventQueue::Call")

message(STATUS "test_hot_reload: OK (pid=${_pid1}, reloaded=true, restart_pid=${_pid3}).")
