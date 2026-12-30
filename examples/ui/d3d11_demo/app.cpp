// MSix UI off-screen demo: a standalone Direct3D 11 application (the stand-in for a game)
// that renders its own scene and composites msix_ui views delivered as frames
// (RenderMode::offscreen_frames, CEF backend). The six interfaces, the synthetic server and
// the self-test flows are the same as in the WebView2 demo host.
//
//   F1 inventory  F2 bank  F3 dealership  F4 character  F5 HUD  F6 notification + dialog  F7 property
//   Esc closes the focused interface.
//
// Options: --selftest (all six interfaces run their flows; exit code 0 when all pass)
//          --offscreen (window off-screen, for automated runs)  --devtools
//          --frames N (exit after N rendered frames and print frame statistics)
#include "app.hpp"

#include "renderer.hpp"
#include "../demo_host/synthetic_server.hpp"

#include "msix/ui/msix_ui.hpp"

#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace ui = msix::ui;
using ui::json::Value;

namespace demo {

namespace {

const char* kResources[] = {"hud", "notifications", "inventory", "bank", "dealership", "character", "property"};

class Script final : public ui::ScriptBridge {
public:
    explicit Script(SyntheticServer& s) : server_(s) {}
    void call(const ui::RequestInfo&, std::string_view fn, const Value& args, ui::Responder r) override {
        std::string code;
        Value v = server_.script_call(std::string(fn), args, code);
        if (code.empty()) r.resolve(std::move(v));
        else r.reject(code, v.is_string() ? v.as_string() : "script error");
    }

private:
    SyntheticServer& server_;
};

struct App final : ui::HostEvents {
    HWND hwnd = nullptr;
    Renderer renderer;
    std::unique_ptr<ui::Host> host;
    std::unique_ptr<SyntheticServer> server;
    std::map<std::string, ui::ViewId> open;
    std::map<ui::ViewId, std::string> resource_of;
    std::optional<ui::ViewId> mouse_view;
    bool capturing = false;
    HCURSOR cursor = LoadCursor(nullptr, IDC_ARROW);
    bool selftest = false;
    std::set<std::string> passed;
    std::map<std::string, std::string> failed;
    float scale = 1.0f;

    ui::Rect rect_for(const std::string& id) const {
        RECT rc;
        GetClientRect(hwnd, &rc);
        const int w = std::max<int>(rc.right, 1), h = std::max<int>(rc.bottom, 1);
        if (id == "hud" || id == "notifications") return {0, 0, w, h};
        const int pw = std::min(w - 40, static_cast<int>(980 * scale));
        const int ph = std::min(h - 40, static_cast<int>(620 * scale));
        return {(w - pw) / 2, (h - ph) / 2, std::max(pw, 1), std::max(ph, 1)};
    }

    void layout() {
        for (const auto& [id, view] : open) (void)host->set_bounds(view, rect_for(id));
    }

    void toggle(const std::string& id) {
        if (auto it = open.find(id); it != open.end()) {
            (void)host->close_view(it->second);
            return;
        }
        ui::ViewConfig c;
        c.resource_id = id;
        c.bounds = rect_for(id);
        c.scale = scale;
        c.partition = "demo-server";
        if (id == "hud") {
            c.z_order = 0;
            c.input_enabled = false;
        } else if (id == "notifications") {
            c.z_order = 100;
            c.input_enabled = false;
        } else {
            c.z_order = 10;
        }
        if (selftest) c.query = "selftest=1";
        auto v = host->create_view(c);
        if (!v) {
            std::fprintf(stderr, "cannot open %s: %s\n", id.c_str(), v.error().message.c_str());
            return;
        }
        open[id] = v.value();
        resource_of[v.value()] = id;
        if (id != "hud" && id != "notifications") (void)host->focus(v.value());
    }

    std::vector<ui::ViewInfo> draw_order() const {
        auto v = host->views();
        std::stable_sort(v.begin(), v.end(), [](const ui::ViewInfo& a, const ui::ViewInfo& b) { return a.z_order < b.z_order; });
        return v;
    }

    // HostEvents
    void on_view_state(ui::ViewId view, ui::ViewState s) override {
        if (s == ui::ViewState::closed) {
            if (auto it = resource_of.find(view); it != resource_of.end()) {
                open.erase(it->second);
                resource_of.erase(it);
            }
            renderer.forget(view);
            if (mouse_view == view) mouse_view.reset();
        }
    }
    void on_view_failure(ui::ViewId view, ui::FailureKind k, bool recovering) override {
        std::fprintf(stderr, "view %u failure: %s (%s)\n", view, ui::to_string(k), recovering ? "recovering" : "gave up");
    }
    void on_security_event(const ui::SecurityEvent& e) override {
        std::fprintf(stderr, "security[%u] %s: %s\n", e.view, e.kind.c_str(), e.detail.c_str());
    }
    void on_cursor(ui::ViewId view, void* c) override {
        if (mouse_view == view && c) {
            cursor = static_cast<HCURSOR>(c);
            SetCursor(cursor);
        }
    }

    void mouse(UINT msg, WPARAM wp, LPARAM lp) {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) ScreenToClient(hwnd, &pt);
        std::optional<ui::ViewId> target = capturing ? mouse_view : host->hit_test(pt.x, pt.y);
        if (target != mouse_view && !capturing) {
            if (mouse_view) {
                ui::MouseEvent leave;
                leave.kind = ui::MouseEventKind::leave;
                (void)host->send_mouse(*mouse_view, leave);
            }
            mouse_view = target;
            if (!target) cursor = LoadCursor(nullptr, IDC_ARROW);
        }
        if (!target) return;
        const auto info = host->view_info(*target);
        if (!info) return;
        ui::MouseEvent e;
        e.x = pt.x - info->bounds.x;
        e.y = pt.y - info->bounds.y;
        e.modifiers = ui::current_modifiers();
        switch (msg) {
        case WM_MOUSEMOVE: e.kind = ui::MouseEventKind::move; break;
        case WM_LBUTTONDOWN: e.kind = ui::MouseEventKind::down; e.button = ui::MouseButton::left; break;
        case WM_LBUTTONUP: e.kind = ui::MouseEventKind::up; e.button = ui::MouseButton::left; break;
        case WM_RBUTTONDOWN: e.kind = ui::MouseEventKind::down; e.button = ui::MouseButton::right; break;
        case WM_RBUTTONUP: e.kind = ui::MouseEventKind::up; e.button = ui::MouseButton::right; break;
        case WM_MBUTTONDOWN: e.kind = ui::MouseEventKind::down; e.button = ui::MouseButton::middle; break;
        case WM_MBUTTONUP: e.kind = ui::MouseEventKind::up; e.button = ui::MouseButton::middle; break;
        case WM_MOUSEWHEEL: e.kind = ui::MouseEventKind::wheel; e.wheel_delta = GET_WHEEL_DELTA_WPARAM(wp); break;
        case WM_MOUSEHWHEEL: e.kind = ui::MouseEventKind::hwheel; e.wheel_delta = GET_WHEEL_DELTA_WPARAM(wp); break;
        default: return;
        }
        if (e.kind == ui::MouseEventKind::down) {
            capturing = true;
            SetCapture(hwnd);
        } else if (e.kind == ui::MouseEventKind::up) {
            capturing = false;
            ReleaseCapture();
        }
        (void)host->send_mouse(*target, e);
    }

    bool key(UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_KEYDOWN) {
            switch (wp) {
            case VK_F1: toggle("inventory"); return true;
            case VK_F2: toggle("bank"); return true;
            case VK_F3: toggle("dealership"); return true;
            case VK_F4: toggle("character"); return true;
            case VK_F7: toggle("property"); return true;
            case VK_F5: toggle("hud"); return true;
            case VK_F6:
                server->notify("warning", "Speed camera", "You were caught doing 84 km/h in a 50 zone.");
                (void)server->show_dialog("Pay the fine?", "A fine of 150 has been issued. Pay it now?", {"Pay now", "Contest"});
                return true;
            case VK_ESCAPE:
                if (auto f = host->focused_view()) {
                    if (resource_of[*f] != "hud" && resource_of[*f] != "notifications") (void)host->close_view(*f);
                }
                return true;
            default: break;
            }
        }
        if (auto e = ui::key_event_from_win32(msg, wp, lp)) {
            if (host->focused_view()) (void)host->send_key(*e);
            return true;
        }
        return false;
    }
};

App* g_app = nullptr;

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* app = g_app;
    if (app && app->host) {
        switch (msg) {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: app->mouse(msg, wp, lp); return 0;
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
        case WM_CHAR:
            if (app->key(msg, wp, lp)) return 0;
            break;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && app->mouse_view) {
                SetCursor(app->cursor);
                return TRUE;
            }
            break;
        case WM_SIZE:
            app->renderer.resize(LOWORD(lp), HIWORD(lp));
            app->layout();
            break;
        case WM_TIMER: app->server->tick(); return 0;
        default: break;
        }
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

std::filesystem::path exe_dir() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return std::filesystem::path(p).parent_path();
}

} // namespace

int run_demo(const std::vector<std::wstring>& args) {
    bool selftest = false, offscreen = false, devtools = false;
    long long frame_limit = 0;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == L"--selftest") selftest = true;
        else if (args[i] == L"--offscreen") offscreen = true;
        else if (args[i] == L"--devtools") devtools = true;
        else if (args[i] == L"--frames" && i + 1 < args.size()) frame_limit = _wtoll(args[++i].c_str());
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"MSixUiD3D11Demo";
    RegisterClassExW(&wc);
    const DWORD ex = offscreen ? (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE) : 0;
    HWND hwnd = CreateWindowExW(ex, wc.lpszClassName, L"MSix UI off-screen demo (Direct3D 11 + CEF)", WS_OVERLAPPEDWINDOW,
                                offscreen ? -5000 : CW_USEDEFAULT, offscreen ? -5000 : CW_USEDEFAULT, 1440, 900, nullptr,
                                nullptr, wc.hInstance, nullptr);
    ShowWindow(hwnd, offscreen ? SW_SHOWNOACTIVATE : SW_SHOW);

    App app;
    app.hwnd = hwnd;
    app.selftest = selftest;
    app.scale = static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f;
    g_app = &app;
    std::string error;
    if (!app.renderer.init(hwnd, error)) {
        std::fprintf(stderr, "renderer: %s\n", error.c_str());
        return 2;
    }

    ui::HostConfig cfg;
    cfg.window = hwnd; // IME/accessibility parent only; nothing is composed into it by msix_ui
    cfg.render_mode = ui::RenderMode::offscreen_frames;
    cfg.frame_sink = &app.renderer;
    cfg.content = std::make_shared<ui::DirectoryContentProvider>(exe_dir() / "ui");
    cfg.developer_tools = devtools;
    if (selftest || offscreen) {
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        cfg.user_data_dir = std::filesystem::path(tmp) / (L"msix_ui_d3d_" + std::to_wstring(GetCurrentProcessId()));
    }
    auto host = ui::Host::create(std::move(cfg), &app);
    if (!host) {
        std::fprintf(stderr, "msix_ui: %s\n", host.error().message.c_str());
        if (!offscreen && !selftest) MessageBoxA(nullptr, host.error().message.c_str(), "MSix UI off-screen demo", MB_ICONERROR);
        return 2;
    }
    app.host = std::move(host).value();
    const auto caps = app.host->capabilities();
    std::printf("engine %s %s (shared textures: %s)\n", caps.engine.c_str(), caps.engine_version.c_str(),
                caps.shared_texture_frames ? "yes" : "no");

    for (const char* id : kResources) {
        std::ifstream f(exe_dir() / "ui" / id / "manifest.json", std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        auto m = ui::parse_manifest_text(ss.str());
        if (!m || m->id != id) {
            std::fprintf(stderr, "bad manifest for %s\n", id);
            return 3;
        }
        (void)app.host->register_resource(m.value());
    }
    app.server = std::make_unique<SyntheticServer>(*app.host);
    if (!app.server->register_methods()) return 3;
    app.host->set_script_bridge(std::make_shared<Script>(*app.server));
    app.server->on_dialogs_changed = [&app](bool open_dialog) {
        auto it = app.open.find("notifications");
        if (it == app.open.end()) return;
        (void)app.host->set_input_enabled(it->second, open_dialog);
        if (open_dialog) (void)app.host->focus(it->second);
    };
    if (selftest) {
        ui::MethodOptions o;
        o.params = ui::Schema::compile_text(R"({"type":"object","required":["name","ok"],"additionalProperties":false,
            "properties":{"name":{"type":"string","maxLength":32},"ok":{"type":"boolean"},
                          "detail":{"type":"string","maxLength":400}}})").value();
        (void)app.host->register_method("demo.selftest", o, [&app](const ui::RequestInfo& r, const Value& p, ui::Responder resp) {
            const std::string name = p.get_string("name");
            if (name != r.resource_id) return void(resp.reject("wrong_resource", "report your own resource"));
            if (p.get_bool("ok")) app.passed.insert(name);
            else app.failed[name] = p.get_string("detail");
            std::printf("selftest %-14s %s %s\n", name.c_str(), p.get_bool("ok") ? "PASS" : "FAIL", p.get_string("detail").c_str());
            std::fflush(stdout);
            resp.resolve();
        });
    }

    SetTimer(hwnd, 1, 1000, nullptr);
    app.toggle("hud");
    app.toggle("notifications");
    if (selftest) {
        for (const char* id : {"inventory", "bank", "dealership", "character", "property"}) app.toggle(id);
    } else {
        app.toggle("character");
    }

    const auto start = std::chrono::steady_clock::now();
    bool dialog_sent = false;
    long long frames = 0;
    std::vector<double> frame_ms;
    auto last = std::chrono::steady_clock::now();
    int exit_code = 0;
    MSG msg;
    for (bool running = true; running;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) running = false;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;
        const auto now = std::chrono::steady_clock::now();
        const double t = std::chrono::duration<double>(now - start).count();
        app.renderer.render(t, app.draw_order()); // presents with vsync
        frame_ms.push_back(std::chrono::duration<double, std::milli>(now - last).count());
        last = now;
        ++frames;
        if (frame_limit && frames >= frame_limit) break;
        if (selftest) {
            if (!dialog_sent && app.passed.count("notifications") == 0 && t > 1.0)
                dialog_sent = app.server->show_dialog("Self-test", "Choose OK", {"OK", "Cancel"}) > 0;
            if (app.passed.size() + app.failed.size() == std::size(kResources)) {
                exit_code = app.failed.empty() && app.server->last_dialog_choice() == "OK" ? 0 : 1;
                break;
            }
            if (t > 120) {
                std::printf("selftest timed out: %zu passed, %zu failed\n", app.passed.size(), app.failed.size());
                exit_code = 1;
                break;
            }
        }
    }
    if (selftest)
        std::printf("selftest: %zu/%zu interfaces passed, dialog \"%s\", %lld frames rendered, %llu UI frames received "
                    "(%llu shared textures)\n",
                    app.passed.size(), std::size(kResources), app.server->last_dialog_choice().c_str(), frames,
                    static_cast<unsigned long long>(app.renderer.frames_received()),
                    static_cast<unsigned long long>(app.renderer.shared_frames()));
    if (frame_limit && !frame_ms.empty()) {
        std::sort(frame_ms.begin() + 1, frame_ms.end());
        const auto pct = [&](double p) { return frame_ms[1 + static_cast<std::size_t>(p * (frame_ms.size() - 2))]; };
        std::printf("frames %lld: frame time p50 %.2f ms, p95 %.2f ms, p99 %.2f ms; UI frames received %llu (shared %llu), "
                    "last copy %.3f ms\n",
                    frames, pct(0.5), pct(0.95), pct(0.99), static_cast<unsigned long long>(app.renderer.frames_received()),
                    static_cast<unsigned long long>(app.renderer.shared_frames()), app.renderer.last_copy_ms());
    }
    KillTimer(hwnd, 1);
    app.host.reset();
    g_app = nullptr;
    DestroyWindow(hwnd);
    return exit_code;
}

} // namespace demo
