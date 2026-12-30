// Provisional permission namespace: parsing and scope matching (permissions.hpp).
#include "msix/ui/permissions.hpp"

#include "core/url.hpp"

#include <array>

namespace msix::ui {

namespace {

struct CapabilityInfo {
    std::string_view name;
    enum class ScopeKind { none, name, origin } scope;
};

constexpr std::array<CapabilityInfo, 9> known_capabilities{{
    {perm::app_call, CapabilityInfo::ScopeKind::name},
    {perm::app_events, CapabilityInfo::ScopeKind::name},
    {perm::script_call, CapabilityInfo::ScopeKind::name},
    {perm::script_events, CapabilityInfo::ScopeKind::name},
    {perm::ui_open, CapabilityInfo::ScopeKind::name},
    {perm::ui_focus, CapabilityInfo::ScopeKind::none},
    {perm::net_connect, CapabilityInfo::ScopeKind::origin},
    {perm::content_inline_scripts, CapabilityInfo::ScopeKind::none},
    {perm::content_eval, CapabilityInfo::ScopeKind::none},
}};

bool is_lower_alnum(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

bool valid_capability(std::string_view c) noexcept {
    if (c.empty() || c.size() > 64) return false;
    bool segment_start = true;
    for (char ch : c) {
        if (ch == '.') {
            if (segment_start) return false;
            segment_start = true;
            continue;
        }
        if (segment_start) {
            if (!(ch >= 'a' && ch <= 'z')) return false;
            segment_start = false;
        } else if (!is_lower_alnum(ch) && ch != '-') {
            return false;
        }
    }
    return !segment_start;
}

// Dotted name scope; the last segment may be "*" (or the whole scope "*").
bool valid_name_scope(std::string_view s) noexcept {
    if (s.empty() || s.size() > 128) return false;
    if (s == "*") return true;
    std::size_t start = 0;
    for (;;) {
        const std::size_t dot = s.find('.', start);
        const std::string_view seg = s.substr(start, dot == std::string_view::npos ? s.size() - start : dot - start);
        if (seg.empty()) return false;
        if (seg == "*") {
            if (dot != std::string_view::npos) return false; // '*' only as the last segment
        } else {
            for (char ch : seg)
                if (!(is_lower_alnum(ch) || (ch >= 'A' && ch <= 'Z') || ch == '_' || ch == '-')) return false;
        }
        if (dot == std::string_view::npos) return true;
        start = dot + 1;
    }
}

} // namespace

Result<Permission> parse_permission(std::string_view text, bool allow_unknown) {
    if (text.empty() || text.size() > 256) return make_error(Errc::invalid_argument, "permission: bad length");
    const std::size_t colon = text.find(':');
    Permission p;
    p.capability = std::string(text.substr(0, colon));
    if (colon != std::string_view::npos) p.scope = std::string(text.substr(colon + 1));
    if (!valid_capability(p.capability))
        return make_error(Errc::invalid_argument, "permission \"" + std::string(text) + "\": bad capability name");

    const CapabilityInfo* info = nullptr;
    for (const auto& k : known_capabilities)
        if (k.name == p.capability) info = &k;
    if (!info) {
        if (allow_unknown && (p.scope.empty() || valid_name_scope(p.scope))) return p;
        return make_error(Errc::invalid_argument, "permission \"" + std::string(text) + "\": unknown capability");
    }
    switch (info->scope) {
    case CapabilityInfo::ScopeKind::none:
        if (colon != std::string_view::npos)
            return make_error(Errc::invalid_argument, "permission \"" + std::string(text) + "\": takes no scope");
        break;
    case CapabilityInfo::ScopeKind::name:
        if (!valid_name_scope(p.scope))
            return make_error(Errc::invalid_argument, "permission \"" + std::string(text) + "\": bad scope");
        break;
    case CapabilityInfo::ScopeKind::origin: {
        auto origin = detail::parse_origin(p.scope);
        if (!origin)
            return make_error(Errc::invalid_argument,
                              "permission \"" + std::string(text) + "\": scope must be an https:// or wss:// origin");
        p.scope = *origin; // canonical form
        break;
    }
    }
    return p;
}

bool scope_matches(std::string_view granted, std::string_view requested) noexcept {
    if (granted == "*") return !requested.empty();
    if (granted.size() >= 2 && granted.substr(granted.size() - 2) == ".*") {
        const std::string_view prefix = granted.substr(0, granted.size() - 1); // keeps the '.'
        return requested.size() > prefix.size() && requested.substr(0, prefix.size()) == prefix;
    }
    return granted == requested;
}

} // namespace msix::ui
