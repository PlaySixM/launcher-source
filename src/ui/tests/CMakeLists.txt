# Test executables register each case with CTest individually: after every build the
# executable is asked for its test list (--list) and the generated add_test() calls are
# included by ctest for the matching configuration.
function(msix_ui_add_test_executable target label timeout)
    add_executable(${target} ${ARGN} test_main.cpp)
    target_link_libraries(${target} PRIVATE msix_ui::compiler_options msix::ui_static)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    set(list_file "${CMAKE_CURRENT_BINARY_DIR}/${target}_tests_$<CONFIG>.cmake")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -D EXE=$<TARGET_FILE:${target}> -D OUT=${list_file} -D PREFIX=${label}
                -D TIMEOUT=${timeout} -P ${CMAKE_CURRENT_SOURCE_DIR}/discover_tests.cmake
        VERBATIM)
    set(include_file "${CMAKE_CURRENT_BINARY_DIR}/${target}_include.cmake")
    file(WRITE ${include_file}
        "if(EXISTS \"${CMAKE_CURRENT_BINARY_DIR}/${target}_tests_\${CTEST_CONFIGURATION_TYPE}.cmake\")\n"
        "  include(\"${CMAKE_CURRENT_BINARY_DIR}/${target}_tests_\${CTEST_CONFIGURATION_TYPE}.cmake\")\n"
        "else()\n"
        "  add_test(${target}_NOT_BUILT ${target}_NOT_BUILT)\n"
        "endif()\n")
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES ${include_file})
endfunction()

msix_ui_add_test_executable(msix_ui_unit_tests ui.unit 60
    unit_json_tests.cpp unit_schema_tests.cpp unit_permission_tests.cpp unit_content_tests.cpp
    unit_policy_tests.cpp unit_bridge_tests.cpp unit_sdk_schema_tests.cpp crash_report.cpp)
target_link_libraries(msix_ui_unit_tests PRIVATE dbghelp)
target_compile_definitions(msix_ui_unit_tests PRIVATE MSIX_UI_SDK_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../sdk"
    MSIX_UI_EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../../examples/ui")

# Real WebView2 instances on an off-screen, non-activating window.
msix_ui_add_test_executable(msix_ui_integration_tests ui.integration 180
    integration_tests.cpp wv2_harness.cpp frame_collector.cpp crash_report.cpp)
target_link_libraries(msix_ui_integration_tests PRIVATE dbghelp ws2_32 d3d11)
target_compile_definitions(msix_ui_integration_tests PRIVATE MSIX_UI_SDK_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../sdk")

# JavaScript SDK: behaviour tests (Node's built-in runner, no packages) and a TypeScript
# type check of the .d.ts files (needs `npm install` in src/ui/sdk once; skipped otherwise).
find_program(MSIX_UI_NODE node)
set(sdk_dir ${CMAKE_CURRENT_SOURCE_DIR}/../sdk)
if(MSIX_UI_NODE)
    add_test(NAME ui.sdk.node_tests COMMAND ${MSIX_UI_NODE} --test ${sdk_dir}/tests/sdk.test.mjs)
    set_tests_properties(ui.sdk.node_tests PROPERTIES LABELS ui.sdk TIMEOUT 120)
    if(EXISTS ${sdk_dir}/node_modules/typescript/bin/tsc)
        add_test(NAME ui.sdk.typecheck
            COMMAND ${MSIX_UI_NODE} ${sdk_dir}/node_modules/typescript/bin/tsc -p ${sdk_dir}/tests/tsconfig.json)
        set_tests_properties(ui.sdk.typecheck PROPERTIES LABELS ui.sdk TIMEOUT 120)
    else()
        message(STATUS "msix_ui: TypeScript not installed in src/ui/sdk (npm install); ui.sdk.typecheck skipped")
    endif()
else()
    message(STATUS "msix_ui: node not found; SDK tests skipped")
endif()

# The same integration suite against the CEF off-screen backend, run through CEF's console
# bootstrap so the renderer sandbox is active (MSIX_UI_WITH_CEF=ON).
if(MSIX_UI_WITH_CEF)
    add_library(msix_ui_integration_tests_cef SHARED
        integration_tests.cpp wv2_harness.cpp frame_collector.cpp crash_report.cpp cef_main.cpp)
    target_link_libraries(msix_ui_integration_tests_cef PRIVATE msix_ui::compiler_options msix::ui_static
        dbghelp ws2_32 d3d11)
    target_include_directories(msix_ui_integration_tests_cef PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(msix_ui_integration_tests_cef PRIVATE MSIX_UI_SDK_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../sdk")
    add_dependencies(msix_ui_integration_tests_cef msix_ui_cef)
    msix_ui_cef_bootstrap(msix_ui_integration_tests_cef CONSOLE)
    msix_ui_cef_copy_runtime(msix_ui_integration_tests_cef)
    set(exe "$<TARGET_FILE_DIR:msix_ui_integration_tests_cef>/msix_ui_integration_tests_cef.exe")
    set(list_file "${CMAKE_CURRENT_BINARY_DIR}/msix_ui_integration_tests_cef_tests_$<CONFIG>.cmake")
    add_custom_command(TARGET msix_ui_integration_tests_cef POST_BUILD
        COMMAND ${CMAKE_COMMAND} -D EXE=${exe} -D OUT=${list_file} -D PREFIX=ui.integration.cef
                -D TIMEOUT=180 -P ${CMAKE_CURRENT_SOURCE_DIR}/discover_tests.cmake
        VERBATIM)
    set(include_file "${CMAKE_CURRENT_BINARY_DIR}/msix_ui_integration_tests_cef_include.cmake")
    file(WRITE ${include_file}
        "if(EXISTS \"${CMAKE_CURRENT_BINARY_DIR}/msix_ui_integration_tests_cef_tests_\${CTEST_CONFIGURATION_TYPE}.cmake\")\n"
        "  include(\"${CMAKE_CURRENT_BINARY_DIR}/msix_ui_integration_tests_cef_tests_\${CTEST_CONFIGURATION_TYPE}.cmake\")\n"
        "endif()\n")
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES ${include_file})
endif()
