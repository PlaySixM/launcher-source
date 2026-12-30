// One view's end of the JavaScript bridge: protocol parsing, limits, permission and
// schema checks, request tracking, timeouts, subscriptions and heartbeats.
// Engine-independent: the Host feeds it page messages and sends what it produces, so
// the whole protocol is unit-tested without a browser.
#pragma once

#include "core/registry.hpp"
#include "core/task_queue.hpp"
#include "msix/ui/bridge.hpp"
#include "msix/ui/json.hpp"
#include "msix/ui/permissions.hpp"

#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace msix::ui::detail {

using Clock = std::chrono::steady_clock;

enum class EventSource : std::uint8_t { app, script };

/// Callbacks into the Host. All are called on the UI thread.
class SessionHooks {
public:
    virtual ~SessionHooks() = default;
    /// Deliver a JSON message (already serialized) to the page.
    virtual void send_to_page(const std::string& json) = 0;
    /// A protocol violation. `limit_reached` is true once, when the violation budget is spent.
    virtual void on_violation(std::string_view code, std::string_view detail, bool limit_reached) = 0;
    virtual std::shared_ptr<const MethodEntry> find_method(std::string_view name) = 0;
    /// Shared ownership: the bridge stays alive for the duration of a call even if the
    /// application replaces it meanwhile (audit R-L6).
    virtual std::shared_ptr<ScriptBridge> script_bridge() = 0;
    /// ui.open: permission already checked. Returns the result object for the page.
    virtual Result<json::Value> open_view(std::string_view view_name, const json::Value& params) = 0;
    /// ui.close: close this view (called after the response is sent).
    virtual void close_self() = 0;
    /// ui.focus: permission already checked.
    virtual Result<void> focus_self() = 0;
};

struct SessionIdentity {
    ViewId view = invalid_view;
    std::string resource_id;
    std::string view_name;
    std::string partition;
};

class BridgeSession;

} // namespace msix::ui::detail

namespace msix::ui::detail {

struct ResponderState {
    mutable std::mutex m;
    bool done = false;
    std::uint64_t key = 0; ///< Unique per session; matches completions to requests (audit R-M7).
    std::weak_ptr<BridgeSession> session;
    std::shared_ptr<TaskQueue> queue;
    std::string id;
    ~ResponderState();
};

class BridgeSession : public std::enable_shared_from_this<BridgeSession> {
public:
    BridgeSession(SessionIdentity identity, PermissionSet granted, const BridgeLimits& limits,
                  std::chrono::milliseconds script_timeout, SessionHooks& hooks, std::shared_ptr<TaskQueue> queue);
    ~BridgeSession();
    BridgeSession(const BridgeSession&) = delete;
    BridgeSession& operator=(const BridgeSession&) = delete;

    /// A message posted by the page (UTF-8 text).
    void on_message(std::string_view text, Clock::time_point now);
    /// The page's message could not be converted to UTF-8 (unpaired surrogates) or was
    /// not a string: counted as a violation.
    void on_malformed(std::string_view detail, Clock::time_point now);
    /// The engine refused to convert an oversized message (audit R-H5): a violation.
    void on_oversized(std::size_t units, Clock::time_point now);
    /// Expires requests whose handler did not answer in time.
    void poll(Clock::time_point now);
    /// Sends an event if the page subscribed to it. Returns true if sent.
    bool deliver_event(EventSource source, std::string_view name, const json::Value& data);
    /// Heartbeat: sends a ping; the bootstrap script answers with a pong.
    void send_ping(std::uint64_t seq, Clock::time_point now);
    /// Time of the last pong (or of creation/reset when none arrived yet).
    Clock::time_point last_pong() const noexcept { return last_pong_; }
    /// Restarts the liveness clock (a new document finished loading).
    void touch_liveness(Clock::time_point now) noexcept { last_pong_ = now; }
    /// Fails every pending request with `code`, drops subscriptions (page reload or
    /// browser failure). The session stays usable for the next page.
    /// Voids the page's requests and subscriptions (a new document, or a reset). Only a
    /// host-initiated recovery (`recovery = true`, itself limited by RecoveryPolicy) refills the
    /// message budget and clears the violation history: a page that reloads itself must not
    /// get a fresh budget (audit B002 M1).
    void reset(std::string_view code, Clock::time_point now, bool recovery = false);

    /// Completion from a Responder (on the UI thread).
    void finish(std::uintptr_t key, const std::string& id, bool ok, json::Value&& result, BridgeError&& error);

    std::size_t pending_count() const noexcept { return pending_.size(); }
    std::size_t subscription_count() const noexcept { return subscriptions_.size(); }
    const PermissionSet& permissions() const noexcept { return granted_; }
    const SessionIdentity& identity() const noexcept { return identity_; }
    std::uint64_t messages_received() const noexcept { return received_; }

private:
    struct Pending {
        std::uintptr_t key;
        Clock::time_point deadline;
        std::weak_ptr<ResponderState> state;
    };

    void violation(std::string_view code, std::string_view detail, Clock::time_point now, bool notify_page);
    void send(const json::Value& message, bool is_response);
    void respond_error(const std::string& id, std::string_view code, std::string message, json::Value details = nullptr);
    void respond_ok(const std::string& id, json::Value result);
    Responder start(const std::string& id, std::chrono::milliseconds timeout, Clock::time_point now);
    void dispatch(const std::string& id, const std::string& method, const json::Value& params, Clock::time_point now);
    void builtin(const std::string& id, const std::string& method, const json::Value& params, Clock::time_point now);
    RequestInfo request_info(const std::string& id, const std::string& method) const;

    SessionIdentity identity_;
    PermissionSet granted_;
    BridgeLimits limits_;
    std::chrono::milliseconds script_timeout_;
    SessionHooks& hooks_;
    std::shared_ptr<TaskQueue> queue_;

    std::map<std::string, Pending, std::less<>> pending_;
    std::set<std::string, std::less<>> subscriptions_; // "app:<name>" / "script:<name>"
    double tokens_;
    Clock::time_point last_refill_;
    std::deque<Clock::time_point> violations_;
    bool violation_limit_reported_ = false;
    Clock::time_point last_error_notice_{};
    Clock::time_point last_pong_;
    std::uint64_t received_ = 0;
    std::uint64_t next_key_ = 1;
};

} // namespace msix::ui::detail
