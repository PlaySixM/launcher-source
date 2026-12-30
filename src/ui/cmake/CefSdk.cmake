# Optional CEF backend (MSIX_UI_WITH_CEF=ON): Chromium Embedded Framework, pinned.
#
#   MSIX_UI_CEF_ROOT   an extracted CEF binary distribution (offline builds)
#
# By default the pinned "minimal" archive is taken from MSIX_UI_DOWNLOAD_CACHE (verified by
# SHA-256; downloaded if absent) and extracted under the build tree. libcef_dll_wrapper is
# built from the distribution's own CMake with the dynamic CRT (/MD), like msix_ui.
set(MSIX_UI_CEF_VERSION "150.0.25+g326fdac+chromium-150.0.7871.290")
set(MSIX_UI_CEF_SHA256 A07D1CC919BF21C7AC7567592C3EFC219CC7DA30A69AD1903FC1CFED687B0D20)
set(MSIX_UI_CEF_ROOT "" CACHE PATH "Extracted CEF binary distribution (optional)")

if(MSIX_UI_CEF_ROOT)
    set(CEF_ROOT "${MSIX_UI_CEF_ROOT}")
else()
    set(_name "cef_binary_${MSIX_UI_CEF_VERSION}_windows64_minimal")
    set(_pkg "${MSIX_UI_DOWNLOAD_CACHE}/${_name}.tar.bz2")
    set(_ok FALSE)
    if(EXISTS "${_pkg}")
        file(SHA256 "${_pkg}" _have)
        string(TOUPPER "${_have}" _have)
        if(_have STREQUAL MSIX_UI_CEF_SHA256)
            set(_ok TRUE)
        endif()
    endif()
    if(NOT _ok)
        string(REPLACE "+" "%2B" _url_name "${_name}")
        message(STATUS "msix_ui: downloading CEF ${MSIX_UI_CEF_VERSION} (164 MB)")
        file(DOWNLOAD "https://cef-builds.spotifycdn.com/${_url_name}.tar.bz2" "${_pkg}"
            EXPECTED_HASH SHA256=${MSIX_UI_CEF_SHA256} TLS_VERIFY ON STATUS _st SHOW_PROGRESS)
        list(GET _st 0 _code)
        if(NOT _code EQUAL 0)
            message(FATAL_ERROR "msix_ui: CEF download failed: ${_st}. Set MSIX_UI_CEF_ROOT for offline builds.")
        endif()
    endif()
    # Shared with other build trees of this worktree: extraction takes a while.
    set(CEF_ROOT "${MSIX_UI_REPO_ROOT}/build/_deps/${_name}")
    if(NOT EXISTS "${CEF_ROOT}/include/cef_version.h")
        file(ARCHIVE_EXTRACT INPUT "${_pkg}" DESTINATION "${MSIX_UI_REPO_ROOT}/build/_deps")
    endif()
endif()
if(NOT EXISTS "${CEF_ROOT}/include/cef_version.h")
    message(FATAL_ERROR "msix_ui: no CEF distribution at ${CEF_ROOT}")
endif()

set(CEF_RUNTIME_LIBRARY_FLAG "/MD" CACHE STRING "CRT for libcef_dll_wrapper (msix_ui uses the dynamic CRT)" FORCE)
set(USE_SANDBOX ON CACHE BOOL "CEF bootstrap sandbox" FORCE)
list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")
find_package(CEF REQUIRED)
add_subdirectory(${CEF_LIBCEF_DLL_WRAPPER_PATH} libcef_dll_wrapper)

# Files a CEF-enabled application ships next to its executable (README.redistrib.txt).
set(MSIX_UI_CEF_RUNTIME_DIR "${CEF_ROOT}/Release")
set(MSIX_UI_CEF_RESOURCE_DIR "${CEF_ROOT}/Resources")

# msix_ui_cef_copy_runtime(<target>): copies the CEF runtime, resources and licence notices
# next to <target>. Only CEF consumers pay for the ~350 MB.
function(msix_ui_cef_copy_runtime target)
    set(cmds "")
    foreach(f IN LISTS CEF_BINARY_FILES)
        list(APPEND cmds COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MSIX_UI_CEF_RUNTIME_DIR}/${f}" "$<TARGET_FILE_DIR:${target}>")
    endforeach()
    foreach(f chrome_100_percent.pak chrome_200_percent.pak resources.pak icudtl.dat)
        list(APPEND cmds COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MSIX_UI_CEF_RESOURCE_DIR}/${f}" "$<TARGET_FILE_DIR:${target}>")
    endforeach()
    list(APPEND cmds
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/locales"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MSIX_UI_CEF_RESOURCE_DIR}/locales/en-US.pak" "$<TARGET_FILE_DIR:${target}>/locales"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CEF_ROOT}/LICENSE.txt" "$<TARGET_FILE_DIR:${target}>/CEF-LICENSE.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CEF_ROOT}/CREDITS.html" "$<TARGET_FILE_DIR:${target}>/CEF-CREDITS.html")
    add_custom_command(TARGET ${target} POST_BUILD ${cmds} VERBATIM)
endfunction()

# msix_ui_cef_bootstrap(<client_dll_target> [CONSOLE]): installs CEF's bootstrap launcher
# renamed after the client DLL (<name>.exe loads <name>.dll from its own folder), which is
# the only supported way to run CEF with the renderer sandbox on Windows since M138.
function(msix_ui_cef_bootstrap target)
    set(src "bootstrap.exe")
    if(ARGV1 STREQUAL "CONSOLE")
        set(src "bootstrapc.exe")
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MSIX_UI_CEF_RUNTIME_DIR}/${src}"
                "$<TARGET_FILE_DIR:${target}>/$<TARGET_FILE_BASE_NAME:${target}>.exe"
        VERBATIM)
endfunction()
