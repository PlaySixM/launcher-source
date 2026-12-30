#include "core/registry.hpp"

#include "msix/ui/permissions.hpp"

namespace msix::ui::detail {

Result<void> MethodRegistry::add(std::string name, MethodOptions options, MethodHandler handler,
                                 const BridgeLimits& limits) {
    if (!is_valid_bridge_name(name)) return make_error(Errc::invalid_argument, "invalid method name \"" + name + "\"");
    if (name.starts_with("ui.") || name.starts_with("script.") || name.starts_with("msix."))
        return make_error(Errc::invalid_argument, "method namespace is reserved: " + name);
    if (!handler) return make_error(Errc::invalid_argument, "handler is empty");
    if (methods_.count(name)) return make_error(Errc::already_exists, "method already registered: " + name);
    if (options.timeout.count() <= 0 || options.timeout > limits.max_timeout)
        return make_error(Errc::invalid_argument, "timeout must be in (0, max_timeout]");
    auto entry = std::make_shared<MethodEntry>();
    if (options.permission.empty()) {
        entry->permission_capability = std::string(perm::app_call);
        entry->permission_scope = name;
    } else {
        auto p = parse_permission(options.permission);
        if (!p) return p.error();
        if (p.value().scope.find('*') != std::string::npos)
            return make_error(Errc::invalid_argument, "a required permission cannot contain a wildcard");
        entry->permission_capability = p.value().capability;
        entry->permission_scope = p.value().scope;
    }
    entry->name = name;
    entry->options = std::move(options);
    entry->handler = std::move(handler);
    methods_.emplace(std::move(name), std::move(entry));
    return {};
}

Result<void> MethodRegistry::remove(std::string_view name) {
    const auto it = methods_.find(name);
    if (it == methods_.end()) return make_error(Errc::not_found);
    methods_.erase(it);
    return {};
}

std::shared_ptr<const MethodEntry> MethodRegistry::find(std::string_view name) const {
    const auto it = methods_.find(name);
    return it == methods_.end() ? nullptr : it->second;
}

} // namespace msix::ui::detail
