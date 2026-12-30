// MSix UI — symbol visibility and API version.
//
// msix_ui ships as a DLL (msix_ui.dll) for applications and as a static library for
// msix_ui's own tests and tools:
//   * building the library        -> MSIX_UI_BUILDING defined (dllexport)
//   * linking the static library  -> MSIX_UI_STATIC defined (no decoration)
//   * consuming the DLL           -> neither defined (dllimport)
// The CMake targets set these definitions; applications never set them by hand.
#pragma once

#if defined(_WIN32) && !defined(MSIX_UI_STATIC)
#if defined(MSIX_UI_BUILDING)
#define MSIX_UI_API __declspec(dllexport)
#else
#define MSIX_UI_API __declspec(dllimport)
#endif
#else
#define MSIX_UI_API
#endif

/// Public API version (semantic versioning; 0.x: minor versions may break the API).
#define MSIX_UI_VERSION_MAJOR 0
#define MSIX_UI_VERSION_MINOR 1
#define MSIX_UI_VERSION_PATCH 0

/// Bridge protocol version spoken with the JavaScript SDK (docs/ui/BRIDGE_PROTOCOL.md).
#define MSIX_UI_BRIDGE_PROTOCOL_VERSION 1

namespace msix::ui {

struct ApiVersion {
    int major, minor, patch;
};

/// Version of the library actually loaded (may differ from the headers' version when
/// the DLL is replaced). Compatible when majors match and loaded minor >= header minor.
MSIX_UI_API ApiVersion library_version() noexcept;

} // namespace msix::ui
