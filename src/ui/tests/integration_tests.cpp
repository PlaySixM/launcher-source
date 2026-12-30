// Integration tests with real browser engines (label ui.integration): WebView2, and CEF in
// the msix_ui_integration_tests_cef runner (MSIX_UI_TEST_ENGINE=cef).
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>

#include "wv2_harness.hpp"

#include <psapi.h>
#include <tlhelp32.h>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <thread>

using namespace msix::uitest;
using msix::test::Failure;

namespace {

/// True if a file under `dir` contains `marker` as UTF-8 or UTF-16LE (unreadable files are
/// skipped).
bool folder_contains(const std::filesystem::path& dir, const std::string& marker) {
    std::string wide;
    for (char c : marker) {
        wide.push_back(c);
        wide.push_back('\0');
    }
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_directory(e2)) continue;
        std::ifstream in(it->path(), std::ios::binary);
        if (!in) continue;
        const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (data.find(marker) != std::string::npos || data.find(wide) != std::string::npos) {
            std::printf("         marker found in %ls\n", it->path().c_str());
            return true;
        }
    }
    return false;
}

std::string str(const json::Value& v, const char* key) { return v.get_string(key); }

json::Value obj(std::initializer_list<json::Member> m) { return json::Value::object(m); }

std::size_t process_handles() {
    DWORD n = 0;
    GetProcessHandleCount(GetCurrentProcess(), &n);
    return n;
}

} // namespace

// ---- lifecycle ------------------------------------------------------------------------

MSIX_TEST(view_create_ready_and_close) {
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    CHECK(h.state(v) == ViewState::ready);
    h.cmd(v, "location");
    const auto loc = h.wait_report(v, "location");
    CHECK_EQ(str(loc, "origin"), std::string("https://shop.invalid"));
    CHECK(h.host().close_view(v).ok());
    CHECK(h.state(v) == ViewState::closed);
    CHECK(h.pump_until([&] { return h.host().views().empty(); }));
    CHECK(!h.host().close_view(v).ok());
    const auto caps = h.host().capabilities();
    CHECK_EQ(caps.engine, std::string(Harness::cef() ? "cef" : "webview2"));
    CHECK(caps.window_composition == !Harness::cef());
    CHECK(caps.offscreen_frames == Harness::cef());
    CHECK(caps.transparency);
}

MSIX_TEST(offscreen_mode_requires_frame_sink_and_cef_plugin) {
    HWND w = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    HostConfig cfg;
    cfg.window = w;
    cfg.content = std::make_shared<MemoryContentProvider>();
    cfg.render_mode = RenderMode::offscreen_frames;
    CHECK(Host::create(cfg).error().code == Errc::invalid_argument); // no frame sink
    FrameCollector sink;
    cfg.frame_sink = &sink;
    auto h = Host::create(std::move(cfg));
    // Until msix_ui_cef.dll is built next to msix_ui (B002 in progress), off-screen mode
    // reports the missing backend instead of failing obscurely.
    if (!h.ok()) CHECK(h.error().code == Errc::engine_unavailable);
    HostConfig no_content;
    no_content.window = w;
    CHECK(Host::create(std::move(no_content)).error().code == Errc::invalid_argument);
    DestroyWindow(w);
}

MSIX_TEST(create_view_validates_config) {
    Harness h;
    h.add_resource("shop");
    ViewConfig c;
    c.resource_id = "nope";
    CHECK(h.host().create_view(c).error().code == Errc::not_found);
    c.resource_id = "shop";
    c.bounds = {0, 0, 0, 10};
    CHECK(h.host().create_view(c).error().code == Errc::invalid_argument);
    c.bounds = {0, 0, 100, 100};
    c.page = "../escape.html";
    CHECK(h.host().create_view(c).error().code == Errc::invalid_argument);
    c.page.clear();
    c.query = "a=<script>";
    CHECK(h.host().create_view(c).error().code == Errc::invalid_argument);
}

MSIX_TEST(multiple_independent_views) {
    Harness h;
    h.add_resource("shop", {"app.events:shop.*"});
    h.add_resource("bank", {"app.events:shop.*"});
    ViewConfig a;
    a.bounds = {0, 0, 400, 300};
    const ViewId s1 = h.open("shop", a);
    a.bounds = {400, 0, 400, 300};
    a.view_name = "second";
    const ViewId s2 = h.open("shop", a);
    const ViewId b1 = h.open("bank", a);
    CHECK_EQ(h.host().views().size(), std::size_t(3));
    for (ViewId v : {s1, s2, b1}) {
        h.cmd(v, "info");
        const auto r = h.wait_report(v, "info");
        CHECK(r.get_bool("ok"));
        CHECK_EQ(r.find("result")->get_string("resource"), std::string(v == b1 ? "bank" : "shop"));
    }
    // Targeted event: only bank's view receives it.
    for (ViewId v : {s1, s2, b1}) {
        h.cmd(v, "subscribe", obj({{"event", "shop.sale"}}));
        CHECK(h.wait_report(v, "subscribed").get_bool("ok"));
    }
    EventTarget t;
    t.resource_id = "bank";
    CHECK_EQ(h.host().emit("shop.sale", obj({{"pct", 10}}), t).value(), std::size_t(1));
    CHECK_EQ(h.wait_report(b1, "event").find("data")->get_int("pct"), std::int64_t(10));
    h.pump_for(300ms);
    CHECK(!h.has_report(s1, "event"));
    CHECK(!h.has_report(s2, "event"));
    // Closing one view leaves the others working.
    CHECK(h.host().close_view(s1).ok());
    h.cmd(s2, "info");
    CHECK(h.wait_report(s2, "info").get_bool("ok"));
}

MSIX_TEST(repeated_create_and_close_releases_resources) {
    Harness h;
    h.add_resource("shop");
    // Warm-up so lazily created browser processes are not counted as growth.
    h.host().close_view(h.open("shop")).ok();
    h.pump_for(500ms);
    const std::size_t handles_before = process_handles();
    for (int i = 0; i < 20; ++i) {
        const ViewId v = h.open("shop");
        CHECK(h.host().close_view(v).ok());
    }
    h.pump_for(2000ms);
    CHECK(h.host().views().empty());
    const std::size_t handles_after = process_handles();
    std::printf("handles before %zu after %zu\n", handles_before, handles_after);
    CHECK(handles_after < handles_before + 64);
    const auto mem = h.host().memory_usage();
    CHECK(mem.ok());
    std::printf("browser processes after 20 cycles: %u, private %.1f MiB\n", mem->process_count,
                static_cast<double>(mem->total_private_bytes) / (1024.0 * 1024.0));
    std::uint32_t renderers = 0;
    for (const auto& p : mem->processes)
        if (p.kind == "renderer") ++renderers;
    CHECK(renderers <= 2); // renderers of closed views exit (allowing one lingering)
}

MSIX_TEST(host_shutdown_releases_user_data_folder) {
    std::filesystem::path dir;
    {
        Harness h([&](HostConfig& c) { dir = c.user_data_dir; });
        h.add_resource("shop");
        h.open("shop");
    }
    // ~Harness waited for the browser and removed the folder; it must be deletable.
    // CEF: the storage root belongs to the process; cef_main.cpp checks it is removed by
    // shutdown_engine_process.
    if (!Harness::cef()) CHECK(!std::filesystem::exists(dir));
}

// ---- bridge ---------------------------------------------------------------------------

MSIX_TEST(js_to_native_request_and_response) {
    Harness h;
    h.add_resource("shop", {"app.call:shop.*"});
    RequestInfo seen;
    MethodOptions o;
    o.params = Schema::compile_text(R"({"type":"object","required":["item"],"properties":{"item":{"type":"string"}}})").value();
    CHECK(h.host().register_method("shop.buy", o, [&](const RequestInfo& r, const json::Value& p, Responder resp) {
        seen = r;
        resp.resolve(obj({{"item", p.get_string("item")}, {"price", 25}}));
    }).ok());
    const ViewId v = h.open("shop");
    h.cmd(v, "call", obj({{"method", "shop.buy"}, {"params", obj({{"item", "hat"}})}}));
    const auto r = h.wait_report(v, "call");
    CHECK(r.get_bool("ok"));
    CHECK_EQ(r.find("result")->get_int("price"), std::int64_t(25));
    CHECK_EQ(seen.resource_id, std::string("shop"));
    CHECK_EQ(seen.view, v);
    h.cmd(v, "call", obj({{"method", "shop.buy"}, {"params", obj({{"item", 5}})}}));
    CHECK_EQ(str(h.wait_report(v, "call"), "code"), std::string("invalid_params"));
}

MSIX_TEST(native_to_js_events) {
    Harness h;
    h.add_resource("shop", {"app.events:wallet.*"});
    const ViewId v = h.open("shop");
    h.cmd(v, "subscribe", obj({{"event", "wallet.changed"}}));
    CHECK(h.wait_report(v, "subscribed").get_bool("ok"));
    CHECK_EQ(h.host().emit("wallet.changed", obj({{"cash", 42}})).value(), std::size_t(1));
    const auto e = h.wait_report(v, "event");
    CHECK_EQ(e.find("data")->get_int("cash"), std::int64_t(42));
    CHECK_EQ(h.host().emit("wallet.other", nullptr).value(), std::size_t(0));
}

MSIX_TEST(asynchronous_response_from_worker_thread) {
    Harness h;
    h.add_resource("shop", {"app.call:shop.*"});
    std::vector<std::thread> threads;
    CHECK(h.host().register_method("shop.slow", {}, [&](const RequestInfo&, const json::Value&, Responder r) {
        threads.emplace_back([r] {
            Sleep(200);
            r.resolve("late");
        });
    }).ok());
    const ViewId v = h.open("shop");
    h.cmd(v, "call", obj({{"method", "shop.slow"}}));
    CHECK_EQ(str(h.wait_report(v, "call"), "result"), std::string("late"));
    for (auto& t : threads) t.join();
}

MSIX_TEST(request_timeout_reaches_the_page) {
    Harness h;
    h.add_resource("shop", {"app.call:shop.*"});
    Responder kept;
    MethodOptions o;
    o.timeout = 300ms;
    CHECK(h.host().register_method("shop.never", o, [&](const RequestInfo&, const json::Value&, Responder r) { kept = r; }).ok());
    const ViewId v = h.open("shop");
    h.cmd(v, "call", obj({{"method", "shop.never"}}));
    CHECK_EQ(str(h.wait_report(v, "call"), "code"), std::string("timeout"));
    CHECK(!kept.resolve(1));
}

MSIX_TEST(script_bridge_routing) {
    struct Script final : ScriptBridge {
        void call(const RequestInfo& r, std::string_view fn, const json::Value& args, Responder resp) override {
            resp.resolve(obj({{"fn", std::string(fn)}, {"argc", static_cast<std::int64_t>(args.as_array().size())},
                              {"resource", r.resource_id}}));
        }
    };
    Harness h;
    h.add_resource("jobs", {"script.call:jobs.*", "script.events:jobs.*"});
    h.host().set_script_bridge(std::make_shared<Script>());
    const ViewId v = h.open("jobs");
    h.cmd(v, "script", obj({{"fn", "jobs.list"}, {"args", json::Value::array({1, 2, 3})}}));
    const auto r = h.wait_report(v, "script");
    CHECK(r.get_bool("ok"));
    CHECK_EQ(r.find("result")->get_int("argc"), std::int64_t(3));
    h.cmd(v, "script", obj({{"fn", "admin.kick"}}));
    CHECK_EQ(str(h.wait_report(v, "script"), "code"), std::string("permission_denied"));
    h.cmd(v, "subscribe", obj({{"event", "jobs.changed"}, {"source", "script"}}));
    CHECK(h.wait_report(v, "subscribed").get_bool("ok"));
    CHECK_EQ(h.host().emit_script_event("jobs.changed", obj({{"n", 1}})).value(), std::size_t(1));
    CHECK(h.wait_report(v, "event").find("data")->get_int("n") == 1);
}

MSIX_TEST(invalid_messages_are_rejected_and_page_survives) {
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "garbage");
    h.wait_report(v, "garbage");
    CHECK(h.pump_until([&] { return h.security_events("bridge_violation") >= 1; }));
    const std::size_t after_garbage = h.security_events("bridge_violation");
    h.pump_for(300ms); // let the violation report throttle (100 ms) expire
    h.cmd(v, "big", obj({{"n", 70000}}));
    CHECK(h.pump_until([&] { return h.security_events("bridge_violation") > after_garbage; }));
    // The view still works afterwards.
    h.cmd(v, "info");
    CHECK(h.wait_report(v, "info").get_bool("ok"));
    CHECK(h.state(v) == ViewState::ready);
}

MSIX_TEST(message_flood_triggers_rate_limit_and_reset) {
    Harness h([](HostConfig& c) {
        c.limits.messages_per_second = 50;
        c.limits.message_burst = 50;
        c.limits.max_violations = 20;
    });
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "flood", obj({{"n", 500}}));
    CHECK(h.pump_until([&] { return h.failures(v, FailureKind::too_many_violations) >= 1; }));
    // The view was reset and reloads; it comes back ready.
    h.wait_report(v, "loaded", 30s);
    h.cmd(v, "info");
    CHECK(h.wait_report(v, "info").get_bool("ok"));
}

// ---- permissions and isolation --------------------------------------------------------

MSIX_TEST(permissions_are_enforced) {
    Harness h;
    h.add_resource("shop", {"app.call:shop.list", "app.events:shop.*"});
    int bank_calls = 0;
    (void)h.host().register_method("bank.transfer", {}, [&](const RequestInfo&, const json::Value&, Responder r) {
        ++bank_calls;
        r.resolve();
    });
    (void)h.host().register_method("shop.list", {}, [](const RequestInfo&, const json::Value&, Responder r) { r.resolve(1); });
    const ViewId v = h.open("shop");
    h.cmd(v, "call", obj({{"method", "bank.transfer"}}));
    CHECK_EQ(str(h.wait_report(v, "call"), "code"), std::string("permission_denied"));
    h.cmd(v, "call", obj({{"method", "shop.list"}}));
    CHECK(h.wait_report(v, "call").get_bool("ok"));
    h.cmd(v, "subscribe", obj({{"event", "bank.balance"}}));
    CHECK_EQ(str(h.wait_report(v, "subscribed"), "code"), std::string("permission_denied"));
    h.cmd(v, "open_view", obj({{"view", "details"}}));
    CHECK_EQ(str(h.wait_report(v, "open_view"), "code"), std::string("permission_denied"));
    h.cmd(v, "focus_self");
    CHECK_EQ(str(h.wait_report(v, "focus_self"), "code"), std::string("permission_denied"));
    CHECK_EQ(bank_calls, 0);
}

MSIX_TEST(permission_policy_filters_manifest_requests) {
    Harness h([](HostConfig& c) {
        c.permission_policy = [](const ResourceManifest&, const Permission& p) { return p.capability != "app.events"; };
        c.network_origins = {"https://example.com"}; // net.connect also needs the allow-list
    });
    h.add_resource("shop", {"app.call:shop.*", "net.connect:https://example.com"});
    const auto granted = h.host().granted_permissions("shop").value();
    bool has_net = false, has_events = false;
    for (const auto& p : granted) {
        has_net = has_net || p.capability == "net.connect";
        has_events = has_events || p.capability == "app.events";
    }
    CHECK(has_net);     // this policy allows network
    CHECK(!has_events); // ...and refuses events (so the harness page cannot even subscribe)
    Harness d;
    d.add_resource("shop", {"net.connect:https://example.com"});
    for (const auto& p : d.host().granted_permissions("shop").value()) CHECK(p.capability != "net.connect");
}

MSIX_TEST(cross_resource_requests_are_blocked) {
    Harness h;
    h.add_resource("shop");
    h.add_resource("bank");
    const ViewId v = h.open("shop");
    h.cmd(v, "fetch", obj({{"url", "/secret.json"}}));
    const auto own = h.wait_report(v, "fetch");
    CHECK_EQ(own.get_int("status"), std::int64_t(200));
    CHECK(str(own, "body").find("shop") != std::string::npos);
    h.cmd(v, "fetch", obj({{"url", "https://bank.invalid/secret.json"}}));
    const auto other = h.wait_report(v, "fetch");
    CHECK(other.get_int("status", 0) != 200); // CSP or 403
    CHECK(str(other, "body").find("bank") == std::string::npos);
    h.cmd(v, "fetch", obj({{"url", "/%2e%2e/bank/secret.json"}}));
    CHECK(h.wait_report(v, "fetch").get_int("status", 0) != 200);
    h.cmd(v, "fetch", obj({{"url", "/missing.json"}}));
    CHECK_EQ(h.wait_report(v, "fetch").get_int("status"), std::int64_t(404));
}

MSIX_TEST(storage_is_isolated_between_resources_and_partitions) {
    Harness h;
    h.add_resource("shop");
    h.add_resource("bank");
    ViewConfig p1;
    p1.partition = "server-a";
    const ViewId shop_a = h.open("shop", p1);
    const ViewId bank_a = h.open("bank", p1);
    ViewConfig p2;
    p2.partition = "server-b";
    p2.view_name = "b";
    const ViewId shop_b = h.open("shop", p2);
    h.cmd(shop_a, "storage_set", obj({{"key", "k"}, {"value", "shop-a-msixmark7c1f"}}));
    h.wait_report(shop_a, "storage_set");
    h.cmd(shop_a, "cookie_set", obj({{"cookie", "c=1; Domain=invalid; Path=/"}}));
    h.wait_report(shop_a, "cookie_set");
    h.cmd(bank_a, "storage_get", obj({{"key", "k"}}));
    CHECK(h.wait_report(bank_a, "storage_get").find("value")->is_null());
    h.cmd(shop_b, "storage_get", obj({{"key", "k"}}));
    CHECK(h.wait_report(shop_b, "storage_get").find("value")->is_null());
    h.cmd(bank_a, "cookie_get");
    CHECK_EQ(str(h.wait_report(bank_a, "cookie_get"), "cookie"), std::string(""));
    // Same resource, same partition: shared, as expected for one application.
    ViewConfig p3;
    p3.partition = "server-a";
    p3.view_name = "again";
    const ViewId shop_a2 = h.open("shop", p3);
    h.cmd(shop_a2, "storage_get", obj({{"key", "k"}}));
    CHECK_EQ(str(h.wait_report(shop_a2, "storage_get"), "value"), std::string("shop-a-msixmark7c1f"));
    // In-private views keep storage in memory: the value is nowhere in the user-data folder.
    h.pump_for(1500ms);
    CHECK(!folder_contains(h.data_dir(), "msixmark7c1f"));
}

MSIX_TEST(navigation_away_is_blocked) {
    Harness h;
    h.add_resource("shop");
    h.add_resource("bank");
    const ViewId v = h.open("shop");
    for (const char* url : {"https://example.com/", "https://bank.invalid/", "file:///C:/Windows/win.ini",
                            "data:text/html,<p>x</p>"}) {
        h.cmd(v, "navigate", obj({{"url", url}}));
        const auto r = h.wait_report(v, "navigate");
        CHECK(str(r, "still").starts_with("https://shop.invalid/"));
    }
    // file: and data: top-level navigations are already refused by Chromium itself, before
    // NavigationStarting; the others are cancelled by msix_ui and reported.
    CHECK(h.security_events("navigation_blocked") >= 2);
    CHECK(h.state(v) == ViewState::ready);
}

MSIX_TEST(network_is_denied_by_default) {
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "fetch", obj({{"url", "https://example.com/"}}));
    CHECK(h.wait_report(v, "fetch").find("error") != nullptr);
    h.cmd(v, "xhr_status", obj({{"url", "https://example.com/"}}));
    CHECK(h.wait_report(v, "xhr_status").get_bool("error"));
    h.cmd(v, "websocket", obj({{"url", "wss://example.com/"}}));
    const auto ws = h.wait_report(v, "websocket");
    CHECK(!ws.get_bool("open"));
    h.cmd(v, "window_open");
    CHECK(!h.wait_report(v, "window_open").get_bool("opened"));
}

MSIX_TEST(dangerous_page_features_are_disabled) {
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "inline_check");
    CHECK(!h.wait_report(v, "inline_check").get_bool("ran"));
    h.cmd(v, "eval_check");
    CHECK(!h.wait_report(v, "eval_check").get_bool("allowed"));
    h.cmd(v, "host_objects");
    CHECK(!h.wait_report(v, "host_objects").get_bool("reachable"));
    h.cmd(v, "geolocation");
    CHECK(!h.wait_report(v, "geolocation").get_bool("ok"));
    h.cmd(v, "dialogs");
    CHECK(!h.wait_report(v, "dialogs").get_bool("confirm"));
    h.cmd(v, "module_check");
    CHECK(h.wait_report(v, "module_check").get_bool("same"));
}

MSIX_TEST(content_permissions_relax_csp_only_when_granted) {
    // The default policy refuses content.*; an application that wants it says so.
    Harness h([](HostConfig& c) { c.permission_policy = [](const ResourceManifest&, const Permission&) { return true; }; });
    h.add_resource("dev", {"content.inline-scripts", "content.eval"});
    const ViewId v = h.open("dev");
    h.cmd(v, "inline_check");
    CHECK(h.wait_report(v, "inline_check").get_bool("ran"));
    h.cmd(v, "eval_check");
    CHECK(h.wait_report(v, "eval_check").get_bool("allowed"));
}

MSIX_TEST(ui_open_creates_view_of_same_resource) {
    Harness h;
    h.add_resource("shop", {"ui.open:details"});
    const ViewId v = h.open("shop");
    h.cmd(v, "open_view", obj({{"view", "details"}}));
    CHECK_EQ(str(h.wait_report(v, "open_view"), "code"), std::string("unavailable")); // host refused (no config)
    ViewConfig c;
    c.resource_id = "bank"; // ignored: always the requesting resource
    c.bounds = {0, 0, 300, 200};
    h.next_open = c;
    h.cmd(v, "open_view", obj({{"view", "details"}}));
    const auto r = h.wait_report(v, "open_view");
    CHECK(r.get_bool("ok"));
    const ViewId nv = static_cast<ViewId>(r.find("result")->get_int("view"));
    h.wait_report(nv, "loaded", 30s);
    CHECK_EQ(h.host().view_info(nv)->resource_id, std::string("shop"));
    CHECK_EQ(h.host().view_info(nv)->view_name, std::string("details"));
}

MSIX_TEST(page_can_close_itself) {
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "close_self");
    CHECK(h.pump_until([&] { return h.state(v) == ViewState::closed; }));
}

// ---- input, focus, visibility --------------------------------------------------------

MSIX_TEST(mouse_input_reaches_the_page) {
    Harness h;
    h.add_resource("shop");
    ViewConfig c;
    c.bounds = {100, 50, 400, 300};
    const ViewId v = h.open("shop", c);
    h.wait_report(v, "painted"); // Chromium drops input that arrives before the first frame
    h.pump_for(100ms);
    CHECK(h.host().hit_test(150, 100) == std::optional<ViewId>(v));
    CHECK(!h.host().hit_test(50, 20).has_value());
    MouseEvent m;
    m.x = 40;
    m.y = 40;
    CHECK(h.host().send_mouse(v, m).ok());
    m.kind = MouseEventKind::down;
    m.button = MouseButton::left;
    m.modifiers = mod_left_button;
    CHECK(h.host().send_mouse(v, m).ok());
    m.kind = MouseEventKind::up;
    m.modifiers = 0;
    CHECK(h.host().send_mouse(v, m).ok());
    const auto r = h.wait_report(v, "clicked");
    CHECK_EQ(r.get_int("x"), std::int64_t(40));
    CHECK_EQ(r.get_int("y"), std::int64_t(40));
    CHECK(h.host().focused_view() == std::optional<ViewId>(v)); // click focuses
}

MSIX_TEST(keyboard_input_reaches_focused_element) {
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.wait_report(v, "painted");
    h.pump_for(100ms);
    CHECK(!h.host().send_key(KeyEvent{}).ok()); // nothing focused yet
    // Click into the text field, then type "Hi" and Backspace.
    MouseEvent m;
    m.x = 20;
    m.y = 135;
    m.kind = MouseEventKind::down;
    m.button = MouseButton::left;
    h.host().send_mouse(v, m).ok();
    m.kind = MouseEventKind::up;
    h.host().send_mouse(v, m).ok();
    h.pump_for(200ms);
    auto key = [&](std::uint32_t vk, const char* text, std::uint32_t mods = 0) {
        KeyEvent d;
        d.kind = KeyEventKind::down;
        d.virtual_key = vk;
        d.modifiers = mods;
        CHECK(h.host().send_key(d).ok());
        if (text) {
            KeyEvent t;
            t.kind = KeyEventKind::text;
            t.text = text;
            t.modifiers = mods;
            CHECK(h.host().send_key(t).ok());
        }
        KeyEvent u = d;
        u.kind = KeyEventKind::up;
        CHECK(h.host().send_key(u).ok());
    };
    key('H', "H", mod_shift);
    CHECK_EQ(str(h.wait_report(v, "keydown"), "key"), std::string("H"));
    key('I', "i");
    const auto kd = h.wait_report(v, "keydown");
    CHECK_EQ(str(kd, "code"), std::string("KeyI"));
    key(0x08, nullptr); // Backspace
    std::string value;
    CHECK(h.pump_until([&] {
        while (h.has_report(v, "input")) value = str(h.wait_report(v, "input"), "value");
        return value == "H";
    }));
    KeyEvent ime;
    ime.kind = KeyEventKind::text;
    ime.text = "\xe6\x97\xa5\xe6\x9c\xac"; // committed IME text (two characters)
    CHECK(h.host().send_key(ime).ok());
    CHECK(h.pump_until([&] {
        while (h.has_report(v, "input")) value = str(h.wait_report(v, "input"), "value");
        return value == "H\xe6\x97\xa5\xe6\x9c\xac";
    }));
}

MSIX_TEST(focus_moves_between_views) {
    Harness h;
    h.add_resource("shop", {"ui.focus"});
    ViewConfig a;
    a.bounds = {0, 0, 300, 300};
    const ViewId v1 = h.open("shop", a);
    a.bounds = {300, 0, 300, 300};
    a.view_name = "two";
    const ViewId v2 = h.open("shop", a);
    CHECK(h.host().focus(v1).ok());
    h.pump_for(300ms);
    h.cmd(v1, "focus_state");
    CHECK(h.wait_report(v1, "focus_state").get_bool("hasFocus"));
    h.cmd(v2, "focus_self");
    CHECK(h.wait_report(v2, "focus_self").get_bool("ok"));
    CHECK(h.host().focused_view() == std::optional<ViewId>(v2));
    h.pump_for(300ms);
    h.cmd(v2, "focus_state");
    CHECK(h.wait_report(v2, "focus_state").get_bool("hasFocus"));
    h.cmd(v1, "focus_state");
    CHECK(!h.wait_report(v1, "focus_state").get_bool("hasFocus"));
    CHECK(h.host().set_visible(v2, false).ok());
    CHECK(!h.host().focused_view().has_value()); // hiding drops focus
    CHECK(!h.host().hit_test(400, 100).has_value());
}

MSIX_TEST(z_order_and_input_enabled_drive_hit_testing) {
    Harness h;
    h.add_resource("shop");
    ViewConfig a;
    a.bounds = {0, 0, 300, 300};
    a.z_order = 5;
    const ViewId top = h.open("shop", a);
    a.view_name = "under";
    a.z_order = 1;
    const ViewId under = h.open("shop", a);
    CHECK(h.host().hit_test(10, 10) == std::optional<ViewId>(top));
    CHECK(h.host().set_input_enabled(top, false).ok()); // click-through HUD
    CHECK(h.host().hit_test(10, 10) == std::optional<ViewId>(under));
    CHECK(h.host().set_z_order(under, 10).ok());
    CHECK(h.host().set_input_enabled(top, true).ok());
    CHECK(h.host().hit_test(10, 10) == std::optional<ViewId>(under));
    CHECK(h.host().set_bounds(top, {500, 500, 100, 100}).ok());
    CHECK(h.host().hit_test(550, 550) == std::optional<ViewId>(top));
    CHECK(h.host().set_scale(top, 1.5f).ok());
    CHECK(!h.host().set_scale(top, 100.0f).ok());
    CHECK(h.host().view_info(top)->bounds == (Rect{500, 500, 100, 100}));
}

// ---- failure recovery -----------------------------------------------------------------

MSIX_TEST(renderer_crash_is_recovered) {
    Harness h;
    h.add_resource("shop", {"app.events:x.*"});
    const ViewId v = h.open("shop");
    CHECK(h.host().simulate_renderer_crash(v).ok());
    CHECK(h.pump_until([&] { return h.failures(v, FailureKind::render_process_exited) >= 1; }, 20s));
    h.wait_report(v, "loaded", 30s);
    CHECK(h.pump_until([&] { return h.state(v) == ViewState::ready; }));
    CHECK_EQ(h.host().view_info(v)->restarts, std::uint32_t(1));
    h.cmd(v, "info");
    CHECK(h.wait_report(v, "info").get_bool("ok"));
}

MSIX_TEST(browser_process_kill_is_recovered) {
    if (Harness::cef()) {
        // CEF's browser process is the application itself; renderer and GPU process
        // failures are covered by renderer_crash_is_recovered.
        std::printf("         (not applicable to CEF)\n");
        return;
    }
    Harness h;
    h.add_resource("shop");
    h.add_resource("bank");
    const ViewId a = h.open("shop");
    const ViewId b = h.open("bank");
    const DWORD pid = h.host().browser_process_id();
    CHECK(pid != 0);
    HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    CHECK(p != nullptr);
    TerminateProcess(p, 1);
    CloseHandle(p);
    CHECK(h.pump_until([&] { return h.failures(a, FailureKind::browser_process_exited) >= 1; }, 20s));
    h.wait_report(a, "loaded", 45s);
    h.wait_report(b, "loaded", 45s);
    CHECK(h.host().browser_process_id() != pid);
    h.cmd(b, "info");
    CHECK(h.wait_report(b, "info").get_bool("ok"));
}

MSIX_TEST(hung_page_is_recovered_by_watchdog) {
    Harness h([](HostConfig& c) {
        c.watchdog.interval = 500ms;
        c.watchdog.timeout = 3000ms;
    });
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "hang");
    CHECK(h.pump_until(
        [&] {
            return h.failures(v, FailureKind::watchdog_timeout) + h.failures(v, FailureKind::render_process_unresponsive) >= 1;
        },
        30s));
    h.wait_report(v, "loaded", 45s);
    h.cmd(v, "info");
    CHECK(h.wait_report(v, "info").get_bool("ok"));
}

MSIX_TEST(recovery_budget_is_bounded) {
    Harness h([](HostConfig& c) { c.recovery.max_restarts = 1; });
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.host().simulate_renderer_crash(v).ok();
    h.wait_report(v, "loaded", 30s);
    h.host().simulate_renderer_crash(v).ok();
    CHECK(h.pump_until([&] { return h.state(v) == ViewState::failed; }, 20s));
    // Manual reload after the budget is spent.
    CHECK(h.host().reload(v).ok());
    h.wait_report(v, "loaded", 30s);
}

// ---- rendering --------------------------------------------------------------------------

namespace {
// The window paints itself magenta (GDI); views are composed above it.
LRESULT CALLBACK magenta_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        HBRUSH b = CreateSolidBrush(RGB(255, 0, 255));
        FillRect(dc, &ps.rcPaint, b);
        DeleteObject(b);
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_PRINTCLIENT) { // PrintWindow asks the window to draw into its DC
        RECT rc;
        GetClientRect(h, &rc);
        HBRUSH b = CreateSolidBrush(RGB(255, 0, 255));
        FillRect(reinterpret_cast<HDC>(w), &rc, b);
        DeleteObject(b);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
std::uint32_t rgb_at(const std::vector<std::uint32_t>& px, int w, int x, int y) { return px[static_cast<std::size_t>(y) * w + x] & 0xFFFFFF; }
bool color_near(std::uint32_t c, std::uint32_t want) {
    auto ch = [](std::uint32_t v, int s) { return static_cast<int>((v >> s) & 0xFF); };
    for (int s : {0, 8, 16})
        if (std::abs(ch(c, s) - ch(want, s)) > 24) return false;
    return true;
}
} // namespace

MSIX_TEST(composition_order_and_transparency_are_rendered) {
    Harness h;
    SetWindowLongPtrW(h.window(), GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(magenta_proc));
    InvalidateRect(h.window(), nullptr, TRUE);
    h.add_resource("red", {}, "<style>html,body{background:#ff0000 !important}</style>");
    h.add_resource("blue", {}, "<style>html,body{background:#0000ff !important}</style>");
    h.add_resource("clear"); // transparent page (only a small button and text field at top-left)
    ViewConfig c;
    c.bounds = {100, 100, 300, 300};
    c.z_order = 1;
    const ViewId red = h.open("red", c);
    c.bounds = {250, 250, 300, 300};
    c.z_order = 2;
    c.view_name = "blue";
    const ViewId blue = h.open("blue", c);
    c.bounds = {0, 0, 1024, 768};
    c.z_order = 3;
    c.view_name = "clear";
    c.input_enabled = false;
    h.open("clear", c);
    int w = 0, ht = 0;
    std::vector<std::uint32_t> px;
    // Sample points avoid each page's button (0..200, 0..100) and text field (y 120..156).
    constexpr int bg_x = 900, bg_y = 700, red_x = 120, red_y = 380, both_x = 380, both_y = 360;
    // PrintWindow with PW_RENDERFULLCONTENT is expensive and, called in a tight loop, holds
    // back the views' frames: capture at most every 200 ms.
    auto wait_pixels = [&](const std::function<bool()>& ok, std::chrono::milliseconds limit) {
        const auto end = std::chrono::steady_clock::now() + limit;
        do {
            h.pump_for(200ms);
            px = h.capture(w, ht);
            if (ok()) return true;
        } while (std::chrono::steady_clock::now() < end);
        return false;
    };
    const bool rendered = wait_pixels([&] {
        return color_near(rgb_at(px, w, red_x, red_y), 0xFF0000) && color_near(rgb_at(px, w, both_x, both_y), 0x0000FF);
    }, 10s);
    std::printf("samples: bg %06X red %06X overlap %06X\n", rgb_at(px, w, bg_x, bg_y), rgb_at(px, w, red_x, red_y),
                rgb_at(px, w, both_x, both_y));
    if (!rendered) { // keep the evidence for diagnosis
        BITMAPINFOHEADER bi{sizeof bi, w, -ht, 1, 32, BI_RGB};
        BITMAPFILEHEADER fh{0x4D42, static_cast<DWORD>(sizeof fh + sizeof bi + px.size() * 4), 0, 0, sizeof fh + sizeof bi};
        FILE* f = nullptr;
        if (fopen_s(&f, "composition_test_failure.bmp", "wb") == 0 && f) {
            fwrite(&fh, sizeof fh, 1, f);
            fwrite(&bi, sizeof bi, 1, f);
            fwrite(px.data(), 4, px.size(), f);
            fclose(f);
        }
    }
    CHECK(rendered);
    // The full-window "clear" view is on top of everything: red and blue being visible
    // through it proves its transparency. Where no view draws, the window's own content
    // shows (magenta, or black when DWM has not kept the off-screen window's GDI surface),
    // never an opaque white page background.
    CHECK(!color_near(rgb_at(px, w, bg_x, bg_y), 0xFFFFFF));
    CHECK(color_near(rgb_at(px, w, red_x, red_y), 0xFF0000)); // red alone
    CHECK(color_near(rgb_at(px, w, both_x, both_y), 0x0000FF)); // overlap: blue (z 2) above red (z 1)
    CHECK(h.host().hit_test(both_x, both_y) == std::optional<ViewId>(blue));
    // Raising red above blue changes both the picture and hit testing.
    CHECK(h.host().set_z_order(red, 5).ok());
    CHECK(wait_pixels([&] { return color_near(rgb_at(px, w, both_x, both_y), 0xFF0000); }, 5s));
    CHECK(h.host().hit_test(both_x, both_y) == std::optional<ViewId>(red));
    // Hiding red reveals blue again.
    CHECK(h.host().set_visible(red, false).ok());
    CHECK(wait_pixels([&] { return color_near(rgb_at(px, w, both_x, both_y), 0x0000FF); }, 5s));
}

MSIX_TEST(default_user_data_folder_is_per_instance_and_cleaned_up) {
    wchar_t local[MAX_PATH]{};
    GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const auto base = std::filesystem::path(local) / L"MSix" / L"ui" / std::filesystem::path(exe).stem();
    const auto stale = base / L"i-2147483632"; // a process id that cannot be running
    std::filesystem::create_directories(stale / L"leftover");
    const auto mine = base / (L"i-" + std::to_wstring(GetCurrentProcessId()));
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -3000, -3000, 300, 200,
                             nullptr, nullptr, nullptr, nullptr);
    {
        HostConfig cfg;
        cfg.window = w;
        auto content = std::make_shared<MemoryContentProvider>();
        content->add("hello", "index.html", "<!doctype html><p>hi</p>");
        cfg.content = content;
        auto host = Host::create(std::move(cfg));
        CHECK(host.ok());
        CHECK(!std::filesystem::exists(stale)); // swept at start-up
        ResourceManifest m;
        m.id = "hello";
        CHECK(host.value()->register_resource(m).ok());
        ViewConfig vc;
        vc.resource_id = "hello";
        const ViewId v = host.value()->create_view(vc).value();
        const auto end = std::chrono::steady_clock::now() + 30s;
        MSG msg;
        while (host.value()->view_info(v)->state != ViewState::ready && std::chrono::steady_clock::now() < end) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
        }
        CHECK(host.value()->view_info(v)->state == ViewState::ready);
        CHECK(std::filesystem::exists(mine)); // in use
    }
    CHECK(!std::filesystem::exists(mine)); // removed at shutdown
    DestroyWindow(w);
}

// Regression (B004): the heartbeat responder was added to the engine without waiting, and the
// first navigation could run before it existed; a healthy page then never answered the
// watchdog and was reloaded every timeout.
MSIX_TEST(healthy_visible_page_answers_the_watchdog) {
    Harness h([](HostConfig& c) {
        c.watchdog.interval = 500ms;
        c.watchdog.timeout = 3000ms;
    });
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.pump_for(10s); // three timeouts' worth of visible time
    CHECK_EQ(h.failures(v, FailureKind::watchdog_timeout), std::size_t(0));
    CHECK(h.state(v) == ViewState::ready);
}

MSIX_TEST(hidden_views_are_not_mistaken_for_hung_pages) {
    Harness h([](HostConfig& c) {
        c.watchdog.interval = 500ms;
        c.watchdog.timeout = 3000ms;
    });
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    CHECK(h.host().set_visible(v, false).ok());
    h.pump_for(12s); // four watchdog timeouts' worth of hidden time
    CHECK_EQ(h.failures(v, FailureKind::watchdog_timeout), std::size_t(0));
    CHECK(h.state(v) == ViewState::ready);
    CHECK(h.host().set_visible(v, true).ok());
    h.cmd(v, "info");
    CHECK(h.wait_report(v, "info").get_bool("ok"));
}

MSIX_TEST(webrtc_gathers_no_network_candidates) {
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "webrtc");
    const auto r = h.wait_report(v, "webrtc", 20s);
    std::printf("webrtc: %s\n", json::serialize(r).c_str());
    // Either the API is unavailable or no host/srflx/relay candidate is gathered.
    if (!r.find("error")) CHECK_EQ(r.find("candidates")->as_array().size(), std::size_t(0));
}

MSIX_TEST(webrtc_cannot_reach_a_turn_server_over_tcp) {
    // A local TCP listener stands in for an attacker's TURN server; nothing leaves the PC.
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    char ipbuf[64]{};
    const bool lan = GetEnvironmentVariableA("MSIX_UI_TEST_LAN_IP", ipbuf, sizeof ipbuf) > 0;
    addr.sin_addr.s_addr = lan ? inet_addr(ipbuf) : htonl(INADDR_LOOPBACK);
    bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof addr);
    int len = sizeof addr;
    getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &len);
    listen(ls, 4);
    u_long nb = 1;
    ioctlsocket(ls, FIONBIO, &nb);
    const int port = ntohs(addr.sin_port);
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "webrtc_turn", obj({{"url", std::string("turn:") + (lan ? ipbuf : "127.0.0.1") + ":" + std::to_string(port) + "?transport=tcp"}}));
    int accepted = 0;
    h.pump_until([&] {
        SOCKET c = accept(ls, nullptr, nullptr);
        if (c != INVALID_SOCKET) {
            ++accepted;
            closesocket(c);
        }
        return h.has_report(v, "webrtc_turn");
    }, 15s);
    std::printf("TURN/TCP connections received: %d, page: %s\n", accepted, json::serialize(h.wait_report(v, "webrtc_turn")).c_str());
    closesocket(ls);
    WSACleanup();
    CHECK_EQ(accepted, 0);
}

// ---- audit regressions ------------------------------------------------------------------

namespace {
// Wraps the harness provider and throws for one path, like a provider with a bug would.
struct ThrowingProvider final : ContentProvider {
    std::shared_ptr<ContentProvider> inner;
    Result<Content> load(std::string_view r, std::string_view p) override {
        if (p == "boom.json") throw std::runtime_error("provider bug");
        return inner->load(r, p);
    }
};
} // namespace

MSIX_TEST(bad_paths_and_provider_exceptions_do_not_crash_the_host) {
    Harness h([](HostConfig& c) {
        auto t = std::make_shared<ThrowingProvider>();
        t->inner = c.content;
        c.content = t;
    });
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "fetch", obj({{"url", "/%FF"}}));
    CHECK_EQ(h.wait_report(v, "fetch").get_int("status"), std::int64_t(400));
    h.cmd(v, "fetch", obj({{"url", "/boom.json"}}));
    CHECK_EQ(h.wait_report(v, "fetch").get_int("status"), std::int64_t(500));
    h.cmd(v, "info");
    CHECK(h.wait_report(v, "info").get_bool("ok"));
}

MSIX_TEST(default_policy_refuses_whole_namespaces_csp_relaxation_and_network) {
    Harness h([](HostConfig& c) { c.permission_policy = nullptr; }); // library default
    h.add_resource("shop", {"app.call:*", "app.call:shop.*", "script.call:*", "content.eval",
                            "content.inline-scripts", "net.connect:https://api.example.com"});
    std::vector<std::string> granted;
    for (const auto& p : h.host().granted_permissions("shop").value()) granted.push_back(p.to_string());
    for (const auto& g : granted) std::printf("granted: %s\n", g.c_str());
    auto has = [&](const char* s) { return std::find(granted.begin(), granted.end(), s) != granted.end(); };
    CHECK(has("app.call:shop.*"));
    CHECK(!has("app.call:*"));
    CHECK(!has("script.call:*"));
    CHECK(!has("content.eval"));
    CHECK(!has("content.inline-scripts"));
    CHECK(!has("net.connect:https://api.example.com"));
}

MSIX_TEST(network_permission_requires_the_application_allow_list) {
    const auto allow_all = [](const ResourceManifest&, const Permission&) { return true; };
    Harness without([&](HostConfig& c) { c.permission_policy = allow_all; });
    without.add_resource("shop", {"net.connect:https://api.example.com"});
    bool granted = false;
    for (const auto& p : without.host().granted_permissions("shop").value()) granted |= p.capability == "net.connect";
    CHECK(!granted);
    Harness with([&](HostConfig& c) {
        c.permission_policy = allow_all;
        c.network_origins = {"https://API.example.com:443"}; // canonicalised
    });
    with.add_resource("shop", {"net.connect:https://api.example.com"});
    granted = false;
    for (const auto& p : with.host().granted_permissions("shop").value()) granted |= p.capability == "net.connect";
    CHECK(granted);
    HWND w = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    HostConfig bad;
    bad.window = w;
    bad.content = std::make_shared<MemoryContentProvider>();
    bad.network_origins = {"http://insecure.example.com"};
    CHECK(Host::create(std::move(bad)).error().code == Errc::invalid_argument);
    DestroyWindow(w);
}

MSIX_TEST(service_worker_registration_is_refused) {
    Harness h;
    h.add_resource("shop");
    h.content().add("shop", "sw.js", "self.addEventListener('fetch', () => {});");
    const ViewId v = h.open("shop");
    h.cmd(v, "sw_register");
    const auto r = h.wait_report(v, "sw_register");
    std::printf("sw: %s\n", json::serialize(r).c_str());
    CHECK(!r.get_bool("registered"));
}

MSIX_TEST(hidden_or_input_disabled_views_cannot_take_focus) {
    Harness h;
    h.add_resource("shop", {"ui.focus"});
    const ViewId v = h.open("shop");
    CHECK(h.host().set_visible(v, false).ok());
    h.cmd(v, "focus_self");
    CHECK_EQ(str(h.wait_report(v, "focus_self"), "code"), std::string("unavailable"));
    CHECK(!h.host().focused_view().has_value());
    CHECK(h.host().set_visible(v, true).ok());
    CHECK(h.host().set_input_enabled(v, false).ok());
    h.cmd(v, "focus_self");
    CHECK_EQ(str(h.wait_report(v, "focus_self"), "code"), std::string("unavailable"));
    CHECK(h.host().set_input_enabled(v, true).ok());
    h.cmd(v, "focus_self");
    CHECK(h.wait_report(v, "focus_self").get_bool("ok"));
}

MSIX_TEST(huge_messages_are_refused_before_conversion) {
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "post_huge", obj({{"n", 8 * 1024 * 1024}}));
    h.wait_report(v, "post_huge");
    CHECK(h.pump_until([&] {
        for (const auto& e : h.security())
            if (e.kind == "bridge_violation" && e.detail.find("UTF-16 units") != std::string::npos) return true;
        return false;
    }));
    h.cmd(v, "info");
    CHECK(h.wait_report(v, "info").get_bool("ok"));
}

MSIX_TEST(a_page_hanging_while_loading_is_recovered) {
    Harness h([](HostConfig& c) {
        c.load_timeout = 3000ms;
        c.recovery.max_restarts = 1;
    });
    h.content().add("hang", "index.html", "<!doctype html><script src=\"hang.js\"></script><p>never</p>");
    h.content().add("hang", "hang.js", "const end = Date.now() + 600000; while (Date.now() < end) {}");
    ResourceManifest m;
    m.id = "hang";
    CHECK(h.host().register_resource(m).ok());
    ViewConfig c;
    c.resource_id = "hang";
    const ViewId v = h.host().create_view(c).value();
    CHECK(h.pump_until([&] { return h.failures(v, FailureKind::watchdog_timeout) >= 1; }, 20s));
    CHECK(h.pump_until([&] { return h.state(v) == ViewState::failed; }, 20s)); // budget of 1 spent
}

MSIX_TEST(destroying_the_host_from_a_posted_task_is_safe) {
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -3000, -3000, 200, 200,
                             nullptr, nullptr, nullptr, nullptr);
    HostConfig cfg;
    cfg.window = w;
    cfg.content = std::make_shared<MemoryContentProvider>();
    auto host = Host::create(std::move(cfg)).value();
    int after = 0;
    host->post([&] { host.reset(); });
    host->post([&] { ++after; }); // must not run: the queue was closed by the destruction
    const auto end = std::chrono::steady_clock::now() + 3s;
    MSG msg;
    while (host && std::chrono::steady_clock::now() < end) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    }
    CHECK(!host);
    CHECK_EQ(after, 0);
    DestroyWindow(w);
}

// ---- CEF: sandbox and frame pacing ----------------------------------------------------------

namespace {

/// Mandatory integrity level RID of a process (SECURITY_MANDATORY_*_RID), or -1.
long integrity_level(DWORD pid) {
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return -1;
    long rid = -1;
    HANDLE token = nullptr;
    if (OpenProcessToken(p, TOKEN_QUERY, &token)) {
        DWORD size = 0;
        GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &size);
        std::vector<unsigned char> buf(size);
        if (size && GetTokenInformation(token, TokenIntegrityLevel, buf.data(), size, &size)) {
            auto* til = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buf.data());
            rid = static_cast<long>(
                *GetSidSubAuthority(til->Label.Sid, *GetSidSubAuthorityCount(til->Label.Sid) - 1u));
        }
        CloseHandle(token);
    } else if (GetLastError() == ERROR_ACCESS_DENIED) {
        rid = 0; // the sandbox denies even the parent a token query: treat as untrusted
    }
    CloseHandle(p);
    return rid;
}

/// The Chromium process type of a child ("renderer", "gpu-process", "utility:<service>").
std::string chromium_process_type(DWORD pid) {
    using QueryFn = LONG(WINAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static auto query = reinterpret_cast<QueryFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p || !query) return "?";
    std::vector<unsigned char> buf(64 * 1024);
    ULONG len = 0;
    std::string type = "?";
    if (query(p, 60 /*ProcessCommandLineInformation*/, buf.data(), static_cast<ULONG>(buf.size()), &len) >= 0) {
        struct Ustr {
            USHORT Length, MaximumLength;
            PWSTR Buffer;
        };
        const auto* u = reinterpret_cast<const Ustr*>(buf.data());
        const std::wstring cl(u->Buffer, u->Length / sizeof(wchar_t));
        auto arg = [&](const wchar_t* name) {
            const auto at = cl.find(name);
            if (at == std::wstring::npos) return std::string();
            const auto start = at + wcslen(name);
            const auto end = cl.find(L' ', start);
            std::string out;
            for (wchar_t c : cl.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start))
                out.push_back(static_cast<char>(c));
            return out;
        };
        type = arg(L"--type=");
        const std::string sub = arg(L"--utility-sub-type=");
        if (!sub.empty()) type += ":" + sub;
    }
    CloseHandle(p);
    return type;
}

} // namespace

MSIX_TEST(cef_renderers_run_in_the_sandbox) {
    if (!Harness::cef()) {
        std::printf("         (CEF only; WebView2 sandboxes its renderers itself)\n");
        return;
    }
    Harness h;
    h.add_resource("shop");
    h.add_resource("bank");
    h.open("shop");
    h.open("bank");
    // Every CEF process is a child of the application. Process that handle untrusted page
    // content must be sandboxed: renderers and the storage service at Untrusted integrity,
    // the GPU process at Low or below. CEF 150 does not sandbox the network service (it runs
    // at the application's level; docs/ui/UI_SECURITY.md); it is only checked not to exceed
    // the application. Any other child type fails the test until it is reviewed.
    const long self = integrity_level(GetCurrentProcessId());
    int renderers = 0, children = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe{sizeof pe};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        if (pe.th32ParentProcessID != GetCurrentProcessId()) continue;
        const long rid = integrity_level(pe.th32ProcessID);
        ++children;
        const std::string type = chromium_process_type(pe.th32ProcessID);
        std::printf("         child %lu integrity 0x%lx %s\n", pe.th32ProcessID, static_cast<unsigned long>(rid),
                    type.c_str());
        CHECK(rid >= 0 && rid <= self);
        if (type == "renderer") {
            ++renderers;
            CHECK_EQ(rid, static_cast<long>(SECURITY_MANDATORY_UNTRUSTED_RID));
        } else if (type == "utility:storage.mojom.StorageService") {
            CHECK_EQ(rid, static_cast<long>(SECURITY_MANDATORY_UNTRUSTED_RID));
        } else if (type == "gpu-process") {
            CHECK(rid <= static_cast<long>(SECURITY_MANDATORY_LOW_RID));
        } else if (type != "utility:network.mojom.NetworkService") {
            throw Failure(__FILE__, __LINE__, "unreviewed CEF child process type " + type);
        }
    }
    CloseHandle(snap);
    CHECK(children >= 3);
    CHECK(renderers >= 1);
}

MSIX_TEST(external_begin_frame_paces_cef_frames) {
    if (!Harness::cef()) {
        Harness h;
        CHECK(!h.host().begin_frame().ok()); // not enabled
        return;
    }
    Harness h([](HostConfig& c) { c.external_begin_frame = true; });
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    // Without begin_frame the view produces no frames at all.
    const auto before = h.frames()->total_frames();
    h.pump_for(500ms);
    const auto idle = h.frames()->total_frames() - before;
    CHECK(idle <= 1);
    // Each begin_frame produces at most one frame; the page animates, so frames do arrive.
    h.cmd(v, "animate");
    for (int i = 0; i < 30; ++i) {
        CHECK(h.host().begin_frame().ok());
        h.pump_for(16ms);
    }
    const auto driven = h.frames()->total_frames() - before - idle;
    std::printf("         idle %llu frames, driven %llu frames for 30 begin_frame calls\n",
                static_cast<unsigned long long>(idle), static_cast<unsigned long long>(driven));
    CHECK(driven >= 5);
    CHECK(driven <= 31);
}

MSIX_TEST(page_cursor_is_reported_as_a_stable_shape) {
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.wait_report(v, "painted");
    auto hover = [&](const char* css, CursorShape expected) {
        h.cmd(v, "cursor", obj({{"value", css}}));
        h.wait_report(v, "cursor");
        h.cursors.clear();
        // Move the mouse around inside the view so the engine re-evaluates the cursor.
        for (int i = 0; i < 6; ++i) {
            MouseEvent m;
            m.kind = MouseEventKind::move;
            m.x = 300 + i * 7;
            m.y = 300 + i * 5;
            (void)h.host().send_mouse(v, m);
            h.pump_for(60ms);
            for (const auto& [view, shape] : h.cursors)
                if (view == v && shape == expected) return true;
        }
        return h.pump_until([&] {
            for (const auto& [view, shape] : h.cursors)
                if (view == v && shape == expected) return true;
            return false;
        }, 3s);
    };
    CHECK(hover("pointer", CursorShape::hand));
    CHECK(hover("text", CursorShape::ibeam));
    CHECK(hover("ew-resize", CursorShape::resize_ew));
    CHECK(hover("not-allowed", CursorShape::not_allowed));
    CHECK(hover("default", CursorShape::pointer));
}

// ---- SDK templates ---------------------------------------------------------------------------

namespace {

/// Runs a resource folder from disk (an SDK template) against a minimal `example.*` API and
/// checks it loads, subscribes, takes focus and calls the server when Enter is pressed.
void run_template(const std::filesystem::path& dir) {
    Harness h;
    std::ifstream mf(dir / "manifest.json", std::ios::binary);
    const std::string manifest_text((std::istreambuf_iterator<char>(mf)), std::istreambuf_iterator<char>());
    auto manifest = parse_manifest_text(manifest_text);
    CHECK(manifest.ok());
    const std::string id = manifest.value().id;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        const auto rel = std::filesystem::relative(it->path(), dir).generic_string();
        if (rel.rfind("node_modules", 0) == 0 || rel.rfind("src/", 0) == 0) continue;
        std::ifstream in(it->path(), std::ios::binary);
        h.content().add(id, rel, std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()));
    }
    CHECK(h.host().register_resource(manifest.value()).ok());
    int gets = 0, increments = 0;
    std::int64_t count = 3;
    (void)h.host().register_method("example.get", {}, [&](const RequestInfo&, const json::Value&, Responder r) {
        ++gets;
        r.resolve(obj({{"count", count}}));
    });
    MethodOptions o;
    o.params = Schema::compile_text(R"({"type":"object","required":["by"],"additionalProperties":false,
        "properties":{"by":{"type":"integer","minimum":1,"maximum":10}}})").value();
    (void)h.host().register_method("example.increment", o, [&](const RequestInfo&, const json::Value& p, Responder r) {
        ++increments;
        count += p.get_int("by");
        r.resolve(obj({{"count", count}}));
    });
    ViewConfig vc;
    vc.resource_id = id;
    const ViewId v = h.host().create_view(vc).value();
    CHECK(h.pump_until([&] { return h.state(v) == ViewState::ready && gets >= 1; }, 30s));
    // Subscribed to example.changed, and took keyboard focus (msix.ui.focus).
    CHECK(h.pump_until([&] {
        const auto n = h.host().emit("example.changed", obj({{"count", count}}));
        return n.ok() && n.value() == 1;
    }, 10s));
    CHECK(h.pump_until([&] { return h.host().focused_view() == v; }, 10s));
    h.pump_for(300ms);
    KeyEvent k;
    k.virtual_key = 0x0D; // Enter on the focused "Add one" button
    CHECK(h.host().send_key(k).ok());
    k.kind = KeyEventKind::text;
    k.text = "\r";
    CHECK(h.host().send_key(k).ok());
    k.kind = KeyEventKind::up;
    k.text.clear();
    CHECK(h.host().send_key(k).ok());
    CHECK(h.pump_until([&] { return increments == 1; }, 10s));
    CHECK_EQ(count, static_cast<std::int64_t>(4));
    // Escape closes the view through msix.ui.close().
    k = KeyEvent{};
    k.virtual_key = 0x1B;
    CHECK(h.host().send_key(k).ok());
    CHECK(h.pump_until([&] { return h.state(v) == ViewState::closed; }, 10s));
}

} // namespace

MSIX_TEST(sdk_vanilla_template_runs_in_the_host) {
    run_template(std::filesystem::path(MSIX_UI_SDK_DIR) / "templates" / "vanilla");
}

MSIX_TEST(sdk_react_template_build_runs_in_the_host) {
    // The React template must be built first (npm install && npm run build); point the test
    // at its dist/ folder. Skipped otherwise: the build needs npm packages.
    wchar_t dist[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"MSIX_UI_REACT_TEMPLATE_DIST", dist, MAX_PATH)) {
        std::printf("         (skipped: set MSIX_UI_REACT_TEMPLATE_DIST to a built templates/react/dist)\n");
        return;
    }
    run_template(dist);
}

MSIX_TEST(cef_select_popup_is_a_separate_layer) {
    if (!Harness::cef()) {
        std::printf("         (CEF only: WebView2 draws popups in its own windows)\n");
        return;
    }
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.wait_report(v, "painted");
    h.cmd(v, "add_select");
    h.wait_report(v, "add_select");
    h.pump_for(200ms);
    const auto before = h.frames()->latest(v);
    MouseEvent m;
    m.x = 480;
    m.y = 74;
    m.kind = MouseEventKind::down;
    m.button = MouseButton::left;
    CHECK(h.host().send_mouse(v, m).ok());
    m.kind = MouseEventKind::up;
    CHECK(h.host().send_mouse(v, m).ok());
    CHECK(h.pump_until([&] {
        const auto p = h.frames()->popup(v);
        return p.visible && p.image.width > 0 && p.image.height > 0;
    }, 10s));
    const auto p = h.frames()->popup(v);
    std::printf("         popup %dx%d at (%d,%d)\n", p.image.width, p.image.height, p.rect.x, p.rect.y);
    // The popup sits below the <select>, inside the view, and did not replace the view frame.
    CHECK(p.rect.x >= 390 && p.rect.x <= 420 && p.rect.y >= 80);
    CHECK(p.image.width >= 150);
    const auto after = h.frames()->latest(v);
    CHECK_EQ(after.width, before.width);
    CHECK_EQ(after.height, before.height);
    // Escape closes it.
    KeyEvent k;
    k.virtual_key = 0x1B;
    CHECK(h.host().send_key(k).ok());
    k.kind = KeyEventKind::up;
    CHECK(h.host().send_key(k).ok());
    CHECK(h.pump_until([&] { return !h.frames()->popup(v).visible; }, 10s));
}

MSIX_TEST(application_can_decide_page_focus_requests) {
    Harness h;
    h.grant_focus_requests = false; // like a game that owns focus (UI-host FOCUS_REQUEST)
    h.add_resource("shop", {"ui.focus"});
    const ViewId v = h.open("shop");
    h.cmd(v, "focus_self");
    CHECK(h.wait_report(v, "focus_self").get_bool("ok")); // the page cannot tell
    CHECK(h.focus_requests == std::vector<ViewId>{v});
    CHECK(!h.host().focused_view().has_value());          // not granted yet
    CHECK(h.host().focus(v).ok());                        // the application grants it
    CHECK(h.host().focused_view() == std::optional<ViewId>(v));
}

MSIX_TEST(cef_native_dialogs_are_refused) {
    // Audit B002 M3: no native file picker or print dialog inside the game process.
    if (!Harness::cef()) {
        std::printf("         (CEF only: WebView2 shows these dialogs in its own windows; UI_SECURITY.md)\n");
        return;
    }
    Harness h;
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.wait_report(v, "painted");
    h.cmd(v, "add_file_input");
    h.wait_report(v, "add_file_input");
    MouseEvent m;
    m.x = 500;
    m.y = 135;
    m.kind = MouseEventKind::down;
    m.button = MouseButton::left;
    CHECK(h.host().send_mouse(v, m).ok());
    m.kind = MouseEventKind::up;
    CHECK(h.host().send_mouse(v, m).ok());
    CHECK(h.pump_until([&] {
        for (const auto& e : h.security())
            if (e.kind == "file_dialog_blocked") return true;
        return false;
    }, 10s));
    // window.print() returns at once and opens nothing (printing is disabled per context).
    h.cmd(v, "print");
    h.wait_report(v, "print", 10s);
    h.cmd(v, "info");
    CHECK(h.wait_report(v, "info").get_bool("ok")); // the page still works
}

MSIX_TEST(cef_oversized_messages_are_refused_in_the_renderer) {
    // Audit B002 L4: the renderer does not copy oversized messages across processes; the
    // host still reports them as before.
    if (!Harness::cef()) return;
    Harness h([](HostConfig& c) { c.limits.max_message_bytes = 4096; });
    h.add_resource("shop");
    const ViewId v = h.open("shop");
    h.cmd(v, "post_huge", obj({{"n", 100000}}));
    CHECK(h.pump_until([&] {
        for (const auto& e : h.security())
            if (e.kind == "bridge_violation" && e.detail.find("UTF-16 units") != std::string::npos) return true;
        return false;
    }, 10s));
    h.cmd(v, "info");
    CHECK(h.wait_report(v, "info").get_bool("ok"));
}
