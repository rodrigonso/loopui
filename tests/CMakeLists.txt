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

if(TARGET loopui_arch)
    add_test(NAME LoopUIArchTests
        COMMAND "${CMAKE_COMMAND}"
            "-DLOOPUI_ARCH_BIN=$<TARGET_FILE:loopui_arch>"
            "-DLOOPUI_REPO_ROOT=${PROJECT_SOURCE_DIR}"
            "-DLOOPUI_TEST_TMP_DIR=${CMAKE_CURRENT_BINARY_DIR}/loopui_arch_test_tmp"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/test_loopui_arch.cmake")
    if(WIN32)
        add_test(NAME LoopUIArchRepoCheck
            COMMAND "${CMAKE_COMMAND}"
                "-DLOOPUI_ARCH_BIN=$<TARGET_FILE:loopui_arch>"
                "-DLOOPUI_REPO_ROOT=${PROJECT_SOURCE_DIR}"
                "-DLOOPUI_BUILD_DIR=${PROJECT_BINARY_DIR}"
                "-DLOOPUI_BUILD_CONFIG=$<CONFIG>"
                "-DLOOPUI_TEST_TMP_DIR=${CMAKE_CURRENT_BINARY_DIR}/loopui_arch_repo_tmp"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/test_loopui_arch_repo.cmake")
        set_tests_properties(LoopUIArchRepoCheck PROPERTIES TIMEOUT 180)
    endif()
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
loopui_add_app(LoopUITemplateApp
    HARNESS
    SOURCES
        "${PROJECT_SOURCE_DIR}/templates/app/src/app.cpp"
    WINDOWS_ICON
        "${PROJECT_SOURCE_DIR}/templates/app/src/app.ico"
    MACOS_ICON
        "${PROJECT_SOURCE_DIR}/templates/app/src/app.icns")
loopui_add_harness_test(LoopUITemplateTests
    COMMAND test LoopUITemplateApp "${PROJECT_SOURCE_DIR}/templates/app/tests" --session ctest-template
    PROPERTIES TIMEOUT 300 RESOURCE_LOCK LoopUIBuild)

add_subdirectory(hot_reload_app)

set(_sdk_hot_reload_args
    "-DLOOPUI_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DLOOPUI_TEST_TMP_DIR=${CMAKE_CURRENT_BINARY_DIR}/sdk_hot_reload_test_tmp"
    "-DLOOPUI_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}")
if(WIN32)
    list(APPEND _sdk_hot_reload_args
        "-DLOOPUI_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        "-DLOOPUI_ARCH=${LOOPUI_ARCH}"
        "-DLOOPUI_LLVM_ROOT=${LOOPUI_LLVM_ROOT}"
        "-DLOOPUI_FXC=${LOOPUI_FXC}")
elseif(APPLE)
    list(APPEND _sdk_hot_reload_args
        "-DLOOPUI_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
        "-DLOOPUI_OBJCXX_COMPILER=${CMAKE_OBJCXX_COMPILER}"
        "-DLOOPUI_OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}"
        "-DLOOPUI_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
endif()
add_test(NAME LoopUISdkHotReloadTests
    COMMAND "${CMAKE_COMMAND}" ${_sdk_hot_reload_args}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/test_sdk_hot_reload.cmake")
set_tests_properties(LoopUISdkHotReloadTests PROPERTIES TIMEOUT 120)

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

# Offscreen GPU/WARP tests contend heavily on 3-4 vCPU CI runners when run concurrently.
set(_gpu_tests LoopUIUiTests LoopUICrashTests LoopUIStressTests LoopUITemplateTests)
if(TARGET Gallery)
    list(APPEND _gpu_tests LoopUIGalleryTests)
endif()
if(LOOPUI_HOT_RELOAD AND TARGET LoopUICli)
    list(APPEND _gpu_tests LoopUIHotReloadTests)
endif()
set_property(TEST ${_gpu_tests} APPEND PROPERTY RESOURCE_LOCK LoopUIGpu)
