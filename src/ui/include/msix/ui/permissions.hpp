// MSix UI — provisional permission namespace (docs/ui/UI_SECURITY.md, section 4).
//
// A permission is "<capability>[:<scope>]":
//   capability  lowercase dotted name, e.g. "app.call"
//   scope       what it applies to, e.g. "bank.transfer"; in a grant the last dotted
//               segment may be "*" ("bank.*"), and "*" alone matches every scope.
//
// Capabilities understood by msix_ui 0.1:
//   app.call:<method>        call a method registered by the host application
//   app.events:<event>       subscribe to an event emitted by the host application
//   script.call:<function>   call a function of the external scripting runtime
//   script.events:<event>    subscribe to an event emitted by the scripting runtime
//   ui.open:<view>           open another view of the same resource ("*" = any)
//   ui.focus                 take keyboard focus programmatically
//   net.connect:<origin>     network access to exactly this https origin
//   content.inline-scripts   allow inline <script> and on* attributes (CSP)
//   content.eval             allow eval()/new Function() (CSP 'unsafe-eval')
//
// This namespace is msix_ui's own until the shared permission contract is agreed
// between workstreams (docs/ui/WORKSTREAM_B.md). Nothing here is imposed on other
// MSix components.
#pragma once

#include "msix/ui/export.hpp"
#include "msix/ui/result.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace msix::ui {

namespace perm {
inline constexpr std::string_view app_call = "app.call";
inline constexpr std::string_view app_events = "app.events";
inline constexpr std::string_view script_call = "script.call";
inline constexpr std::string_view script_events = "script.events";
inline constexpr std::string_view ui_open = "ui.open";
inline constexpr std::string_view ui_focus = "ui.focus";
inline constexpr std::string_view net_connect = "net.connect";
inline constexpr std::string_view content_inline_scripts = "content.inline-scripts";
inline constexpr std::string_view content_eval = "content.eval";
} // namespace perm

struct Permission {
    std::string capability;
    std::string scope; ///< Empty for capabilities without a scope.

    std::string to_string() const { return scope.empty() ? capability : capability + ":" + scope; }
    friend bool operator==(const Permission&, const Permission&) = default;
};

/// Parses and validates one permission string. Unknown capabilities are accepted
/// syntactically only if `allow_unknown` (so newer manifests can be read); the bridge
/// never honours a capability it does not know.
MSIX_UI_API Result<Permission> parse_permission(std::string_view text, bool allow_unknown = false);

/// True if `granted_scope` (which may end in ".*" or be "*") covers `requested`.
/// `requested` is always concrete (no wildcards).
MSIX_UI_API bool scope_matches(std::string_view granted_scope, std::string_view requested) noexcept;

/// The permissions granted to one resource. Not thread-safe; owned by one view.
class PermissionSet {
public:
    PermissionSet() = default;

    /// Adds a grant; rejects malformed or unknown permissions.
    Result<void> grant(std::string_view text) {
        auto p = parse_permission(text);
        if (!p) return p.error();
        for (const auto& g : grants_)
            if (g == p.value()) return {};
        grants_.push_back(std::move(p).value());
        return {};
    }
    void grant(Permission p) { grants_.push_back(std::move(p)); }

    bool allows(std::string_view capability, std::string_view scope = {}) const noexcept {
        for (const auto& g : grants_) {
            if (g.capability != capability) continue;
            if (scope.empty() ? g.scope.empty() : scope_matches(g.scope, scope)) return true;
        }
        return false;
    }

    const std::vector<Permission>& grants() const noexcept { return grants_; }
    bool empty() const noexcept { return grants_.empty(); }

private:
    std::vector<Permission> grants_;
};

} // namespace msix::ui
