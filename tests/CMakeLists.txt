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
    add_test(NAME LoopUIGalleryTests COMMAND LoopUICli test Gallery --session ctest)
    set_tests_properties(LoopUIGalleryTests PROPERTIES TIMEOUT 300 RESOURCE_LOCK LoopUIBuild)
endif()

# Thousands of cards nested to a chosen depth, with budgets for the layout work they take.
add_subdirectory(stress)
add_test(NAME LoopUIStressTests COMMAND LoopUICli test Stress --session ctest-stress)
set_tests_properties(LoopUIStressTests PROPERTIES TIMEOUT 300 RESOURCE_LOCK LoopUIBuild)

# The app template loopui new copies, built and tested as an app named LoopUITemplateApp.
loopui_add_app(LoopUITemplateApp HARNESS SOURCES "${PROJECT_SOURCE_DIR}/templates/app/src/app.cpp")
add_test(NAME LoopUITemplateTests
    COMMAND LoopUICli test LoopUITemplateApp "${PROJECT_SOURCE_DIR}/templates/app/tests" --session ctest-template)
set_tests_properties(LoopUITemplateTests PROPERTIES TIMEOUT 300 RESOURCE_LOCK LoopUIBuild)
