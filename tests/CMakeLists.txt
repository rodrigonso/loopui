loopui_add_test(LoopUIUnitTests SOURCES unit_tests.cpp core_tests.cpp runtime_tests.cpp headless_tests.cpp http_tests.cpp)
loopui_add_test(LoopUIUiTests SOURCES ui_tests.cpp options_tests.cpp)
loopui_add_test(LoopUICrashTests SOURCES crash_tests.cpp)

if(TARGET loopui_check)
    add_test(NAME LoopUICheckTests
        COMMAND "${CMAKE_COMMAND}"
            "-DLOOPUI_CHECK_BIN=$<TARGET_FILE:loopui_check>"
            "-DLOOPUI_TEST_TMP_DIR=${CMAKE_CURRENT_BINARY_DIR}/loopui_check_test_tmp"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/test_loopui_check.cmake")
endif()

# loopui test builds the app, which is up to date by now, and runs its tests. Both tests build in
# this tree, so they never run at once.
if(TARGET Gallery)
    loopui_add_harness_test(LoopUIGalleryTests COMMAND test Gallery --session ctest
        PROPERTIES TIMEOUT 300 RESOURCE_LOCK LoopUIBuild)
endif()

# Thousands of cards nested to a chosen depth, with budgets for the layout work they take.
add_subdirectory(stress)
loopui_add_harness_test(LoopUIStressTests COMMAND test Stress --session ctest-stress
    PROPERTIES TIMEOUT 300 RESOURCE_LOCK LoopUIBuild)

# The app template loopui new copies, built and tested as an app named LoopUITemplateApp.
loopui_add_app(LoopUITemplateApp HARNESS SOURCES "${PROJECT_SOURCE_DIR}/templates/app/src/app.cpp")
loopui_add_harness_test(LoopUITemplateTests
    COMMAND test LoopUITemplateApp "${PROJECT_SOURCE_DIR}/templates/app/tests" --session ctest-template
    PROPERTIES TIMEOUT 300 RESOURCE_LOCK LoopUIBuild)

add_subdirectory(hot_reload_app)

if(LOOPUI_HOT_RELOAD AND TARGET LoopUICli)
    add_test(NAME LoopUIHotReloadTests
        CONFIGURATIONS Debug
        COMMAND "${CMAKE_COMMAND}"
            "-DLOOPUI_CLI=$<TARGET_FILE:LoopUICli>"
            "-DLOOPUI_APP_SOURCE=${PROJECT_SOURCE_DIR}/templates/app/src/app.cpp"
            "-DLOOPUI_HOT_APP_SOURCE=${CMAKE_CURRENT_SOURCE_DIR}/hot_reload_app/src/app.cpp"
            "-DLOOPUI_IS_WIN32=$<BOOL:${WIN32}>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/test_hot_reload.cmake")
    set_tests_properties(LoopUIHotReloadTests PROPERTIES TIMEOUT 120 RESOURCE_LOCK LoopUIBuild)
endif()
