# msix_ui: engine-independent client UI framework.
#
# Builds as a top-level project (cmake -S src/ui, see src/ui/CMakePresets.json) and as a
# subdirectory of the MSix tree. It does not depend on msix_transport or on the root
# vcpkg manifest. Its only third-party input is the Microsoft WebView2 SDK (headers and
# the static loader), fetched pinned by version and SHA-256 (cmake/WebView2Sdk.cmake).
cmake_minimum_required(VERSION 3.25)

project(MSixUI
    VERSION 0.1.0
    DESCRIPTION "MSix client UI framework"
    LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "msix_ui targets Windows x64 only (WebView2 backend).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(MSIX_UI_BUILD_TESTS "Build msix_ui tests" ON)
option(MSIX_UI_BUILD_EXAMPLES "Build the msix_ui demo host and example interfaces" ON)
option(MSIX_UI_BUILD_BENCH "Build the msix_ui measurement tool" ON)
option(MSIX_UI_WITH_CEF "Build the optional CEF off-screen backend (msix_ui_cef.dll, about 350 MB of runtime files)" OFF)

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>")
endif()

set(MSIX_UI_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE INTERNAL "")
include(cmake/MSixUiOptions.cmake)
include(cmake/WebView2Sdk.cmake)
include(cmake/EmbedFile.cmake)

# ---- library ---------------------------------------------------------------------------
set(MSIX_UI_CORE_SOURCES
    src/core/result.cpp
    src/core/json.cpp
    src/core/schema.cpp
    src/core/permissions.cpp
    src/core/url.cpp
    src/core/content.cpp
    src/core/policy.cpp
    src/core/bridge_session.cpp
    src/core/registry.cpp
    src/core/manifest.cpp
    src/core/utf.cpp
    src/core/keymap.cpp
)
set(MSIX_UI_HOST_SOURCES
    src/host/host.cpp
    src/host/input.cpp
    src/engine/webview2/wv2_engine.cpp
    src/engine/cef_loader.cpp
)

msix_ui_embed_files(${CMAKE_CURRENT_BINARY_DIR}/generated/msix_ui_embedded.inc
    sdk_script      ${CMAKE_CURRENT_SOURCE_DIR}/sdk/msix-ui.js
    sdk_module      ${CMAKE_CURRENT_SOURCE_DIR}/sdk/msix-ui.mjs
    sdk_types       ${CMAKE_CURRENT_SOURCE_DIR}/sdk/msix-ui.d.ts
    bootstrap       ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/bootstrap.js)

set(MSIX_UI_PUBLIC_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/include")

add_library(msix_ui_obj OBJECT ${MSIX_UI_CORE_SOURCES} ${MSIX_UI_HOST_SOURCES}
    ${CMAKE_CURRENT_BINARY_DIR}/generated/msix_ui_embedded.inc)
target_include_directories(msix_ui_obj
    PUBLIC  $<BUILD_INTERFACE:${MSIX_UI_PUBLIC_INCLUDE}>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_compile_features(msix_ui_obj PUBLIC cxx_std_20)
target_compile_definitions(msix_ui_obj PRIVATE MSIX_UI_BUILDING
    MSIX_UI_VERSION_STRING="${PROJECT_VERSION}")
target_link_libraries(msix_ui_obj PRIVATE msix_ui::compiler_options msix_ui::webview2_sdk)

set(MSIX_UI_SYSTEM_LIBS dcomp d3d11 dxgi user32 ole32 oleaut32 shlwapi shell32 advapi32 version userenv)

# Public package: msix_ui.dll + import library. The WebView2 loader is linked statically,
# so consumers ship only msix_ui.dll (the WebView2 Runtime itself is part of Windows 11).
add_library(msix_ui SHARED $<TARGET_OBJECTS:msix_ui_obj>)
add_library(msix::ui ALIAS msix_ui)
target_include_directories(msix_ui PUBLIC
    $<BUILD_INTERFACE:${MSIX_UI_PUBLIC_INCLUDE}> $<INSTALL_INTERFACE:include>)
target_compile_features(msix_ui PUBLIC cxx_std_20)
target_link_libraries(msix_ui PRIVATE msix_ui::compiler_options msix_ui::webview2_sdk ${MSIX_UI_SYSTEM_LIBS})
set_target_properties(msix_ui PROPERTIES DEBUG_POSTFIX d VERSION ${PROJECT_VERSION} EXPORT_NAME ui)

# Static library for msix_ui's own tests and tools (they also use internal headers).
add_library(msix_ui_static STATIC $<TARGET_OBJECTS:msix_ui_obj>)
add_library(msix::ui_static ALIAS msix_ui_static)
target_include_directories(msix_ui_static PUBLIC ${MSIX_UI_PUBLIC_INCLUDE}
    ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(msix_ui_static PUBLIC cxx_std_20)
target_compile_definitions(msix_ui_static PUBLIC MSIX_UI_STATIC)
target_link_libraries(msix_ui_static PUBLIC msix_ui::webview2_sdk ${MSIX_UI_SYSTEM_LIBS})
# The object library is compiled once, for the DLL; the static archive reuses the
# objects, so MSIX_UI_STATIC must not change the declarations' linkage in a way that
# matters: exported symbols are still resolvable from a static archive.

if(MSIX_UI_WITH_CEF)
    include(cmake/MsixUiCef.cmake)
endif()

# ---- install / package -----------------------------------------------------------------
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
install(TARGETS msix_ui EXPORT msix_uiTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY ${MSIX_UI_PUBLIC_INCLUDE}/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT msix_uiTargets NAMESPACE msix::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/msix_ui)
configure_package_config_file(cmake/msix_uiConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/msix_uiConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/msix_ui)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/msix_uiConfigVersion.cmake
    COMPATIBILITY SameMinorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/msix_uiConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/msix_uiConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/msix_ui)
install(DIRECTORY sdk/ DESTINATION ${CMAKE_INSTALL_DATADIR}/msix_ui/sdk
    PATTERN "node_modules" EXCLUDE PATTERN "tests" EXCLUDE PATTERN "package-lock.json" EXCLUDE)
install(FILES ${MSIX_UI_WEBVIEW2_DIR}/LICENSE.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/msix_ui/licenses
    RENAME WebView2-SDK-LICENSE.txt)

# ---- tests, examples, tools ------------------------------------------------------------
if(MSIX_UI_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(MSIX_UI_BUILD_EXAMPLES)
    add_subdirectory(${MSIX_UI_REPO_ROOT}/examples/ui ${CMAKE_CURRENT_BINARY_DIR}/examples)
endif()
if(MSIX_UI_BUILD_BENCH)
    add_subdirectory(bench)
endif()
