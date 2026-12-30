// MSix UI — native side of the JavaScript bridge: application methods, responders,
// structured errors, limits and the scripting-runtime adapter.
//
// Pages never call native code directly. A page sends a JSON request naming a method;
// msix_ui checks the message size, rate, shape, the sender's origin, the resource's
// permission for that method and the parameters' schema, and only then invokes the
// handler the host application registered. Handlers answer through a Responder, now
// or later, from any thread. The protocol is specified in docs/ui/BRIDGE_PROTOCOL.md.
#pragma once

#include "msix/ui/export.hpp"
#include "msix/ui/json.hpp"
#include "msix/ui/schema.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace msix::ui {

/// Identifies one UI view (one browser instance) inside a Host. Never reused.
using ViewId = std::uint32_t;
inline constexpr ViewId invalid_view = 0;

/// Error codes the bridge itself produces (BRIDGE_PROTOCOL.md section 6).
namespace bridge_error {
inline constexpr std::string_view bad_message = "bad_message";         ///< Not valid JSON / wrong shape.
inline constexpr std::string_view unsupported_version = "unsupported_version";
inline constexpr std::string_view too_large = "too_large";             ///< Message over the size limit.
inline constexpr std::string_view rate_limited = "rate_limited";
inline constexpr std::string_view too_many_pending = "too_many_pending";
inline constexpr std::string_view duplicate_id = "duplicate_id";
inline constexpr std::string_view unknown_method = "unknown_method";
inline constexpr std::string_view permission_denied = "permission_denied";
inline constexpr std::string_view invalid_params = "invalid_params";
inline constexpr std::string_view timeout = "timeout";
inline constexpr std::string_view handler_failed = "handler_failed";   ///< Handler threw or dropped the responder.
inline constexpr std::string_view unavailable = "unavailable";         ///< No script runtime / view closing.
inline constexpr std::string_view view_reset = "view_reset";           ///< Browser failure recovery.
} // namespace bridge_error

/// A structured error returned to JavaScript. Application handlers may use their own
/// codes (lowercase [a-z0-9_], 1-48 chars, e.g. "insufficient_funds"); invalid codes
/// are replaced by "handler_failed".
struct BridgeError {
    std::string code;
    std::string message;
    json::Value details; ///< Optional structured data (null = omitted).
};

/// Who sent a request.
struct RequestInfo {
    ViewId view = invalid_view;
    std::string resource_id; ///< Resource that owns the view (its origin).
    std::string view_name;
    std::string partition;   ///< Server/session partition the view belongs to.
    std::string method;
    std::string request_id;  ///< Chosen by the page; unique among its pending requests.
};

namespace detail {
struct ResponderState;
MSIX_UI_API bool responder_complete(ResponderState& s, bool ok, json::Value&& result, BridgeError&& error) noexcept;
MSIX_UI_API bool responder_pending(const ResponderState& s) noexcept;
} // namespace detail

/// Completes one request. Copyable; all copies refer to the same request. The first
/// resolve()/reject() wins and later calls return false, as do calls after the request
/// timed out or its view was closed or reset. Thread-safe: may be called from any thread;
/// the answer is delivered on the host's UI thread. If every copy is destroyed without
/// an answer the page receives "handler_failed".
class Responder {
public:
    Responder() = default;
    explicit Responder(std::shared_ptr<detail::ResponderState> s) noexcept : s_(std::move(s)) {}

    bool resolve(json::Value result = nullptr) const {
        return s_ && detail::responder_complete(*s_, true, std::move(result), {});
    }
    bool reject(BridgeError error) const {
        return s_ && detail::responder_complete(*s_, false, nullptr, std::move(error));
    }
    bool reject(std::string code, std::string message, json::Value details = nullptr) const {
        return reject(BridgeError{std::move(code), std::move(message), std::move(details)});
    }
    /// True until answered, timed out or cancelled.
    bool pending() const { return s_ && detail::responder_pending(*s_); }

private:
    std::shared_ptr<detail::ResponderState> s_;
};

/// Handler for an application method. Runs on the host's UI thread. `params` has
/// already passed the method's schema. Exceptions become "handler_failed".
using MethodHandler = std::function<void(const RequestInfo& request, const json::Value& params, Responder responder)>;

struct MethodOptions {
    /// Parameter schema. Null: params must be absent, null or an empty object.
    SchemaPtr params;
    /// Time the handler has to answer before the page receives "timeout".
    std::chrono::milliseconds timeout{10000};
    /// Permission required. Empty: "app.call:<method name>".
    std::string permission;
};

/// Adapter to an external scripting runtime (MSix scripting, Assignment 004). msix_ui
/// routes `script.call` requests and script event subscriptions through it; the
/// runtime never sees raw page messages. Called on the host's UI thread.
class ScriptBridge {
public:
    virtual ~ScriptBridge() = default;
    /// Invoke `function` with `args` (a JSON array). Permission "script.call:<function>"
    /// has already been checked; validating args is the runtime's job.
    virtual void call(const RequestInfo& request, std::string_view function, const json::Value& args,
                      Responder responder) = 0;
};

/// Bridge limits, per view unless noted. Defaults suit interactive UIs.
struct BridgeLimits {
    std::size_t max_message_bytes = 64 * 1024;       ///< Page -> native, UTF-8 bytes.
    std::size_t max_outbound_bytes = 1024 * 1024;    ///< Native -> page (responses, events).
    std::size_t max_json_depth = 32;
    std::size_t max_pending_requests = 64;
    std::size_t max_subscriptions = 128;
    double messages_per_second = 200;                ///< Token-bucket refill rate.
    double message_burst = 400;                      ///< Token-bucket capacity.
    /// Protocol violations (malformed, oversized, rate-limited, wrong origin) tolerated
    /// within `violation_window` before the view is reset as misbehaving.
    std::size_t max_violations = 64;
    std::chrono::milliseconds violation_window{10000};
    std::chrono::milliseconds max_timeout{60000};    ///< Upper bound for MethodOptions::timeout.
};

/// True for a valid method or event name: dotted segments of [A-Za-z0-9_-], 1-96 chars.
MSIX_UI_API bool is_valid_bridge_name(std::string_view name) noexcept;
/// True for a valid application error code: [a-z][a-z0-9_-]{0,47} (hyphens: the scripting
/// runtime's codes, such as "invalid-argument", pass through unchanged).
MSIX_UI_API bool is_valid_error_code(std::string_view code) noexcept;

} // namespace msix::ui
