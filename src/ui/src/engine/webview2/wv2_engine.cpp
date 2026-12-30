// WebView2 engine backend: visual (DirectComposition) hosting, one composition
// controller per view, request interception, navigation lockdown, input injection.
// Everything WebView2-specific in msix_ui lives in this file.
#include "engine/engine.hpp"

#include "core/keymap.hpp"
#include "core/utf.hpp"
#include "msix/ui/json.hpp"

#include <windows.h>

#include <dcomp.h>
#include <psapi.h>
#include <shlwapi.h>
#include <wrl.h>

#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include <algorithm>
#include <chrono>
#include <string>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace msix::ui::detail {

/// An environment variable's value (empty when unset), without the CRT's deprecated _wgetenv.
static std::wstring env_value(const wchar_t* name) {
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n) return {};
    std::wstring v(n, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, v.data(), n);
    v.resize(got < n ? got : 0);
    return v;
}

namespace {

std::string hr_text(HRESULT hr) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "0x%08lX", static_cast<unsigned long>(hr));
    return buf;
}

std::string take_string(LPWSTR s) {
    if (!s) return {};
    std::string out = narrow(s);
    CoTaskMemFree(s);
    return out;
}

// Pumps messages until `done()` or the timeout; used only for shutdown waits.
void pump_until(const std::function<bool()>& done, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    MSG msg;
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (done()) break;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    }
}

class Wv2Engine;

// ---------------------------------------------------------------------------------------

class Wv2View final : public EngineView {
public:
    Wv2View(Wv2Engine& engine, const EngineViewParams& params, EngineViewClient& client);
    ~Wv2View() override { close(); }

    void start();

    void navigate(const std::string& url) override {
        if (webview_) webview_->Navigate(widen(url).c_str());
    }
    void reload() override {
        if (webview_) webview_->Reload();
    }
    bool post_message(const std::string& json) override {
        if (!webview_) return false;
        return SUCCEEDED(webview_->PostWebMessageAsJson(widen(json).c_str()));
    }
    void set_visible(bool visible) override {
        params_.visible = visible;
        if (!controller_) return;
        controller_->put_IsVisible(visible ? TRUE : FALSE);
        // Hidden views release memory; visible views get normal priority back.
        ComPtr<ICoreWebView2_19> w19;
        if (webview_ && SUCCEEDED(webview_.As(&w19)))
            w19->put_MemoryUsageTargetLevel(visible ? COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL
                                                    : COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW);
    }
    void set_bounds(Rect b) override;
    void set_scale(float scale) override {
        params_.scale = scale;
        ComPtr<ICoreWebView2Controller3> c3;
        if (controller_ && SUCCEEDED(controller_.As(&c3))) c3->put_RasterizationScale(scale);
    }
    void send_mouse(const MouseEvent& e) override;
    void send_key(const KeyEvent& e) override;
    void set_focused(bool focused) override {
        focused_ = focused;
        cdp("Emulation.setFocusEmulationEnabled",
            json::Value::object({{"enabled", focused}}));
    }
    void crash_renderer() override { cdp("Page.crash", json::Value::object()); }
    /// Makes the page produce a new frame (after its visual was re-attached to the tree).
    void repaint() {
        if (!controller_ || !params_.visible) return;
        controller_->put_IsVisible(FALSE);
        controller_->put_IsVisible(TRUE);
    }
    void close() override;
    void detach() override {
        *alive_ = false;
        // Stop the page now; it is closed on the next message-loop turn (audit R-H2).
        if (webview_) webview_->Stop();
        if (controller_) controller_->put_IsVisible(FALSE);
    }

    IDCompositionVisual* visual() const { return visual_.Get(); }
    ICoreWebView2* webview() const { return webview_.Get(); }

private:
    void on_created(HRESULT hr, ICoreWebView2CompositionController* cc, ICoreWebView2Controller* windowed);
    void configure();
    void cdp(const char* method, const json::Value& params);

    Wv2Engine& engine_;
    EngineViewParams params_;
    EngineViewClient& client_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    ComPtr<IDCompositionVisual2> visual_;
    ComPtr<ICoreWebView2CompositionController> composition_;
    ComPtr<ICoreWebView2Controller> controller_;
    ComPtr<ICoreWebView2> webview_;
    bool focused_ = false;
    bool closed_ = false;
};

// ---------------------------------------------------------------------------------------

class Wv2Engine final : public Engine {
public:
    Wv2Engine(const EngineConfig& config, EngineEvents& events) : config_(config), events_(events) {}
    ~Wv2Engine() override { shutdown(std::chrono::milliseconds(3000)); }

    Result<void> start();

    Capabilities capabilities() const override {
        Capabilities c;
        c.engine = "webview2";
        c.engine_version = version_;
        c.window_composition = true;
        c.offscreen_frames = false;
        c.shared_texture_frames = false;
        c.transparency = true;
        c.keyboard_injection = true;
        c.mouse_injection = true;
        c.ime_composition = false;
        c.per_view_process_isolation = true;
        c.storage_partitions = true;
        return c;
    }
    bool ready() const override { return env_ != nullptr; }

    std::unique_ptr<EngineView> create_view(const EngineViewParams& params, EngineViewClient& client) override {
        auto v = std::make_unique<Wv2View>(*this, params, client);
        v->start();
        return v;
    }

    void restack(const std::vector<EngineView*>& bottom_to_top) override;

    Result<MemoryReport> memory_usage() const override;

    std::uint32_t browser_process_id() const override { return browser_pid_; }

    void shutdown(std::chrono::milliseconds timeout) override;

    // ---- used by Wv2View ---------------------------------------------------------------
    ICoreWebView2Environment* env() const { return env_.Get(); }
    IDCompositionDesktopDevice* dcomp() const { return dcomp_.Get(); }
    /// PlaySixM/launcher#16 (Wine/Proton): no DirectComposition (DCompositionCreateDevice2 E_NOTIMPL), so every view is a
    /// windowed WebView2 controller, a child window of `window()` that takes its own mouse and keyboard input.
    bool windowed() const { return windowed_; }
    HWND window() const { return static_cast<HWND>(config_.window); }
    const EngineConfig& config() const { return config_; }
    void commit() {
        if (dcomp_) dcomp_->Commit();
    }
    void note_browser_pid(UINT32 pid) {
        if (pid) browser_pid_ = pid;
    }
    /// Browser-process loss reported by a view; forwarded to the Host once.
    void browser_lost() {
        if (lost_) return;
        lost_ = true;
        events_.on_engine_lost();
    }

private:
    EngineConfig config_;
    EngineEvents& events_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    std::string version_;
    bool windowed_ = false;
    std::wstring browser_folder_;
    ComPtr<ICoreWebView2Environment> env_;
    ComPtr<IDCompositionDesktopDevice> dcomp_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual2> root_;
    std::vector<IDCompositionVisual*> stack_; // visuals in the tree, bottom to top
    UINT32 browser_pid_ = 0;
    bool lost_ = false;
    bool shut_down_ = false;
    bool browser_exited_ = false;
    EventRegistrationToken exit_token_{};
};

void Wv2View::set_bounds(Rect b) {
    params_.bounds = b;
    // The view's visual is moved to the position; the controller covers the visual from
    // (0,0), so view-relative input coordinates need no translation.
    if (visual_) {
        visual_->SetOffsetX(static_cast<float>(b.x));
        visual_->SetOffsetY(static_cast<float>(b.y));
        engine_.commit();
    }
    if (controller_)
        controller_->put_Bounds(engine_.windowed() ? RECT{b.x, b.y, b.x + b.width, b.y + b.height} : RECT{0, 0, b.width, b.height});
}

Result<void> Wv2Engine::start() {
    // PlaySixM/launcher#16: a Fixed Version runtime named by WEBVIEW2_BROWSER_EXECUTABLE_FOLDER (Wine and Proton prefixes)
    // is used when it holds msedgewebview2.exe, as the standard loader does; the Evergreen registry keys are not needed.
    if (const std::wstring folder = env_value(L"WEBVIEW2_BROWSER_EXECUTABLE_FOLDER"); !folder.empty()) {
        std::error_code fec;
        if (std::filesystem::exists(std::filesystem::path(folder) / L"msedgewebview2.exe", fec)) browser_folder_ = folder;
    }
    {
        LPWSTR v = nullptr;
        if (SUCCEEDED(GetAvailableCoreWebView2BrowserVersionString(browser_folder_.empty() ? nullptr : browser_folder_.c_str(), &v)) && v)
            version_ = take_string(v);
    }
    if (version_.empty())
        return make_error(Errc::engine_unavailable, "the Microsoft Edge WebView2 Runtime is not installed");
    HWND hwnd = window();
    if (!hwnd || !IsWindow(hwnd)) return make_error(Errc::invalid_argument, "HostConfig::window is not a window");

    // PlaySixM/launcher#16: without DirectComposition (Wine's dcomp.dll returns E_NOTIMPL), or when
    // SIXM_UI_WEBVIEW_WINDOWED=1 asks for it, views are windowed WebView2 controllers instead of composition ones.
    HRESULT hr = S_OK;
    if (env_value(L"SIXM_UI_WEBVIEW_WINDOWED") == L"1") {
        windowed_ = true;
    } else {
        hr = DCompositionCreateDevice2(nullptr, IID_PPV_ARGS(&dcomp_));
        // topmost=TRUE: the UI is composed above whatever the application renders into the window.
        if (SUCCEEDED(hr)) hr = dcomp_->CreateTargetForHwnd(hwnd, TRUE, &target_);
        if (SUCCEEDED(hr)) {
            dcomp_->CreateVisual(&root_);
            target_->SetRoot(root_.Get());
            commit();
        } else {
            target_.Reset();
            dcomp_.Reset();
            windowed_ = true;
        }
    }

    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    // Defence in depth: WebRTC traffic bypasses request interception. Microsoft does not
    // support browser flags for production use (docs/ui/UI_SECURITY.md, residual risks).
    std::wstring args = L"--force-webrtc-ip-handling-policy=disable_non_proxied_udp "
                        L"--webrtc-ip-handling-policy=disable_non_proxied_udp "
                        L"--autoplay-policy=no-user-gesture-required";
    if (config_.keep_active_when_occluded)
        args += L" --disable-features=CalculateNativeWinOcclusion --disable-backgrounding-occluded-windows";
    // Network lockdown for traffic request interception cannot see (WebRTC TURN over TCP,
    // audit R-M5): everything not answered by msix_ui goes to a closed local proxy port,
    // loopback included, except origins the application allow-listed.
    args += L" --proxy-server=http://127.0.0.1:9 --proxy-bypass-list=<-loopback>";
    for (const auto& origin : config_.network_origins) args += L";" + widen(origin);
    options->put_AdditionalBrowserArguments(args.c_str());
    ComPtr<ICoreWebView2EnvironmentOptions2> o2;
    if (SUCCEEDED(options.As(&o2))) o2->put_ExclusiveUserDataFolderAccess(TRUE);

    std::error_code ec;
    std::filesystem::create_directories(config_.user_data_dir, ec);
    std::weak_ptr<bool> alive = alive_;
    hr = CreateCoreWebView2EnvironmentWithOptions(
        browser_folder_.empty() ? nullptr : browser_folder_.c_str(), config_.user_data_dir.wstring().c_str(), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this, alive](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (alive.expired()) return S_OK;
                if (FAILED(result) || !env) {
                    events_.on_engine_ready(
                        make_error(Errc::engine_unavailable, "WebView2 environment failed: " + hr_text(result)));
                    return S_OK;
                }
                env_ = env;
                ComPtr<ICoreWebView2Environment5> e5;
                if (SUCCEEDED(env_.As(&e5)))
                    e5->add_BrowserProcessExited(
                        Callback<ICoreWebView2BrowserProcessExitedEventHandler>(
                            [this, alive](ICoreWebView2Environment*, ICoreWebView2BrowserProcessExitedEventArgs* args) -> HRESULT {
                                if (alive.expired()) return S_OK;
                                browser_exited_ = true;
                                COREWEBVIEW2_BROWSER_PROCESS_EXIT_KIND kind{};
                                args->get_BrowserProcessExitKind(&kind);
                                if (!shut_down_ && kind == COREWEBVIEW2_BROWSER_PROCESS_EXIT_KIND_FAILED) browser_lost();
                                return S_OK;
                            })
                            .Get(),
                        &exit_token_);
                events_.on_engine_ready({});
                return S_OK;
            })
            .Get());
    if (FAILED(hr)) return make_error(Errc::engine_unavailable, "CreateCoreWebView2Environment failed: " + hr_text(hr));
    return {};
}

void Wv2Engine::restack(const std::vector<EngineView*>& bottom_to_top) {
    if (!root_) return;
    std::vector<IDCompositionVisual*> want;
    for (EngineView* v : bottom_to_top)
        if (auto* vis = static_cast<Wv2View*>(v)->visual()) want.push_back(vis);
    if (want == stack_) return;
    auto contains = [](const std::vector<IDCompositionVisual*>& s, IDCompositionVisual* v) {
        return std::find(s.begin(), s.end(), v) != s.end();
    };
    // A WebView2 visual that is detached and re-attached keeps showing nothing until its
    // page draws again, so visuals already in the tree are never moved unless the z-order
    // itself changed. Closing removes one visual; creating inserts one in place.
    for (auto it = stack_.begin(); it != stack_.end();) {
        if (!contains(want, *it)) {
            root_->RemoveVisual(*it);
            it = stack_.erase(it);
        } else {
            ++it;
        }
    }
    std::vector<IDCompositionVisual*> kept;
    for (auto* v : want)
        if (contains(stack_, v)) kept.push_back(v);
    if (kept != stack_) {
        // Relative order of existing views changed (set_z_order): rebuild, then repaint.
        root_->RemoveAllVisuals();
        IDCompositionVisual* previous = nullptr;
        for (auto* v : want) {
            // With a null reference, insertAbove=FALSE places the visual on top of its
            // siblings (and TRUE at the bottom), so the first one uses FALSE.
            root_->AddVisual(v, previous ? TRUE : FALSE, previous);
            previous = v;
        }
        stack_ = want;
        commit();
        for (EngineView* v : bottom_to_top) static_cast<Wv2View*>(v)->repaint();
        return;
    }
    for (std::size_t i = 0; i < want.size(); ++i) {
        IDCompositionVisual* v = want[i];
        if (contains(stack_, v)) continue;
        IDCompositionVisual* below = nullptr;
        for (std::size_t j = i; j-- > 0;)
            if (contains(stack_, want[j])) {
                below = want[j];
                break;
            }
        if (below) {
            root_->AddVisual(v, TRUE, below);
            stack_.insert(std::find(stack_.begin(), stack_.end(), below) + 1, v);
        } else if (!stack_.empty()) {
            root_->AddVisual(v, FALSE, stack_.front()); // below the current bottom
            stack_.insert(stack_.begin(), v);
        } else {
            root_->AddVisual(v, FALSE, nullptr);
            stack_.push_back(v);
        }
    }
    commit();
}

Result<MemoryReport> Wv2Engine::memory_usage() const {
    ComPtr<ICoreWebView2Environment8> e8;
    if (!env_ || FAILED(env_.As(&e8))) return make_error(Errc::unsupported, "process information unavailable");
    ComPtr<ICoreWebView2ProcessInfoCollection> infos;
    if (FAILED(e8->GetProcessInfos(&infos))) return make_error(Errc::engine_failed, "GetProcessInfos failed");
    UINT32 n = 0;
    infos->get_Count(&n);
    MemoryReport report;
    for (UINT32 i = 0; i < n; ++i) {
        ComPtr<ICoreWebView2ProcessInfo> info;
        if (FAILED(infos->GetValueAtIndex(i, &info))) continue;
        INT32 pid = 0;
        COREWEBVIEW2_PROCESS_KIND kind{};
        info->get_ProcessId(&pid);
        info->get_Kind(&kind);
        MemoryReport::Process p;
        p.pid = static_cast<std::uint32_t>(pid);
        switch (kind) {
        case COREWEBVIEW2_PROCESS_KIND_BROWSER: p.kind = "browser"; break;
        case COREWEBVIEW2_PROCESS_KIND_RENDERER: p.kind = "renderer"; break;
        case COREWEBVIEW2_PROCESS_KIND_GPU: p.kind = "gpu"; break;
        case COREWEBVIEW2_PROCESS_KIND_UTILITY: p.kind = "utility"; break;
        default: p.kind = "other"; break;
        }
        if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid))) {
            PROCESS_MEMORY_COUNTERS_EX pmc{};
            if (GetProcessMemoryInfo(h, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc))
                p.private_bytes = pmc.PrivateUsage;
            CloseHandle(h);
        }
        report.total_private_bytes += p.private_bytes;
        report.processes.push_back(std::move(p));
    }
    report.process_count = static_cast<std::uint32_t>(report.processes.size());
    return report;
}

void Wv2Engine::shutdown(std::chrono::milliseconds timeout) {
    if (shut_down_) return;
    shut_down_ = true;
    const bool had_env = env_ != nullptr;
    ComPtr<ICoreWebView2Environment5> e5;
    if (had_env) env_.As(&e5);
    // Views are closed by the Host before this point. Dropping the last environment
    // reference lets the browser process exit; wait so the user-data folder is released.
    env_.Reset();
    if (had_env && !browser_exited_ && !lost_) pump_until([this] { return browser_exited_; }, timeout);
    if (e5) e5->remove_BrowserProcessExited(exit_token_);
    *alive_ = false;
    alive_ = std::make_shared<bool>(false);
    if (root_) root_->RemoveAllVisuals();
    stack_.clear();
    commit();
    root_.Reset();
    target_.Reset();
    dcomp_.Reset();
}

// ---------------------------------------------------------------------------------------

Wv2View::Wv2View(Wv2Engine& engine, const EngineViewParams& params, EngineViewClient& client)
    : engine_(engine), params_(params), client_(client) {}

void Wv2View::start() {
    std::weak_ptr<bool> alive = alive_;
    ComPtr<ICoreWebView2Environment10> e10;
    ComPtr<ICoreWebView2Environment3> e3;
    if (!engine_.env() || FAILED(engine_.env()->QueryInterface(IID_PPV_ARGS(&e10))) ||
        FAILED(engine_.env()->QueryInterface(IID_PPV_ARGS(&e3)))) {
        client_.on_engine_view_created(make_error(Errc::engine_unavailable, "WebView2 Runtime too old (profiles)"));
        return;
    }
    ComPtr<ICoreWebView2ControllerOptions> opts;
    e10->CreateCoreWebView2ControllerOptions(&opts);
    opts->put_ProfileName(widen(params_.profile).c_str());
    opts->put_IsInPrivateModeEnabled(engine_.config().persistent_storage ? FALSE : TRUE);
    if (engine_.windowed()) {
        const HRESULT whr = e10->CreateCoreWebView2ControllerWithOptions(
            engine_.window(), opts.Get(),
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [this, alive](HRESULT result, ICoreWebView2Controller* c) -> HRESULT {
                    if (alive.expired() || !*alive.lock()) return S_OK;
                    on_created(result, nullptr, c);
                    return S_OK;
                })
                .Get());
        if (FAILED(whr)) client_.on_engine_view_created(make_error(Errc::engine_failed, "controller creation: " + hr_text(whr)));
        return;
    }
    const HRESULT hr = e10->CreateCoreWebView2CompositionControllerWithOptions(
        engine_.window(), opts.Get(),
        Callback<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler>(
            [this, alive](HRESULT result, ICoreWebView2CompositionController* cc) -> HRESULT {
                if (alive.expired() || !*alive.lock()) return S_OK;
                on_created(result, cc, nullptr);
                return S_OK;
            })
            .Get());
    if (FAILED(hr)) client_.on_engine_view_created(make_error(Errc::engine_failed, "controller creation: " + hr_text(hr)));
}

void Wv2View::on_created(HRESULT hr, ICoreWebView2CompositionController* cc, ICoreWebView2Controller* windowed) {
    if (FAILED(hr) || (!cc && !windowed)) {
        client_.on_engine_view_created(make_error(Errc::engine_failed, "controller creation failed: " + hr_text(hr)));
        return;
    }
    if (cc) {
        composition_ = cc;
        composition_.As(&controller_);
    } else {
        controller_ = windowed;  // its own child window: input goes to it directly
    }
    controller_->get_CoreWebView2(&webview_);
    if (composition_) {
        engine_.dcomp()->CreateVisual(&visual_);
        composition_->put_RootVisualTarget(visual_.Get());
    }
    configure();
    // The heartbeat responder must be in place before the first navigation. Adding a document
    // script is asynchronous: a navigation started before it completes runs without it, and
    // the watchdog then recovers a healthy page every timeout. So the view reports "created"
    // (which makes the host navigate) only once the script is registered.
    const std::string& bootstrap = engine_.config().bootstrap_script;
    if (bootstrap.empty()) {
        client_.on_engine_view_created({});
        return;
    }
    std::weak_ptr<bool> alive = alive_;
    const HRESULT added = webview_->AddScriptToExecuteOnDocumentCreated(
        widen(bootstrap).c_str(),
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [this, alive](HRESULT result, LPCWSTR) -> HRESULT {
                if (alive.expired() || !*alive.lock()) return S_OK;
                if (FAILED(result))
                    client_.on_engine_view_created(make_error(Errc::engine_failed, "bootstrap script: " + hr_text(result)));
                else
                    client_.on_engine_view_created({});
                return S_OK;
            })
            .Get());
    if (FAILED(added)) client_.on_engine_view_created(make_error(Errc::engine_failed, "bootstrap script: " + hr_text(added)));
}

void Wv2View::configure() {

    if (params_.transparent) {
        ComPtr<ICoreWebView2Controller2> c2;
        if (SUCCEEDED(controller_.As(&c2))) c2->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{0, 0, 0, 0});
    }
    ComPtr<ICoreWebView2Controller3> c3;
    if (SUCCEEDED(controller_.As(&c3))) {
        c3->put_ShouldDetectMonitorScaleChanges(FALSE);
        c3->put_BoundsMode(COREWEBVIEW2_BOUNDS_MODE_USE_RAW_PIXELS);
        c3->put_RasterizationScale(params_.scale);
    }
    set_bounds(params_.bounds);

    // ---- settings: everything a game UI does not need is off -------------------------
    const bool dev = engine_.config().developer_tools;
    ComPtr<ICoreWebView2Settings> s;
    webview_->get_Settings(&s);
    s->put_IsScriptEnabled(TRUE);
    s->put_IsWebMessageEnabled(TRUE);
    s->put_AreDefaultScriptDialogsEnabled(FALSE);
    s->put_IsStatusBarEnabled(FALSE);
    s->put_AreDevToolsEnabled(dev ? TRUE : FALSE);
    s->put_AreDefaultContextMenusEnabled(dev ? TRUE : FALSE);
    s->put_AreHostObjectsAllowed(FALSE);
    s->put_IsZoomControlEnabled(FALSE);
    s->put_IsBuiltInErrorPageEnabled(FALSE);
    ComPtr<ICoreWebView2Settings3> s3;
    if (SUCCEEDED(s.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(dev ? TRUE : FALSE);
    ComPtr<ICoreWebView2Settings4> s4;
    if (SUCCEEDED(s.As(&s4))) {
        s4->put_IsPasswordAutosaveEnabled(FALSE);
        s4->put_IsGeneralAutofillEnabled(FALSE);
    }
    ComPtr<ICoreWebView2Settings5> s5;
    if (SUCCEEDED(s.As(&s5))) s5->put_IsPinchZoomEnabled(FALSE);
    ComPtr<ICoreWebView2Settings6> s6;
    if (SUCCEEDED(s.As(&s6))) s6->put_IsSwipeNavigationEnabled(FALSE);
    ComPtr<ICoreWebView2Settings8> s8;
    if (SUCCEEDED(s.As(&s8))) s8->put_IsReputationCheckingRequired(FALSE);

    UINT32 pid = 0;
    webview_->get_BrowserProcessId(&pid);
    engine_.note_browser_pid(pid);

    // The bootstrap script (heartbeat responder) is added by on_created, which waits for it.

    // ---- event handlers ---------------------------------------------------------------------
    // Each handler checks the view's state first:
    //   gone     - the Wv2View was destroyed: touch nothing.
    //   detached - being torn down (ui.close, reset, recovery): refuse everything without
    //              asking the client, so nothing falls back to WebView2's permissive
    //              defaults during the teardown window (audit R-H2).
    //   live     - ask the client (the Host's policy).
    // Exceptions never cross into WebView2: a failing decision becomes a refusal (R-H1).
    enum class St { gone, detached, live };
    std::weak_ptr<bool> weak = alive_;
    auto state = [weak] {
        auto a = weak.lock();
        return !a ? St::gone : (*a ? St::live : St::detached);
    };
    auto forbidden = [this]() {
        ComPtr<ICoreWebView2WebResourceResponse> response;
        engine_.env()->CreateWebResourceResponse(nullptr, 403, L"Forbidden",
                                                 L"Content-Type: text/plain\r\nCache-Control: no-store\r\n", &response);
        return response;
    };

    // ---- request interception: every request, every source kind ------------------------
    ComPtr<ICoreWebView2_22> w22;
    if (SUCCEEDED(webview_.As(&w22)))
        w22->AddWebResourceRequestedFilterWithRequestSourceKinds(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL,
                                                                 COREWEBVIEW2_WEB_RESOURCE_REQUEST_SOURCE_KINDS_ALL);
    else
        webview_->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);

    EventRegistrationToken tok{};
    webview_->add_WebResourceRequested(
        Callback<ICoreWebView2WebResourceRequestedEventHandler>(
            [this, state, forbidden](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
                const St st = state();
                if (st == St::gone) return S_OK;
                try {
                    if (st == St::detached) {
                        args->put_Response(forbidden().Get());
                        return S_OK;
                    }
                    ComPtr<ICoreWebView2WebResourceRequest> req;
                    args->get_Request(&req);
                    LPWSTR uri = nullptr, method = nullptr;
                    req->get_Uri(&uri);
                    req->get_Method(&method);
                    const std::string u = take_string(uri), m = take_string(method);
                    BOOL sw = FALSE;
                    ComPtr<ICoreWebView2HttpRequestHeaders> headers;
                    if (SUCCEEDED(req->get_Headers(&headers)) && headers) headers->Contains(L"Service-Worker", &sw);
                    auto resp = client_.on_engine_request(u, m, sw != FALSE);
                    if (!resp) return S_OK; // allowed network request (closed proxy unless allow-listed)
                    ComPtr<IStream> stream;
                    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(resp->body.data()),
                                                    static_cast<UINT>(resp->body.size())));
                    ComPtr<ICoreWebView2WebResourceResponse> response;
                    engine_.env()->CreateWebResourceResponse(stream.Get(), resp->status, widen(resp->reason).c_str(),
                                                             widen(resp->headers).c_str(), &response);
                    args->put_Response(response.Get());
                } catch (...) {
                    args->put_Response(forbidden().Get());
                }
                return S_OK;
            })
            .Get(),
        &tok);

    // ---- navigation lockdown -----------------------------------------------------------
    auto on_nav = [this, state](ICoreWebView2NavigationStartingEventArgs* args, bool frame) {
        const St st = state();
        if (st == St::gone) return;
        if (st == St::detached) {
            args->put_Cancel(TRUE);
            return;
        }
        try {
            LPWSTR uri = nullptr;
            args->get_Uri(&uri);
            BOOL redirect = FALSE;
            args->get_IsRedirected(&redirect);
            if (!client_.on_engine_navigation(take_string(uri), frame, redirect != FALSE)) args->put_Cancel(TRUE);
        } catch (...) {
            args->put_Cancel(TRUE);
        }
    };
    webview_->add_NavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>(
            [on_nav](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                on_nav(args, false);
                return S_OK;
            })
            .Get(),
        &tok);
    webview_->add_FrameNavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>(
            [on_nav](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                on_nav(args, true);
                return S_OK;
            })
            .Get(),
        &tok);
    webview_->add_ContentLoading(
        Callback<ICoreWebView2ContentLoadingEventHandler>(
            [this, state](ICoreWebView2*, ICoreWebView2ContentLoadingEventArgs*) -> HRESULT {
                if (state() != St::live) return S_OK;
                try {
                    client_.on_engine_content_loading();
                } catch (...) {
                }
                return S_OK;
            })
            .Get(),
        &tok);
    webview_->add_NavigationCompleted(
        Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [this, state](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                if (state() != St::live) return S_OK;
                try {
                    BOOL ok = FALSE;
                    args->get_IsSuccess(&ok);
                    int status = 0;
                    ComPtr<ICoreWebView2NavigationCompletedEventArgs2> a2;
                    if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&a2)))) a2->get_HttpStatusCode(&status);
                    client_.on_engine_navigation_completed(ok != FALSE, status);
                } catch (...) {
                }
                return S_OK;
            })
            .Get(),
        &tok);

    // ---- things untrusted content may never do (refused even while detached) ----------
    auto report_blocked = [this, state](const char* kind, std::string detail) {
        if (state() != St::live) return;
        try {
            client_.on_engine_blocked(kind, detail);
        } catch (...) {
        }
    };
    webview_->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [state, report_blocked](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                if (state() == St::gone) return S_OK;
                args->put_Handled(TRUE); // no window is created
                LPWSTR uri = nullptr;
                args->get_Uri(&uri);
                report_blocked("new_window_blocked", take_string(uri));
                return S_OK;
            })
            .Get(),
        &tok);
    webview_->add_PermissionRequested(
        Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [state, report_blocked](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                if (state() == St::gone) return S_OK;
                args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
                COREWEBVIEW2_PERMISSION_KIND kind{};
                args->get_PermissionKind(&kind);
                report_blocked("permission_denied", "permission kind " + std::to_string(static_cast<int>(kind)));
                return S_OK;
            })
            .Get(),
        &tok);
    ComPtr<ICoreWebView2_4> w4;
    if (SUCCEEDED(webview_.As(&w4)))
        w4->add_DownloadStarting(
            Callback<ICoreWebView2DownloadStartingEventHandler>(
                [state, report_blocked](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT {
                    if (state() == St::gone) return S_OK;
                    args->put_Cancel(TRUE);
                    args->put_Handled(TRUE);
                    report_blocked("download_blocked", "");
                    return S_OK;
                })
                .Get(),
            &tok);
    ComPtr<ICoreWebView2_10> w10;
    if (SUCCEEDED(webview_.As(&w10)))
        w10->add_BasicAuthenticationRequested(
            Callback<ICoreWebView2BasicAuthenticationRequestedEventHandler>(
                [state, report_blocked](ICoreWebView2*, ICoreWebView2BasicAuthenticationRequestedEventArgs* args) -> HRESULT {
                    if (state() == St::gone) return S_OK;
                    args->put_Cancel(TRUE);
                    report_blocked("authentication_blocked", "");
                    return S_OK;
                })
                .Get(),
            &tok);
    ComPtr<ICoreWebView2_18> w18;
    if (SUCCEEDED(webview_.As(&w18)))
        w18->add_LaunchingExternalUriScheme(
            Callback<ICoreWebView2LaunchingExternalUriSchemeEventHandler>(
                [state, report_blocked](ICoreWebView2*, ICoreWebView2LaunchingExternalUriSchemeEventArgs* args) -> HRESULT {
                    if (state() == St::gone) return S_OK;
                    args->put_Cancel(TRUE);
                    LPWSTR uri = nullptr;
                    args->get_Uri(&uri);
                    report_blocked("external_protocol_blocked", take_string(uri));
                    return S_OK;
                })
                .Get(),
            &tok);
    webview_->add_ScriptDialogOpening(
        Callback<ICoreWebView2ScriptDialogOpeningEventHandler>(
            [](ICoreWebView2*, ICoreWebView2ScriptDialogOpeningEventArgs*) -> HRESULT {
                return S_OK; // not accepted: alert/confirm/prompt return immediately (false/null)
            })
            .Get(),
        &tok);

    // ---- bridge messages -----------------------------------------------------------------
    const std::size_t max_units = engine_.config().max_message_units;
    webview_->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this, state, max_units](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                if (state() != St::live) return S_OK;
                try {
                    LPWSTR source = nullptr;
                    args->get_Source(&source);
                    const std::string src = take_string(source);
                    LPWSTR text = nullptr;
                    std::optional<std::string> body;
                    std::size_t oversized = 0;
                    if (SUCCEEDED(args->TryGetWebMessageAsString(&text)) && text) {
                        // Length is checked before any conversion or copy (audit R-H5).
                        const std::size_t units = wcslen(text);
                        if (units > max_units) oversized = units;
                        else body = narrow_strict(text);
                        CoTaskMemFree(text);
                    }
                    client_.on_engine_message(std::move(body), src, oversized);
                } catch (...) {
                }
                return S_OK;
            })
            .Get(),
        &tok);

    // ---- failures ------------------------------------------------------------------------
    webview_->add_ProcessFailed(
        Callback<ICoreWebView2ProcessFailedEventHandler>(
            [this, state](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
                if (state() != St::live) return S_OK;
                try {
                    COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                    args->get_ProcessFailedKind(&kind);
                    switch (kind) {
                    case COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED: engine_.browser_lost(); break;
                    case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED:
                        client_.on_engine_failure(EngineFailure::renderer_exited);
                        break;
                    case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE:
                        client_.on_engine_failure(EngineFailure::renderer_unresponsive);
                        break;
                    case COREWEBVIEW2_PROCESS_FAILED_KIND_FRAME_RENDER_PROCESS_EXITED:
                        client_.on_engine_failure(EngineFailure::frame_renderer_exited);
                        break;
                    case COREWEBVIEW2_PROCESS_FAILED_KIND_GPU_PROCESS_EXITED:
                        client_.on_engine_failure(EngineFailure::gpu_exited);
                        break;
                    default: client_.on_engine_failure(EngineFailure::other); break;
                    }
                } catch (...) {
                }
                return S_OK;
            })
            .Get(),
        &tok);

    if (composition_) composition_->add_CursorChanged(
        Callback<ICoreWebView2CursorChangedEventHandler>([this, state](ICoreWebView2CompositionController* cc,
                                                                       IUnknown*) -> HRESULT {
            if (state() != St::live) return S_OK;
            try {
                HCURSOR cursor = nullptr;
                cc->get_Cursor(&cursor);
                UINT32 system_id = 0;
                cc->get_SystemCursorId(&system_id);
                client_.on_engine_cursor(cursor, cursor ? cursor_shape_from_system_id(system_id) : CursorShape::none);
            } catch (...) {
            }
            return S_OK;
        }).Get(),
        &tok);

    set_visible(params_.visible);
}

void Wv2View::cdp(const char* method, const json::Value& params) {
    if (!webview_) return;
    webview_->CallDevToolsProtocolMethod(
        widen(method).c_str(), widen(json::serialize(params)).c_str(),
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [](HRESULT, LPCWSTR) -> HRESULT { return S_OK; })
            .Get());
}

void Wv2View::send_mouse(const MouseEvent& e) {
    if (!composition_) return;
    COREWEBVIEW2_MOUSE_EVENT_KIND kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE;
    UINT32 data = 0;
    auto button_kind = [&](bool down) {
        switch (e.button) {
        case MouseButton::left: return down ? COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP;
        case MouseButton::right: return down ? COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP;
        case MouseButton::middle: return down ? COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP;
        case MouseButton::x1:
            data = XBUTTON1;
            return down ? COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_UP;
        case MouseButton::x2:
            data = XBUTTON2;
            return down ? COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOWN : COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_UP;
        default: return COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE;
        }
    };
    switch (e.kind) {
    case MouseEventKind::move: kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE; break;
    case MouseEventKind::down: kind = button_kind(true); break;
    case MouseEventKind::up: kind = button_kind(false); break;
    case MouseEventKind::wheel:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_WHEEL;
        data = static_cast<UINT32>(e.wheel_delta);
        break;
    case MouseEventKind::hwheel:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_HORIZONTAL_WHEEL;
        data = static_cast<UINT32>(e.wheel_delta);
        break;
    case MouseEventKind::leave: kind = COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE; break;
    }
    int keys = COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE;
    if (e.modifiers & mod_left_button) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_LEFT_BUTTON;
    if (e.modifiers & mod_right_button) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_RIGHT_BUTTON;
    if (e.modifiers & mod_middle_button) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_MIDDLE_BUTTON;
    if (e.modifiers & mod_shift) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_SHIFT;
    if (e.modifiers & mod_ctrl) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_CONTROL;
    // View-relative: the controller Bounds start at (0,0) of the view's own visual.
    POINT pt{e.x, e.y};
    if (kind == COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE) pt = POINT{0, 0};
    composition_->SendMouseInput(kind, static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(keys), data, pt);
}

void Wv2View::send_key(const KeyEvent& e) {
    if (engine_.windowed()) return;  // a windowed controller gets the keyboard itself
    int mods = 0;
    if (e.modifiers & mod_alt) mods |= 1;
    if (e.modifiers & mod_ctrl) mods |= 2;
    if (e.modifiers & mod_meta) mods |= 4;
    if (e.modifiers & mod_shift) mods |= 8;
    if (e.kind == KeyEventKind::text) {
        // A single character arrives as a keypress-style "char" event; longer committed
        // text (IME results, paste helpers) is inserted as text.
        std::size_t cps = 0;
        for (unsigned char c : e.text)
            if ((c & 0xC0u) != 0x80u) ++cps;
        if (cps == 1)
            cdp("Input.dispatchKeyEvent", json::Value::object({{"type", "char"},
                                                               {"text", e.text},
                                                               {"unmodifiedText", e.text},
                                                               {"modifiers", mods}}));
        else if (cps > 1)
            cdp("Input.insertText", json::Value::object({{"text", e.text}}));
        return;
    }
    const DomKey dk = dom_key_from_vk(e.virtual_key, e.modifiers);
    json::Value p = json::Value::object({{"type", e.kind == KeyEventKind::down ? "rawKeyDown" : "keyUp"},
                                         {"windowsVirtualKeyCode", static_cast<std::int64_t>(e.virtual_key)},
                                         {"nativeVirtualKeyCode", static_cast<std::int64_t>(e.virtual_key)},
                                         {"key", dk.key},
                                         {"code", dk.code},
                                         {"modifiers", mods},
                                         {"autoRepeat", e.repeat}});
    cdp("Input.dispatchKeyEvent", p);
}

void Wv2View::close() {
    if (closed_) return;
    closed_ = true;
    *alive_ = false;
    if (controller_) controller_->Close();
    if (composition_) composition_->put_RootVisualTarget(nullptr);
    webview_.Reset();
    controller_.Reset();
    composition_.Reset();
    visual_.Reset();
}

} // namespace

std::string webview2_runtime_version() {
    // PlaySixM/launcher#16: a Fixed Version runtime named by WEBVIEW2_BROWSER_EXECUTABLE_FOLDER counts as installed.
    std::wstring folder;
    if (const std::wstring f = env_value(L"WEBVIEW2_BROWSER_EXECUTABLE_FOLDER"); !f.empty()) {
        std::error_code ec;
        if (std::filesystem::exists(std::filesystem::path(f) / L"msedgewebview2.exe", ec)) folder = f;
    }
    LPWSTR v = nullptr;
    if (FAILED(GetAvailableCoreWebView2BrowserVersionString(folder.empty() ? nullptr : folder.c_str(), &v)) || !v) return {};
    return take_string(v);
}

Result<std::unique_ptr<Engine>> create_webview2_engine(const EngineConfig& config, EngineEvents& events) {
    auto e = std::make_unique<Wv2Engine>(config, events);
    auto r = e->start();
    if (!r) return r.error();
    return std::unique_ptr<Engine>(std::move(e));
}

} // namespace msix::ui::detail
