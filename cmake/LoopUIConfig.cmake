set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT TARGET LoopUI::LoopUI)
    get_filename_component(_loopui_sdk_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
    add_subdirectory("${_loopui_sdk_root}" "${CMAKE_BINARY_DIR}/loopui")
endif()
