function(_loopui_app_error target detail)
    message(FATAL_ERROR "loopui_add_app(${target}) ${detail}")
endfunction()

function(_loopui_app_rc_path path output)
    file(REAL_PATH "${path}" _path)
    string(REPLACE "\\" "/" _path "${_path}")
    string(REPLACE "\"" "\\\"" _path "${_path}")
    set(${output} "${_path}" PARENT_SCOPE)
endfunction()

function(_loopui_validate_resource_name target name)
    string(LENGTH "${name}" _length)
    if(name STREQUAL "")
        set(_reason "must not be empty")
    elseif(_length GREATER 1024)
        set(_reason "exceeds the portable 1024-character limit")
    elseif(name MATCHES "\\\\")
        set(_reason "must use forward slashes")
    elseif(name MATCHES ":")
        set(_reason "must not contain a drive prefix or colon")
    elseif(name MATCHES "^/")
        set(_reason "must be relative")
    elseif(name MATCHES "//" OR name MATCHES "/$")
        set(_reason "contains an empty path segment")
    elseif(name MATCHES "(^|/)(\\.|\\.\\.)(/|$)")
        set(_reason "must not contain '.' or '..' path segments")
    elseif(NOT name MATCHES "^[A-Za-z0-9._/-]+$")
        set(_reason "may contain only portable ASCII letters, digits, '.', '_', '-', and '/'")
    endif()

    if(_reason)
        _loopui_app_error("${target}" "resource '${name}' ${_reason}.")
    endif()
endfunction()

function(_loopui_validate_windows_manifest target path)
    file(READ "${path}" _contents)
    if(NOT _contents MATCHES "<assembly[ \t\r\n>]" OR NOT _contents MATCHES "manifestVersion")
        _loopui_app_error("${target}"
            "WINDOWS_MANIFEST is not a side-by-side assembly manifest: ${path}")
    endif()

    # LoopUI lays out in device-independent pixels and reports the Windows 10
    # feature level, so a replacement manifest that omits either setting renders
    # blurry or takes compatibility shims. Both failures look like framework bugs.
    if(NOT _contents MATCHES "dpiAware")
        list(APPEND _missing "dpiAwareness windowsSetting")
    endif()
    if(NOT _contents MATCHES "supportedOS")
        list(APPEND _missing "compatibility supportedOS entry")
    endif()
    if(NOT _contents MATCHES "Microsoft[.]Windows[.]Common-Controls")
        list(APPEND _missing "Common Controls v6 dependency for native dialogs")
    endif()
    if(_missing)
        list(JOIN _missing " and no " _missing)
        _loopui_app_error("${target}"
            "WINDOWS_MANIFEST replaces LoopUI's manifest but declares no ${_missing}. "
            "Copy ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/windows/LoopUIApp.manifest and add to it: ${path}")
    endif()
endfunction()

function(_loopui_validate_macos_bundle_identifier target identifier)
    string(LENGTH "${identifier}" _length)
    if(identifier STREQUAL "")
        set(_reason "must not be empty")
    elseif(_length GREATER 255)
        set(_reason "exceeds 255 characters")
    elseif(NOT identifier MATCHES "^[A-Za-z0-9.-]+$")
        set(_reason "may contain only ASCII letters, digits, '-', and '.'")
    elseif(identifier MATCHES "^\\." OR identifier MATCHES "\\.$"
           OR identifier MATCHES "\\.\\.")
        set(_reason "must contain non-empty dot-separated components")
    endif()

    if(NOT _reason)
        string(REPLACE "." ";" _components "${identifier}")
        list(LENGTH _components _component_count)
        if(_component_count LESS 2)
            set(_reason "must contain at least two dot-separated components")
        else()
            foreach(_component IN LISTS _components)
                if(NOT _component MATCHES "^[A-Za-z0-9]([A-Za-z0-9-]*[A-Za-z0-9])?$")
                    set(_reason
                        "components must begin and end with an ASCII letter or digit")
                    break()
                endif()
            endforeach()
        endif()
    endif()

    if(_reason)
        _loopui_app_error("${target}"
            "MACOS_BUNDLE_IDENTIFIER '${identifier}' ${_reason}.")
    endif()
endfunction()

function(_loopui_default_macos_bundle_identifier target output)
    string(REGEX REPLACE "[^A-Za-z0-9-]" "-" _component "${target}")
    string(REGEX REPLACE "^-+" "" _component "${_component}")
    string(REGEX REPLACE "-+$" "" _component "${_component}")
    string(LENGTH "${_component}" _component_length)
    if(_component_length GREATER 200)
        string(SUBSTRING "${_component}" 0 200 _component)
        string(REGEX REPLACE "-+$" "" _component "${_component}")
    endif()
    if(_component STREQUAL "")
        set(_component "app")
    endif()
    set(${output} "dev.loopui.${_component}" PARENT_SCOPE)
endfunction()

function(_loopui_windows_app_sources target windows_icon windows_manifest
        resource_root resource_names output)
    set(_resource_names "${${resource_names}}")
    set(_first_resource_id 1000)
    list(LENGTH _resource_names _resource_count)
    math(EXPR _last_resource_id "${_first_resource_id} + ${_resource_count} - 1")
    if(_last_resource_id GREATER 65535)
        _loopui_app_error("${target}"
            "has ${_resource_count} resources, exceeding Windows resource IDs ${_first_resource_id}-65535.")
    endif()

    if(_resource_count GREATER 0)
        if(NOT resource_root)
            _loopui_app_error("${target}" "requires RESOURCE_ROOT when RESOURCES are provided.")
        endif()
        get_filename_component(_resource_root "${resource_root}" ABSOLUTE
            BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(NOT IS_DIRECTORY "${_resource_root}")
            _loopui_app_error("${target}"
                "RESOURCE_ROOT must be an existing directory: ${_resource_root}")
        endif()
        file(REAL_PATH "${_resource_root}" _resource_root)

        set(_validated_names)
        set(_casefolded_names)
        foreach(_name IN LISTS _resource_names)
            _loopui_validate_resource_name("${target}" "${_name}")

            string(TOLOWER "${_name}" _casefolded)
            list(FIND _casefolded_names "${_casefolded}" _duplicate_index)
            if(NOT _duplicate_index EQUAL -1)
                list(GET _validated_names ${_duplicate_index} _duplicate)
                _loopui_app_error("${target}"
                    "resources '${_duplicate}' and '${_name}' collide case-insensitively.")
            endif()

            set(_source "${_resource_root}/${_name}")
            if(NOT EXISTS "${_source}" OR IS_DIRECTORY "${_source}")
                _loopui_app_error("${target}"
                    "resource '${_name}' must name an existing file beneath RESOURCE_ROOT: ${_source}")
            endif()
            file(REAL_PATH "${_source}" _source)

            string(TOLOWER "${_resource_root}" _root_for_compare)
            string(TOLOWER "${_source}" _source_for_compare)
            cmake_path(IS_PREFIX _root_for_compare "${_source_for_compare}" NORMALIZE _is_beneath_root)
            if(NOT _is_beneath_root)
                _loopui_app_error("${target}"
                    "resource '${_name}' resolves outside RESOURCE_ROOT: ${_source}")
            endif()

            list(APPEND _validated_names "${_name}")
            list(APPEND _casefolded_names "${_casefolded}")
        endforeach()
        list(SORT _resource_names COMPARE STRING CASE SENSITIVE ORDER ASCENDING)
    endif()

    if(windows_icon)
        get_filename_component(_windows_icon "${windows_icon}" ABSOLUTE
            BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(NOT EXISTS "${_windows_icon}" OR IS_DIRECTORY "${_windows_icon}")
            _loopui_app_error("${target}"
                "WINDOWS_ICON must be an existing file: ${_windows_icon}")
        endif()
        get_filename_component(_icon_extension "${_windows_icon}" EXT)
        string(TOLOWER "${_icon_extension}" _icon_extension)
        if(NOT _icon_extension STREQUAL ".ico")
            _loopui_app_error("${target}"
                "WINDOWS_ICON must use the .ico extension: ${_windows_icon}")
        endif()
        file(REAL_PATH "${_windows_icon}" _windows_icon)
    endif()

    if(windows_manifest)
        get_filename_component(_manifest "${windows_manifest}" ABSOLUTE
            BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(NOT EXISTS "${_manifest}" OR IS_DIRECTORY "${_manifest}")
            _loopui_app_error("${target}"
                "WINDOWS_MANIFEST must be an existing file: ${_manifest}")
        endif()
        _loopui_validate_windows_manifest("${target}" "${_manifest}")
    else()
        set(_manifest "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/windows/LoopUIApp.manifest")
        if(NOT EXISTS "${_manifest}" OR IS_DIRECTORY "${_manifest}")
            message(FATAL_ERROR "LoopUI's Windows application manifest is missing: ${_manifest}")
        endif()
    endif()
    _loopui_app_rc_path("${_manifest}" _manifest)

    set(_resource_script "${CMAKE_CURRENT_BINARY_DIR}/${target}.loopui.rc")
    set(_resource_resolver "${CMAKE_CURRENT_BINARY_DIR}/${target}.loopui_resources.cpp")
    set(_resource_inputs "${_manifest}")
    string(CONCAT _rc
        "// Generated by loopui_add_app; do not edit.\n"
        "1 24 \"${_manifest}\"\n")
    string(CONCAT _resolver
        "// Generated by loopui_add_app; do not edit.\n"
        "#include \"loopui/platform/resources/win32/win32_resources_internal.h\"\n\n"
        "namespace Resources::Internal\n{\n"
        "    u16 ResolveWindowsResourceId(const SChar* relativePath)\n    {\n"
        "        if (!relativePath) return 0;\n")

    if(_windows_icon)
        _loopui_app_rc_path("${_windows_icon}" _icon_path)
        string(APPEND _rc "LOOPUI_APP_ICON ICON \"${_icon_path}\"\n")
        list(APPEND _resource_inputs "${_windows_icon}")
    endif()

    set(_resource_id ${_first_resource_id})
    foreach(_name IN LISTS _resource_names)
        set(_source "${_resource_root}/${_name}")
        _loopui_app_rc_path("${_source}" _source)
        string(APPEND _rc "${_resource_id} RCDATA \"${_source}\"\n")
        string(APPEND _resolver
            "        if (SStr_Compare(relativePath, u\"${_name}\") == 0) return ${_resource_id};\n")
        list(APPEND _resource_inputs "${_source}")
        math(EXPR _resource_id "${_resource_id} + 1")
    endforeach()
    string(APPEND _resolver "        return 0;\n    }\n    namespace { const bool s_registered = (RegisterWindowsResourceResolver(&ResolveWindowsResourceId), true); }\n}\n")

    file(GENERATE OUTPUT "${_resource_script}" CONTENT "${_rc}")
    file(GENERATE OUTPUT "${_resource_resolver}" CONTENT "${_resolver}")
    set_source_files_properties("${_resource_script}" PROPERTIES
        GENERATED TRUE OBJECT_DEPENDS "${_resource_inputs}")
    set_source_files_properties("${_resource_resolver}" PROPERTIES GENERATED TRUE)
    set(${output} "${_resource_script};${_resource_resolver}" PARENT_SCOPE)
endfunction()

function(_loopui_macos_app_sources target macos_icon resource_root resource_names output icon_name)
    set(_resource_names "${${resource_names}}")
    set(_platform_sources)
    if(_resource_names)
        if(NOT resource_root)
            _loopui_app_error("${target}" "requires RESOURCE_ROOT when RESOURCES are provided.")
        endif()
        get_filename_component(_resource_root "${resource_root}" ABSOLUTE
            BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(NOT IS_DIRECTORY "${_resource_root}")
            _loopui_app_error("${target}"
                "RESOURCE_ROOT must be an existing directory: ${_resource_root}")
        endif()
        file(REAL_PATH "${_resource_root}" _resource_root)

        set(_validated_names)
        set(_casefolded_names)
        foreach(_name IN LISTS _resource_names)
            _loopui_validate_resource_name("${target}" "${_name}")
            string(TOLOWER "${_name}" _casefolded)
            list(FIND _casefolded_names "${_casefolded}" _duplicate_index)
            if(NOT _duplicate_index EQUAL -1)
                list(GET _validated_names ${_duplicate_index} _duplicate)
                _loopui_app_error("${target}"
                    "resources '${_duplicate}' and '${_name}' collide case-insensitively.")
            endif()

            set(_source "${_resource_root}/${_name}")
            if(NOT EXISTS "${_source}" OR IS_DIRECTORY "${_source}")
                _loopui_app_error("${target}"
                    "resource '${_name}' must name an existing file beneath RESOURCE_ROOT: ${_source}")
            endif()
            file(REAL_PATH "${_source}" _source)
            cmake_path(IS_PREFIX _resource_root "${_source}" NORMALIZE _is_beneath_root)
            if(NOT _is_beneath_root)
                _loopui_app_error("${target}"
                    "resource '${_name}' resolves outside RESOURCE_ROOT: ${_source}")
            endif()

            cmake_path(GET _name PARENT_PATH _resource_directory)
            if(_resource_directory)
                set(_package_location "Resources/${_resource_directory}")
            else()
                set(_package_location "Resources")
            endif()
            set_source_files_properties("${_source}" PROPERTIES
                MACOSX_PACKAGE_LOCATION "${_package_location}")
            list(APPEND _platform_sources "${_source}")
            list(APPEND _validated_names "${_name}")
            list(APPEND _casefolded_names "${_casefolded}")
        endforeach()
    endif()

    if(macos_icon)
        get_filename_component(_macos_icon "${macos_icon}" ABSOLUTE
            BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(NOT EXISTS "${_macos_icon}" OR IS_DIRECTORY "${_macos_icon}")
            _loopui_app_error("${target}" "MACOS_ICON must be an existing file: ${_macos_icon}")
        endif()
        get_filename_component(_icon_extension "${_macos_icon}" EXT)
        string(TOLOWER "${_icon_extension}" _icon_extension)
        if(NOT _icon_extension STREQUAL ".icns")
            _loopui_app_error("${target}"
                "MACOS_ICON must use the .icns extension: ${_macos_icon}")
        endif()
        file(REAL_PATH "${_macos_icon}" _macos_icon)
        set_source_files_properties("${_macos_icon}" PROPERTIES
            MACOSX_PACKAGE_LOCATION "Resources")
        list(APPEND _platform_sources "${_macos_icon}")
        get_filename_component(_icon_name "${_macos_icon}" NAME)
    endif()

    set(${output} "${_platform_sources}" PARENT_SCOPE)
    set(${icon_name} "${_icon_name}" PARENT_SCOPE)
endfunction()

# ENTRY names the object library that supplies the entry point, if one does;
# CONSOLE gives a Windows console program, for tests.
function(_loopui_add_executable target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "CONSOLE"
        "ENTRY;PCH;WINDOWS_ICON;WINDOWS_MANIFEST;MACOS_ICON;MACOS_BUNDLE_IDENTIFIER;RESOURCE_ROOT"
        "SOURCES;RESOURCES")
    get_filename_component(_loopui_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    set(_entry "")
    if(ARG_ENTRY)
        set(_entry "$<TARGET_OBJECTS:${ARG_ENTRY}>")
    endif()
    if(WIN32)
        _loopui_windows_app_sources("${target}" "${ARG_WINDOWS_ICON}" "${ARG_WINDOWS_MANIFEST}"
            "${ARG_RESOURCE_ROOT}" ARG_RESOURCES _platform_sources)
        if(ARG_CONSOLE)
            add_executable(${target} ${ARG_SOURCES} ${_platform_sources} ${_entry})
        else()
            add_executable(${target} WIN32 ${ARG_SOURCES} ${_platform_sources} ${_entry})
        endif()
    elseif(APPLE)
        _loopui_macos_app_sources("${target}" "${ARG_MACOS_ICON}"
            "${ARG_RESOURCE_ROOT}" ARG_RESOURCES _platform_sources _macos_icon_name)
        if(ARG_MACOS_BUNDLE_IDENTIFIER)
            set(LOOPUI_BUNDLE_IDENTIFIER "${ARG_MACOS_BUNDLE_IDENTIFIER}")
        else()
            _loopui_default_macos_bundle_identifier(
                "${target}" LOOPUI_BUNDLE_IDENTIFIER)
        endif()
        _loopui_validate_macos_bundle_identifier(
            "${target}" "${LOOPUI_BUNDLE_IDENTIFIER}")
        set(LOOPUI_BUNDLE_EXECUTABLE "${target}")
        set(LOOPUI_BUNDLE_NAME "${target}")
        set(LOOPUI_BUNDLE_ICON_FILE "${_macos_icon_name}")
        set(_info_plist "${CMAKE_CURRENT_BINARY_DIR}/${target}.Info.plist")
        configure_file(
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/macos/Info.plist.in"
            "${_info_plist}"
            @ONLY)
        add_executable(${target} MACOSX_BUNDLE
            ${ARG_SOURCES}
            ${_platform_sources}
            ${_entry})
        set_target_properties(${target} PROPERTIES
            MACOSX_BUNDLE_INFO_PLIST "${_info_plist}"
            MACOSX_BUNDLE_BUNDLE_NAME "${target}"
            MACOSX_BUNDLE_GUI_IDENTIFIER "${LOOPUI_BUNDLE_IDENTIFIER}"
            MACOSX_BUNDLE_ICON_FILE "${_macos_icon_name}"
            OBJCXX_STANDARD 20
            OBJCXX_STANDARD_REQUIRED YES
            OBJCXX_EXTENSIONS NO)
        set(_loopui_lto_object
            "${CMAKE_CURRENT_BINARY_DIR}/${target}.$<CONFIG>.lto.o")
        target_link_options(${target} PRIVATE
            "$<$<CONFIG:Release>:-Wl,-object_path_lto,${_loopui_lto_object}>")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E rm -rf
                "$<TARGET_BUNDLE_DIR:${target}>.dSYM"
            COMMAND "${LOOPUI_XCRUN}" dsymutil
                "$<TARGET_FILE:${target}>"
                -o "$<TARGET_BUNDLE_DIR:${target}>.dSYM"
            VERBATIM)
    else()
        _loopui_app_error("${target}" "does not support this platform.")
    endif()
    target_link_libraries(${target} PRIVATE LoopUI::LoopUI)
    loopui_configure_compilation(${target})
    if(ARG_PCH)
        set(_pch "${ARG_PCH}")
    else()
        set(_pch "${_loopui_root}/loopui/loopui.h")
    endif()
    target_precompile_headers(${target} PRIVATE "${_pch}")
    if(WIN32)
        target_link_options(${target} PRIVATE
            /MANIFEST:NO
            /DEBUG:FULL
            "$<$<CONFIG:Debug>:/DEBUG:GHASH>"
            "$<$<CONFIG:Release>:/OPT:REF;/OPT:ICF>")
    endif()
    if(LOOPUI_HOT_RELOAD)
        if(APPLE)
            set_target_properties(${target} PROPERTIES BUILD_RPATH "@loader_path")
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:LoopUI::LoopUI>" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    endif()
endfunction()

function(_loopui_get_prop target prop out_var)
    get_target_property(_val ${target} ${prop})
    if("${_val}" STREQUAL "_val-NOTFOUND")
        set(_val "")
    endif()
    set(${out_var} "${_val}" PARENT_SCOPE)
endfunction()

function(_loopui_hot_diff_prop target prop out_added out_base)
    _loopui_get_prop(${target} ${prop} _cur)
    _loopui_get_prop(${target} "_LOOPUI_HOT_BASE_${prop}" _base)
    set(_remaining "${_base}")
    set(_added)
    foreach(_item IN LISTS _cur)
        list(FIND _remaining "${_item}" _idx)
        if(_idx EQUAL -1)
            list(APPEND _added "${_item}")
        else()
            list(REMOVE_AT _remaining ${_idx})
        endif()
    endforeach()
    set(${out_added} "${_added}" PARENT_SCOPE)
    set(${out_base} "${_base}" PARENT_SCOPE)
endfunction()

function(_loopui_is_host_source source directory out_var)
    string(TOLOWER "${source}" _lower)
    if(_lower MATCHES "\\.rc>*$")
        set(${out_var} TRUE PARENT_SCOPE)
        return()
    endif()
    if(APPLE AND directory AND NOT source MATCHES "\\$<")
        get_source_file_property(_pkg_loc "${source}" DIRECTORY "${directory}" MACOSX_PACKAGE_LOCATION)
        if(_pkg_loc)
            set(${out_var} TRUE PARENT_SCOPE)
            return()
        endif()
    endif()
    set(${out_var} FALSE PARENT_SCOPE)
endfunction()

set_property(GLOBAL PROPERTY _LOOPUI_HOT_COPY_PROPS
    INCLUDE_DIRECTORIES
    COMPILE_DEFINITIONS
    COMPILE_OPTIONS
    COMPILE_FEATURES
    PRECOMPILE_HEADERS)

set_property(GLOBAL PROPERTY _LOOPUI_HOT_SCALAR_PROPS
    CXX_STANDARD CXX_STANDARD_REQUIRED CXX_EXTENSIONS
    C_STANDARD C_STANDARD_REQUIRED C_EXTENSIONS
    OBJCXX_STANDARD OBJCXX_STANDARD_REQUIRED OBJCXX_EXTENSIONS)

function(_loopui_finalize_hot_module target module)
    get_property(_copy_props GLOBAL PROPERTY _LOOPUI_HOT_COPY_PROPS)
    get_property(_scalar_props GLOBAL PROPERTY _LOOPUI_HOT_SCALAR_PROPS)

    foreach(_prop IN LISTS _copy_props)
        _loopui_hot_diff_prop(${target} ${_prop} _added _base)
        if(_added)
            set_property(TARGET ${module} APPEND PROPERTY ${_prop} ${_added})
        endif()
    endforeach()

    _loopui_hot_diff_prop(${target} MANUALLY_ADDED_DEPENDENCIES _added _base)
    list(REMOVE_ITEM _added "${module}")
    if(_added)
        add_dependencies(${module} ${_added})
    endif()

    foreach(_prop IN LISTS _scalar_props)
        _loopui_get_prop(${target} ${_prop} _cur)
        _loopui_get_prop(${target} "_LOOPUI_HOT_BASE_${_prop}" _base)
        if(NOT "${_cur}" STREQUAL "${_base}" AND NOT "${_cur}" STREQUAL "")
            set_target_properties(${module} PROPERTIES ${_prop} "${_cur}")
        endif()
    endforeach()

    _loopui_hot_diff_prop(${target} LINK_LIBRARIES _added _base)
    if(_added)
        target_link_libraries(${module} PRIVATE ${_added})
        set_target_properties(${target} PROPERTIES LINK_LIBRARIES "${_base}")
    endif()

    _loopui_hot_diff_prop(${target} LINK_DIRECTORIES _added _base)
    if(_added)
        set_property(TARGET ${module} APPEND PROPERTY LINK_DIRECTORIES ${_added})
        set_target_properties(${target} PROPERTIES LINK_DIRECTORIES "${_base}")
    endif()

    _loopui_hot_diff_prop(${target} LINK_OPTIONS _added _base)
    if(_added)
        set(_keep ${_base})
        set(_move)
        set(_flag_prefix "(^|>:)(LINKER:)?(/|-)")
        foreach(_opt IN LISTS _added)
            string(TOUPPER "${_opt}" _opt_upper)
            if(_opt_upper MATCHES "${_flag_prefix}(STACK|HEAP|SUBSYSTEM|MANIFEST(UAC|INPUT|DEPENDENCY)?|ENTRY|LARGEADDRESSAWARE|TSAWARE|ALLOWISOLATION)(:|>|$)")
                list(APPEND _keep "${_opt}")
            elseif(_opt_upper MATCHES "${_flag_prefix}(PDBALTPATH|BREPRO|DEBUG|GUARD|NATVIS|DYNAMICBASE|NXCOMPAT|HIGHENTROPYVA|CETCOMPAT)(:|>|$)")
                list(APPEND _keep "${_opt}")
                list(APPEND _move "${_opt}")
            else()
                list(APPEND _move "${_opt}")
            endif()
        endforeach()
        if(_move)
            set_property(TARGET ${module} APPEND PROPERTY LINK_OPTIONS ${_move})
            set_target_properties(${target} PROPERTIES LINK_OPTIONS "${_keep}")
        endif()
    endif()

    _loopui_hot_diff_prop(${target} SOURCES _added _base)
    if(_added)
        _loopui_get_prop(${target} SOURCE_DIR _target_dir)
        _loopui_get_prop(${module} SOURCES _mod_sources)
        set(_keep ${_base})
        set(_move)
        foreach(_src IN LISTS _added)
            _loopui_is_host_source("${_src}" "${_target_dir}" _is_host)
            if(_is_host)
                list(APPEND _keep "${_src}")
            else()
                list(FIND _mod_sources "${_src}" _already)
                if(_already EQUAL -1)
                    list(APPEND _move "${_src}")
                endif()
            endif()
        endforeach()
        if(_move)
            set_property(TARGET ${module} APPEND PROPERTY SOURCES ${_move})
        endif()
        set_target_properties(${target} PROPERTIES SOURCES "${_keep}")
    endif()
endfunction()

function(_loopui_finalize_hot_modules)
    get_property(_apps GLOBAL PROPERTY LOOPUI_HOT_APPS)
    foreach(_app IN LISTS _apps)
        get_target_property(_mod ${_app} LOOPUI_HOT_MODULE)
        if(_mod)
            _loopui_finalize_hot_module("${_app}" "${_mod}")
        endif()
    endforeach()
endfunction()

function(loopui_add_app target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "HARNESS;HEADLESS;TESTS"
        "WINDOWS_ICON;WINDOWS_MANIFEST;MACOS_ICON;MACOS_BUNDLE_IDENTIFIER;RESOURCE_ROOT"
        "SOURCES;RESOURCES")
    if(ARG_KEYWORDS_MISSING_VALUES)
        list(JOIN ARG_KEYWORDS_MISSING_VALUES ", " _missing)
        _loopui_app_error("${target}" "requires values for: ${_missing}.")
    elseif(ARG_UNPARSED_ARGUMENTS)
        list(JOIN ARG_UNPARSED_ARGUMENTS ", " _unparsed)
        _loopui_app_error("${target}" "received unrecognized arguments: ${_unparsed}.")
    elseif(NOT ARG_SOURCES)
        _loopui_app_error("${target}" "requires SOURCES.")
    elseif(ARG_HARNESS AND ARG_HEADLESS)
        _loopui_app_error("${target}" "cannot be both HARNESS and HEADLESS: the harness drives an app's UI.")
    elseif(ARG_TESTS AND NOT ARG_HARNESS)
        _loopui_app_error("${target}" "TESTS requires HARNESS.")
    endif()

    set(_hot_app OFF)
    if(ARG_HARNESS AND LOOPUI_HOT_RELOAD)
        set(_hot_app ON)
    endif()

    # A harness app's entry point is the harness's, which runs the app in a window unless the
    # loopui CLI launched it. Release builds, the ones that ship, take LoopUIEntry and leave the
    # harness out, unless LOOPUI_RELEASE_HARNESS puts it in.
    if(_hot_app)
        set(_host_stub "${CMAKE_CURRENT_BINARY_DIR}/${target}.loopui_host.cpp")
        file(GENERATE OUTPUT "${_host_stub}" CONTENT "\n")
        set_source_files_properties("${_host_stub}" PROPERTIES GENERATED TRUE SKIP_PRECOMPILE_HEADERS ON)
        set(_host_sources "${_host_stub}")
        set(_module_sources)
        foreach(_src IN LISTS ARG_SOURCES)
            _loopui_is_host_source("${_src}" "${CMAKE_CURRENT_SOURCE_DIR}" _is_host)
            if(_is_host)
                list(APPEND _host_sources "${_src}")
            else()
                list(APPEND _module_sources "${_src}")
            endif()
        endforeach()
        set(_arguments SOURCES ${_host_sources})
    else()
        set(_arguments SOURCES ${ARG_SOURCES})
    endif()
    if(ARG_HEADLESS)
        list(APPEND _arguments ENTRY LoopUIHeadlessEntry)
    elseif(NOT ARG_HARNESS)
        list(APPEND _arguments ENTRY LoopUIEntry)
    endif()
    foreach(_keyword IN ITEMS WINDOWS_ICON WINDOWS_MANIFEST MACOS_ICON MACOS_BUNDLE_IDENTIFIER RESOURCE_ROOT)
        if(ARG_${_keyword})
            list(APPEND _arguments ${_keyword} "${ARG_${_keyword}}")
        endif()
    endforeach()
    if(ARG_RESOURCES)
        list(APPEND _arguments RESOURCES ${ARG_RESOURCES})
    endif()
    _loopui_add_executable(${target} ${_arguments})
    if(ARG_RESOURCES)
        get_filename_component(_res_root "${ARG_RESOURCE_ROOT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        file(REAL_PATH "${_res_root}" _res_root)
        set(_res_files)
        foreach(_res IN LISTS ARG_RESOURCES)
            file(REAL_PATH "${_res_root}/${_res}" _res_path)
            list(APPEND _res_files "${_res_path}")
        endforeach()
        set_target_properties(${target} PROPERTIES LOOPUI_RESOURCES "${_res_files}")
    endif()
    if(ARG_HARNESS)
        if(_hot_app)
            get_filename_component(_loopui_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
            set(_module "${target}_module")
            set(_module_stub "${CMAKE_CURRENT_BINARY_DIR}/${target}.loopui_module.cpp")
            file(GENERATE OUTPUT "${_module_stub}" CONTENT
"#include \"loopui/host/app.h\"
#if defined(_WIN32)
#define LOOPUI_HOT_EXPORT __declspec(dllexport)
#else
#define LOOPUI_HOT_EXPORT __attribute__((visibility(\"default\")))
#endif
extern \"C\" LOOPUI_HOT_EXPORT void LoopUI_GetAppConfig(Host::Config* out) { *out = Host::MakeAppConfig(); }
")
            set_source_files_properties("${_module_stub}" PROPERTIES GENERATED TRUE SKIP_PRECOMPILE_HEADERS ON)
            add_library(${_module} SHARED ${_module_sources} "${_module_stub}")
            target_link_libraries(${_module} PRIVATE LoopUI::LoopUI)
            loopui_configure_compilation(${_module})
            target_precompile_headers(${_module} PRIVATE "${_loopui_root}/loopui/loopui.h")
            if(WIN32)
                target_link_options(${_module} PRIVATE /DEBUG:FULL "$<$<CONFIG:Debug>:/DEBUG:GHASH>")
            elseif(APPLE)
                set_target_properties(${_module} PROPERTIES
                    BUILD_RPATH "@executable_path;@loader_path"
                    OBJCXX_STANDARD 20
                    OBJCXX_STANDARD_REQUIRED YES
                    OBJCXX_EXTENSIONS NO)
                add_custom_command(TARGET ${_module} POST_BUILD
                    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "$<TARGET_FILE:${_module}>" "$<TARGET_FILE_DIR:${target}>"
                    VERBATIM)
            endif()
            target_link_libraries(${target} PRIVATE LoopUI::Harness)
            add_dependencies(${target} ${_module})
            set_target_properties(${target} PROPERTIES LOOPUI_HOT_MODULE "${_module}")
            get_property(_copy_props GLOBAL PROPERTY _LOOPUI_HOT_COPY_PROPS)
            get_property(_scalar_props GLOBAL PROPERTY _LOOPUI_HOT_SCALAR_PROPS)
            foreach(_prop IN ITEMS ${_copy_props} ${_scalar_props}
                    LINK_LIBRARIES LINK_DIRECTORIES LINK_OPTIONS MANUALLY_ADDED_DEPENDENCIES SOURCES)
                _loopui_get_prop(${target} ${_prop} _base_val)
                set_target_properties(${target} PROPERTIES "_LOOPUI_HOT_BASE_${_prop}" "${_base_val}")
            endforeach()
            set_property(GLOBAL APPEND PROPERTY LOOPUI_HOT_APPS "${target}")
            get_property(_hot_finalize_scheduled GLOBAL PROPERTY _LOOPUI_HOT_FINALIZE_SCHEDULED)
            if(NOT _hot_finalize_scheduled)
                set_property(GLOBAL PROPERTY _LOOPUI_HOT_FINALIZE_SCHEDULED ON)
                cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _loopui_finalize_hot_modules)
            endif()
        elseif(LOOPUI_RELEASE_HARNESS)
            target_link_libraries(${target} PRIVATE LoopUI::Harness)
        else()
            target_sources(${target} PRIVATE "$<$<CONFIG:Release>:$<TARGET_OBJECTS:LoopUIEntry>>")
            target_link_libraries(${target} PRIVATE "$<$<NOT:$<CONFIG:Release>>:LoopUI::Harness>")
        endif()
        set_property(GLOBAL APPEND PROPERTY LOOPUI_HARNESS_APPS ${target})
        if(ARG_TESTS)
            enable_testing()
            loopui_add_harness_test(${target}Tests COMMAND test ${target} --session ctest PROPERTIES TIMEOUT 300)
        endif()
    endif()
endfunction()

function(loopui_add_shader target name source)
    cmake_parse_arguments(PARSE_ARGV 3 ARG "" "" "MODULES")
    if(ARG_KEYWORDS_MISSING_VALUES OR ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "Expected loopui_add_shader(target name source [MODULES file...]).")
    endif()
    if(NOT TARGET "${target}" OR NOT name MATCHES "^[A-Za-z][A-Za-z0-9_]*$")
        message(FATAL_ERROR "loopui_add_shader requires an existing target and a shader identifier.")
    endif()
    get_target_property(_module "${target}" LOOPUI_HOT_MODULE)
    if(_module)
        set(target "${_module}")
    endif()
    get_target_property(_translator loopui_shaders LOOPUI_TRANSLATOR)
    get_target_property(_constants loopui_shaders LOOPUI_CONSTANTS)
    set(_dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../loopui/platform/renderer/shaders")
    cmake_path(ABSOLUTE_PATH source)
    set(_inputs "${source}")
    foreach(_file IN LISTS ARG_MODULES)
        cmake_path(ABSOLUTE_PATH _file)
        list(APPEND _inputs "${_file}")
    endforeach()
    set(_framework "${_dir}/app.wgsl" "${_dir}/fragment.wgsl" "${_dir}/samplers.wgsl" "${_constants}"
        "${_dir}/clip.wgsl" "${_dir}/box.wgsl" "${_dir}/coverage.wgsl")
    set(_args ${_inputs} --framework ${_framework} --app "${name}")
    set(_out "${CMAKE_CURRENT_BINARY_DIR}/app_shaders/${target}/$<CONFIG>")
    set(_base "${_out}/${name}")
    set(_header "${_out}/loopui_shaders/${name}")
    if(WIN32)
        set(_language hlsl)
        set(_translated "${_base}.hlsl")
        set(_binary "${_base}.cso")
        add_custom_command(OUTPUT "${_binary}"
            COMMAND "${LOOPUI_FXC}" /nologo /WX /E loopui_app_fragment /T ps_5_0 /O3 /Fo "${_binary}" "${_translated}"
            DEPENDS "${_translated}" VERBATIM)
        if(LOOPUI_BUILD_TESTS)
            add_test(NAME LoopUIShaderMetal_${target}_${name}
                COMMAND "${_translator}" ${_args} --target msl -o "${_base}.metal")
        endif()
    else()
        set(_language msl)
        set(_translated "${_base}.metal")
        set(_binary "${_base}.metallib")
        add_custom_command(OUTPUT "${_binary}" BYPRODUCTS "${_base}.air"
            COMMAND "${LOOPUI_XCRUN}" -sdk macosx metal -c "-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}"
                "${_translated}" -o "${_base}.air"
            COMMAND "${LOOPUI_XCRUN}" -sdk macosx metallib "${_base}.air" -o "${_binary}"
            DEPENDS "${_translated}" VERBATIM)
    endif()
    add_custom_command(OUTPUT "${_translated}" "${_header}.h"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_out}/loopui_shaders"
        COMMAND "${_translator}" ${_args} --header "${_header}.h" --target ${_language} -o "${_translated}"
        DEPENDS loopui_shaders "${_translator}" ${_inputs} ${_framework} VERBATIM)
    loopui_embed_binary("${_binary}" "${_header}.data.h" "g_loopui_shader_${name}" -DSHADER=ON)
    target_sources(${target} PRIVATE "${_header}.h" "${_header}.data.h")
    get_target_property(_type "${target}" TYPE)
    if(_type STREQUAL "INTERFACE_LIBRARY")
        target_include_directories(${target} INTERFACE "${_out}")
    else()
        target_include_directories(${target} PRIVATE "${_out}")
    endif()
endfunction()

# Registers a CTest test that runs the loopui CLI with COMMAND's arguments, such as
# `test MyApp --session ctest`, in the configurations whose HARNESS apps have the harness: all
# but Release, unless LOOPUI_RELEASE_HARNESS. PROPERTIES are set on the test.
function(loopui_add_harness_test name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "COMMAND;PROPERTIES")
    if(NOT ARG_COMMAND)
        message(FATAL_ERROR "loopui_add_harness_test(${name}) requires COMMAND.")
    endif()
    set(_restrict "")
    if(NOT LOOPUI_RELEASE_HARNESS)
        if(CMAKE_CONFIGURATION_TYPES)
            set(_configurations ${CMAKE_CONFIGURATION_TYPES})
            list(REMOVE_ITEM _configurations Release)
            if(NOT _configurations)
                return()
            endif()
            set(_restrict CONFIGURATIONS ${_configurations})
        elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
            return()
        endif()
    endif()
    if(TARGET LoopUICli)
        set(_cli LoopUICli)
    elseif(DEFINED LOOPUI_CLI AND EXISTS "${LOOPUI_CLI}")
        set(_cli "${LOOPUI_CLI}")
    else()
        find_program(_cli NAMES loopui)
        if(NOT _cli)
            set(_cli loopui)
        endif()
    endif()
    add_test(NAME ${name} ${_restrict} WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" COMMAND ${_cli} ${ARG_COMMAND})
    if(ARG_PROPERTIES)
        set_tests_properties(${name} PROPERTIES ${ARG_PROPERTIES})
    endif()
endfunction()

# A test program with its own main, which drives apps in offscreen hosts through
# LoopUI::Automation. It is built like an app, so the renderer finds its resources, and is
# registered with CTest.
function(loopui_add_test target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES")
    if(ARG_KEYWORDS_MISSING_VALUES OR ARG_UNPARSED_ARGUMENTS OR NOT ARG_SOURCES)
        _loopui_app_error("${target}" "takes SOURCES and nothing else.")
    endif()
    get_filename_component(_loopui_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    _loopui_add_executable(${target} CONSOLE PCH "${_loopui_root}/loopui/pch.h" SOURCES ${ARG_SOURCES})
    target_link_libraries(${target} PRIVATE LoopUI::Automation)
    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES TIMEOUT 300)
endfunction()
