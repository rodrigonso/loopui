cmake_minimum_required(VERSION 3.25)

project(__APP_NAME__ LANGUAGES CXX)

find_package(LoopUI REQUIRED)

loopui_add_app(__APP_NAME__
    HARNESS
    TESTS
    SOURCES
        src/app.cpp
    WINDOWS_ICON
        src/app.ico
    MACOS_ICON
        src/app.icns)
