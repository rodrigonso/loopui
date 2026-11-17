cmake_minimum_required(VERSION 3.25)

project(__APP_NAME__ LANGUAGES CXX)

# LoopUI is a pinned submodule, built from source. It supplies the entry point, the precompiled
# header, loopui_add_app() and the loopui CLI.
add_subdirectory(extern/loopui)

# HARNESS lets the loopui CLI launch the app and drive it: see AGENTS.md.
loopui_add_app(__APP_NAME__
    HARNESS
    SOURCES
        src/app.cpp)

# loopui test builds the app, which is up to date by now, and runs every .test file in tests/.
enable_testing()
add_test(NAME __APP_NAME__Tests COMMAND LoopUICli test __APP_NAME__ --session ctest)
set_tests_properties(__APP_NAME__Tests PROPERTIES TIMEOUT 300)
