# The optional CEF backend plugin, msix_ui_cef.dll (MSIX_UI_WITH_CEF=ON). msix_ui.dll loads it
# at run time, so WebView2-only applications neither link nor ship CEF.
include(cmake/CefSdk.cmake)

set(_gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
msix_ui_embed_files(${_gen}/msix_ui_cef_embedded.inc
    webview_shim ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/cef/webview_shim.js
    bootstrap    ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/bootstrap.js)

add_library(msix_ui_cef SHARED src/engine/cef/cef_engine.cpp ${_gen}/msix_ui_cef_embedded.inc)
target_include_directories(msix_ui_cef PRIVATE ${MSIX_UI_PUBLIC_INCLUDE} ${CMAKE_CURRENT_SOURCE_DIR}/src ${_gen})
target_include_directories(msix_ui_cef SYSTEM PRIVATE ${CEF_ROOT})
target_compile_definitions(msix_ui_cef PRIVATE UNICODE _UNICODE CEF_USE_BOOTSTRAP)
target_compile_features(msix_ui_cef PRIVATE cxx_std_20)
target_link_libraries(msix_ui_cef PRIVATE msix_ui::compiler_options libcef_dll_wrapper
    "${MSIX_UI_CEF_RUNTIME_DIR}/libcef.lib" user32 psapi)
# The plugin sits next to msix_ui.dll; the CEF runtime files are copied by applications
# that opt in (msix_ui_cef_copy_runtime).
