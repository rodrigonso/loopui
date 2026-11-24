loopui_add_test(LoopUIUiTests SOURCES ui_tests.cpp)
loopui_add_test(LoopUIHeadlessTests SOURCES headless_tests.cpp)
loopui_add_test(LoopUIHttpTests SOURCES http_tests.cpp)
loopui_add_test(LoopUICrashTests SOURCES crash_tests.cpp)
loopui_add_test(LoopUIOptionsTests SOURCES options_tests.cpp)
loopui_add_test(LoopUICoreTests SOURCES core_tests.cpp)
loopui_add_test(LoopUIRuntimeTests SOURCES runtime_tests.cpp)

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
