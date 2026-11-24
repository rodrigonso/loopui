cmake_minimum_required(VERSION 3.25)

project(__APP_NAME__ LANGUAGES CXX)

# LoopUI is a pinned submodule, built from source. It supplies the entry point, the precompiled
# header, loopui_add_app() and the loopui CLI.
add_subdirectory(extern/loopui)

# HARNESS lets the loopui CLI launch the app and drive it: see AGENTS.md. Release builds leave
# the harness out unless built with tools/build -ReleaseHarness.
loopui_add_app(__APP_NAME__
    HARNESS
    SOURCES
        src/app.cpp)

# loopui test builds the app, which is up to date by now, and runs every .test file in tests/.
enable_testing()
loopui_add_harness_test(__APP_NAME__Tests COMMAND test __APP_NAME__ --session ctest PROPERTIES TIMEOUT 300)
