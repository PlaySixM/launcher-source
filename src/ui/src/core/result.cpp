#include "msix/ui/export.hpp"
#include "msix/ui/host.hpp"
#include "msix/ui/json.hpp"
#include "msix/ui/result.hpp"

namespace msix::ui {

ApiVersion library_version() noexcept {
    return {MSIX_UI_VERSION_MAJOR, MSIX_UI_VERSION_MINOR, MSIX_UI_VERSION_PATCH};
}

const char* to_string(Errc code) noexcept {
    switch (code) {
    case Errc::invalid_argument: return "invalid_argument";
    case Errc::invalid_state: return "invalid_state";
    case Errc::not_found: return "not_found";
    case Errc::already_exists: return "already_exists";
    case Errc::unsupported: return "unsupported";
    case Errc::limit_exceeded: return "limit_exceeded";
    case Errc::permission_denied: return "permission_denied";
    case Errc::io_error: return "io_error";
    case Errc::parse_error: return "parse_error";
    case Errc::engine_unavailable: return "engine_unavailable";
    case Errc::engine_failed: return "engine_failed";
    case Errc::timeout: return "timeout";
    case Errc::closed: return "closed";
    case Errc::internal: return "internal";
    }
    return "unknown";
}

const char* to_string(ViewState s) noexcept {
    switch (s) {
    case ViewState::creating: return "creating";
    case ViewState::loading: return "loading";
    case ViewState::ready: return "ready";
    case ViewState::recovering: return "recovering";
    case ViewState::failed: return "failed";
    case ViewState::closed: return "closed";
    }
    return "unknown";
}

const char* to_string(FailureKind k) noexcept {
    switch (k) {
    case FailureKind::browser_process_exited: return "browser_process_exited";
    case FailureKind::render_process_exited: return "render_process_exited";
    case FailureKind::render_process_unresponsive: return "render_process_unresponsive";
    case FailureKind::watchdog_timeout: return "watchdog_timeout";
    case FailureKind::navigation_failed: return "navigation_failed";
    case FailureKind::too_many_violations: return "too_many_violations";
    case FailureKind::creation_failed: return "creation_failed";
    }
    return "unknown";
}

namespace json {
const char* to_string(Type t) noexcept {
    switch (t) {
    case Type::null: return "null";
    case Type::boolean: return "boolean";
    case Type::number: return "number";
    case Type::string: return "string";
    case Type::array: return "array";
    case Type::object: return "object";
    }
    return "unknown";
}
} // namespace json

} // namespace msix::ui
