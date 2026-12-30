#include "core/bridge_session.hpp"

#include <algorithm>
#include <exception>

namespace msix::ui {

bool is_valid_bridge_name(std::string_view name) noexcept {
    if (name.empty() || name.size() > 96) return false;
    bool segment_start = true;
    for (char c : name) {
        if (c == '.') {
            if (segment_start) return false;
            segment_start = true;
            continue;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return false;
        segment_start = false;
    }
    return !segment_start;
}

bool is_valid_error_code(std::string_view code) noexcept {
    if (code.empty() || code.size() > 48) return false;
    if (!(code[0] >= 'a' && code[0] <= 'z')) return false;
    for (char c : code)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    return true;
}

namespace detail {

// ---- Responder ------------------------------------------------------------------------

namespace {

void post_completion(ResponderState& s, bool ok, json::Value&& result, BridgeError&& error) {
    if (!s.queue) return;
    s.queue->post([session = s.session, key = static_cast<std::uintptr_t>(s.key), id = s.id, ok,
                   result = std::move(result), error = std::move(error)]() mutable {
        if (auto sp = session.lock()) sp->finish(key, id, ok, std::move(result), std::move(error));
    });
}

} // namespace

bool responder_complete(ResponderState& s, bool ok, json::Value&& result, BridgeError&& error) noexcept {
    try {
        {
            std::lock_guard lock(s.m);
            if (s.done) return false;
            s.done = true;
        }
        post_completion(s, ok, std::move(result), std::move(error));
        return true;
    } catch (...) {
        return false;
    }
}

bool responder_pending(const ResponderState& s) noexcept {
    std::lock_guard lock(s.m);
    return !s.done;
}

ResponderState::~ResponderState() {
    bool dropped = false;
    {
        std::lock_guard lock(m);
        if (!done) {
            done = true;
            dropped = true;
        }
    }
    if (dropped) {
        try {
            post_completion(*this, false, nullptr,
                            BridgeError{std::string(bridge_error::handler_failed), "the handler did not answer", nullptr});
        } catch (...) {
        }
    }
}

// ---- protocol helpers -----------------------------------------------------------------

namespace {

bool valid_request_id(std::string_view id) {
    if (id.empty() || id.size() > 64) return false;
    for (char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
              c == '.' || c == ':'))
            return false;
    return true;
}

json::Value error_object(std::string_view code, std::string message, json::Value details) {
    json::Value e = json::Value::object({{"code", std::string(code)}, {"message", std::move(message)}});
    if (!details.is_null()) e.set("details", std::move(details));
    return e;
}

const SchemaPtr& schema_subscribe() {
    static const SchemaPtr s = Schema::compile_text(R"({
        "type": "object", "required": ["event"], "additionalProperties": false,
        "properties": {
            "event": {"type": "string", "minLength": 1, "maxLength": 96},
            "source": {"enum": ["app", "script"]}
        }})")
                                   .value();
    return s;
}

const SchemaPtr& schema_open() {
    static const SchemaPtr s = Schema::compile_text(R"({
        "type": "object", "required": ["view"], "additionalProperties": false,
        "properties": {
            "view": {"type": "string", "minLength": 1, "maxLength": 64},
            "params": {}
        }})")
                                   .value();
    return s;
}

const SchemaPtr& schema_script_call() {
    static const SchemaPtr s = Schema::compile_text(R"({
        "type": "object", "required": ["function"], "additionalProperties": false,
        "properties": {
            "function": {"type": "string", "minLength": 1, "maxLength": 96},
            "args": {"type": "array", "maxItems": 64}
        }})")
                                   .value();
    return s;
}

bool params_empty(const json::Value& p) { return p.is_null() || (p.is_object() && p.as_object().empty()); }

json::Value violation_details(const SchemaViolation& v) {
    return json::Value::object({{"path", v.path}, {"reason", v.message}});
}

} // namespace

// ---- BridgeSession --------------------------------------------------------------------

BridgeSession::BridgeSession(SessionIdentity identity, PermissionSet granted, const BridgeLimits& limits,
                             std::chrono::milliseconds script_timeout, SessionHooks& hooks,
                             std::shared_ptr<TaskQueue> queue)
    : identity_(std::move(identity)),
      granted_(std::move(granted)),
      limits_(limits),
      script_timeout_(script_timeout),
      hooks_(hooks),
      queue_(std::move(queue)),
      tokens_(limits.message_burst),
      last_refill_(Clock::now()),
      last_pong_(Clock::now()) {}

BridgeSession::~BridgeSession() {
    // Outstanding responders become no-ops: resolve() returns false.
    for (auto& [id, p] : pending_)
        if (auto s = p.state.lock()) {
            std::lock_guard lock(s->m);
            s->done = true;
        }
}

void BridgeSession::violation(std::string_view code, std::string_view detail, Clock::time_point now,
                              bool notify_page) {
    violations_.push_back(now);
    while (!violations_.empty() && now - violations_.front() > limits_.violation_window) violations_.pop_front();
    const bool limit = violations_.size() > limits_.max_violations && !violation_limit_reported_;
    if (limit) violation_limit_reported_ = true;
    if (notify_page && now - last_error_notice_ >= std::chrono::milliseconds(250)) {
        // Notices are themselves throttled so a flood cannot be amplified.
        last_error_notice_ = now;
        send(json::Value::object({{"v", MSIX_UI_BRIDGE_PROTOCOL_VERSION},
                                  {"type", "protocol_error"},
                                  {"error", error_object(code, std::string(detail), nullptr)}}),
             false);
    }
    hooks_.on_violation(code, detail, limit);
}

void BridgeSession::send(const json::Value& message, bool is_response) {
    std::string text = json::serialize(message);
    if (text.size() > limits_.max_outbound_bytes) {
        if (!is_response) return;
        const json::Value* id = message.find("id");
        text = json::serialize(json::Value::object(
            {{"v", MSIX_UI_BRIDGE_PROTOCOL_VERSION},
             {"type", "response"},
             {"id", id ? *id : json::Value()},
             {"ok", false},
             {"error", error_object(bridge_error::too_large, "response exceeds the outbound size limit", nullptr)}}));
    }
    hooks_.send_to_page(text);
}

void BridgeSession::respond_error(const std::string& id, std::string_view code, std::string message,
                                  json::Value details) {
    send(json::Value::object({{"v", MSIX_UI_BRIDGE_PROTOCOL_VERSION},
                              {"type", "response"},
                              {"id", id},
                              {"ok", false},
                              {"error", error_object(code, std::move(message), std::move(details))}}),
         true);
}

void BridgeSession::respond_ok(const std::string& id, json::Value result) {
    send(json::Value::object({{"v", MSIX_UI_BRIDGE_PROTOCOL_VERSION},
                              {"type", "response"},
                              {"id", id},
                              {"ok", true},
                              {"result", std::move(result)}}),
         true);
}

void BridgeSession::on_malformed(std::string_view detail, Clock::time_point now) {
    ++received_;
    violation(bridge_error::bad_message, detail, now, true);
}

void BridgeSession::on_oversized(std::size_t units, Clock::time_point now) {
    ++received_;
    violation(bridge_error::too_large, "message of " + std::to_string(units) + " UTF-16 units exceeds the size limit", now, true);
}

void BridgeSession::on_message(std::string_view text, Clock::time_point now) {
    ++received_;
    // 1. Rate (token bucket), before any parsing work.
    const double elapsed = std::max(0.0, std::chrono::duration<double>(now - last_refill_).count());
    if (now > last_refill_) last_refill_ = now;
    tokens_ = std::min(limits_.message_burst, tokens_ + elapsed * limits_.messages_per_second);
    if (tokens_ < 1.0) {
        violation(bridge_error::rate_limited, "message rate limit exceeded", now, true);
        return;
    }
    tokens_ -= 1.0;
    // 2. Size.
    if (text.size() > limits_.max_message_bytes) {
        violation(bridge_error::too_large, "message exceeds " + std::to_string(limits_.max_message_bytes) + " bytes",
                  now, true);
        return;
    }
    // 3. Strict JSON with depth limit.
    json::ParseLimits pl;
    pl.max_depth = limits_.max_json_depth;
    pl.max_string_bytes = limits_.max_message_bytes;
    auto parsed = json::parse(text, pl);
    if (!parsed) {
        violation(bridge_error::bad_message, parsed.error().message, now, true);
        return;
    }
    const json::Value& msg = parsed.value();
    if (!msg.is_object()) {
        violation(bridge_error::bad_message, "message must be a JSON object", now, true);
        return;
    }
    // 4. Envelope.
    const std::string type = msg.get_string("type");
    const json::Value* idv = msg.find("id");
    const std::string id = idv && idv->is_string() && valid_request_id(idv->as_string()) ? idv->as_string() : "";
    const json::Value* v = msg.find("v");
    if (!v || !v->is_integer() || v->as_int() != MSIX_UI_BRIDGE_PROTOCOL_VERSION) {
        if (!id.empty() && type == "request")
            respond_error(id, bridge_error::unsupported_version, "bridge protocol version 1 is required");
        else
            violation(bridge_error::unsupported_version, "bridge protocol version 1 is required", now, true);
        return;
    }
    if (type == "pong") {
        for (const auto& [k, val] : msg.as_object()) {
            (void)val;
            if (k != "v" && k != "type" && k != "seq") {
                violation(bridge_error::bad_message, "unexpected member in pong", now, false);
                return;
            }
        }
        last_pong_ = now;
        return;
    }
    if (type != "request") {
        violation(bridge_error::bad_message, "unknown message type", now, true);
        return;
    }
    for (const auto& [k, val] : msg.as_object()) {
        (void)val;
        if (k != "v" && k != "type" && k != "id" && k != "method" && k != "params") {
            if (!id.empty())
                respond_error(id, bridge_error::bad_message, "unexpected member \"" + k + "\"");
            else
                violation(bridge_error::bad_message, "unexpected member", now, true);
            return;
        }
    }
    if (id.empty()) {
        violation(bridge_error::bad_message, "request id must be 1-64 chars of [A-Za-z0-9_.:-]", now, true);
        return;
    }
    const json::Value* mv = msg.find("method");
    if (!mv || !mv->is_string() || !is_valid_bridge_name(mv->as_string())) {
        respond_error(id, bridge_error::bad_message, "method must be a dotted name");
        return;
    }
    if (pending_.count(id)) {
        respond_error(id, bridge_error::duplicate_id, "a request with this id is still pending");
        return;
    }
    if (pending_.size() >= limits_.max_pending_requests) {
        respond_error(id, bridge_error::too_many_pending, "too many pending requests");
        return;
    }
    const json::Value* params = msg.find("params");
    static const json::Value null_params;
    dispatch(id, mv->as_string(), params ? *params : null_params, now);
}

RequestInfo BridgeSession::request_info(const std::string& id, const std::string& method) const {
    return RequestInfo{identity_.view, identity_.resource_id, identity_.view_name, identity_.partition, method, id};
}

Responder BridgeSession::start(const std::string& id, std::chrono::milliseconds timeout, Clock::time_point now) {
    auto state = std::make_shared<ResponderState>();
    state->session = weak_from_this();
    state->queue = queue_;
    state->id = id;
    state->key = next_key_++;
    pending_.emplace(id, Pending{static_cast<std::uintptr_t>(state->key), now + timeout, state});
    return Responder(std::move(state));
}

void BridgeSession::dispatch(const std::string& id, const std::string& method, const json::Value& params,
                             Clock::time_point now) {
    if (method.starts_with("ui.") || method == "script.call") {
        builtin(id, method, params, now);
        return;
    }
    const auto entry = hooks_.find_method(method);
    if (!entry) {
        respond_error(id, bridge_error::unknown_method, "no such method: " + method);
        return;
    }
    if (!granted_.allows(entry->permission_capability, entry->permission_scope)) {
        respond_error(id, bridge_error::permission_denied,
                      "resource lacks permission " + entry->permission_capability + ":" + entry->permission_scope);
        return;
    }
    if (entry->options.params) {
        SchemaViolation sv;
        if (!entry->options.params->validate(params, &sv)) {
            respond_error(id, bridge_error::invalid_params, "params" + sv.path + " " + sv.message,
                          violation_details(sv));
            return;
        }
    } else if (!params_empty(params)) {
        respond_error(id, bridge_error::invalid_params, "this method takes no parameters");
        return;
    }
    Responder r = start(id, entry->options.timeout, now);
    try {
        entry->handler(request_info(id, method), params, r);
    } catch (const std::exception& e) {
        r.reject(std::string(bridge_error::handler_failed), "handler error");
        (void)e; // the exception text is not forwarded to untrusted content
    } catch (...) {
        r.reject(std::string(bridge_error::handler_failed), "handler error");
    }
}

void BridgeSession::builtin(const std::string& id, const std::string& method, const json::Value& params,
                            Clock::time_point now) {
    auto check = [&](const SchemaPtr& schema) {
        SchemaViolation sv;
        if (schema->validate(params, &sv)) return true;
        respond_error(id, bridge_error::invalid_params, "params" + sv.path + " " + sv.message, violation_details(sv));
        return false;
    };
    if (method == "ui.subscribe" || method == "ui.unsubscribe") {
        if (!check(schema_subscribe())) return;
        const std::string event = params.get_string("event");
        const std::string source = params.get_string("source", "app");
        if (!is_valid_bridge_name(event)) {
            respond_error(id, bridge_error::invalid_params, "invalid event name");
            return;
        }
        const std::string key = source + ":" + event;
        if (method == "ui.unsubscribe") {
            subscriptions_.erase(key);
            respond_ok(id, json::Value::object({{"event", event}, {"source", source}, {"subscribed", false}}));
            return;
        }
        const auto cap = source == "app" ? perm::app_events : perm::script_events;
        if (!granted_.allows(cap, event)) {
            respond_error(id, bridge_error::permission_denied,
                          "resource lacks permission " + std::string(cap) + ":" + event);
            return;
        }
        if (!subscriptions_.count(key) && subscriptions_.size() >= limits_.max_subscriptions) {
            respond_error(id, bridge_error::too_many_pending, "too many subscriptions");
            return;
        }
        subscriptions_.insert(key);
        respond_ok(id, json::Value::object({{"event", event}, {"source", source}, {"subscribed", true}}));
        return;
    }
    if (method == "ui.info") {
        if (!params_empty(params)) {
            respond_error(id, bridge_error::invalid_params, "this method takes no parameters");
            return;
        }
        json::Value perms = json::Value::array();
        for (const auto& g : granted_.grants()) perms.push(g.to_string());
        respond_ok(id, json::Value::object({{"resource", identity_.resource_id},
                                            {"view", identity_.view_name},
                                            {"protocol", MSIX_UI_BRIDGE_PROTOCOL_VERSION},
                                            {"permissions", std::move(perms)}}));
        return;
    }
    if (method == "ui.close") {
        if (!params_empty(params)) {
            respond_error(id, bridge_error::invalid_params, "this method takes no parameters");
            return;
        }
        respond_ok(id, nullptr);
        hooks_.close_self();
        return;
    }
    if (method == "ui.focus") {
        if (!granted_.allows(perm::ui_focus)) {
            respond_error(id, bridge_error::permission_denied, "resource lacks permission ui.focus");
            return;
        }
        auto r = hooks_.focus_self();
        if (!r) respond_error(id, bridge_error::unavailable, r.error().message);
        else respond_ok(id, nullptr);
        return;
    }
    if (method == "ui.open") {
        if (!check(schema_open())) return;
        const std::string view = params.get_string("view");
        if (!is_valid_bridge_name(view)) {
            respond_error(id, bridge_error::invalid_params, "invalid view name");
            return;
        }
        if (!granted_.allows(perm::ui_open, view)) {
            respond_error(id, bridge_error::permission_denied, "resource lacks permission ui.open:" + view);
            return;
        }
        static const json::Value none;
        const json::Value* p = params.find("params");
        auto r = hooks_.open_view(view, p ? *p : none);
        if (!r) respond_error(id, bridge_error::unavailable, r.error().message);
        else respond_ok(id, std::move(r).value());
        return;
    }
    if (method == "script.call") {
        if (!check(schema_script_call())) return;
        const std::string fn = params.get_string("function");
        if (!is_valid_bridge_name(fn)) {
            respond_error(id, bridge_error::invalid_params, "invalid function name");
            return;
        }
        if (!granted_.allows(perm::script_call, fn)) {
            respond_error(id, bridge_error::permission_denied, "resource lacks permission script.call:" + fn);
            return;
        }
        const std::shared_ptr<ScriptBridge> bridge = hooks_.script_bridge();
        if (!bridge) {
            respond_error(id, bridge_error::unavailable, "no scripting runtime is attached");
            return;
        }
        const json::Value* args = params.find("args");
        static const json::Value empty_args = json::Value::array();
        Responder r = start(id, script_timeout_, now);
        try {
            bridge->call(request_info(id, method), fn, args ? *args : empty_args, r);
        } catch (...) {
            r.reject(std::string(bridge_error::handler_failed), "script bridge error");
        }
        return;
    }
    respond_error(id, bridge_error::unknown_method, "no such method: " + method);
}

void BridgeSession::finish(std::uintptr_t key, const std::string& id, bool ok, json::Value&& result,
                           BridgeError&& error) {
    const auto it = pending_.find(id);
    if (it == pending_.end() || it->second.key != key) return; // timed out, reset or stale
    pending_.erase(it);
    if (ok) {
        respond_ok(id, std::move(result));
        return;
    }
    if (!is_valid_error_code(error.code)) {
        error.code = std::string(bridge_error::handler_failed);
        error.message = "handler error";
        error.details = nullptr;
    }
    respond_error(id, error.code, std::move(error.message), std::move(error.details));
}

void BridgeSession::poll(Clock::time_point now) {
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (now < it->second.deadline) {
            ++it;
            continue;
        }
        bool expire = true;
        if (auto s = it->second.state.lock()) {
            std::lock_guard lock(s->m);
            if (s->done) expire = false; // completion already queued; let finish() deliver it
            else s->done = true;
        }
        // A destroyed state already queued "handler_failed"; we answer with timeout instead.
        if (!expire) {
            ++it;
            continue;
        }
        const std::string id = it->first;
        it = pending_.erase(it);
        respond_error(id, bridge_error::timeout, "the application did not answer in time");
    }
}

bool BridgeSession::deliver_event(EventSource source, std::string_view name, const json::Value& data) {
    const std::string key = std::string(source == EventSource::app ? "app:" : "script:") + std::string(name);
    if (!subscriptions_.count(key)) return false;
    const std::string text = json::serialize(json::Value::object({{"v", MSIX_UI_BRIDGE_PROTOCOL_VERSION},
                                                                  {"type", "event"},
                                                                  {"source", source == EventSource::app ? "app" : "script"},
                                                                  {"event", std::string(name)},
                                                                  {"data", data}}));
    if (text.size() > limits_.max_outbound_bytes) return false;
    hooks_.send_to_page(text);
    return true;
}

void BridgeSession::send_ping(std::uint64_t seq, Clock::time_point now) {
    (void)now;
    hooks_.send_to_page(json::serialize(json::Value::object(
        {{"v", MSIX_UI_BRIDGE_PROTOCOL_VERSION}, {"type", "ping"}, {"seq", static_cast<std::int64_t>(seq)}})));
}

void BridgeSession::reset(std::string_view code, Clock::time_point now, bool recovery) {
    std::vector<std::string> ids;
    for (auto& [id, p] : pending_) {
        if (auto s = p.state.lock()) {
            std::lock_guard lock(s->m);
            s->done = true;
        }
        ids.push_back(id);
    }
    pending_.clear();
    subscriptions_.clear();
    last_pong_ = now;
    if (recovery) {
        violations_.clear();
        violation_limit_reported_ = false;
        tokens_ = limits_.message_burst;
        last_refill_ = now;
    }
    // The page that sent these requests is gone; the answers are dropped by the engine
    // if no page is listening, or reach the reloaded page, whose SDK ignores unknown ids.
    for (const auto& id : ids) respond_error(id, code, "the view was reset");
}

} // namespace detail
} // namespace msix::ui
