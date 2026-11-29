cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED LOOPUI_CLI OR NOT EXISTS "${LOOPUI_CLI}")
    message(FATAL_ERROR "test_hot_reload: LOOPUI_CLI is required")
endif()
if(NOT DEFINED LOOPUI_APP_SOURCE OR NOT EXISTS "${LOOPUI_APP_SOURCE}")
    message(FATAL_ERROR "test_hot_reload: LOOPUI_APP_SOURCE is required")
endif()

set(_session "ctest-hot-reload")

function(_run_cli out_rc out_text)
    execute_process(
        COMMAND "${LOOPUI_CLI}" ${ARGN} --session "${_session}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _stdout
        ERROR_VARIABLE _stderr)
    set(${out_rc} "${_rc}" PARENT_SCOPE)
    set(${out_text} "${_stdout}${_stderr}" PARENT_SCOPE)
endfunction()

function(_stop_session)
    execute_process(
        COMMAND "${LOOPUI_CLI}" stop --session "${_session}"
        OUTPUT_QUIET ERROR_QUIET)
endfunction()

_stop_session()

_run_cli(_rc1 _out1 dev LoopUITemplateApp)
if(NOT _rc1 EQUAL 0)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: initial dev failed:\n${_out1}")
endif()
if(NOT _out1 MATCHES "\"pid\":([0-9]+)")
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: could not read initial pid:\n${_out1}")
endif()
set(_pid1 "${CMAKE_MATCH_1}")

file(TOUCH "${LOOPUI_APP_SOURCE}")

_run_cli(_rc2 _out2 dev LoopUITemplateApp)
if(NOT _rc2 EQUAL 0)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: hot reload dev failed:\n${_out2}")
endif()
if(NOT _out2 MATCHES "\"pid\":([0-9]+)")
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: could not read reloaded pid:\n${_out2}")
endif()
set(_pid2 "${CMAKE_MATCH_1}")
if(NOT _pid1 STREQUAL _pid2)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: expected same pid ${_pid1}, got ${_pid2}:\n${_out2}")
endif()
string(FIND "${_out2}" "\"reloaded\":true" _rel_pos)
if(_rel_pos EQUAL -1)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: expected reloaded:true:\n${_out2}")
endif()

_run_cli(_rc3 _out3 assert count.text == 0)
if(NOT _rc3 EQUAL 0)
    _stop_session()
    message(FATAL_ERROR "test_hot_reload: post-reload assert failed:\n${_out3}")
endif()

_run_cli(_rc4 _out4 dev LoopUITemplateApp --restart)
_stop_session()
if(NOT _rc4 EQUAL 0)
    message(FATAL_ERROR "test_hot_reload: --restart dev failed:\n${_out4}")
endif()
if(NOT _out4 MATCHES "\"pid\":([0-9]+)")
    message(FATAL_ERROR "test_hot_reload: could not read restarted pid:\n${_out4}")
endif()
set(_pid3 "${CMAKE_MATCH_1}")
if(_pid1 STREQUAL _pid3)
    message(FATAL_ERROR "test_hot_reload: expected --restart to launch a new pid, still ${_pid3}:\n${_out4}")
endif()
string(FIND "${_out4}" "\"reloaded\":true" _rel_pos2)
if(NOT _rel_pos2 EQUAL -1)
    message(FATAL_ERROR "test_hot_reload: expected --restart not to report reloaded:true:\n${_out4}")
endif()

message(STATUS "test_hot_reload: OK (pid=${_pid1}, reloaded=true, restart_pid=${_pid3}).")
