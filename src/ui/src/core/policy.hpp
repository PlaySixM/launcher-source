// Security policy shared by every engine backend: resource origins, which requests and
// navigations a view may make, and the HTTP headers (CSP etc.) on served content.
// Engine-independent and unit-tested; the WebView2 backend only applies the decisions.
#pragma once

#include "core/url.hpp"
#include "msix/ui/permissions.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace msix::ui::detail {

/// Each resource gets its own origin "https://<resource-id>.invalid". Two labels make
/// every resource its own site (separate cookies, storage and, where the engine does
/// site isolation, renderer process). ".invalid" (RFC 6761) never resolves, so a request
/// that escaped interception fails closed instead of reaching a real host.
inline constexpr std::string_view origin_tld = "invalid";
/// Reserved path served by msix_ui itself on every resource origin.
inline constexpr std::string_view reserved_prefix = "/_msix/";

std::string resource_origin(std::string_view resource_id);
std::string resource_host(std::string_view resource_id);
/// Resource id for a host of the form "<id>.invalid", else nullopt.
std::optional<std::string> resource_from_host(std::string_view host);

enum class RequestAction {
    serve_resource,   ///< Own origin: answer from the ContentProvider.
    serve_reserved,   ///< Own origin, /_msix/...: answer from msix_ui (SDK files).
    allow_network,    ///< net.connect granted for this origin: let the engine fetch it.
    block_cross_resource,
    block_network,
    block_scheme,
    ignore,           ///< data:, blob:, about: — handled by the engine, never network.
};

struct RequestDecision {
    RequestAction action = RequestAction::block_scheme;
    std::string reason;
};

RequestDecision classify_request(std::string_view url, std::string_view own_resource, const PermissionSet& granted);

/// Top-level and frame navigations: only the view's own origin (and about:blank /
/// about:srcdoc for frames) is allowed.
bool navigation_allowed(std::string_view url, std::string_view own_resource, bool is_frame);

/// Content-Security-Policy for a resource, derived from its granted permissions.
std::string content_security_policy(const PermissionSet& granted);

/// Response headers ("Name: value\r\n"...) for content served to a view.
std::string response_headers(std::string_view mime_type, const PermissionSet& granted);

/// Headers for error responses (403/404/405/500): no content, strict CSP.
std::string error_headers();

} // namespace msix::ui::detail
