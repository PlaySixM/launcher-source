// Minimal external application using the installed msix_ui package: one off-screen
// window, one view, one application method. The page calls it and the program exits 0
// when the round trip worked. Everything here uses public headers only.
#include <msix/ui/msix_ui.hpp>

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <filesystem>

namespace ui = msix::ui;

int main() {
    const auto v = ui::library_version();
    std::printf("msix_ui %d.%d.%d (headers %d.%d)\n", v.major, v.minor, v.patch, MSIX_UI_VERSION_MAJOR,
                MSIX_UI_VERSION_MINOR);
    if (v.major != MSIX_UI_VERSION_MAJOR || v.minor < MSIX_UI_VERSION_MINOR) return 4;

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"consumer", WS_POPUP, -3000, -3000,
                                640, 480, nullptr, nullptr, nullptr, nullptr);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);

    auto content = std::make_shared<ui::MemoryContentProvider>();
    content->add("hello", "index.html",
                 "<!doctype html><script src=\"/_msix/msix-ui.js\"></script><script src=\"app.js\"></script>");
    content->add("hello", "app.js",
                 "msix.request('consumer.greet', { name: 'MSix' })"
                 ".then((r) => msix.request('consumer.done', { ok: r.greeting === 'Hello, MSix' }));");

    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    ui::HostConfig cfg;
    cfg.window = hwnd;
    cfg.content = content;
    cfg.keep_active_when_occluded = true;
    cfg.user_data_dir = std::filesystem::path(tmp) / (L"msix_ui_consumer_" + std::to_wstring(GetCurrentProcessId()));
    auto host = ui::Host::create(std::move(cfg));
    if (!host) {
        std::printf("Host::create failed: %s\n", host.error().message.c_str());
        return 2;
    }
    ui::ResourceManifest m;
    m.id = "hello";
    m.permissions.push_back(ui::parse_permission("app.call:consumer.*").value());
    (void)host.value()->register_resource(m);

    ui::MethodOptions greet;
    greet.params = ui::Schema::compile_text(
                       R"({"type":"object","required":["name"],"properties":{"name":{"type":"string","maxLength":32}}})")
                       .value();
    (void)host.value()->register_method("consumer.greet", greet,
                                        [](const ui::RequestInfo&, const ui::json::Value& p, ui::Responder r) {
                                            r.resolve(ui::json::Value::object({{"greeting", "Hello, " + p.get_string("name")}}));
                                        });
    int result = -1;
    ui::MethodOptions done;
    done.params = ui::Schema::compile_text(R"({"type":"object","required":["ok"],"properties":{"ok":{"type":"boolean"}}})").value();
    (void)host.value()->register_method("consumer.done", done,
                                        [&](const ui::RequestInfo&, const ui::json::Value& p, ui::Responder r) {
                                            result = p.get_bool("ok") ? 0 : 1;
                                            r.resolve();
                                        });
    ui::ViewConfig vc;
    vc.resource_id = "hello";
    if (!host.value()->create_view(vc)) return 3;

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    MSG msg;
    while (result < 0 && std::chrono::steady_clock::now() < deadline) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    }
    host.value().reset();
    DestroyWindow(hwnd);
    std::printf("round trip %s\n", result == 0 ? "OK" : "FAILED");
    return result == 0 ? 0 : 1;
}
