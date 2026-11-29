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

_expect_cli(_out1 "initial dev" dev LoopUITemplateApp)
_extract_pid("${_out1}" "initial" _pid1)

file(TOUCH "${LOOPUI_APP_SOURCE}")
_expect_cli(_out2 "hot reload dev" dev LoopUITemplateApp)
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

_expect_cli(_out4 "--restart dev" dev LoopUITemplateApp --restart)
_stop_session()
_extract_pid("${_out4}" "restarted" _pid3)
if(_pid1 STREQUAL _pid3)
    message(FATAL_ERROR "test_hot_reload: expected --restart to launch a new pid, still ${_pid3}:\n${_out4}")
endif()
string(FIND "${_out4}" "\"reloaded\":true" _rel_pos2)
if(NOT _rel_pos2 EQUAL -1)
    message(FATAL_ERROR "test_hot_reload: expected --restart not to report reloaded:true:\n${_out4}")
endif()

_expect_cli(_out5 "HotReloadApp initial dev" dev HotReloadApp)
_extract_pid("${_out5}" "HotReloadApp" _hot_pid1)
_expect_cli(_unused "HotReloadApp summary" assert summary.text == inc-ok:149)
if(LOOPUI_IS_WIN32)
    _expect_cli(_unused "HotReloadApp VERSIONINFO" assert exe_version.text == 9.8.7.6)
    _expect_cli(_unused "HotReloadApp extra .rc" assert exe_extra_rc.text == rc-extra-ok)
endif()

file(TOUCH "${LOOPUI_HOT_APP_SOURCE}")
_expect_cli(_out6 "HotReloadApp hot reload" dev HotReloadApp)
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
_stop_session()

message(STATUS "test_hot_reload: OK (pid=${_pid1}, reloaded=true, restart_pid=${_pid3}).")
