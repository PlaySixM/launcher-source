// Application methods registered by the host (Host::register_method).
#pragma once

#include "msix/ui/bridge.hpp"
#include "msix/ui/result.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace msix::ui::detail {

struct MethodEntry {
    std::string name;
    MethodOptions options;
    MethodHandler handler;
    std::string permission_capability; ///< e.g. "app.call"
    std::string permission_scope;      ///< e.g. "bank.transfer"
};

class MethodRegistry {
public:
    Result<void> add(std::string name, MethodOptions options, MethodHandler handler, const BridgeLimits& limits);
    Result<void> remove(std::string_view name);
    /// Shared ownership so a handler may unregister its own method while running.
    std::shared_ptr<const MethodEntry> find(std::string_view name) const;
    std::size_t size() const { return methods_.size(); }

private:
    std::map<std::string, std::shared_ptr<const MethodEntry>, std::less<>> methods_;
};

} // namespace msix::ui::detail
