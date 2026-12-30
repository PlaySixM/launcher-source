// Bridge protocol tests without a browser: the session is fed page messages directly.
#include "test_framework.hpp"

#include "core/bridge_session.hpp"
#include "msix/ui/host.hpp"

#include <chrono>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace msix::ui;
using namespace msix::ui::detail;
using namespace std::chrono_literals;

namespace {

struct FakeHooks final : SessionHooks {
    std::vector<json::Value> sent;
    std::vector<std::string> violations;
    bool limit_reached = false;
    MethodRegistry registry;
    BridgeLimits limits;
    std::shared_ptr<ScriptBridge> script;
    int closes = 0;
    int focuses = 0;

    void send_to_page(const std::string& text) override { sent.push_back(json::parse(text).value()); }
    void on_violation(std::string_view code, std::string_view, bool limit) override {
        violations.emplace_back(code);
        limit_reached = limit_reached || limit;
    }
    std::shared_ptr<const MethodEntry> find_method(std::string_view name) override { return registry.find(name); }
    std::shared_ptr<ScriptBridge> script_bridge() override { return script; }
    Result<json::Value> open_view(std::string_view view, const json::Value&) override {
        return json::Value::object({{"opened", std::string(view)}});
    }
    void close_self() override { ++closes; }
    Result<void> focus_self() override {
        ++focuses;
        return {};
    }

    const json::Value& last() const { return sent.back(); }
};

struct Fixture {
    FakeHooks hooks;
    std::shared_ptr<TaskQueue> queue = std::make_shared<TaskQueue>();
    std::shared_ptr<BridgeSession> session;
    Clock::time_point now = Clock::now();

    explicit Fixture(std::initializer_list<const char*> grants, BridgeLimits limits = {}) {
        hooks.limits = limits;
        PermissionSet p;
        for (const char* g : grants)
            if (!p.grant(g)) throw msix::test::Failure(__FILE__, __LINE__, std::string("bad grant ") + g);
        session = std::make_shared<BridgeSession>(SessionIdentity{7, "shop", "main", "srv1"}, std::move(p), limits,
                                                  std::chrono::milliseconds(1000), hooks, queue);
    }
    void send(const std::string& text) {
        session->on_message(text, now);
        queue->run_pending();
    }
    void request(const std::string& id, const std::string& method, const std::string& params = "null") {
        send(R"({"v":1,"type":"request","id":")" + id + R"(","method":")" + method + R"(","params":)" + params + "}");
    }
    void add(const char* name, MethodHandler h, const char* schema = nullptr, std::chrono::milliseconds timeout = 1000ms) {
        MethodOptions o;
        o.timeout = timeout;
        if (schema) o.params = Schema::compile_text(schema).value();
        if (!hooks.registry.add(name, std::move(o), std::move(h), hooks.limits))
            throw msix::test::Failure(__FILE__, __LINE__, "register failed");
    }
};

std::string error_code(const json::Value& m) {
    const json::Value* e = m.find("error");
    return e ? e->get_string("code") : std::string();
}

} // namespace

MSIX_TEST(bridge_request_reaches_handler_and_resolves) {
    Fixture f({"app.call:shop.*"});
    RequestInfo seen;
    f.add("shop.buy", [&](const RequestInfo& r, const json::Value& p, Responder resp) {
        seen = r;
        resp.resolve(json::Value::object({{"bought", p.get_string("item")}}));
    }, R"({"type":"object","required":["item"],"properties":{"item":{"type":"string"}}})");
    f.request("r1", "shop.buy", R"({"item":"apple"})");
    CHECK_EQ(seen.view, ViewId(7));
    CHECK_EQ(seen.resource_id, std::string("shop"));
    CHECK_EQ(seen.partition, std::string("srv1"));
    CHECK_EQ(seen.request_id, std::string("r1"));
    CHECK_EQ(f.hooks.sent.size(), std::size_t(1));
    CHECK_EQ(f.hooks.last().get_string("type"), std::string("response"));
    CHECK_EQ(f.hooks.last().get_string("id"), std::string("r1"));
    CHECK(f.hooks.last().get_bool("ok"));
    CHECK_EQ(f.hooks.last().find("result")->get_string("bought"), std::string("apple"));
    CHECK_EQ(f.session->pending_count(), std::size_t(0));
}

MSIX_TEST(bridge_enforces_permissions_and_unknown_methods) {
    Fixture f({"app.call:shop.list"});
    int calls = 0;
    f.add("shop.list", [&](const RequestInfo&, const json::Value&, Responder r) { ++calls; r.resolve(); });
    f.add("bank.transfer", [&](const RequestInfo&, const json::Value&, Responder r) { ++calls; r.resolve(); });
    f.request("a", "bank.transfer");
    CHECK_EQ(error_code(f.hooks.last()), std::string("permission_denied"));
    f.request("b", "shop.missing");
    CHECK_EQ(error_code(f.hooks.last()), std::string("unknown_method"));
    f.request("c", "shop.list");
    CHECK(f.hooks.last().get_bool("ok"));
    CHECK_EQ(calls, 1);
}

MSIX_TEST(bridge_validates_params_with_schema) {
    Fixture f({"app.call:*"});
    int calls = 0;
    f.add("bank.transfer", [&](const RequestInfo&, const json::Value&, Responder r) { ++calls; r.resolve(); },
          R"({"type":"object","required":["amount"],"additionalProperties":false,
              "properties":{"amount":{"type":"integer","minimum":1}}})");
    f.add("bank.balance", [&](const RequestInfo&, const json::Value&, Responder r) { ++calls; r.resolve(); });
    f.request("1", "bank.transfer", R"({"amount":-5})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("invalid_params"));
    CHECK_EQ(f.hooks.last().find("error")->find("details")->get_string("path"), std::string("/amount"));
    f.request("2", "bank.transfer", R"({"amount":5,"to":"me"})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("invalid_params"));
    f.request("3", "bank.balance", R"({"x":1})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("invalid_params"));
    f.request("4", "bank.balance", R"({})");
    CHECK(f.hooks.last().get_bool("ok"));
    CHECK_EQ(calls, 1);
}

MSIX_TEST(bridge_rejects_malformed_messages) {
    Fixture f({"app.call:*"});
    const char* bad[] = {
        "not json", "[]", "\"str\"", R"({"v":1,"type":"request"})", R"({"v":1,"type":"bogus","id":"x"})",
        R"({"type":"request","id":"x","method":"a.b"})", R"({"v":2,"type":"request","id":"x","method":"a.b"})",
        R"({"v":1,"type":"request","id":"bad id!","method":"a.b"})", R"({"v":1,"type":"request","id":"","method":"a"})",
    };
    for (const char* b : bad) f.send(b);
    CHECK(f.hooks.violations.size() >= std::size_t(7));
    f.request("x", "a..b");
    CHECK_EQ(error_code(f.hooks.last()), std::string("bad_message"));
    f.send(R"({"v":1,"type":"request","id":"y","method":"a.b","extra":1})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("bad_message"));
    f.send(R"({"v":2,"type":"request","id":"z","method":"a.b"})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("unsupported_version"));
    CHECK_EQ(f.session->pending_count(), std::size_t(0));
}

MSIX_TEST(bridge_enforces_size_and_depth_limits) {
    BridgeLimits lim;
    lim.max_message_bytes = 256;
    lim.max_json_depth = 4;
    Fixture f({"app.call:*"}, lim);
    f.add("a.b", [](const RequestInfo&, const json::Value&, Responder r) { r.resolve(); },
          R"({"type":"object"})");
    f.request("1", "a.b", R"({"s":")" + std::string(300, 'x') + R"("})");
    CHECK_EQ(f.hooks.violations.back(), std::string("too_large"));
    f.request("2", "a.b", R"({"a":{"b":{"c":{"d":{"e":1}}}}})");
    CHECK_EQ(f.hooks.violations.back(), std::string("bad_message"));
}

MSIX_TEST(bridge_rate_limits_and_reports_violation_budget) {
    BridgeLimits lim;
    lim.messages_per_second = 10;
    lim.message_burst = 5;
    lim.max_violations = 3;
    Fixture f({"app.call:*"}, lim);
    int calls = 0;
    f.add("a.b", [&](const RequestInfo&, const json::Value&, Responder r) { ++calls; r.resolve(); });
    for (int i = 0; i < 20; ++i) f.request("r" + std::to_string(i), "a.b");
    CHECK_EQ(calls, 5);
    CHECK(f.hooks.limit_reached);
    // Tokens refill over time.
    f.now += 1s;
    f.request("later", "a.b");
    CHECK_EQ(calls, 6);
}

MSIX_TEST(bridge_duplicate_ids_and_pending_limit) {
    BridgeLimits lim;
    lim.max_pending_requests = 2;
    Fixture f({"app.call:*"}, lim);
    std::vector<Responder> held;
    f.add("slow.op", [&](const RequestInfo&, const json::Value&, Responder r) { held.push_back(r); });
    f.request("1", "slow.op");
    f.request("1", "slow.op");
    CHECK_EQ(error_code(f.hooks.last()), std::string("duplicate_id"));
    f.request("2", "slow.op");
    f.request("3", "slow.op");
    CHECK_EQ(error_code(f.hooks.last()), std::string("too_many_pending"));
    held[0].resolve(1);
    f.queue->run_pending();
    CHECK(f.hooks.last().get_bool("ok"));
    CHECK_EQ(f.session->pending_count(), std::size_t(1));
}

MSIX_TEST(bridge_times_out_slow_handlers) {
    Fixture f({"app.call:*"});
    Responder kept;
    f.add("slow.op", [&](const RequestInfo&, const json::Value&, Responder r) { kept = r; }, nullptr, 100ms);
    f.request("t", "slow.op");
    CHECK(kept.pending());
    f.session->poll(f.now + 50ms);
    CHECK_EQ(f.hooks.sent.size(), std::size_t(0));
    f.session->poll(f.now + 150ms);
    CHECK_EQ(error_code(f.hooks.last()), std::string("timeout"));
    CHECK(!kept.pending());
    CHECK(!kept.resolve(1)); // too late
    f.queue->run_pending();
    CHECK_EQ(f.hooks.sent.size(), std::size_t(1));
}

MSIX_TEST(bridge_responder_from_another_thread_and_dropped_responder) {
    Fixture f({"app.call:*"});
    f.add("async.op", [&](const RequestInfo&, const json::Value&, Responder r) {
        std::thread([r] { r.resolve("done"); }).join();
    });
    f.add("drop.op", [&](const RequestInfo&, const json::Value&, Responder) {});
    f.add("throw.op", [&](const RequestInfo&, const json::Value&, Responder) { throw std::runtime_error("secret"); });
    f.add("badcode.op", [&](const RequestInfo&, const json::Value&, Responder r) { r.reject("Bad Code!", "x"); });
    f.add("appcode.op", [&](const RequestInfo&, const json::Value&, Responder r) {
        r.reject("insufficient_funds", "not enough money", json::Value::object({{"balance", 5}}));
    });
    f.request("a", "async.op");
    CHECK_EQ(f.hooks.last().get_string("result"), std::string("done"));
    f.request("b", "drop.op");
    CHECK_EQ(error_code(f.hooks.last()), std::string("handler_failed"));
    f.request("c", "throw.op");
    CHECK_EQ(error_code(f.hooks.last()), std::string("handler_failed"));
    CHECK(json::serialize(f.hooks.last()).find("secret") == std::string::npos);
    f.request("d", "badcode.op");
    CHECK_EQ(error_code(f.hooks.last()), std::string("handler_failed"));
    f.request("e", "appcode.op");
    CHECK_EQ(error_code(f.hooks.last()), std::string("insufficient_funds"));
    CHECK_EQ(f.hooks.last().find("error")->find("details")->get_int("balance"), std::int64_t(5));
}

MSIX_TEST(bridge_subscriptions_require_permission) {
    Fixture f({"app.events:wallet.*"});
    f.request("1", "ui.subscribe", R"({"event":"wallet.changed"})");
    CHECK(f.hooks.last().get_bool("ok"));
    f.request("2", "ui.subscribe", R"({"event":"admin.secrets"})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("permission_denied"));
    f.request("3", "ui.subscribe", R"({"event":"wallet.changed","source":"script"})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("permission_denied"));
    f.request("4", "ui.subscribe", R"({"event":"x","bogus":1})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("invalid_params"));
    const std::size_t before = f.hooks.sent.size();
    CHECK(f.session->deliver_event(EventSource::app, "wallet.changed", json::Value::object({{"cash", 10}})));
    CHECK(!f.session->deliver_event(EventSource::app, "admin.secrets", nullptr));
    CHECK(!f.session->deliver_event(EventSource::script, "wallet.changed", nullptr));
    CHECK_EQ(f.hooks.sent.size(), before + 1);
    CHECK_EQ(f.hooks.last().get_string("type"), std::string("event"));
    CHECK_EQ(f.hooks.last().find("data")->get_int("cash"), std::int64_t(10));
    f.request("5", "ui.unsubscribe", R"({"event":"wallet.changed"})");
    CHECK(!f.session->deliver_event(EventSource::app, "wallet.changed", nullptr));
}

MSIX_TEST(bridge_builtins_open_close_focus_info) {
    Fixture f({"ui.open:details", "app.call:shop.*"});
    f.request("1", "ui.open", R"({"view":"details","params":{"id":3}})");
    CHECK_EQ(f.hooks.last().find("result")->get_string("opened"), std::string("details"));
    f.request("2", "ui.open", R"({"view":"admin"})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("permission_denied"));
    f.request("3", "ui.focus");
    CHECK_EQ(error_code(f.hooks.last()), std::string("permission_denied"));
    CHECK_EQ(f.hooks.focuses, 0);
    f.request("4", "ui.info");
    CHECK_EQ(f.hooks.last().find("result")->get_string("resource"), std::string("shop"));
    CHECK_EQ(f.hooks.last().find("result")->find("permissions")->as_array().size(), std::size_t(2));
    f.request("5", "ui.close");
    CHECK(f.hooks.last().get_bool("ok"));
    CHECK_EQ(f.hooks.closes, 1);
    f.request("6", "ui.nonexistent");
    CHECK_EQ(error_code(f.hooks.last()), std::string("unknown_method"));
}

namespace {
struct EchoScript final : ScriptBridge {
    std::string last_fn;
    void call(const RequestInfo&, std::string_view fn, const json::Value& args, Responder r) override {
        last_fn = std::string(fn);
        r.resolve(args);
    }
};
} // namespace

MSIX_TEST(bridge_script_calls_are_permissioned_and_routed) {
    Fixture f({"script.call:jobs.*"});
    f.request("1", "script.call", R"({"function":"jobs.list","args":[1,2]})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("unavailable"));
    auto script = std::make_shared<EchoScript>();
    f.hooks.script = script;
    f.request("2", "script.call", R"({"function":"jobs.list","args":[1,2]})");
    CHECK(f.hooks.last().get_bool("ok"));
    CHECK_EQ(f.hooks.last().find("result")->as_array().size(), std::size_t(2));
    CHECK_EQ(script->last_fn, std::string("jobs.list"));
    f.request("3", "script.call", R"({"function":"admin.kick","args":[]})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("permission_denied"));
    f.request("4", "script.call", R"({"function":"jobs.list","args":"x"})");
    CHECK_EQ(error_code(f.hooks.last()), std::string("invalid_params"));
}

MSIX_TEST(bridge_reset_fails_pending_and_clears_subscriptions) {
    Fixture f({"app.call:*", "app.events:*"});
    Responder kept;
    f.add("slow.op", [&](const RequestInfo&, const json::Value&, Responder r) { kept = r; });
    f.request("1", "slow.op");
    f.request("2", "ui.subscribe", R"({"event":"e.x"})");
    f.session->reset(bridge_error::view_reset, f.now);
    CHECK_EQ(error_code(f.hooks.last()), std::string("view_reset"));
    CHECK_EQ(f.session->pending_count(), std::size_t(0));
    CHECK_EQ(f.session->subscription_count(), std::size_t(0));
    CHECK(!kept.resolve(1));
}

MSIX_TEST(bridge_registry_rejects_reserved_and_invalid_names) {
    MethodRegistry reg;
    BridgeLimits lim;
    auto h = [](const RequestInfo&, const json::Value&, Responder) {};
    CHECK(!reg.add("ui.close", {}, h, lim).ok());
    CHECK(!reg.add("script.x", {}, h, lim).ok());
    CHECK(!reg.add("bad name", {}, h, lim).ok());
    CHECK(!reg.add("a.b", {}, nullptr, lim).ok());
    MethodOptions too_long;
    too_long.timeout = 10min;
    CHECK(!reg.add("a.c", too_long, h, lim).ok());
    MethodOptions wild;
    wild.permission = "app.call:*";
    CHECK(!reg.add("a.d", wild, h, lim).ok());
    CHECK(reg.add("a.b", {}, h, lim).ok());
    CHECK(reg.add("a.b", {}, h, lim).error().code == Errc::already_exists);
}

MSIX_TEST(bridge_heartbeat_pong_updates_liveness) {
    Fixture f({});
    const auto before = f.session->last_pong();
    f.session->send_ping(1, f.now);
    CHECK_EQ(f.hooks.last().get_string("type"), std::string("ping"));
    f.now += 1s;
    f.send(R"({"v":1,"type":"pong","seq":1})");
    CHECK(f.session->last_pong() > before);
}

MSIX_TEST(bridge_oversized_messages_are_violations) {
    Fixture f({});
    f.session->on_oversized(10'000'000, f.now);
    CHECK_EQ(f.hooks.violations.back(), std::string("too_large"));
    CHECK_EQ(f.hooks.last().get_string("type"), std::string("protocol_error"));
}

MSIX_TEST(application_error_code_grammar) {
    using msix::ui::is_valid_error_code;
    CHECK(is_valid_error_code("insufficient_funds"));
    CHECK(is_valid_error_code("invalid-argument")); // the scripting runtime's codes
    CHECK(is_valid_error_code("a"));
    CHECK(is_valid_error_code(std::string(48, 'a')));
    CHECK(!is_valid_error_code(std::string(49, 'a')));
    CHECK(!is_valid_error_code(""));
    CHECK(!is_valid_error_code("-leading"));
    CHECK(!is_valid_error_code("_leading"));
    CHECK(!is_valid_error_code("9lives"));
    CHECK(!is_valid_error_code("Upper"));
    CHECK(!is_valid_error_code("has space"));
    CHECK(!is_valid_error_code("dot.ted"));
}

MSIX_TEST(capability_bits_follow_the_declaration_order) {
    Capabilities c;
    CHECK_EQ(capability_bits(c), 0u);
    c.window_composition = true;
    CHECK_EQ(capability_bits(c), 1u);
    c = Capabilities{};
    c.offscreen_frames = c.shared_texture_frames = c.transparency = true;
    CHECK_EQ(capability_bits(c), 0b1110u);
    c = Capabilities{};
    c.storage_partitions = true;
    CHECK_EQ(capability_bits(c), 1u << 8);
    c.ime_composition = c.per_view_process_isolation = c.keyboard_injection = c.mouse_injection = true;
    CHECK_EQ(capability_bits(c), (1u << 8) | (1u << 7) | (1u << 6) | (1u << 5) | (1u << 4));
}

MSIX_TEST(page_navigation_does_not_refill_the_message_budget) {
    // Audit B002 M1: a page that reloads itself must not get a fresh budget each time.
    BridgeLimits lim;
    lim.messages_per_second = 10;
    lim.message_burst = 5;
    lim.max_violations = 100;
    Fixture f({"app.call:*"}, lim);
    f.add("a.b", [](const RequestInfo&, const json::Value&, Responder r) { r.resolve(); });
    for (int i = 0; i < 5; ++i) f.request("r" + std::to_string(i), "a.b");
    const auto before = f.hooks.violations.size();
    f.session->reset("view_reset", f.now);           // the page navigated (same instant)
    f.request("after-nav", "a.b");
    CHECK_EQ(f.hooks.violations.size(), before + 1);  // still out of tokens
    CHECK_EQ(f.hooks.violations.back(), std::string("rate_limited"));
    f.session->reset("view_reset", f.now, true);      // host-initiated recovery refills
    f.request("after-recovery", "a.b");
    CHECK_EQ(f.hooks.violations.size(), before + 1);
}

MSIX_TEST(task_queue_keeps_running_after_a_task_throws) {
    // 2026-12-16: std::bad_alloc from a posted task (Windows short of memory) left the Host's window procedure and
    // ended the SixM launcher with the game client it runs. A throwing task now ends only itself.
    TaskQueue q;
    int ran = 0;
    q.post([&] { ++ran; });
    q.post([] { throw std::bad_alloc(); });
    q.post([] { throw std::runtime_error("task failed"); });
    q.post([&] { ++ran; });
    CHECK_EQ(q.run_pending(), std::size_t(4));
    CHECK_EQ(ran, 2);
    CHECK_EQ(q.failed(), std::size_t(2));
    q.post([&] { ++ran; });
    CHECK_EQ(q.run_pending(), std::size_t(1));
    CHECK_EQ(ran, 3);
}

MSIX_TEST(task_queue_logs_failures_once_per_type_per_30_seconds) {
    // Audit of the 2026-12-16 fix: failures were only counted. Now each is logged, once per exception type every 30 s
    // with the repeats counted, and what is logged changes nothing else: every task still runs.
    TaskQueue q;
    std::vector<std::string> lines;
    auto now = TaskQueue::Clock::time_point{} + std::chrono::hours(1);
    q.set_failure_log([&](const std::string& line) { lines.push_back(line); }, [&] { return now; });
    int ran = 0;
    for (int i = 0; i < 3; ++i) q.post([] { throw std::bad_alloc(); });
    q.post([] { throw std::runtime_error("task failed"); });
    q.post([] { throw 7; });
    q.post([&] { ++ran; });
    CHECK_EQ(q.run_pending(), std::size_t(6));
    CHECK_EQ(ran, 1);
    CHECK_EQ(q.failed(), std::size_t(5));
    CHECK_EQ(lines.size(), std::size_t(3)); // bad_alloc once, runtime_error once, unknown once
    CHECK(lines[0].find("std::bad_alloc") != std::string::npos && lines[0].find("out of memory") != std::string::npos);
    CHECK(lines[1].find("runtime_error") != std::string::npos && lines[1].find("task failed") != std::string::npos);
    CHECK(lines[2].find("unknown exception") != std::string::npos);
    now += std::chrono::seconds(29);
    q.post([] { throw std::bad_alloc(); });
    q.run_pending();
    CHECK_EQ(lines.size(), std::size_t(3)); // still within 30 s: counted
    now += std::chrono::seconds(2);
    q.post([] { throw std::bad_alloc(); });
    q.run_pending();
    CHECK_EQ(lines.size(), std::size_t(4));
    CHECK(lines[3].find("std::bad_alloc") != std::string::npos && lines[3].find("3 more of this type") != std::string::npos);
    // A log that throws is dropped; the queue goes on.
    q.set_failure_log([](const std::string&) { throw std::runtime_error("log failed"); }, [&] { return now; });
    q.post([] { throw std::logic_error("again"); });
    q.post([&] { ++ran; });
    CHECK_EQ(q.run_pending(), std::size_t(2));
    CHECK_EQ(ran, 2);
}
