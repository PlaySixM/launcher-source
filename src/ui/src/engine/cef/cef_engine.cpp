// CEF backend (msix_ui_cef.dll): windowless (off-screen) Chromium views that deliver frames
// to the application's FrameSink. Loaded on demand by msix_ui.dll (engine/cef_loader.cpp);
// applications that only use WebView2 never load it.
//
// Process model: CEF's sandbox requires the application to be started by CEF's bootstrap
// launcher with its code in a DLL (RunWinMain/RunConsoleMain), which calls
// msix::ui::run_engine_subprocess(sandbox_info) first; every CEF sub-process runs the same
// executable. Renderer-side code (the chrome.webview shim, bridge messages) lives here too.
//
// Threads: CEF's UI thread is the Host's UI thread (external message pump driven by a
// message-only window). Request decisions arrive on CEF's IO thread and are posted to the
// UI thread (EngineConfig::post_ui), so all policy still runs on the Host's thread.
#include "engine/engine.hpp"

#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_parser.h"
#include "include/cef_render_process_handler.h"
#include "include/cef_request_context.h"
#include "include/cef_resource_handler.h"
#include "include/cef_resource_request_handler.h"
#include "include/cef_v8.h"
#include "include/cef_version.h"
#include "include/wrapper/cef_helpers.h"

#include <windows.h>

#include <tlhelp32.h>
#include <psapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "msix_ui_cef_embedded.inc"

namespace msix::ui::detail {
namespace {

// ---- small helpers ----------------------------------------------------------------------

std::string to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

/// Strict UTF-16 -> UTF-8: nullopt for unpaired surrogates (same rule as WebView2 path).
std::optional<std::string> to_utf8_strict(const std::wstring& w) {
    if (w.empty()) return std::string{};
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w.data(), static_cast<int>(w.size()), nullptr, 0,
                                      nullptr, nullptr);
    if (n <= 0) return std::nullopt;
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr,
                        nullptr);
    return out;
}

std::wstring to_wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string embedded(const unsigned char* data, std::size_t size) {
    return std::string(reinterpret_cast<const char*>(data), size);
}

// ---- process-wide state -------------------------------------------------------------------

struct Process {
    std::mutex m;
    bool subprocess_checked = false;
    void* sandbox_info = nullptr;  ///< From run_engine_subprocess (bootstrap); null = unsandboxed
    bool initialized = false;
    DWORD ui_thread = 0;
    std::filesystem::path root_dir;
    bool root_owned = false; ///< Remove root_dir after CefShutdown (the Host created it).
    HWND pump = nullptr;
    bool in_work = false;
    std::atomic<int> open_browsers{0};
};
Process& process() {
    static Process p;
    return p;
}

constexpr UINT kPumpWork = WM_APP + 0x41;
constexpr UINT_PTR kPumpTimer = 1;
constexpr UINT_PTR kPumpFallback = 2;

void do_message_loop_work() {
    auto& p = process();
    if (p.in_work) return; // CEF must not be re-entered
    p.in_work = true;
    CefDoMessageLoopWork();
    p.in_work = false;
}

LRESULT CALLBACK pump_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == kPumpWork) {
        const auto delay = static_cast<std::int64_t>(lp);
        if (delay <= 0) {
            KillTimer(h, kPumpTimer);
            do_message_loop_work();
        } else {
            SetTimer(h, kPumpTimer, static_cast<UINT>(std::min<std::int64_t>(delay, 1000)), nullptr);
        }
        return 0;
    }
    if (msg == WM_TIMER && (wp == kPumpTimer || wp == kPumpFallback)) {
        if (wp == kPumpTimer) KillTimer(h, kPumpTimer);
        do_message_loop_work();
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// ---- renderer side: chrome.webview shim and bridge messages --------------------------------

class PostHandler final : public CefV8Handler {
public:
    /// `max_units`: the host's message size limit (UTF-16 units), passed at browser creation.
    explicit PostHandler(std::size_t max_units) : max_units_(max_units) {}
    bool Execute(const CefString& name, CefRefPtr<CefV8Value>, const CefV8ValueList& args, CefRefPtr<CefV8Value>& retval,
                 CefString&) override {
        if (name != "post") return false;
        auto ctx = CefV8Context::GetCurrentContext();
        if (!ctx) return true;
        auto frame = ctx->GetFrame();
        if (!frame || !frame->IsMain()) return true;
        auto msg = CefProcessMessage::Create("msix.post");
        auto list = msg->GetArgumentList();
        if (!args.empty() && args[0]->IsString()) {
            const CefString text = args[0]->GetStringValue();
            // Oversized messages are not copied across processes: only their length is sent,
            // and the host reports them (audit B002 L4). The browser checks again.
            if (text.length() > max_units_) list->SetDouble(0, static_cast<double>(text.length()));
            else list->SetString(0, text);
        } else {
            list->SetNull(0); // non-string: the host reports a malformed message
        }
        frame->SendProcessMessage(PID_BROWSER, msg);
        retval = CefV8Value::CreateUndefined();
        return true;
    }

private:
    std::size_t max_units_;
    IMPLEMENT_REFCOUNTING(PostHandler);
};

// ---- the CefApp (browser and renderer processes) ------------------------------------------

class App final : public CefApp, public CefBrowserProcessHandler, public CefRenderProcessHandler {
public:
    CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override { return this; }
    CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override { return this; }

    void OnBeforeCommandLineProcessing(const CefString& process_type, CefRefPtr<CefCommandLine> cl) override {
        if (!process_type.empty()) return;
        // Backstops for the per-context preferences (closed proxy, WebRTC policy).
        cl->AppendSwitchWithValue("force-webrtc-ip-handling-policy", "disable_non_proxied_udp");
        cl->AppendSwitchWithValue("autoplay-policy", "no-user-gesture-required");
        cl->AppendSwitch("disable-component-update");
        cl->AppendSwitch("disable-background-networking");
        cl->AppendSwitch("disable-extensions");
    }

    void OnScheduleMessagePumpWork(int64_t delay_ms) override {
        HWND pump = process().pump;
        if (pump) PostMessageW(pump, kPumpWork, 0, static_cast<LPARAM>(delay_ms));
    }

    // Renderer process -------------------------------------------------------------------
    void OnBrowserCreated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefDictionaryValue> extra_info) override {
        std::size_t max_units = 64 * 1024;
        if (extra_info && extra_info->HasKey("max_units")) max_units = static_cast<std::size_t>(extra_info->GetDouble("max_units"));
        std::lock_guard lock(renderer_m_);
        max_units_[browser->GetIdentifier()] = max_units;
    }
    void OnBrowserDestroyed(CefRefPtr<CefBrowser> browser) override {
        std::lock_guard lock(renderer_m_);
        max_units_.erase(browser->GetIdentifier());
    }

    void OnContextCreated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                          CefRefPtr<CefV8Context> context) override {
        if (!frame->IsMain()) return; // like WebView2: only the top-level document talks to the host
        CefRefPtr<CefV8Value> shim, exception_value;
        CefRefPtr<CefV8Exception> exception;
        if (!context->Eval(embedded(webview_shim, webview_shim_size), "msix-ui://shim.js", 0, shim, exception) ||
            !shim || !shim->IsFunction())
            return;
        std::size_t max_units = 64 * 1024;
        {
            std::lock_guard lock(renderer_m_);
            if (auto it = max_units_.find(browser->GetIdentifier()); it != max_units_.end()) max_units = it->second;
        }
        CefV8ValueList args{CefV8Value::CreateFunction("post", new PostHandler(max_units))};
        auto dispatch = shim->ExecuteFunctionWithContext(context, nullptr, args);
        if (!dispatch || !dispatch->IsFunction()) return;
        {
            std::lock_guard lock(renderer_m_);
            renderer_[browser->GetIdentifier()] = Entry{context, dispatch};
        }
        CefRefPtr<CefV8Value> ignored;
        context->Eval(embedded(bootstrap, bootstrap_size), "msix-ui://bootstrap.js", 0, ignored, exception);
    }

    void OnContextReleased(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                           CefRefPtr<CefV8Context> context) override {
        if (!frame->IsMain()) return;
        std::lock_guard lock(renderer_m_);
        auto it = renderer_.find(browser->GetIdentifier());
        if (it != renderer_.end() && it->second.context->IsSame(context)) renderer_.erase(it);
    }

    bool OnProcessMessageReceived(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame>, CefProcessId source,
                                  CefRefPtr<CefProcessMessage> message) override {
        if (source != PID_BROWSER || message->GetName() != "msix.deliver") return false;
        Entry e;
        {
            std::lock_guard lock(renderer_m_);
            auto it = renderer_.find(browser->GetIdentifier());
            if (it == renderer_.end()) return true;
            e = it->second;
        }
        if (!e.context->Enter()) return true;
        e.dispatch->ExecuteFunction(nullptr, CefV8ValueList{CefV8Value::CreateString(message->GetArgumentList()->GetString(0))});
        e.context->Exit();
        return true;
    }

private:
    struct Entry {
        CefRefPtr<CefV8Context> context;
        CefRefPtr<CefV8Value> dispatch;
    };
    std::mutex renderer_m_;
    std::map<int, Entry> renderer_;
    std::map<int, std::size_t> max_units_; // browser id -> host message limit
    IMPLEMENT_REFCOUNTING(App);
};

CefRefPtr<App>& the_app() {
    static CefRefPtr<App> app = new App();
    return app;
}

// ---- resource responses -------------------------------------------------------------------

class StaticResponse final : public CefResourceHandler {
public:
    explicit StaticResponse(EngineResponse r) : r_(std::move(r)) {}
    bool Open(CefRefPtr<CefRequest>, bool& handle_request, CefRefPtr<CefCallback>) override {
        handle_request = true;
        return true;
    }
    void GetResponseHeaders(CefRefPtr<CefResponse> response, int64_t& length, CefString&) override {
        response->SetStatus(r_.status);
        response->SetStatusText(r_.reason);
        CefResponse::HeaderMap headers;
        std::string mime = "application/octet-stream";
        std::size_t pos = 0;
        while (pos < r_.headers.size()) {
            const std::size_t end = r_.headers.find("\r\n", pos);
            const std::string line = r_.headers.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
            pos = end == std::string::npos ? r_.headers.size() : end + 2;
            const std::size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            std::string name = line.substr(0, colon), value = line.substr(colon + 1);
            while (!value.empty() && value.front() == ' ') value.erase(0, 1);
            if (_stricmp(name.c_str(), "Content-Type") == 0) {
                const std::size_t semi = value.find(';');
                mime = value.substr(0, semi);
                if (semi != std::string::npos) {
                    const std::size_t cs = value.find("charset=", semi);
                    if (cs != std::string::npos) response->SetCharset(value.substr(cs + 8));
                }
            }
            headers.emplace(name, value);
        }
        response->SetMimeType(mime);
        response->SetHeaderMap(headers);
        length = static_cast<int64_t>(r_.body.size());
    }
    bool Read(void* out, int bytes_to_read, int& bytes_read, CefRefPtr<CefResourceReadCallback>) override {
        const std::size_t left = r_.body.size() - offset_;
        if (left == 0) {
            bytes_read = 0;
            return false;
        }
        const std::size_t n = std::min<std::size_t>(left, static_cast<std::size_t>(bytes_to_read));
        std::memcpy(out, r_.body.data() + offset_, n);
        offset_ += n;
        bytes_read = static_cast<int>(n);
        return true;
    }
    void Cancel() override {}

private:
    EngineResponse r_;
    std::size_t offset_ = 0;
    IMPLEMENT_REFCOUNTING(StaticResponse);
};

EngineResponse forbidden() {
    return EngineResponse{403, "Forbidden", "Content-Type: text/plain\r\nCache-Control: no-store\r\n", "Forbidden"};
}

class CefEngine;
class ViewClient;

/// Per-request decision: OnBeforeResourceLoad (IO thread) asks the Host on the UI thread,
/// then GetResourceHandler serves the decided response (or lets the request through).
class RequestDecision final : public CefResourceRequestHandler {
public:
    RequestDecision(CefRefPtr<ViewClient> client) : client_(std::move(client)) {}
    ReturnValue OnBeforeResourceLoad(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefRequest> request,
                                     CefRefPtr<CefCallback> callback) override;
    CefRefPtr<CefResourceHandler> GetResourceHandler(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>,
                                                     CefRefPtr<CefRequest>) override {
        std::lock_guard lock(m_);
        if (!decided_) return new StaticResponse(forbidden()); // never undecided traffic
        if (!response_) return nullptr;                        // allowed: default network handling
        return new StaticResponse(*response_);
    }
    void OnProtocolExecution(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefRequest>,
                             bool& allow_os_execution) override {
        allow_os_execution = false; // never launch external protocol handlers
    }
    void set(std::optional<EngineResponse> r) {
        std::lock_guard lock(m_);
        response_ = std::move(r);
        decided_ = true;
    }

private:
    CefRefPtr<ViewClient> client_;
    std::mutex m_;
    bool decided_ = false;
    std::optional<EngineResponse> response_;
    IMPLEMENT_REFCOUNTING(RequestDecision);
};

/// Requests no view's client handled: CEF asks the request context for them, e.g. requests
/// from service or shared workers, which have no browser (audit B002 M2). All refused.
class RefuseAll final : public CefResourceRequestHandler {
public:
    CefRefPtr<CefResourceHandler> GetResourceHandler(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>,
                                                     CefRefPtr<CefRequest>) override {
        return new StaticResponse(forbidden());
    }
    void OnProtocolExecution(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefRequest>,
                             bool& allow_os_execution) override {
        allow_os_execution = false;
    }
    IMPLEMENT_REFCOUNTING(RefuseAll);
};

// ---- per-view CEF client -----------------------------------------------------------------

class CefView;

/// The refcounted CEF side of a view. `owner_` (UI thread only) is null once the view is
/// detached or closed; from then on every decision is a refusal (as in the WebView2 backend).
class ViewClient final : public CefClient,
                         public CefRenderHandler,
                         public CefLifeSpanHandler,
                         public CefLoadHandler,
                         public CefRequestHandler,
                         public CefDisplayHandler,
                         public CefPermissionHandler,
                         public CefDownloadHandler,
                         public CefJSDialogHandler,
                         public CefContextMenuHandler,
                         public CefDialogHandler {
public:
    ViewClient(CefView* owner, std::function<bool(std::function<void()>)> post_ui, bool devtools,
               std::shared_ptr<std::atomic<int>> engine_browsers, std::shared_ptr<std::atomic<bool>> policy_ok)
        : owner_(owner), post_ui_(std::move(post_ui)), devtools_(devtools), engine_browsers_(std::move(engine_browsers)),
          policy_ok_(std::move(policy_ok)) {}
    bool policy_ok() const { return policy_ok_ && policy_ok_->load(); }

    // Accessors used by the owner (UI thread).
    void detach() {
        owner_ = nullptr;
        live_.store(false);
    }
    bool live() const { return live_.load(); }
    CefRefPtr<CefBrowser> browser() const { return browser_; }
    bool closed() const { return closed_; }

    // CefClient
    CefRefPtr<CefRenderHandler> GetRenderHandler() override { return this; }
    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
    CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }
    CefRefPtr<CefRequestHandler> GetRequestHandler() override { return this; }
    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
    CefRefPtr<CefPermissionHandler> GetPermissionHandler() override { return this; }
    CefRefPtr<CefDownloadHandler> GetDownloadHandler() override { return this; }
    CefRefPtr<CefJSDialogHandler> GetJSDialogHandler() override { return this; }
    CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override { return this; }
    CefRefPtr<CefDialogHandler> GetDialogHandler() override { return this; }
    bool OnProcessMessageReceived(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, CefProcessId source,
                                  CefRefPtr<CefProcessMessage> message) override;

    // CefRenderHandler
    void GetViewRect(CefRefPtr<CefBrowser>, CefRect& rect) override;
    bool GetScreenInfo(CefRefPtr<CefBrowser>, CefScreenInfo& info) override;
    void OnPaint(CefRefPtr<CefBrowser>, PaintElementType type, const RectList& dirty, const void* buffer, int width,
                 int height) override;
    void OnAcceleratedPaint(CefRefPtr<CefBrowser>, PaintElementType type, const RectList& dirty,
                            const CefAcceleratedPaintInfo& info) override;
    void OnPopupShow(CefRefPtr<CefBrowser>, bool show) override;
    void OnPopupSize(CefRefPtr<CefBrowser>, const CefRect& rect) override;

    // CefLifeSpanHandler
    void OnAfterCreated(CefRefPtr<CefBrowser> browser) override;
    bool OnBeforePopup(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int, const CefString& target_url, const CefString&,
                       CefLifeSpanHandler::WindowOpenDisposition, bool, const CefPopupFeatures&, CefWindowInfo&, CefRefPtr<CefClient>&,
                       CefBrowserSettings&, CefRefPtr<CefDictionaryValue>&, bool*) override {
        blocked("new_window_blocked", target_url.ToString());
        return true; // no popup is ever created
    }
    void OnBeforeClose(CefRefPtr<CefBrowser>) override {
        --process().open_browsers;
        if (engine_browsers_) --*engine_browsers_;
        closed_ = true;
        browser_ = nullptr;
    }

    // CefLoadHandler
    void OnLoadStart(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, TransitionType) override;
    void OnLoadEnd(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, int status) override;
    void OnLoadError(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, ErrorCode, const CefString&,
                     const CefString&) override;

    // CefRequestHandler
    bool OnBeforeBrowse(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool,
                        bool is_redirect) override;
    CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>,
                                                                   CefRefPtr<CefRequest>, bool, bool, const CefString&,
                                                                   bool& disable_default_handling) override {
        // Every request gets a decision from the Host (OnBeforeResourceLoad). Refusals are served
        // by GetResourceHandler; allowed requests (net.connect origins) use default handling.
        disable_default_handling = false;
        return new RequestDecision(this);
    }
    void OnRenderProcessTerminated(CefRefPtr<CefBrowser>, TerminationStatus, int, const CefString&) override;
    bool GetAuthCredentials(CefRefPtr<CefBrowser>, const CefString& origin_url, bool, const CefString&, int,
                            const CefString&, const CefString&, CefRefPtr<CefAuthCallback>) override {
        // Called on the IO thread: report on the UI thread (audit B002 L2).
        CefRefPtr<ViewClient> self = this;
        const std::string origin = origin_url.ToString();
        post_ui([self, origin] { self->blocked("authentication_blocked", origin); });
        return false; // cancelled
    }
    bool OnSelectClientCertificate(CefRefPtr<CefBrowser>, bool, const CefString& host, int, const X509CertificateList&,
                                   CefRefPtr<CefSelectClientCertificateCallback> callback) override {
        callback->Select(nullptr); // never show the certificate picker; continue without one
        blocked("client_certificate_blocked", host.ToString());
        return true;
    }

    // CefDialogHandler: no native file pickers in the game (audit B002 M3).
    bool OnFileDialog(CefRefPtr<CefBrowser>, FileDialogMode, const CefString&, const CefString&,
                      const std::vector<CefString>&, const std::vector<CefString>&, const std::vector<CefString>&,
                      CefRefPtr<CefFileDialogCallback> callback) override {
        callback->Cancel();
        blocked("file_dialog_blocked", "");
        return true;
    }

    // CefDisplayHandler
    bool OnCursorChange(CefRefPtr<CefBrowser>, CefCursorHandle cursor, cef_cursor_type_t,
                        const CefCursorInfo&) override;

    // CefPermissionHandler: everything is denied.
    bool OnRequestMediaAccessPermission(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, const CefString& origin, uint32_t,
                                        CefRefPtr<CefMediaAccessCallback> callback) override {
        callback->Cancel();
        blocked("permission_denied", "media access from " + origin.ToString());
        return true;
    }
    bool OnShowPermissionPrompt(CefRefPtr<CefBrowser>, uint64_t, const CefString& origin, uint32_t permissions,
                                CefRefPtr<CefPermissionPromptCallback> callback) override {
        callback->Continue(CEF_PERMISSION_RESULT_DENY);
        blocked("permission_denied", "permissions " + std::to_string(permissions) + " from " + origin.ToString());
        return true;
    }

    // CefDownloadHandler: no downloads.
    bool CanDownload(CefRefPtr<CefBrowser>, const CefString& url, const CefString&) override {
        blocked("download_blocked", url.ToString());
        return false;
    }
    bool OnBeforeDownload(CefRefPtr<CefBrowser>, CefRefPtr<CefDownloadItem>, const CefString&,
                          CefRefPtr<CefBeforeDownloadCallback>) override {
        return false; // cancelled
    }

    // CefJSDialogHandler: alert/confirm/prompt return immediately.
    bool OnJSDialog(CefRefPtr<CefBrowser>, const CefString&, JSDialogType, const CefString&, const CefString&,
                    CefRefPtr<CefJSDialogCallback>, bool& suppress_message) override {
        suppress_message = true;
        return false;
    }
    bool OnBeforeUnloadDialog(CefRefPtr<CefBrowser>, const CefString&, bool,
                              CefRefPtr<CefJSDialogCallback> callback) override {
        callback->Continue(true, CefString());
        return true;
    }

    // CefContextMenuHandler
    void OnBeforeContextMenu(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefContextMenuParams>,
                             CefRefPtr<CefMenuModel> model) override {
        if (!devtools_) model->Clear();
    }

    // Called on the UI thread by RequestDecision.
    std::optional<EngineResponse> decide(const std::string& url, const std::string& method, bool sw);
    bool post_ui(std::function<void()> f) { return post_ui_ && post_ui_(std::move(f)); }

private:
    void blocked(const char* kind, const std::string& detail);

    CefView* owner_;
    std::atomic<bool> live_{true};
    std::function<bool(std::function<void()>)> post_ui_;
    bool devtools_;
    std::shared_ptr<std::atomic<int>> engine_browsers_; // this engine's open browsers (shutdown waits)
    std::shared_ptr<std::atomic<bool>> policy_ok_;      // the request context's lockdown applied
    CefRefPtr<CefBrowser> browser_;
    bool closed_ = false;
    IMPLEMENT_REFCOUNTING(ViewClient);
};


// ---- the EngineView -----------------------------------------------------------------------

class CefView final : public EngineView {
public:
    CefView(CefEngine& engine, const EngineViewParams& params, EngineViewClient& client);
    ~CefView() override { close(); }

    void start();
    void navigate(const std::string& url) override {
        if (auto b = browser()) b->GetMainFrame()->LoadURL(url);
    }
    void reload() override {
        if (auto b = browser()) b->Reload();
    }
    bool post_message(const std::string& json) override {
        auto b = browser();
        if (!b) return false;
        auto msg = CefProcessMessage::Create("msix.deliver");
        msg->GetArgumentList()->SetString(0, json);
        b->GetMainFrame()->SendProcessMessage(PID_RENDERER, msg);
        return true;
    }
    void set_visible(bool visible) override {
        params_.visible = visible;
        if (auto b = browser()) b->GetHost()->WasHidden(!visible);
    }
    void set_bounds(Rect b) override {
        params_.bounds = b;
        if (auto br = browser()) br->GetHost()->WasResized();
    }
    void set_scale(float scale) override {
        params_.scale = scale;
        if (auto b = browser()) {
            b->GetHost()->NotifyScreenInfoChanged();
            b->GetHost()->WasResized();
        }
    }
    void send_mouse(const MouseEvent& e) override;
    void send_key(const KeyEvent& e) override;
    void set_focused(bool focused) override {
        if (auto b = browser()) b->GetHost()->SetFocus(focused);
    }
    void crash_renderer() override {
        if (auto b = browser()) b->GetHost()->ExecuteDevToolsMethod(0, "Page.crash", nullptr);
    }
    void begin_frame() override {
        if (auto b = browser()) b->GetHost()->SendExternalBeginFrame();
    }
    void repaint() override {
        if (auto b = browser()) b->GetHost()->Invalidate(PET_VIEW);
    }
    void detach() override {
        if (!client_) return;
        client_->detach(); // from now on everything is refused
        if (auto b = browser()) {
            b->StopLoad();
            b->GetHost()->WasHidden(true);
        }
    }
    void close() override {
        if (closed_) return;
        closed_ = true;
        if (client_) {
            client_->detach();
            if (auto b = client_->browser()) b->GetHost()->CloseBrowser(true);
        }
    }

    // Used by ViewClient (UI thread).
    CefRefPtr<CefBrowser> browser() const { return client_ ? client_->browser() : nullptr; }
    EngineViewClient& client() { return client_iface_; }
    const EngineViewParams& params() const { return params_; }
    FrameSink* sink() const;
    CefRefPtr<ViewClient> view_client() const { return client_; }
    std::size_t max_message_units() const;
    void created(CefRefPtr<CefBrowser>) {
        if (!closed_) client_iface_.on_engine_view_created({});
    }
    Rect popup_rect;
    bool popup_visible = false;

private:
    CefEngine& engine_;
    EngineViewParams params_;
    EngineViewClient& client_iface_;
    CefRefPtr<ViewClient> client_;
    bool closed_ = false;
    std::chrono::steady_clock::time_point last_down_{};
    POINT last_down_pt_{};
    MouseButton last_button_ = MouseButton::none;
    int click_count_ = 1;
};

// ---- the Engine ------------------------------------------------------------------------

class CefEngine final : public Engine {
public:
    explicit CefEngine(const EngineConfig& cfg, EngineEvents& events) : cfg_(cfg), events_(events) {}
    ~CefEngine() override { shutdown(std::chrono::milliseconds(3000)); }

    Capabilities capabilities() const override {
        Capabilities c;
        c.engine = "cef";
        c.engine_version = CEF_VERSION;
        c.window_composition = false;
        c.offscreen_frames = true;
        c.shared_texture_frames = true;
        c.transparency = true;
        c.keyboard_injection = true;
        c.mouse_injection = true;
        c.ime_composition = false;
        c.per_view_process_isolation = true;
        c.storage_partitions = true;
        return c;
    }
    bool ready() const override { return process().initialized; }

    std::unique_ptr<EngineView> create_view(const EngineViewParams& params, EngineViewClient& client) override {
        auto v = std::make_unique<CefView>(*this, params, client);
        v->start();
        return v;
    }
    void restack(const std::vector<EngineView*>&) override {} // the application composites frames
    Result<MemoryReport> memory_usage() const override;
    std::uint32_t browser_process_id() const override { return GetCurrentProcessId(); }
    bool holds_user_data_dir() const override { return cfg_.user_data_dir == process().root_dir; }
    void shutdown(std::chrono::milliseconds timeout) override;

    const EngineConfig& config() const { return cfg_; }
    /// The request context of a storage partition; created on first use.
    struct Context {
        CefRefPtr<CefRequestContext> context;
        std::shared_ptr<std::atomic<bool>> ok;
    };
    Context context_for(const std::string& profile, std::vector<std::string> origins);
    std::shared_ptr<std::atomic<int>> browsers() const { return browsers_; }

private:
    EngineConfig cfg_;
    EngineEvents& events_;
    std::map<std::string, Context> contexts_;
    std::shared_ptr<std::atomic<int>> browsers_ = std::make_shared<std::atomic<int>>(0);
    bool shut_down_ = false;
};

FrameSink* CefView::sink() const { return engine_.config().frame_sink; }
std::size_t CefView::max_message_units() const { return engine_.config().max_message_units; }

CefView::CefView(CefEngine& engine, const EngineViewParams& params, EngineViewClient& client)
    : engine_(engine), params_(params), client_iface_(client) {}

/// Request-context settings: in-memory unless persistent storage was requested. The
/// lockdown preferences (closed proxy, WebRTC policy, no printing) are applied before any
/// browser uses it. If one cannot be applied the context is marked failed and every
/// request of its views is refused (audit B002 L3: fail closed).
class ContextHandler final : public CefRequestContextHandler {
public:
    /// `origins`: the network origins granted to the resources using this context.
    ContextHandler(std::vector<std::string> origins, std::shared_ptr<std::atomic<bool>> ok)
        : origins_(std::move(origins)), ok_(std::move(ok)) {}
    void OnRequestContextInitialized(CefRefPtr<CefRequestContext> ctx) override {
        CEF_REQUIRE_UI_THREAD();
        std::string bypass = "<-loopback>";
        for (const auto& o : origins_) bypass += ";" + o;
        auto proxy = CefDictionaryValue::Create();
        proxy->SetString("mode", "fixed_servers");
        proxy->SetString("server", "http://127.0.0.1:9");
        proxy->SetString("bypass_list", bypass);
        auto v = CefValue::Create();
        v->SetDictionary(proxy);
        auto policy = CefValue::Create();
        policy->SetString("disable_non_proxied_udp");
        auto no = CefValue::Create();
        no->SetBool(false);
        bool ok = true;
        auto set = [&](const char* name, CefRefPtr<CefValue> value, bool required) {
            CefString err;
            if (!ctx->SetPreference(name, value, err) && required) ok = false;
        };
        set("proxy", v, true);
        set("webrtc.ip_handling_policy", policy, true);
        set("webrtc.multiple_routes_enabled", no, false);
        set("webrtc.nonproxied_udp_enabled", no, false);
        set("printing.enabled", no, false); // window.print() never opens a system dialog
        ok_->store(ok);
    }
    /// Only requests that no view's client handled reach this: requests without a browser,
    /// e.g. from service or shared workers. They never get the Host's decision, so they are
    /// all refused (audit B002 M2).
    CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>,
                                                                   CefRefPtr<CefRequest>, bool, bool, const CefString&,
                                                                   bool& disable_default_handling) override {
        disable_default_handling = true;
        return new RefuseAll();
    }

private:
    std::vector<std::string> origins_;
    std::shared_ptr<std::atomic<bool>> ok_;
    IMPLEMENT_REFCOUNTING(ContextHandler);
};

CefEngine::Context CefEngine::context_for(const std::string& profile, std::vector<std::string> origins) {
    // One context per storage partition and set of granted network origins, so the proxy
    // bypass list holds only what the resources using the context were granted (M2).
    std::sort(origins.begin(), origins.end());
    std::string key = profile;
    for (const auto& o : origins) key += "\n" + o;
    auto it = contexts_.find(key);
    if (it != contexts_.end()) return it->second;
    CefRequestContextSettings s;
    if (cfg_.persistent_storage) CefString(&s.cache_path) = (process().root_dir / to_wide(profile)).wstring();
    s.persist_session_cookies = false;
    Context c;
    c.ok = std::make_shared<std::atomic<bool>>(false); // until the lockdown is applied
    c.context = CefRequestContext::CreateContext(s, new ContextHandler(std::move(origins), c.ok));
    contexts_[key] = c;
    return c;
}

void CefView::start() {
    const auto ctx = engine_.context_for(params_.profile, params_.network_origins);
    client_ = new ViewClient(this, engine_.config().post_ui, engine_.config().developer_tools, engine_.browsers(), ctx.ok);
    CefWindowInfo wi;
    wi.SetAsWindowless(static_cast<HWND>(engine_.config().window));
    wi.shared_texture_enabled = 1;
    wi.external_begin_frame_enabled = engine_.config().external_begin_frame ? 1 : 0;
    CefBrowserSettings bs;
    bs.windowless_frame_rate = 60;
    bs.background_color = params_.transparent ? CefColorSetARGB(0, 0, 0, 0) : CefColorSetARGB(255, 255, 255, 255);
    // The renderer refuses oversized messages before they cross processes (L4).
    auto extra = CefDictionaryValue::Create();
    extra->SetDouble("max_units", static_cast<double>(engine_.config().max_message_units));
    // Created without a URL: the Host navigates once creation is reported.
    if (!CefBrowserHost::CreateBrowser(wi, client_, CefString(), bs, extra, ctx.context))
        client_iface_.on_engine_view_created(make_error(Errc::engine_failed, "CefBrowserHost::CreateBrowser failed"));
}

void CefView::send_mouse(const MouseEvent& e) {
    auto b = browser();
    if (!b) return;
    const float s = params_.scale > 0 ? params_.scale : 1.0f;
    CefMouseEvent me;
    me.x = static_cast<int>(e.x / s); // CEF takes DIPs
    me.y = static_cast<int>(e.y / s);
    uint32_t m = 0;
    if (e.modifiers & mod_shift) m |= EVENTFLAG_SHIFT_DOWN;
    if (e.modifiers & mod_ctrl) m |= EVENTFLAG_CONTROL_DOWN;
    if (e.modifiers & mod_alt) m |= EVENTFLAG_ALT_DOWN;
    if (e.modifiers & mod_left_button) m |= EVENTFLAG_LEFT_MOUSE_BUTTON;
    if (e.modifiers & mod_right_button) m |= EVENTFLAG_RIGHT_MOUSE_BUTTON;
    if (e.modifiers & mod_middle_button) m |= EVENTFLAG_MIDDLE_MOUSE_BUTTON;
    me.modifiers = m;
    auto host = b->GetHost();
    auto button = [&](MouseButton mb) {
        return mb == MouseButton::right ? MBT_RIGHT : mb == MouseButton::middle ? MBT_MIDDLE : MBT_LEFT;
    };
    switch (e.kind) {
    case MouseEventKind::move: host->SendMouseMoveEvent(me, false); break;
    case MouseEventKind::leave: host->SendMouseMoveEvent(me, true); break;
    case MouseEventKind::down: {
        // Double clicks: same button, within the system interval and distance.
        const auto now = std::chrono::steady_clock::now();
        const bool again = e.button == last_button_ &&
                           now - last_down_ < std::chrono::milliseconds(GetDoubleClickTime()) &&
                           std::abs(e.x - last_down_pt_.x) <= GetSystemMetrics(SM_CXDOUBLECLK) &&
                           std::abs(e.y - last_down_pt_.y) <= GetSystemMetrics(SM_CYDOUBLECLK);
        click_count_ = again ? std::min(click_count_ + 1, 3) : 1;
        last_down_ = now;
        last_down_pt_ = POINT{e.x, e.y};
        last_button_ = e.button;
        host->SendMouseClickEvent(me, button(e.button), false, click_count_);
        break;
    }
    case MouseEventKind::up: host->SendMouseClickEvent(me, button(e.button), true, click_count_); break;
    case MouseEventKind::wheel: host->SendMouseWheelEvent(me, 0, e.wheel_delta); break;
    case MouseEventKind::hwheel: host->SendMouseWheelEvent(me, e.wheel_delta, 0); break;
    }
}

void CefView::send_key(const KeyEvent& e) {
    auto b = browser();
    if (!b) return;
    uint32_t m = 0;
    if (e.modifiers & mod_shift) m |= EVENTFLAG_SHIFT_DOWN;
    if (e.modifiers & mod_ctrl) m |= EVENTFLAG_CONTROL_DOWN;
    if (e.modifiers & mod_alt) m |= EVENTFLAG_ALT_DOWN;
    auto host = b->GetHost();
    if (e.kind == KeyEventKind::text) {
        const std::wstring w = to_wide(e.text);
        const bool one_char = w.size() == 1 || (w.size() == 2 && IS_HIGH_SURROGATE(w[0]) && IS_LOW_SURROGATE(w[1]));
        if (!one_char) {
            host->ImeCommitText(w, CefRange::InvalidRange(), 0); // committed IME text and longer input
            return;
        }
        for (wchar_t c : w) {
            CefKeyEvent k;
            k.type = KEYEVENT_CHAR;
            k.windows_key_code = c;
            k.character = c;
            k.unmodified_character = c;
            k.modifiers = m;
            host->SendKeyEvent(k);
        }
        return;
    }
    CefKeyEvent k;
    k.type = e.kind == KeyEventKind::down ? KEYEVENT_RAWKEYDOWN : KEYEVENT_KEYUP;
    k.windows_key_code = static_cast<int>(e.virtual_key);
    // CEF 150 derives KeyboardEvent.code from native_key_code, read as a Chromium native
    // key code: the scan code, with 0xE000 added for extended keys.
    std::uint32_t scan = e.scan_code & 0xFF;
    const UINT mapped = MapVirtualKeyW(e.virtual_key, MAPVK_VK_TO_VSC_EX);
    if (scan == 0) scan = mapped & 0xFF;
    bool extended = (mapped & 0xFF00) == 0xE000;
    switch (e.virtual_key) { // keys that share a scan code with a numpad key
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
    case VK_INSERT: case VK_DELETE: case VK_RCONTROL: case VK_RMENU: case VK_DIVIDE: case VK_NUMLOCK: case VK_LWIN:
    case VK_RWIN: case VK_APPS: extended = true; break;
    default: break;
    }
    k.native_key_code = static_cast<int>(scan | (extended ? 0xE000u : 0u));
    k.is_system_key = (e.modifiers & mod_alt) != 0;
    k.modifiers = m;
    host->SendKeyEvent(k);
}

// ---- ViewClient implementation ------------------------------------------------------------

void ViewClient::blocked(const char* kind, const std::string& detail) {
    if (owner_) owner_->client().on_engine_blocked(kind, detail.substr(0, 512));
}

void ViewClient::OnAfterCreated(CefRefPtr<CefBrowser> browser) {
    ++process().open_browsers;
    if (engine_browsers_) ++*engine_browsers_;
    browser_ = browser;
    if (owner_) owner_->created(browser);
    else browser->GetHost()->CloseBrowser(true); // closed while being created
}

void ViewClient::GetViewRect(CefRefPtr<CefBrowser>, CefRect& rect) {
    if (!owner_) {
        rect = CefRect(0, 0, 1, 1);
        return;
    }
    const auto& p = owner_->params();
    const float s = p.scale > 0 ? p.scale : 1.0f;
    rect = CefRect(0, 0, std::max(1, static_cast<int>(p.bounds.width / s + 0.5f)),
                   std::max(1, static_cast<int>(p.bounds.height / s + 0.5f)));
}

bool ViewClient::GetScreenInfo(CefRefPtr<CefBrowser> browser, CefScreenInfo& info) {
    if (!owner_) return false;
    CefRect r;
    GetViewRect(browser, r);
    info.device_scale_factor = owner_->params().scale > 0 ? owner_->params().scale : 1.0f;
    info.rect = r;
    info.available_rect = r;
    return true;
}

void ViewClient::OnPopupShow(CefRefPtr<CefBrowser>, bool show) {
    if (!owner_) return;
    owner_->popup_visible = show;
    if (!show && owner_->sink()) {
        Frame f; // a popup frame of size 0 hides the popup layer
        f.view = owner_->params().id;
        f.layer = FrameLayer::popup;
        owner_->sink()->on_frame(f);
    }
}

void ViewClient::OnPopupSize(CefRefPtr<CefBrowser>, const CefRect& rect) {
    if (!owner_) return;
    const float s = owner_->params().scale > 0 ? owner_->params().scale : 1.0f;
    owner_->popup_rect = Rect{static_cast<int>(rect.x * s), static_cast<int>(rect.y * s),
                              static_cast<int>(rect.width * s), static_cast<int>(rect.height * s)};
}

void ViewClient::OnAcceleratedPaint(CefRefPtr<CefBrowser>, PaintElementType type, const RectList& dirty,
                                    const CefAcceleratedPaintInfo& info) {
    if (!owner_ || !owner_->sink()) return;
    Frame f;
    f.view = owner_->params().id;
    f.shared_texture = info.shared_texture_handle; // valid only during on_frame: the sink copies it
    f.format = info.format == CEF_COLOR_TYPE_RGBA_8888 ? FrameFormat::rgba8_premultiplied : FrameFormat::bgra8_premultiplied;
    f.width = owner_->params().bounds.width;
    f.height = owner_->params().bounds.height;
    if (type == PET_POPUP) {
        f.layer = FrameLayer::popup;
        f.popup_rect = owner_->popup_rect;
        f.width = owner_->popup_rect.width;
        f.height = owner_->popup_rect.height;
    }
    for (const auto& r : dirty) f.dirty.push_back(Rect{r.x, r.y, r.width, r.height});
    owner_->sink()->on_frame(f);
}

void ViewClient::OnPaint(CefRefPtr<CefBrowser>, PaintElementType type, const RectList& dirty, const void* buffer,
                         int width, int height) {
    if (!owner_ || !owner_->sink()) return;
    Frame f;
    f.view = owner_->params().id;
    f.pixels = buffer; // CPU path (shared textures unavailable): BGRA premultiplied
    f.stride = width * 4;
    f.width = width;
    f.height = height;
    if (type == PET_POPUP) {
        f.layer = FrameLayer::popup;
        f.popup_rect = owner_->popup_rect;
    }
    for (const auto& r : dirty) f.dirty.push_back(Rect{r.x, r.y, r.width, r.height});
    owner_->sink()->on_frame(f);
}

CursorShape cursor_shape(cef_cursor_type_t t) {
    switch (t) {
    case CT_CROSS: return CursorShape::crosshair;
    case CT_HAND: return CursorShape::hand;
    case CT_IBEAM:
    case CT_VERTICALTEXT: return CursorShape::ibeam;
    case CT_WAIT: return CursorShape::wait;
    case CT_HELP: return CursorShape::help;
    case CT_EASTRESIZE:
    case CT_WESTRESIZE:
    case CT_EASTWESTRESIZE:
    case CT_COLUMNRESIZE: return CursorShape::resize_ew;
    case CT_NORTHRESIZE:
    case CT_SOUTHRESIZE:
    case CT_NORTHSOUTHRESIZE:
    case CT_ROWRESIZE: return CursorShape::resize_ns;
    case CT_NORTHEASTRESIZE:
    case CT_SOUTHWESTRESIZE:
    case CT_NORTHEASTSOUTHWESTRESIZE: return CursorShape::resize_nesw;
    case CT_NORTHWESTRESIZE:
    case CT_SOUTHEASTRESIZE:
    case CT_NORTHWESTSOUTHEASTRESIZE: return CursorShape::resize_nwse;
    case CT_MOVE:
    case CT_GRAB:
    case CT_GRABBING: return CursorShape::move;
    case CT_NOTALLOWED:
    case CT_NODROP:
    case CT_DND_NONE: return CursorShape::not_allowed;
    case CT_PROGRESS: return CursorShape::progress;
    case CT_NONE: return CursorShape::none;
    default: return CursorShape::pointer;
    }
}

bool ViewClient::OnCursorChange(CefRefPtr<CefBrowser>, CefCursorHandle cursor, cef_cursor_type_t type,
                                const CefCursorInfo&) {
    if (owner_) owner_->client().on_engine_cursor(cursor, cursor_shape(type));
    return true;
}

void ViewClient::OnLoadStart(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, TransitionType) {
    if (owner_ && frame->IsMain()) owner_->client().on_engine_content_loading();
}

void ViewClient::OnLoadEnd(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, int status) {
    if (owner_ && frame->IsMain()) owner_->client().on_engine_navigation_completed(true, status);
}

void ViewClient::OnLoadError(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, ErrorCode, const CefString&,
                             const CefString&) {
    if (owner_ && frame->IsMain()) owner_->client().on_engine_navigation_completed(false, 0);
}

bool ViewClient::OnBeforeBrowse(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool,
                                bool is_redirect) {
    if (!owner_) return true; // detached or closed: cancel
    return !owner_->client().on_engine_navigation(request->GetURL().ToString(), !frame->IsMain(), is_redirect);
}

void ViewClient::OnRenderProcessTerminated(CefRefPtr<CefBrowser>, TerminationStatus, int, const CefString&) {
    if (owner_) owner_->client().on_engine_failure(EngineFailure::renderer_exited);
}

bool ViewClient::OnProcessMessageReceived(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, CefProcessId source,
                                          CefRefPtr<CefProcessMessage> message) {
    if (source != PID_RENDERER || message->GetName() != "msix.post") return false;
    // The renderer is untrusted: only the main frame counts, and its URL comes from the
    // browser process' own record of the frame, not from the message.
    if (!owner_ || !frame || !frame->IsMain()) return true;
    const std::string source_url = frame->GetURL().ToString();
    auto args = message->GetArgumentList();
    if (args->GetSize() >= 1 && args->GetType(0) == VTYPE_DOUBLE) { // the renderer refused an oversized message
        owner_->client().on_engine_message(std::nullopt, source_url, static_cast<std::size_t>(args->GetDouble(0)));
        return true;
    }
    if (args->GetSize() < 1 || args->GetType(0) != VTYPE_STRING) {
        owner_->client().on_engine_message(std::nullopt, source_url, 0);
        return true;
    }
    const CefString text = args->GetString(0);
    const std::size_t units = text.length();
    if (units > owner_->max_message_units()) {
        owner_->client().on_engine_message(std::nullopt, source_url, units); // refused before conversion
        return true;
    }
    owner_->client().on_engine_message(to_utf8_strict(text.ToWString()), source_url, 0);
    return true;
}

std::optional<EngineResponse> ViewClient::decide(const std::string& url, const std::string& method, bool sw) {
    if (!owner_) return forbidden();
    return owner_->client().on_engine_request(url, method, sw);
}

CefResourceRequestHandler::ReturnValue RequestDecision::OnBeforeResourceLoad(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>,
                                                                              CefRefPtr<CefRequest> request,
                                                                              CefRefPtr<CefCallback> callback) {
    if (!client_->live() || !client_->policy_ok()) { // detached, or the context's lockdown failed: fail closed
        set(forbidden());
        return RV_CONTINUE;
    }
    const std::string url = request->GetURL().ToString();
    const std::string method = request->GetMethod().ToString();
    const bool sw = !request->GetHeaderByName("Service-Worker").empty();
    CefRefPtr<RequestDecision> self = this;
    CefRefPtr<ViewClient> client = client_;
    // IO thread -> Host UI thread -> continue the request (CEF callbacks are thread-safe).
    const bool posted = client_->post_ui([self, client, url, method, sw, callback] {
        std::optional<EngineResponse> r = forbidden();
        try {
            r = client->decide(url, method, sw);
        } catch (...) {
        }
        self->set(std::move(r));
        callback->Continue();
    });
    if (!posted) {
        set(forbidden());
        return RV_CONTINUE;
    }
    return RV_CONTINUE_ASYNC;
}

// ---- Engine implementation ----------------------------------------------------------------

Result<MemoryReport> CefEngine::memory_usage() const {
    MemoryReport report;
    const DWORD self = GetCurrentProcessId();
    auto add = [&](DWORD pid, const char* kind) {
        if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            PROCESS_MEMORY_COUNTERS_EX pmc{};
            if (GetProcessMemoryInfo(h, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc)) {
                report.processes.push_back(MemoryReport::Process{pid, kind, pmc.PrivateUsage});
                report.total_private_bytes += pmc.PrivateUsage;
            }
            CloseHandle(h);
        }
    };
    // The browser process is the application itself; count only CEF's child processes and
    // report the application separately as "host".
    add(self, "host");
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe{sizeof pe};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        if (pe.th32ParentProcessID == self) add(pe.th32ProcessID, "child");
    CloseHandle(snap);
    report.process_count = static_cast<std::uint32_t>(report.processes.size());
    return report;
}

void CefEngine::shutdown(std::chrono::milliseconds timeout) {
    if (shut_down_) return;
    shut_down_ = true;
    // The Host closed every view; pump until CEF has destroyed the browsers (OnBeforeClose)
    // so nothing outlives the request contexts.
    const auto end = std::chrono::steady_clock::now() + timeout;
    MSG msg;
    while (browsers_->load() > 0 && std::chrono::steady_clock::now() < end) { // this engine's browsers only (L5)
        do_message_loop_work();
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    }
    contexts_.clear();
}

} // namespace
} // namespace msix::ui::detail

// ---- plugin entry points ------------------------------------------------------------------

namespace {

using namespace msix::ui;
using namespace msix::ui::detail;

void set_error(char* out, std::size_t n, const std::string& text) {
    if (out && n) strncpy_s(out, n, text.c_str(), _TRUNCATE);
}

bool g_process_shut_down = false;

/// Removes a folder whose files CEF may still hold open in this process (Chromium does not
/// close every database handle at CefShutdown). Files opened with FILE_SHARE_DELETE are
/// deleted with POSIX semantics (gone from the folder at once); whatever remains is removed
/// by the next start-up's sweep of folders of dead processes (host.cpp).
bool delete_posix(const std::filesystem::path& path, bool directory) {
    HANDLE h = CreateFileW(path.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | (directory ? FILE_FLAG_BACKUP_SEMANTICS : 0),
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    FILE_DISPOSITION_INFO_EX info{FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
                                  FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE};
    const bool ok = SetFileInformationByHandle(h, FileDispositionInfoEx, &info, sizeof info) != FALSE;
    CloseHandle(h);
    return ok;
}

void remove_tree(const std::filesystem::path& root) {
    for (int attempt = 0; attempt < 20; ++attempt) {
        std::error_code ec;
        std::vector<std::filesystem::path> dirs;
        for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            if (it->is_directory(e2) && !it->is_symlink(e2)) dirs.push_back(it->path());
            else delete_posix(it->path(), false);
        }
        for (auto d = dirs.rbegin(); d != dirs.rend(); ++d) delete_posix(*d, true);
        delete_posix(root, true);
        if (!std::filesystem::exists(root, ec)) return;
        Sleep(100); // sub-processes may still be exiting
    }
}

} // namespace

/// Must equal engine_plugin_abi in msix_ui.dll.
extern "C" __declspec(dllexport) int msix_ui_cef_plugin_abi() { return engine_plugin_abi; }

/// Called first in every process of a CEF application (via msix::ui::run_engine_subprocess).
/// Returns the sub-process exit code, or -1 in the browser (application) process.
extern "C" __declspec(dllexport) int msix_ui_cef_execute_process(void* sandbox_info) {
    auto& p = process();
    p.sandbox_info = sandbox_info;
    p.subprocess_checked = true;
    CefMainArgs args(GetModuleHandleW(nullptr));
    return CefExecuteProcess(args, the_app(), sandbox_info);
}

extern "C" __declspec(dllexport) Engine* msix_ui_cef_create_engine(const EngineConfig* cfg, EngineEvents* events,
                                                                   char* error, std::size_t error_size) {
    auto& p = process();
    if (g_process_shut_down) {
        set_error(error, error_size, "CEF was shut down in this process and cannot be started again");
        return nullptr;
    }
    if (!p.subprocess_checked) {
        set_error(error, error_size,
                  "call msix::ui::run_engine_subprocess() first in main/RunWinMain: CEF runs its sub-processes from "
                  "the same executable");
        return nullptr;
    }
    if (!p.sandbox_info && !cfg->allow_unsandboxed_engine) {
        set_error(error, error_size,
                  "the CEF renderer sandbox is not available: start the application through CEF's bootstrap launcher "
                  "(see docs/ui/UI_ARCHITECTURE.md) or set HostConfig::allow_unsandboxed_engine for development only");
        return nullptr;
    }
    if (p.initialized && p.ui_thread != GetCurrentThreadId()) {
        set_error(error, error_size, "CEF is already running on another thread of this process");
        return nullptr;
    }
    if (!p.initialized) {
        WNDCLASSEXW wc{sizeof wc};
        wc.lpfnWndProc = pump_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"MSixUiCefPump";
        RegisterClassExW(&wc);
        p.pump = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
        if (!p.pump) {
            set_error(error, error_size, "cannot create the CEF message pump window");
            return nullptr;
        }
        std::error_code ec;
        std::filesystem::create_directories(cfg->user_data_dir, ec);
        p.root_dir = cfg->user_data_dir;
        p.root_owned = cfg->user_data_owned;
        CefSettings s;
        s.no_sandbox = p.sandbox_info ? 0 : 1;
        s.windowless_rendering_enabled = 1;
        s.multi_threaded_message_loop = 0;
        s.external_message_pump = 1;
        s.command_line_args_disabled = 1; // ignore switches an attacker could put on the command line
        s.persist_session_cookies = 0;
        CefString(&s.root_cache_path) = p.root_dir.wstring();
        CefString(&s.log_file) = (p.root_dir / L"cef.log").wstring();
        s.log_severity = LOGSEVERITY_ERROR;
        CefString(&s.locale) = "en-US";
        s.background_color = CefColorSetARGB(0, 0, 0, 0);
        CefMainArgs args(GetModuleHandleW(nullptr));
        if (!CefInitialize(args, s, the_app(), p.sandbox_info)) {
            set_error(error, error_size, "CefInitialize failed (see cef.log in the user-data folder)");
            DestroyWindow(p.pump);
            p.pump = nullptr;
            return nullptr;
        }
        p.initialized = true;
        p.ui_thread = GetCurrentThreadId();
        SetTimer(p.pump, kPumpFallback, 33, nullptr); // safety net if a schedule request is lost
    }
    // CEF has one cache root per process (the first Host's folder). In-memory partitions
    // work for every Host; persistent ones must live under that root.
    if (cfg->persistent_storage && cfg->user_data_dir != p.root_dir) {
        set_error(error, error_size,
                  "CEF keeps one storage root per process: persistent_storage needs the same user_data_dir as the "
                  "first Host of this process");
        return nullptr;
    }
    auto* engine = new CefEngine(*cfg, *events);
    events->on_engine_ready({});
    return engine;
}

/// Shuts CEF down for the process (once, at exit, after every Host is destroyed).
extern "C" __declspec(dllexport) void msix_ui_cef_shutdown_process() {
    auto& p = process();
    if (!p.initialized || p.ui_thread != GetCurrentThreadId()) return;
    for (int i = 0; i < 50 && p.open_browsers.load() > 0; ++i) {
        do_message_loop_work();
        Sleep(10);
    }
    KillTimer(p.pump, kPumpFallback);
    CefShutdown();
    DestroyWindow(p.pump);
    p.pump = nullptr;
    p.initialized = false;
    if (p.root_owned) remove_tree(p.root_dir);
    g_process_shut_down = true;
}
