# Package config for `find_package(LoopUI REQUIRED)`.
# `loopui build` passes CMAKE_PREFIX_PATH=<sdk>/cmake; raw CMake builds can pass
# -DLoopUI_DIR=<sdk>/cmake or -DCMAKE_PREFIX_PATH=<sdk>/cmake.
if(NOT TARGET LoopUI::LoopUI)
    get_filename_component(_loopui_sdk_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
    add_subdirectory("${_loopui_sdk_root}" "${CMAKE_BINARY_DIR}/loopui")
endif()
