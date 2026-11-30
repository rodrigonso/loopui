add_library(HotReloadHelper STATIC helper/helper.cpp)
target_include_directories(HotReloadHelper PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/helper")
target_compile_features(HotReloadHelper PRIVATE cxx_std_20)
if(WIN32)
    target_compile_definitions(HotReloadHelper PRIVATE UNICODE _UNICODE)
endif()
loopui_configure_compilation(HotReloadHelper)

loopui_add_app(HotReloadApp
    HARNESS
    SOURCES
        src/app.cpp
        $<$<PLATFORM_ID:Windows>:src/version.rc>)

target_include_directories(HotReloadApp PRIVATE include)
target_compile_definitions(HotReloadApp PRIVATE
    HOT_RELOAD_TEST_DEFINE=42
    HOT_RELOAD_VERSION_STR="9.8.7.6")
target_sources(HotReloadApp PRIVATE
    src/extra.cpp
    $<$<PLATFORM_ID:Windows>:src/win32_version.cpp>
    $<$<PLATFORM_ID:Windows>:src/extra.rc>)
target_link_libraries(HotReloadApp PRIVATE HotReloadHelper)
if(WIN32)
    set_source_files_properties(src/win32_version.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_link_libraries(HotReloadApp PRIVATE version.lib user32.lib)
    target_link_options(HotReloadApp PRIVATE /PDBALTPATH:%_PDB%)
endif()
