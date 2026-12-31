loopui_add_test(LoopUIUnitTests SOURCES
    unit_tests.cpp
    headless_tests.cpp
    http_tests.cpp
    unit/arena_tests.cpp
    unit/collections_tests.cpp
    unit/color_tests.cpp
    unit/date_tests.cpp
    unit/desktop_tests.cpp
    unit/drop_tests.cpp
    unit/event_queue_tests.cpp
    unit/filesystem_tests.cpp
    unit/image_tests.cpp
    unit/input_tests.cpp
    unit/json_tests.cpp
    unit/layout_tests.cpp
    unit/markdown_tests.cpp
    unit/rendering_tests.cpp
    unit/settings_tests.cpp
    unit/string_tests.cpp)
add_test(NAME LoopUIUnmatchedFilter COMMAND LoopUIUnitTests --only NoSuchTest)
set_tests_properties(LoopUIUnmatchedFilter PROPERTIES WILL_FAIL TRUE)
loopui_add_test(LoopUIUiTests SOURCES
    ui_tests.cpp
    options_tests.cpp
    "${PROJECT_SOURCE_DIR}/harness/cli/gallery/code_highlighter.cpp"
    "${PROJECT_SOURCE_DIR}/harness/cli/view/activity.cpp"
    "${PROJECT_SOURCE_DIR}/harness/cli/view/log.cpp"
    "${PROJECT_SOURCE_DIR}/harness/cli/view/preview.cpp"
    ui/accordion_tests.cpp
    ui/automation_io_tests.cpp
    ui/automation_tests.cpp
    ui/buttons_tests.cpp
    ui/code_highlighter_tests.cpp
    ui/collections_tests.cpp
    ui/command_palette_tests.cpp
    ui/component_state_tests.cpp
    ui/composition_tests.cpp
    ui/controls_tests.cpp
    ui/diagnostics_tests.cpp
    ui/drag_drop_tests.cpp
    ui/focus_scroll_tests.cpp
    ui/fonts_tests.cpp
    ui/forms_tests.cpp
    ui/host_tests.cpp
    ui/hotkeys_tests.cpp
    ui/icons_tests.cpp
    ui/layout_tests.cpp
    ui/chat_view_tests.cpp
    ui/list_view_tests.cpp
    ui/menus_tests.cpp
    ui/navigation_tests.cpp
    ui/overlays_tests.cpp
    ui/performance_tests.cpp
    ui/pickers_tests.cpp
    ui/rendering_tests.cpp
    ui/markdown_tests.cpp
    ui/rich_text_tests.cpp
    ui/support.cpp
    ui/tab_actions_tests.cpp
    ui/table_view_tests.cpp
    ui/tabs_tests.cpp
    ui/text_cache_tests.cpp
    ui/text_core_tests.cpp
    ui/text_editor_tests.cpp
    ui/text_input_tests.cpp
    ui/text_tests.cpp
    ui/theme_tests.cpp
    ui/timing_tests.cpp
    ui/touch_tests.cpp
    ui/tree_view_tests.cpp)
target_link_libraries(LoopUIUiTests PRIVATE LoopUIGalleryShaders)
loopui_add_shader(LoopUIUiTests ShaderProbe ui/shader_probe.wgsl MODULES ui/shader_probe_helpers.wgsl)
_loopui_add_executable(LoopUIMarkdownBenchmark CONSOLE PCH "${PROJECT_SOURCE_DIR}/loopui/pch.h"
    SOURCES markdown_benchmark.cpp ui/support.cpp)
target_link_libraries(LoopUIMarkdownBenchmark PRIVATE LoopUI::Harness)
loopui_add_test(LoopUICrashTests SOURCES crash_tests.cpp)
if(TARGET LoopUIGallery)
    loopui_add_test(LoopUIGalleryTests SOURCES gallery_tests.cpp ui/support.cpp)
    target_link_libraries(LoopUIGalleryTests PRIVATE LoopUIGallery)
endif()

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

if(APPLE)
    add_subdirectory(glass EXCLUDE_FROM_ALL)
endif()

add_subdirectory(controls)
loopui_add_harness_test(LoopUIControlsTests COMMAND test Controls --session ctest-controls
    PROPERTIES TIMEOUT 300 RESOURCE_LOCK LoopUIBuild)

loopui_add_app(LoopUITemplateApp
    SOURCES
        "${PROJECT_SOURCE_DIR}/templates/app/src/app.cpp"
    WINDOWS_ICON
        "${PROJECT_SOURCE_DIR}/templates/app/src/app.ico"
    MACOS_ICON
        "${PROJECT_SOURCE_DIR}/templates/app/src/app.icns")
loopui_add_harness_test(LoopUITemplateTests
    COMMAND test LoopUITemplateApp "${PROJECT_SOURCE_DIR}/templates/app/tests" --session ctest-template
    PROPERTIES TIMEOUT 300 RESOURCE_LOCK LoopUIBuild)

add_subdirectory(hot_reload)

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
        -P "${CMAKE_CURRENT_SOURCE_DIR}/hot_reload/test_sdk_hot_reload.cmake")
set_tests_properties(LoopUISdkHotReloadTests PROPERTIES TIMEOUT 120)

if(LOOPUI_HOT_RELOAD AND TARGET LoopUICli)
    add_test(NAME LoopUIHotReloadTests
        CONFIGURATIONS Debug
        COMMAND "${CMAKE_COMMAND}"
            "-DLOOPUI_CLI=$<TARGET_FILE:LoopUICli>"
            "-DLOOPUI_APP_SOURCE=${PROJECT_SOURCE_DIR}/templates/app/src/app.cpp"
            "-DLOOPUI_HOT_APP_SOURCE=${CMAKE_CURRENT_SOURCE_DIR}/hot_reload/src/app.cpp"
            "-DLOOPUI_IS_WIN32=$<BOOL:${WIN32}>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/hot_reload/test_hot_reload.cmake")
    set_tests_properties(LoopUIHotReloadTests PROPERTIES TIMEOUT 120 RESOURCE_LOCK LoopUIBuild)
endif()

set(_gpu_tests LoopUIUiTests LoopUICrashTests LoopUIControlsTests LoopUITemplateTests)
if(APPLE)
    loopui_add_test(LoopUIAppBarTests SOURCES macos_app_bar_tests.mm)
    set_tests_properties(LoopUIAppBarTests PROPERTIES TIMEOUT 30 LABELS "window")
    list(APPEND _gpu_tests LoopUIAppBarTests)
endif()
if(TARGET LoopUICli)
    add_test(NAME LoopUIProtocolTests
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:LoopUICli>"
            "-DAPP=$<TARGET_FILE:LoopUITemplateApp>"
            "-DPROJECT=${CMAKE_CURRENT_BINARY_DIR}/protocol-test-$<CONFIG>"
            "-DARCH=${LOOPUI_ARCH}"
            "-DNINJA=${CMAKE_MAKE_PROGRAM}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/test_cli_protocol.cmake")
    set_tests_properties(LoopUIProtocolTests PROPERTIES TIMEOUT 60 RESOURCE_LOCK LoopUIBuild)
    add_test(NAME LoopUISkillTests
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:LoopUICli>"
            "-DSKILL=${PROJECT_SOURCE_DIR}/skills/loopui/SKILL.md"
            "-DSCRIPT=${CMAKE_CURRENT_BINARY_DIR}/skill-$<CONFIG>.txt"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/test_skill.cmake")
    set_tests_properties(LoopUITemplateTests PROPERTIES FIXTURES_SETUP LoopUITemplateApp)
    set_tests_properties(LoopUISkillTests PROPERTIES TIMEOUT 60 RESOURCE_LOCK LoopUIBuild FIXTURES_REQUIRED LoopUITemplateApp)
    loopui_add_test(LoopUIAttachTests SOURCES attach_tests.cpp)
    add_dependencies(LoopUIAttachTests LoopUICli)
    set_tests_properties(LoopUIAttachTests PROPERTIES ENVIRONMENT "LOOPUI_TEST_CLI=$<TARGET_FILE:LoopUICli>" TIMEOUT 90 LABELS "window")
    add_test(NAME LoopUIBackdropTests COMMAND LoopUIAttachTests --backdrops)
    set_tests_properties(LoopUIBackdropTests PROPERTIES TIMEOUT 30 LABELS "window")
    list(APPEND _gpu_tests LoopUIAttachTests LoopUIBackdropTests LoopUIProtocolTests LoopUISkillTests)
endif()
if(TARGET LoopUIGalleryTests)
    list(APPEND _gpu_tests LoopUIGalleryTests)
endif()
if(LOOPUI_HOT_RELOAD AND TARGET LoopUICli)
    list(APPEND _gpu_tests LoopUIHotReloadTests)
endif()
set_property(TEST ${_gpu_tests} APPEND PROPERTY RESOURCE_LOCK LoopUIGpu)
