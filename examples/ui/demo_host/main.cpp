// MSix UI demo host: a standalone Win32 application standing in for a game client.
//
// The window draws an animated "game world" with GDI; msix_ui composes six community-style
// interfaces above it (inventory, bank, dealership, character creation, HUD, notifications).
// All state lives in demo::SyntheticServer; the pages only send validated requests.
//
//   F1 inventory   F2 bank   F3 dealership   F4 characters   F7 property
//   F5 toggle HUD  F6 sample notification + dialog   Esc close the focused interface
//
// Options:
//   --screenshot <file.bmp> [--show <interface>]  capture the window (documentation aid)
//   --panel-width <px>                            panel width in DIPs (default 980)
//   --selftest     open every interface with ?selftest=1; each page runs a scripted flow
//                  and reports; exits 0 when all seven passed (used by CTest)
//   --offscreen    place the window off-screen and keep views active (automated runs)
//   --devtools     enable DevTools / context menus in the pages
#include "synthetic_server.hpp"

#include "msix/ui/msix_ui.hpp"

#include <windows.h>
#include <windowsx.h>

#include <chrono>
#include <cmath>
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

namespace {

const char* kResources[] = {"hud", "notifications", "inventory", "bank", "dealership", "character", "property"};

struct App;
App* g_app = nullptr;

class Script final : public ui::ScriptBridge {
public:
    explicit Script(demo::SyntheticServer& s) : server_(s) {}
    void call(const ui::RequestInfo&, std::string_view fn, const Value& args, ui::Responder r) override {
        std::string code;
        Value v = server_.script_call(std::string(fn), args, code);
        if (code.empty()) r.resolve(std::move(v));
        else r.reject(code, v.is_string() ? v.as_string() : "script error");
    }

private:
    demo::SyntheticServer& server_;
};

struct App final : ui::HostEvents {
    HWND hwnd = nullptr;
    std::unique_ptr<ui::Host> host;
    std::unique_ptr<demo::SyntheticServer> server;
    std::map<std::string, ui::ViewId> open;     // resource -> view
    std::map<ui::ViewId, std::string> resource_of;
    std::optional<ui::ViewId> mouse_view;       // view under the mouse / capturing it
    bool capturing = false;
    HCURSOR cursor = LoadCursor(nullptr, IDC_ARROW);
    bool selftest = false;
    std::set<std::string> passed;
    std::map<std::string, std::string> failed;
    double phase = 0;
    float scale = 1.0f;
    int panel_width = 980; // --panel-width: narrower panels (layout checks)

    // ---- layout --------------------------------------------------------------------------
    ui::Rect rect_for(const std::string& id) const {
        RECT rc;
        GetClientRect(hwnd, &rc);
        const int w = rc.right, h = rc.bottom;
        if (id == "hud" || id == "notifications") return {0, 0, std::max(w, 1), std::max(h, 1)};
        const int pw = std::min(w - 40, static_cast<int>(panel_width * scale));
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
            c.input_enabled = false; // click-through overlay
        } else if (id == "notifications") {
            c.z_order = 100;
            c.input_enabled = false; // enabled only while a dialog is open (see on_dialogs_changed)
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

    // ---- HostEvents ------------------------------------------------------------------------
    void on_view_state(ui::ViewId view, ui::ViewState s) override {
        if (s == ui::ViewState::closed) {
            auto it = resource_of.find(view);
            if (it != resource_of.end()) {
                open.erase(it->second);
                resource_of.erase(it);
            }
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

    // ---- input ---------------------------------------------------------------------------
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
                server->show_dialog("Pay the fine?", "A fine of 150 has been issued. Pay it now?", {"Pay now", "Contest"});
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

    // ---- "game world" painting -------------------------------------------------------------
    void paint() {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        const int horizon = static_cast<int>(rc.bottom * 55 / 100);
        for (int y = 0; y < horizon; y += 4) { // sky gradient
            const int t = y * 255 / std::max(horizon, 1);
            HBRUSH b = CreateSolidBrush(RGB(30 + t / 4, 60 + t / 3, 110 + t / 2));
            RECT r{0, y, rc.right, y + 4};
            FillRect(mem, &r, b);
            DeleteObject(b);
        }
        HBRUSH ground = CreateSolidBrush(RGB(48, 56, 52));
        RECT g{0, horizon, rc.right, rc.bottom};
        FillRect(mem, &g, ground);
        DeleteObject(ground);
        HPEN lane = CreatePen(PS_SOLID, 6, RGB(220, 200, 90));
        HGDIOBJ op = SelectObject(mem, lane);
        const int offset = static_cast<int>(phase * 40) % 120;
        for (int x = -120 + offset; x < rc.right; x += 120) {
            MoveToEx(mem, x, (horizon + rc.bottom) / 2, nullptr);
            LineTo(mem, x + 60, (horizon + rc.bottom) / 2);
        }
        SelectObject(mem, op);
        DeleteObject(lane);
        for (int i = 0; i < 9; ++i) { // skyline
            const int bx = (i * 173 + 40) % std::max<LONG>(rc.right, 1);
            const int bh = 80 + (i * 61) % 160;
            HBRUSH b = CreateSolidBrush(RGB(25 + i * 3, 30 + i * 2, 45 + i * 4));
            RECT r{bx, horizon - bh, bx + 110, horizon};
            FillRect(mem, &r, b);
            DeleteObject(b);
        }
        const int car_x = static_cast<int>((std::sin(phase * 0.6) * 0.4 + 0.5) * (rc.right - 160));
        HBRUSH car = CreateSolidBrush(RGB(200, 40, 50));
        RECT c{car_x, rc.bottom - 140, car_x + 160, rc.bottom - 90};
        FillRect(mem, &c, car);
        DeleteObject(car);
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(235, 235, 235));
        const wchar_t* help = L"MSix UI demo host  |  F1 inventory  F2 bank  F3 dealership  F4 character  F5 HUD  "
                              L"F6 notification  F7 property  Esc close";
        TextOutW(mem, 12, rc.bottom - 28, help, static_cast<int>(wcslen(help)));
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
    }
};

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
        case WM_SIZE: app->layout(); break;
        case WM_PAINT: app->paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_TIMER:
            if (wp == 1) {
                app->phase += 1.0 / 30.0;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (wp == 2) {
                app->server->tick();
            }
            return 0;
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

int main(int argc, char** argv) {
    bool selftest = false, offscreen = false, devtools = false;
    int panel_width = 980;
    std::wstring screenshot;
    std::string show = "dealership"; // interface on top in --screenshot mode
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--screenshot" && i + 1 < argc) screenshot = std::filesystem::path(argv[++i]).wstring();
        if (a == "--show" && i + 1 < argc) show = argv[++i];
        if (a == "--panel-width" && i + 1 < argc) panel_width = std::clamp(std::atoi(argv[++i]), 320, 1600);
        if (a == "--selftest") selftest = true;
        else if (a == "--offscreen") offscreen = true;
        else if (a == "--devtools") devtools = true;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"MSixUiDemoHost";
    RegisterClassExW(&wc);
    const DWORD ex = offscreen ? (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE) : 0;
    HWND hwnd = CreateWindowExW(ex, wc.lpszClassName, L"MSix UI demo host", WS_OVERLAPPEDWINDOW,
                                offscreen ? -5000 : CW_USEDEFAULT, offscreen ? -5000 : CW_USEDEFAULT, 1440, 900, nullptr,
                                nullptr, wc.hInstance, nullptr);
    ShowWindow(hwnd, offscreen ? SW_SHOWNOACTIVATE : SW_SHOW);

    App app;
    app.hwnd = hwnd;
    app.selftest = selftest;
    app.scale = static_cast<float>(GetDpiForWindow(hwnd)) / 96.0f;
    app.panel_width = panel_width;
    g_app = &app;

    ui::HostConfig cfg;
    cfg.window = hwnd;
    cfg.content = std::make_shared<ui::DirectoryContentProvider>(exe_dir() / "ui");
    cfg.developer_tools = devtools;
    cfg.keep_active_when_occluded = offscreen;
    if (selftest || offscreen) {
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        cfg.user_data_dir = std::filesystem::path(tmp) / (L"msix_ui_demo_" + std::to_wstring(GetCurrentProcessId()));
    }
    auto host = ui::Host::create(std::move(cfg), &app);
    if (!host) {
        std::fprintf(stderr, "msix_ui: %s\n", host.error().message.c_str());
        MessageBoxA(nullptr, host.error().message.c_str(), "MSix UI demo host", MB_ICONERROR);
        return 2;
    }
    app.host = std::move(host).value();
    std::printf("engine %s %s\n", app.host->capabilities().engine.c_str(), app.host->capabilities().engine_version.c_str());

    // Resources: manifest.json in each folder (the stand-in for the MSix resource system).
    for (const char* id : kResources) {
        std::ifstream f(exe_dir() / "ui" / id / "manifest.json", std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        auto m = ui::parse_manifest_text(ss.str());
        if (!m || m->id != id) {
            std::fprintf(stderr, "bad manifest for %s: %s\n", id, m ? "id mismatch" : m.error().message.c_str());
            return 3;
        }
        (void)app.host->register_resource(m.value());
    }
    app.server = std::make_unique<demo::SyntheticServer>(*app.host);
    if (!app.server->register_methods()) {
        std::fprintf(stderr, "method registration failed\n");
        return 3;
    }
    app.host->set_script_bridge(std::make_shared<Script>(*app.server));
    // The notifications overlay covers the window; it takes input only while a dialog is open.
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
            std::printf("selftest %-14s %s %s\n", name.c_str(), p.get_bool("ok") ? "PASS" : "FAIL",
                        p.get_string("detail").c_str());
            std::fflush(stdout);
            resp.resolve();
        });
    }

    SetTimer(hwnd, 1, 33, nullptr);
    SetTimer(hwnd, 2, 1000, nullptr);
    app.toggle("hud");
    app.toggle("notifications");
    if (selftest) {
        for (const char* id : {"inventory", "bank", "dealership", "character", "property"}) app.toggle(id);
    } else {
        app.toggle("character");
    }

    if (!screenshot.empty()) {
        // Documentation aid: open the dealership, raise a toast, capture the window
        // (PrintWindow with PW_RENDERFULLCONTENT includes the composed WebView2 visuals).
        if (show != "character") app.toggle("character"); // one panel at a time, as in a game
        if (show != "character" && show != "hud" && show != "notifications") app.toggle(show);
        const auto t0 = std::chrono::steady_clock::now();
        MSG m;
        bool notified = false;
        while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(6)) {
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            if (!notified && std::chrono::steady_clock::now() - t0 > std::chrono::seconds(3)) {
                app.server->notify("success", "Vehicle purchased", "Pip is waiting outside. Plate MSX 042.");
                notified = true;
            }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
        RECT rc;
        GetClientRect(hwnd, &rc);
        HDC wdc = GetDC(hwnd);
        HDC mem = CreateCompatibleDC(wdc);
        HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
        SelectObject(mem, bmp);
        PrintWindow(hwnd, mem, PW_CLIENTONLY | PW_RENDERFULLCONTENT);
        BITMAPINFOHEADER bi{sizeof bi, rc.right, -rc.bottom, 1, 32, BI_RGB};
        std::vector<std::uint8_t> px(static_cast<std::size_t>(rc.right) * rc.bottom * 4);
        GetDIBits(mem, bmp, 0, rc.bottom, px.data(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS);
        BITMAPFILEHEADER fh{0x4D42, static_cast<DWORD>(sizeof fh + sizeof bi + px.size()), 0, 0, sizeof fh + sizeof bi};
        std::ofstream f(screenshot, std::ios::binary);
        f.write(reinterpret_cast<const char*>(&fh), sizeof fh);
        f.write(reinterpret_cast<const char*>(&bi), sizeof bi);
        f.write(reinterpret_cast<const char*>(px.data()), static_cast<std::streamsize>(px.size()));
        DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(hwnd, wdc);
        app.host.reset();
        g_app = nullptr;
        DestroyWindow(hwnd);
        return f ? 0 : 1;
    }
    const auto start = std::chrono::steady_clock::now();
    bool dialog_sent = false;
    MSG msg;
    int exit_code = 0;
    for (;;) {
        if (selftest) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) break;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            const auto elapsed = std::chrono::steady_clock::now() - start;
            if (!dialog_sent && app.passed.count("notifications") == 0 && elapsed > std::chrono::seconds(1)) {
                // The notifications page answers this dialog in self-test mode. Events are not
                // queued for pages that have not subscribed yet, so retry until one received it.
                dialog_sent = app.server->show_dialog("Self-test", "Choose OK", {"OK", "Cancel"}) > 0;
            }
            if (app.passed.size() + app.failed.size() == std::size(kResources)) {
                exit_code = app.failed.empty() && app.server->last_dialog_choice() == "OK" ? 0 : 1;
                break;
            }
            if (elapsed > std::chrono::seconds(90)) {
                std::printf("selftest timed out: %zu passed, %zu failed\n", app.passed.size(), app.failed.size());
                exit_code = 1;
                break;
            }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
            continue;
        }
        const BOOL r = GetMessageW(&msg, nullptr, 0, 0);
        if (r <= 0) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (selftest) {
        std::printf("selftest: %zu/%zu interfaces passed, dialog choice \"%s\", cash %lld bank %lld, vehicles %zu\n",
                    app.passed.size(), std::size(kResources), app.server->last_dialog_choice().c_str(),
                    static_cast<long long>(app.server->cash()), static_cast<long long>(app.server->bank()),
                    app.server->owned().size());
    }
    KillTimer(hwnd, 1);
    KillTimer(hwnd, 2);
    app.host.reset();
    g_app = nullptr;
    DestroyWindow(hwnd);
    return exit_code;
}
