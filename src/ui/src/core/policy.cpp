#include "core/policy.hpp"

#include "msix/ui/manifest.hpp"

namespace msix::ui::detail {

std::string resource_host(std::string_view resource_id) {
    return std::string(resource_id) + "." + std::string(origin_tld);
}

std::string resource_origin(std::string_view resource_id) { return "https://" + resource_host(resource_id); }

std::optional<std::string> resource_from_host(std::string_view host) {
    const std::string suffix = "." + std::string(origin_tld);
    if (host.size() <= suffix.size() || host.substr(host.size() - suffix.size()) != suffix) return std::nullopt;
    const std::string_view id = host.substr(0, host.size() - suffix.size());
    if (!is_valid_resource_id(id)) return std::nullopt;
    return std::string(id);
}

RequestDecision classify_request(std::string_view url, std::string_view own_resource, const PermissionSet& granted) {
    const auto u = parse_url(url);
    if (!u) return {RequestAction::block_scheme, "unparseable URL"};
    if (u->scheme == "data" || u->scheme == "blob" || u->scheme == "about") return {RequestAction::ignore, {}};
    if (!u->hierarchical) return {RequestAction::block_scheme, "scheme " + u->scheme};
    if (u->scheme == "https" || u->scheme == "wss") {
        if (const auto res = resource_from_host(u->host)) {
            if (u->scheme == "https" && *res == own_resource && u->port == -1) {
                if (u->path.starts_with(reserved_prefix)) return {RequestAction::serve_reserved, {}};
                return {RequestAction::serve_resource, {}};
            }
            return {RequestAction::block_cross_resource, "resource " + *res};
        }
        const std::string origin = u->origin();
        if (granted.allows(perm::net_connect, origin)) return {RequestAction::allow_network, {}};
        return {RequestAction::block_network, origin};
    }
    if (u->scheme == "http" || u->scheme == "ws") return {RequestAction::block_network, "insecure scheme " + u->scheme};
    return {RequestAction::block_scheme, "scheme " + u->scheme};
}

bool navigation_allowed(std::string_view url, std::string_view own_resource, bool is_frame) {
    const auto u = parse_url(url);
    if (!u) return false;
    if (is_frame && u->scheme == "about" && (u->path == "blank" || u->path == "srcdoc")) return true;
    if (!u->hierarchical || u->scheme != "https" || u->port != -1) return false;
    const auto res = resource_from_host(u->host);
    return res && *res == own_resource;
}

std::string content_security_policy(const PermissionSet& granted) {
    std::string connect = "'self'";
    for (const auto& g : granted.grants())
        if (g.capability == perm::net_connect) connect += " " + g.scope;
    std::string script = "'self'";
    if (granted.allows(perm::content_inline_scripts)) script += " 'unsafe-inline'";
    if (granted.allows(perm::content_eval)) script += " 'unsafe-eval'";
    return "default-src 'self'; script-src " + script +
           "; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; font-src 'self' data:; media-src 'self' "
           "data: blob:; connect-src " +
           connect +
           "; worker-src 'self' blob:; frame-src 'self'; child-src 'self' blob:; object-src 'none'; base-uri 'self'; "
           "form-action 'none'; frame-ancestors 'self'";
}

std::string response_headers(std::string_view mime_type, const PermissionSet& granted) {
    std::string h;
    h += "Content-Type: " + std::string(mime_type) + "\r\n";
    h += "Content-Security-Policy: " + content_security_policy(granted) + "\r\n";
    h += "X-Content-Type-Options: nosniff\r\n";
    h += "Referrer-Policy: no-referrer\r\n";
    h += "Cache-Control: no-store\r\n";
    h += "Cross-Origin-Resource-Policy: same-origin\r\n";
    h += "Cross-Origin-Opener-Policy: same-origin\r\n";
    h += "Permissions-Policy: camera=(), microphone=(), geolocation=(), usb=(), serial=(), hid=(), bluetooth=(), "
         "payment=(), display-capture=(), clipboard-read=(), clipboard-write=(), publickey-credentials-get=(), "
         "screen-wake-lock=(), idle-detection=(), local-fonts=()\r\n";
    return h;
}

std::string error_headers() {
    return "Content-Type: text/plain; charset=utf-8\r\nContent-Security-Policy: default-src 'none'\r\n"
           "X-Content-Type-Options: nosniff\r\nCache-Control: no-store\r\n";
}

} // namespace msix::ui::detail
