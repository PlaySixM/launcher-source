# Microsoft WebView2 SDK (NuGet package Microsoft.Web.WebView2), pinned by version and
# SHA-256. Only the native headers and WebView2LoaderStatic.lib are used; nothing from
# the package is redistributed except its licence text.
#
#   MSIX_UI_WEBVIEW2_SDK_DIR   use an already extracted package (offline builds)
#   MSIX_UI_DOWNLOAD_CACHE     where the .nupkg is cached (default: <repo>/build/_downloads)
set(MSIX_UI_WEBVIEW2_VERSION 1.0.4370.26)
set(MSIX_UI_WEBVIEW2_SHA256 1C0DACAC84B70109B3FD42F90C53A0BA942ABC3A87590D7A4E0CCD86E4A06CF4)

set(MSIX_UI_WEBVIEW2_SDK_DIR "" CACHE PATH "Extracted Microsoft.Web.WebView2 package (optional)")
set(MSIX_UI_DOWNLOAD_CACHE "${MSIX_UI_REPO_ROOT}/build/_downloads" CACHE PATH "Download cache for msix_ui")

if(MSIX_UI_WEBVIEW2_SDK_DIR)
    set(MSIX_UI_WEBVIEW2_DIR "${MSIX_UI_WEBVIEW2_SDK_DIR}")
else()
    set(_name "microsoft.web.webview2.${MSIX_UI_WEBVIEW2_VERSION}.nupkg")
    set(_pkg "${MSIX_UI_DOWNLOAD_CACHE}/${_name}")
    set(_ok FALSE)
    if(EXISTS "${_pkg}")
        file(SHA256 "${_pkg}" _have)
        string(TOUPPER "${_have}" _have)
        if(_have STREQUAL MSIX_UI_WEBVIEW2_SHA256)
            set(_ok TRUE)
        endif()
    endif()
    if(NOT _ok)
        message(STATUS "msix_ui: downloading WebView2 SDK ${MSIX_UI_WEBVIEW2_VERSION}")
        file(DOWNLOAD
            "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${MSIX_UI_WEBVIEW2_VERSION}/${_name}"
            "${_pkg}" EXPECTED_HASH SHA256=${MSIX_UI_WEBVIEW2_SHA256} TLS_VERIFY ON STATUS _st)
        list(GET _st 0 _code)
        if(NOT _code EQUAL 0)
            message(FATAL_ERROR "msix_ui: WebView2 SDK download failed: ${_st}. "
                                "Set MSIX_UI_WEBVIEW2_SDK_DIR to an extracted package for offline builds.")
        endif()
    endif()
    set(MSIX_UI_WEBVIEW2_DIR "${CMAKE_BINARY_DIR}/_deps/webview2-${MSIX_UI_WEBVIEW2_VERSION}")
    if(NOT EXISTS "${MSIX_UI_WEBVIEW2_DIR}/build/native/include/WebView2.h")
        file(ARCHIVE_EXTRACT INPUT "${_pkg}" DESTINATION "${MSIX_UI_WEBVIEW2_DIR}"
            PATTERNS "build/native/include/*" "build/native/x64/*" LICENSE.txt NOTICE.txt)
    endif()
endif()

if(NOT EXISTS "${MSIX_UI_WEBVIEW2_DIR}/build/native/include/WebView2.h")
    message(FATAL_ERROR "msix_ui: WebView2.h not found under ${MSIX_UI_WEBVIEW2_DIR}")
endif()

add_library(msix_ui_webview2_sdk INTERFACE)
add_library(msix_ui::webview2_sdk ALIAS msix_ui_webview2_sdk)
target_include_directories(msix_ui_webview2_sdk SYSTEM INTERFACE
    $<BUILD_INTERFACE:${MSIX_UI_WEBVIEW2_DIR}/build/native/include>)
target_link_libraries(msix_ui_webview2_sdk INTERFACE
    $<BUILD_INTERFACE:${MSIX_UI_WEBVIEW2_DIR}/build/native/x64/WebView2LoaderStatic.lib>)
