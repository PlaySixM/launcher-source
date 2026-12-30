// MSix UI — provisional UI resource manifest (manifest.json at the resource root).
//
//   {
//     "id": "dealership",                 // DNS label: [a-z0-9-], 1-40 chars
//     "version": "1.0.0",
//     "title": "Vehicle dealership",
//     "entry": "index.html",              // relative path inside the resource
//     "permissions": ["app.call:dealership.*", "app.events:wallet.changed"]
//   }
//
// This is msix_ui's stand-in for the shared resource manifest of the MSix resource
// system (Assignment 004, not yet available). See docs/ui/WORKSTREAM_B.md.
#pragma once

#include "msix/ui/export.hpp"
#include "msix/ui/json.hpp"
#include "msix/ui/permissions.hpp"
#include "msix/ui/result.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace msix::ui {

struct ResourceManifest {
    std::string id;
    std::string version;
    std::string title;
    std::string entry = "index.html";
    std::vector<Permission> permissions; ///< Requested, not yet granted.
};

/// True for a valid resource id: 1-40 chars of [a-z0-9-], not starting or ending with
/// '-', and not containing "--" (keeps ids valid as single DNS labels, never punycode).
MSIX_UI_API bool is_valid_resource_id(std::string_view id) noexcept;

MSIX_UI_API Result<ResourceManifest> parse_manifest(const json::Value& document);
MSIX_UI_API Result<ResourceManifest> parse_manifest_text(std::string_view json_text);

} // namespace msix::ui
