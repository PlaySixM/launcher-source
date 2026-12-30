// Host implementation: engine-neutral view management, security policy enforcement,
// bridge sessions, recovery, watchdog, focus and z-order. Engine specifics are behind
// engine/engine.hpp.
#include "msix/ui/host.hpp"

#include "core/bridge_session.hpp"
#include "core/policy.hpp"
#include "core/registry.hpp"
#include "core/task_queue.hpp"
#include "core/url.hpp"
#include "core/utf.hpp"
#include "engine/engine.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <deque>
#include <map>
#include <sddl.h>
#include <shlobj.h>
#include <userenv.h>

#include "msix_ui_embedded.inc"

namespace msix::ui {

namespace {

using detail::Clock;

constexpr UINT kWakeMessage = WM_APP + 0x31;
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTickMs = 50;
const wchar_t* kWindowClass = L"MSixUiHostMessageWindow";

std::string profile_name(const std::string& partition) {
    // FNV-1a 64: a stable, engine-safe profile name per partition. Partitions come from
    // the host application (trusted), so a non-cryptographic hash is sufficient.
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : partition) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    char buf[24];
    std::snprintf(buf, sizeof buf, "msix-%016llx", static_cast<unsigned long long>(h));
    return buf;
}

bool valid_query(std::string_view q) {
    if (q.size() > 1024) return false;
    for (char c : q)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
              c == '_' || c == '~' || c == '=' || c == '&' || c == '%' || c == '+'))
            return false;
    return true;
}

// Where per-application folders live. A sandboxed UI host has no write access to
// %LOCALAPPDATA%: inside an AppContainer it uses the container's own folder
// (%LOCALAPPDATA%\Packages\<container>\AC), and at low integrity %USERPROFILE%\AppData\LocalLow.
std::filesystem::path writable_local_root() {
    std::filesystem::path root;
    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        DWORD is_container = 0, size = 0;
        if (GetTokenInformation(token, TokenIsAppContainer, &is_container, sizeof is_container, &size) && is_container) {
            std::vector<unsigned char> buf(256);
            if (GetTokenInformation(token, TokenAppContainerSid, buf.data(), static_cast<DWORD>(buf.size()), &size)) {
                const auto* info = reinterpret_cast<TOKEN_APPCONTAINER_INFORMATION*>(buf.data());
                LPWSTR sid = nullptr;
                PWSTR folder = nullptr;
                if (ConvertSidToStringSidW(info->TokenAppContainer, &sid) &&
                    SUCCEEDED(GetAppContainerFolderPath(sid, &folder)) && folder)
                    root = folder;
                CoTaskMemFree(folder);
                LocalFree(sid);
            }
        } else {
            DWORD needed = 0;
            GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &needed);
            std::vector<unsigned char> buf(needed ? needed : 1);
            if (needed && GetTokenInformation(token, TokenIntegrityLevel, buf.data(), needed, &needed)) {
                auto* til = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buf.data());
                const DWORD rid = *GetSidSubAuthority(til->Label.Sid, *GetSidSubAuthorityCount(til->Label.Sid) - 1u);
                PWSTR low = nullptr;
                if (rid < SECURITY_MANDATORY_MEDIUM_RID &&
                    SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppDataLow, 0, nullptr, &low)) && low)
                    root = low;
                CoTaskMemFree(low);
            }
        }
        CloseHandle(token);
    }
    if (root.empty()) {
        PWSTR local = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) && local) root = local;
        CoTaskMemFree(local);
    }
    return root;
}

std::filesystem::path msix_ui_base_dir() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return writable_local_root() / L"MSix" / L"ui" / std::filesystem::path(exe).stem();
}

bool process_alive(DWORD pid) {
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return GetLastError() == ERROR_ACCESS_DENIED; // exists but not ours: keep its folder
    const bool alive = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
    CloseHandle(h);
    return alive;
}

// The WebView2 environment is opened with exclusive access, so two processes can never
// share a user-data folder. Default folders therefore are:
//   persistent storage   <base>\persistent       (one running instance at a time)
//   in-private (default) <base>\i-<pid>          (per instance; removed at shutdown, and
//                                                 leftovers of dead processes at start-up)
// CEF and WebView2 never share a folder: a WebView2 Host removing its in-private folder
// must not delete the process-wide CEF storage root (audit B002 L6). CEF folders end "-cef".
std::filesystem::path default_user_data_dir(bool persistent, bool cef, bool& owned) {
    const auto base = msix_ui_base_dir();
    owned = false;
    const std::wstring suffix = cef ? L"-cef" : L"";
    if (persistent) return base / (L"persistent" + suffix);
    std::error_code ec;
    for (std::filesystem::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
        const std::wstring name = it->path().filename().wstring();
        if (name.size() < 3 || name.compare(0, 2, L"i-") != 0) continue;
        const DWORD pid = static_cast<DWORD>(wcstoul(name.c_str() + 2, nullptr, 10));
        if (pid != 0 && pid != GetCurrentProcessId() && !process_alive(pid)) {
            std::error_code rm;
            std::filesystem::remove_all(it->path(), rm);
        }
    }
    owned = true;
    return base / (L"i-" + std::to_wstring(GetCurrentProcessId()) + suffix);
}

class HostImpl;

// ---- per-view record ------------------------------------------------------------------

struct ViewRecord final : detail::EngineViewClient, detail::SessionHooks {
    ViewRecord(HostImpl& h, ViewId i, ViewConfig c) : host(h), id(i), cfg(std::move(c)) {}

    HostImpl& host;
    ViewId id;
    ViewConfig cfg;
    std::string origin;
    std::string entry_url;
    PermissionSet* perms = nullptr; // owned by the resource entry
    std::shared_ptr<detail::BridgeSession> session;
    std::unique_ptr<detail::EngineView> engine;
    ViewState state = ViewState::creating;
    std::deque<Clock::time_point> restarts;
    std::uint32_t restart_count = 0;
    Clock::time_point last_ping{};
    Clock::time_point last_violation_report{};
    Clock::time_point loading_since{};
    std::uint32_t suppressed_violations = 0;
    bool engine_created = false;
    bool loaded_once = false;

    // EngineViewClient
    void on_engine_view_created(Result<void> result) override;
    bool on_engine_navigation(std::string_view url, bool is_frame, bool is_redirect) override;
    std::optional<detail::EngineResponse> on_engine_request(std::string_view url, std::string_view method,
                                                            bool service_worker_script) override;
    void on_engine_message(std::optional<std::string> text, std::string_view source_url,
                           std::size_t oversized_units) override;
    void on_engine_content_loading() override;
    /// Security events from page activity, at most 10 per second per view.
    void report(std::string_view kind, std::string_view detail);
    void on_engine_navigation_completed(bool success, int http_status) override;
    void on_engine_failure(detail::EngineFailure kind) override;
    void on_engine_cursor(void* hcursor, CursorShape shape) override;
    void on_engine_blocked(std::string_view kind, std::string_view detail) override;

    // SessionHooks
    void send_to_page(const std::string& json) override {
        if (engine && engine_created && (state == ViewState::loading || state == ViewState::ready))
            engine->post_message(json);
    }
    void on_violation(std::string_view code, std::string_view detail, bool limit_reached) override;
    std::shared_ptr<const detail::MethodEntry> find_method(std::string_view name) override;
    std::shared_ptr<ScriptBridge> script_bridge() override;
    Result<json::Value> open_view(std::string_view view_name, const json::Value& params) override;
    void close_self() override;
    Result<void> focus_self() override;
};



struct ResourceEntry {
    ResourceManifest manifest;
    PermissionSet granted;
};

// ---- host -----------------------------------------------------------------------------

class HostImpl final : public Host, public detail::EngineEvents {
public:
    HostImpl(HostConfig cfg, HostEvents* events) : cfg_(std::move(cfg)), events_(events) {}
    ~HostImpl() override { shutdown(std::chrono::milliseconds(5000)); }

    Result<void> start();

    // Host
    Capabilities capabilities() const override { return caps_; }
    Result<void> register_resource(const ResourceManifest& manifest) override;
    Result<std::vector<Permission>> granted_permissions(std::string_view resource_id) const override;
    Result<void> register_method(std::string name, MethodOptions options, MethodHandler handler) override {
        if (!on_thread()) return wrong_thread();
        return methods_.add(std::move(name), std::move(options), std::move(handler), cfg_.limits);
    }
    Result<void> unregister_method(std::string_view name) override {
        if (!on_thread()) return wrong_thread();
        return methods_.remove(name);
    }
    void set_script_bridge(std::shared_ptr<ScriptBridge> bridge) override {
        if (on_thread()) script_ = std::move(bridge); // audit R-L6: UI thread only
    }

    Result<ViewId> create_view(ViewConfig config) override;
    Result<void> close_view(ViewId view) override;
    Result<void> reload(ViewId view) override;
    Result<void> set_visible(ViewId view, bool visible) override;
    Result<void> set_bounds(ViewId view, Rect bounds) override;
    Result<void> set_scale(ViewId view, float scale) override;
    Result<void> set_z_order(ViewId view, int z_order) override;
    Result<void> set_input_enabled(ViewId view, bool enabled) override;
    Result<ViewInfo> view_info(ViewId view) const override;
    std::vector<ViewInfo> views() const override;

    std::optional<ViewId> hit_test(int x, int y) const override;
    Result<void> send_mouse(ViewId view, const MouseEvent& event) override;
    Result<void> send_key(const KeyEvent& event) override;
    Result<void> focus(ViewId view) override;
    void clear_focus() override;
    std::optional<ViewId> focused_view() const override { return focused_; }

    Result<std::size_t> emit(std::string_view event, const json::Value& data, const EventTarget& target) override {
        return emit_impl(detail::EventSource::app, event, data, target);
    }
    Result<std::size_t> emit_script_event(std::string_view event, const json::Value& data,
                                          const EventTarget& target) override {
        return emit_impl(detail::EventSource::script, event, data, target);
    }

    Result<MemoryReport> memory_usage() const override {
        if (!engine_ || !engine_->ready()) return make_error(Errc::invalid_state, "engine not running");
        return engine_->memory_usage();
    }
    std::uint32_t browser_process_id() const override { return engine_ ? engine_->browser_process_id() : 0; }
    Result<void> begin_frame() override {
        if (!on_thread()) return wrong_thread();
        if (!cfg_.external_begin_frame)
            return make_error(Errc::invalid_argument, "HostConfig::external_begin_frame is not set");
        for (auto& [id, v] : views_)
            if (v->engine && v->engine_created && v->cfg.visible) v->engine->begin_frame();
        return {};
    }
    Result<void> request_repaint(ViewId id) override {
        if (!on_thread()) return wrong_thread();
        auto* v = find(id);
        if (!v || v->state == ViewState::closed) return make_error(Errc::not_found, "no such view");
        if (v->engine && v->engine_created) v->engine->repaint();
        return {};
    }
    std::shared_ptr<const InputSnapshot> input_snapshot() const override {
        std::lock_guard lock(snapshot_m_);
        return snapshot_;
    }
    /// Republishes the input snapshot (UI thread; cheap: at most max_views views).
    void publish_snapshot() {
        auto s = std::make_shared<InputSnapshot>();
        for (const auto& [id, v] : views_)
            if (v->state == ViewState::ready && v->cfg.visible && v->cfg.input_enabled)
                s->views.push_back(InputSnapshot::View{id, v->cfg.bounds, v->cfg.z_order});
        // Topmost first; ties: newer (higher id) first, matching hit_test().
        std::stable_sort(s->views.begin(), s->views.end(), [](const auto& a, const auto& b) {
            return a.z_order != b.z_order ? a.z_order > b.z_order : a.id > b.id;
        });
        s->focused = focused_;
        std::lock_guard lock(snapshot_m_);
        s->version = snapshot_ ? snapshot_->version + 1 : 1;
        snapshot_ = std::move(s);
    }
    Result<void> simulate_renderer_crash(ViewId id) override {
        if (!on_thread()) return wrong_thread();
        auto* v = find(id);
        if (!v || !v->engine || !v->engine_created) return make_error(Errc::invalid_state, "view has no browser instance");
        v->engine->crash_renderer();
        return {};
    }
    void post(std::function<void()> task) override { queue_->post(std::move(task)); }
    void shutdown(std::chrono::milliseconds timeout) override;

    // EngineEvents
    void on_engine_ready(Result<void> result) override;
    void on_engine_lost() override;

    // ---- used by ViewRecord --------------------------------------------------------------
    HostEvents* events() const { return events_; }
    const HostConfig& config() const { return cfg_; }
    detail::MethodRegistry& methods() { return methods_; }
    std::shared_ptr<ScriptBridge> script() const { return script_; }
    void security_event(ViewId view, std::string kind, std::string detail) {
        if (events_) events_->on_security_event(SecurityEvent{view, std::move(kind), std::move(detail)});
    }
    void set_state(ViewRecord& v, ViewState s) {
        if (v.state == s) return;
        v.state = s;
        if (s == ViewState::loading) v.loading_since = Clock::now();
        publish_snapshot();
        if (events_) events_->on_view_state(v.id, s);
    }
    void recover(ViewRecord& v, FailureKind kind);
    void restack();
    void defer(std::function<void()> f) { queue_->post(std::move(f)); }
    ViewRecord* find(ViewId id) {
        const auto it = views_.find(id);
        return it == views_.end() ? nullptr : it->second.get();
    }
    void run_queue() {
        wake_pending_->store(false);
        // A task may destroy the Host; keep the queue alive and stop once it is closed
        // (audit R-M6). Nothing touches *this after run_pending().
        const auto q = queue_;
        q->run_pending();
    }
    void tick();

private:
    bool on_thread() const { return GetCurrentThreadId() == thread_; }
    static Error wrong_thread() { return make_error(Errc::invalid_state, "Host methods must be called on its UI thread"); }
    void start_engine_view(ViewRecord& v);
    /// Engine for the configured render mode: WebView2 (window_composition) or the
    /// optional CEF backend, msix_ui_cef.dll (offscreen_frames).
    Result<std::unique_ptr<detail::Engine>> create_engine();
    Result<std::size_t> emit_impl(detail::EventSource src, std::string_view event, const json::Value& data,
                                  const EventTarget& target);
    void destroy_view(ViewRecord& v, bool now);
    void retire(std::unique_ptr<detail::EngineView> ev);

    HostConfig cfg_;
    HostEvents* events_;
    DWORD thread_ = GetCurrentThreadId();
    bool com_initialized_ = false;
    bool owns_user_data_ = false; // default in-private folder: removed at shutdown
    HWND msg_window_ = nullptr;
    std::shared_ptr<std::atomic<bool>> wake_pending_ = std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<detail::TaskQueue> queue_;
    std::unique_ptr<detail::Engine> engine_;
    Clock::time_point engine_started_{};
    std::deque<Clock::time_point> engine_restarts_;
    Capabilities caps_;
    detail::MethodRegistry methods_;
    std::shared_ptr<ScriptBridge> script_;
    std::map<std::string, ResourceEntry, std::less<>> resources_;
    std::map<ViewId, std::unique_ptr<ViewRecord>> views_;
    ViewId next_id_ = 1;
    std::optional<ViewId> focused_;
    std::uint64_t ping_seq_ = 0;
    bool shut_down_ = false;
    bool engine_failed_ = false;
    mutable std::mutex snapshot_m_;
    std::shared_ptr<const InputSnapshot> snapshot_ = std::make_shared<InputSnapshot>();
};

LRESULT CALLBACK message_window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* host = reinterpret_cast<HostImpl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (host) {
        if (msg == kWakeMessage) {
            host->run_queue();
            return 0;
        }
        if (msg == WM_TIMER && wp == kTimerId) {
            host->tick();
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

Result<void> HostImpl::start() {
    if (!cfg_.content) return make_error(Errc::invalid_argument, "HostConfig::content is required");
    const bool offscreen = cfg_.render_mode == RenderMode::offscreen_frames;
    if (offscreen && !cfg_.frame_sink)
        return make_error(Errc::invalid_argument, "offscreen_frames needs HostConfig::frame_sink");
    // window_composition draws into the window; offscreen_frames only uses it (optionally)
    // as the parent for IME and accessibility.
    if (!offscreen && (!cfg_.window || !IsWindow(static_cast<HWND>(cfg_.window))))
        return make_error(Errc::invalid_argument, "HostConfig::window must be a valid HWND");
    if (cfg_.window && GetWindowThreadProcessId(static_cast<HWND>(cfg_.window), nullptr) != thread_)
        return make_error(Errc::invalid_argument, "the window must belong to the calling (UI) thread");

    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (hr == RPC_E_CHANGED_MODE) return make_error(Errc::invalid_state, "the UI thread must be a COM STA thread");
    com_initialized_ = SUCCEEDED(hr);

    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = message_window_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc); // fails harmlessly if already registered
    msg_window_ = CreateWindowExW(0, kWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    if (!msg_window_) return make_error(Errc::internal, "cannot create the host message window");
    SetWindowLongPtrW(msg_window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    SetTimer(msg_window_, kTimerId, kTickMs, nullptr);

    HWND w = msg_window_;
    auto pending = wake_pending_;
    queue_ = std::make_shared<detail::TaskQueue>([w, pending] {
        // If the post fails the flag is cleared so a later post retries (audit R-L5).
        if (!pending->exchange(true) && !PostMessageW(w, kWakeMessage, 0, 0)) pending->store(false);
    });
    // A task that threw is skipped (run_pending); say so, once per exception type every 30 s.
    queue_->set_failure_log([log = cfg_.diagnostic_log](const std::string& message) {
        OutputDebugStringA((message + "\n").c_str());
        if (log) log(message);
    });

    for (auto& origin : cfg_.network_origins) {
        auto canonical = detail::parse_origin(origin);
        if (!canonical) return make_error(Errc::invalid_argument, "network_origins: not an https/wss origin: " + origin);
        origin = *canonical;
    }
    if (cfg_.user_data_dir.empty())
        cfg_.user_data_dir = default_user_data_dir(cfg_.persistent_storage,
                                                   cfg_.render_mode == RenderMode::offscreen_frames, owns_user_data_);
    if (!cfg_.permission_policy)
        // Manifests come with untrusted content, so the default refuses what would make
        // permissions meaningless (audit R-H4): network, CSP relaxation, and grants of a
        // whole capability ("app.call:*"). Namespaced grants such as "bank.*" are allowed.
        cfg_.permission_policy = [](const ResourceManifest&, const Permission& p) {
            return p.capability != perm::net_connect && p.capability != perm::content_inline_scripts &&
                   p.capability != perm::content_eval && p.scope != "*";
        };

    engine_started_ = Clock::now();
    auto engine = create_engine();
    if (!engine) return engine.error();
    engine_ = std::move(engine).value();
    caps_ = engine_->capabilities();
    return {};
}

void HostImpl::on_engine_ready(Result<void> result) {
    if (!result) {
        engine_failed_ = true;
        for (auto& [id, v] : views_) {
            set_state(*v, ViewState::failed);
            if (events_) events_->on_view_failure(id, FailureKind::creation_failed, false);
        }
        return;
    }
    // WebView2 may complete environment creation synchronously, inside
    // create_webview2_engine(), before engine_ is assigned: start views on the next turn.
    defer([this] {
        if (shut_down_ || !engine_ || !engine_->ready()) return;
        for (auto& [id, v] : views_)
            if (!v->engine && v->state != ViewState::failed && v->state != ViewState::closed) start_engine_view(*v);
    });
}

void HostImpl::on_engine_lost() {
    // Every browser instance is dead. Recreate the engine (within the recovery budget)
    // and then every view that still has restarts left.
    const auto now = Clock::now();
    while (!engine_restarts_.empty() && now - engine_restarts_.front() > cfg_.recovery.window)
        engine_restarts_.pop_front();
    const bool can_restart = engine_restarts_.size() < cfg_.recovery.max_restarts;
    for (auto& [id, v] : views_) {
        if (v->state == ViewState::closed || v->state == ViewState::failed) continue;
        v->session->reset(bridge_error::view_reset, now, true);
        retire(std::move(v->engine));
        v->engine_created = false;
        ++v->restart_count;
        set_state(*v, can_restart ? ViewState::recovering : ViewState::failed);
        if (events_) events_->on_view_failure(id, FailureKind::browser_process_exited, can_restart);
    }
    if (focused_) {
        focused_.reset();
        if (events_) events_->on_focus_changed(std::nullopt);
    }
    defer([this, can_restart] {
        if (shut_down_) return;
        engine_.reset(); // the old browser is gone; nothing to wait for
        if (!can_restart) {
            engine_failed_ = true;
            return;
        }
        engine_restarts_.push_back(Clock::now());
        engine_started_ = Clock::now();
        auto engine = create_engine();
        if (!engine) {
            engine_failed_ = true;
            for (auto& [id, v] : views_)
                if (v->state == ViewState::recovering) {
                    set_state(*v, ViewState::failed);
                    if (events_) events_->on_view_failure(id, FailureKind::creation_failed, false);
                }
            return;
        }
        engine_ = std::move(engine).value();
    });
}

Result<std::unique_ptr<detail::Engine>> HostImpl::create_engine() {
    detail::EngineConfig ec;
    ec.window = cfg_.window;
    ec.render_mode = cfg_.render_mode;
    ec.frame_sink = cfg_.frame_sink;
    ec.user_data_dir = cfg_.user_data_dir;
    ec.developer_tools = cfg_.developer_tools;
    ec.persistent_storage = cfg_.persistent_storage;
    ec.max_message_units = cfg_.limits.max_message_bytes;
    ec.network_origins = cfg_.network_origins;
    ec.keep_active_when_occluded = cfg_.keep_active_when_occluded;
    ec.allow_unsandboxed_engine = cfg_.allow_unsandboxed_engine;
    ec.external_begin_frame = cfg_.external_begin_frame;
    ec.user_data_owned = owns_user_data_;
    ec.bootstrap_script.assign(reinterpret_cast<const char*>(bootstrap), bootstrap_size);
    // Thread-safe hop to the UI thread for engines that make decisions on other threads.
    std::weak_ptr<detail::TaskQueue> q = queue_;
    ec.post_ui = [q](std::function<void()> task) {
        if (auto sp = q.lock()) return sp->post(std::move(task));
        return false;
    };
    if (cfg_.render_mode == RenderMode::offscreen_frames) return detail::create_cef_engine(ec, *this);
    return detail::create_webview2_engine(ec, *this);
}

Result<void> HostImpl::register_resource(const ResourceManifest& manifest) {
    if (!on_thread()) return wrong_thread();
    if (!is_valid_resource_id(manifest.id)) return make_error(Errc::invalid_argument, "invalid resource id");
    if (resources_.count(manifest.id)) return make_error(Errc::already_exists, "resource already registered");
    if (!manifest.entry.empty()) {
        auto entry = normalise_resource_path(manifest.entry);
        if (!entry || entry.value() != manifest.entry) return make_error(Errc::invalid_argument, "invalid entry path");
    }
    ResourceEntry e;
    e.manifest = manifest;
    for (const auto& requested : manifest.permissions) {
        // Re-validate: the manifest may not have come through parse_manifest (audit R-L1).
        auto p = parse_permission(requested.to_string());
        if (!p) return make_error(Errc::invalid_argument, p.error().message);
        if (!cfg_.permission_policy(manifest, p.value())) continue;
        // Network needs both the policy and the application-wide allow-list, because only
        // allow-listed origins bypass the engine's closed proxy (audit R-M5).
        if (p.value().capability == perm::net_connect &&
            std::find(cfg_.network_origins.begin(), cfg_.network_origins.end(), p.value().scope) == cfg_.network_origins.end())
            continue;
        e.granted.grant(std::move(p).value());
    }
    resources_.emplace(manifest.id, std::move(e));
    return {};
}

Result<std::vector<Permission>> HostImpl::granted_permissions(std::string_view resource_id) const {
    const auto it = resources_.find(resource_id);
    if (it == resources_.end()) return make_error(Errc::not_found, "unknown resource");
    return it->second.granted.grants();
}

Result<ViewId> HostImpl::create_view(ViewConfig config) {
    if (!on_thread()) return wrong_thread();
    if (shut_down_) return make_error(Errc::closed, "host is shut down");
    if (engine_failed_) return make_error(Errc::engine_failed, "the browser engine could not be (re)started");
    const auto res = resources_.find(config.resource_id);
    if (res == resources_.end()) return make_error(Errc::not_found, "resource not registered: " + config.resource_id);
    std::size_t live = 0;
    for (const auto& [id, v] : views_)
        if (v->state != ViewState::closed) ++live;
    if (live >= cfg_.max_views) return make_error(Errc::limit_exceeded, "max_views reached");
    if (!is_valid_bridge_name(config.view_name)) return make_error(Errc::invalid_argument, "invalid view name");
    if (config.bounds.width <= 0 || config.bounds.height <= 0 || config.bounds.width > 16384 ||
        config.bounds.height > 16384)
        return make_error(Errc::invalid_argument, "bounds must be 1..16384 pixels");
    if (!(config.scale >= 0.25f && config.scale <= 8.0f)) return make_error(Errc::invalid_argument, "scale out of range");
    if (config.partition.empty() || config.partition.size() > 256)
        return make_error(Errc::invalid_argument, "partition must be 1-256 bytes");
    if (!valid_query(config.query)) return make_error(Errc::invalid_argument, "query has forbidden characters");
    std::string page = res->second.manifest.entry;
    if (!config.page.empty()) {
        auto p = normalise_resource_path(config.page);
        if (!p) return make_error(Errc::invalid_argument, "page: " + p.error().message);
        page = p.value();
    }

    const ViewId id = next_id_++;
    auto v = std::make_unique<ViewRecord>(*this, id, std::move(config));
    v->perms = &res->second.granted;
    v->origin = detail::resource_origin(v->cfg.resource_id);
    v->entry_url = v->origin + "/" + page + (v->cfg.query.empty() ? "" : "?" + v->cfg.query);
    v->session = std::make_shared<detail::BridgeSession>(
        detail::SessionIdentity{id, v->cfg.resource_id, v->cfg.view_name, v->cfg.partition}, *v->perms, cfg_.limits,
        std::chrono::milliseconds(10000), *v, queue_);
    ViewRecord& ref = *v;
    views_.emplace(id, std::move(v));
    if (events_) events_->on_view_state(id, ViewState::creating);
    if (engine_ && engine_->ready()) start_engine_view(ref);
    return id;
}

void HostImpl::start_engine_view(ViewRecord& v) {
    detail::EngineViewParams p;
    p.id = v.id;
    p.profile = profile_name(v.cfg.partition);
    p.transparent = v.cfg.transparent;
    p.bounds = v.cfg.bounds;
    p.scale = v.cfg.scale;
    p.visible = v.cfg.visible;
    if (v.perms)
        for (const auto& g : v.perms->grants())
            if (g.capability == perm::net_connect) p.network_origins.push_back(g.scope);
    v.engine_created = false;
    v.engine = engine_->create_view(p, v);
}

void ViewRecord::on_engine_view_created(Result<void> result) {
    if (!result) {
        host.set_state(*this, ViewState::failed);
        if (host.events()) host.events()->on_view_failure(id, FailureKind::creation_failed, false);
        return;
    }
    engine_created = true;
    host.restack();
    host.set_state(*this, ViewState::loading);
    // The application's on_view_state may have closed or reset this view (audit R-M3).
    if (!engine || !engine_created) return;
    if (host.focused_view() == id) engine->set_focused(true);
    session->reset(bridge_error::view_reset, Clock::now());
    engine->navigate(entry_url);
}

bool ViewRecord::on_engine_navigation(std::string_view url, bool is_frame, bool /*is_redirect*/) {
    if (!detail::navigation_allowed(url, cfg.resource_id, is_frame)) {
        report("navigation_blocked", url.substr(0, 512));
        return false;
    }
    // The session is reset when the new document commits (on_engine_content_loading), not
    // here: the navigation may still be cancelled, e.g. by a download (audit R-L2/R-M7).
    return true;
}

void ViewRecord::on_engine_content_loading() {
    // A new document replaced the page: the previous page's requests and subscriptions are void.
    session->reset(bridge_error::view_reset, Clock::now());
    if (state == ViewState::ready) host.set_state(*this, ViewState::loading);
}

void ViewRecord::report(std::string_view kind, std::string_view detail) {
    const auto now = Clock::now();
    if (now - last_violation_report < std::chrono::milliseconds(100)) {
        ++suppressed_violations; // at most 10 events per second per view (audit R-M8)
        return;
    }
    last_violation_report = now;
    std::string d(detail.substr(0, 512));
    if (suppressed_violations) d += " (+" + std::to_string(suppressed_violations) + " suppressed)";
    suppressed_violations = 0;
    host.security_event(id, std::string(kind), std::move(d));
}

std::optional<detail::EngineResponse> ViewRecord::on_engine_request(std::string_view url, std::string_view method,
                                                                    bool service_worker_script) {
    const auto d = detail::classify_request(url, cfg.resource_id, *perms);
    auto error = [&](int status, const char* reason) {
        return detail::EngineResponse{status, reason, detail::error_headers(), std::string(reason)};
    };
    switch (d.action) {
    case detail::RequestAction::ignore:
    case detail::RequestAction::allow_network: return std::nullopt;
    case detail::RequestAction::block_cross_resource:
        report("request_blocked", "cross-resource: " + d.reason);
        return error(403, "Forbidden");
    case detail::RequestAction::block_network:
        report("request_blocked", "network: " + d.reason);
        return error(403, "Forbidden");
    case detail::RequestAction::block_scheme:
        report("request_blocked", d.reason);
        return error(403, "Forbidden");
    case detail::RequestAction::serve_reserved:
    case detail::RequestAction::serve_resource: break;
    }
    if (method != "GET" && method != "HEAD") return error(405, "Method Not Allowed");
    if (service_worker_script) {
        // A service worker could answer navigations with its own, CSP-less responses (audit R-M4).
        report("request_blocked", "service worker registration");
        return error(403, "Forbidden");
    }
    const auto u = detail::parse_url(url);
    if (d.action == detail::RequestAction::serve_reserved) {
        const std::string_view path = u->path;
        auto serve = [&](const unsigned char* data, std::size_t size, const char* mime) {
            return detail::EngineResponse{200, "OK", detail::response_headers(mime, *perms),
                                          std::string(reinterpret_cast<const char*>(data), size)};
        };
        if (path == "/_msix/msix-ui.js") return serve(sdk_script, sdk_script_size, "text/javascript; charset=utf-8");
        if (path == "/_msix/msix-ui.mjs") return serve(sdk_module, sdk_module_size, "text/javascript; charset=utf-8");
        if (path == "/_msix/msix-ui.d.ts") return serve(sdk_types, sdk_types_size, "text/plain; charset=utf-8");
        return error(404, "Not Found");
    }
    auto path = normalise_resource_path(u->path);
    if (!path) {
        report("request_blocked", "path: " + path.error().message);
        return error(400, "Bad Request");
    }
    Result<Content> content = make_error(Errc::internal);
    try {
        content = host.config().content->load(cfg.resource_id, path.value());
    } catch (...) {
        return error(500, "Internal Server Error"); // providers must not crash the host (R-H1)
    }
    if (!content) {
        if (content.error().code == Errc::not_found) return error(404, "Not Found");
        if (content.error().code == Errc::permission_denied) {
            report("request_blocked", "content provider refused " + path.value());
            return error(403, "Forbidden");
        }
        return error(500, "Internal Server Error");
    }
    detail::EngineResponse r;
    r.headers = detail::response_headers(content->mime_type, *perms);
    if (method == "GET") r.body = std::move(content->body);
    return r;
}

void ViewRecord::on_engine_message(std::optional<std::string> text, std::string_view source_url,
                                   std::size_t oversized_units) {
    const auto now = Clock::now();
    if (oversized_units) {
        session->on_oversized(oversized_units, now);
        return;
    }
    const auto src = detail::parse_url(source_url);
    if (!src || src->origin() != origin) {
        // Only the view's own top-level document may talk to the host.
        session->on_malformed("message from a foreign origin", now);
        return;
    }
    if (!text) {
        session->on_malformed("message must be a string of valid UTF-16", now);
        return;
    }
    session->on_message(*text, now);
}

void ViewRecord::on_engine_navigation_completed(bool success, int http_status) {
    const bool ok = success && (http_status == 0 || (http_status >= 200 && http_status < 300));
    if (ok) {
        loaded_once = true;
        last_ping = Clock::now();
        session->touch_liveness(last_ping); // liveness starts now; subscriptions stay
        host.set_state(*this, ViewState::ready);
        return;
    }
    if (!loaded_once && state == ViewState::loading) {
        host.set_state(*this, ViewState::failed);
        if (host.events()) host.events()->on_view_failure(id, FailureKind::navigation_failed, false);
    } else if (state == ViewState::loading) {
        // A later navigation failed or was blocked; the previous document stays visible.
        host.set_state(*this, ViewState::ready);
    }
}

void ViewRecord::on_engine_failure(detail::EngineFailure kind) {
    switch (kind) {
    case detail::EngineFailure::renderer_exited: host.recover(*this, FailureKind::render_process_exited); break;
    case detail::EngineFailure::renderer_unresponsive:
        host.recover(*this, FailureKind::render_process_unresponsive);
        break;
    default: break; // GPU and iframe renderer failures recover inside the engine
    }
}

void ViewRecord::on_engine_cursor(void* hcursor, CursorShape shape) {
    if (host.events()) host.events()->on_cursor_shape(id, shape);
    if (host.events()) host.events()->on_cursor(id, hcursor);
}

void ViewRecord::on_engine_blocked(std::string_view kind, std::string_view detail) {
    report(kind, detail);
}

void ViewRecord::on_violation(std::string_view code, std::string_view detail, bool limit_reached) {
    // Violations are reported at most 10 per second per view; the rest are counted.
    const auto now = Clock::now();
    if (now - last_violation_report >= std::chrono::milliseconds(100)) {
        last_violation_report = now;
        std::string d = std::string(code) + ": " + std::string(detail.substr(0, 256));
        if (suppressed_violations) d += " (+" + std::to_string(suppressed_violations) + " suppressed)";
        suppressed_violations = 0;
        host.security_event(id, "bridge_violation", std::move(d));
    } else {
        ++suppressed_violations;
    }
    if (limit_reached) {
        const ViewId self = id;
        host.defer([h = &host, self] {
            if (auto* v = h->find(self)) h->recover(*v, FailureKind::too_many_violations);
        });
    }
}

std::shared_ptr<const detail::MethodEntry> ViewRecord::find_method(std::string_view name) {
    return host.methods().find(name);
}

std::shared_ptr<ScriptBridge> ViewRecord::script_bridge() { return host.script(); }

Result<json::Value> ViewRecord::open_view(std::string_view view_name, const json::Value& params) {
    if (!host.events()) return make_error(Errc::unsupported, "the application does not open views");
    auto cfg2 = host.events()->on_open_request(id, std::string(view_name), params);
    if (!cfg2) return make_error(Errc::permission_denied, "the application refused to open the view");
    // A page may only open views of its own resource, in its own partition.
    cfg2->resource_id = cfg.resource_id;
    cfg2->partition = cfg.partition;
    cfg2->view_name = std::string(view_name);
    auto v = host.create_view(std::move(*cfg2));
    if (!v) return v.error();
    return json::Value::object({{"view", static_cast<std::int64_t>(v.value())}});
}

void ViewRecord::close_self() {
    const ViewId self = id;
    host.defer([h = &host, self] { (void)h->close_view(self); });
}

Result<void> ViewRecord::focus_self() {
    // A page may only take focus while the user can see and use it (audit R-M1).
    if (state != ViewState::ready || !cfg.visible || !cfg.input_enabled)
        return make_error(Errc::invalid_state, "the view must be visible and accept input to take focus");
    if (host.events() && !host.events()->on_focus_request(id)) return {}; // the application decides
    return host.focus(id);
}

// ---- view operations ------------------------------------------------------------------

void HostImpl::recover(ViewRecord& v, FailureKind kind) {
    if (v.state == ViewState::closed || v.state == ViewState::failed || shut_down_) return;
    const auto now = Clock::now();
    while (!v.restarts.empty() && now - v.restarts.front() > cfg_.recovery.window) v.restarts.pop_front();
    const bool can = v.restarts.size() < cfg_.recovery.max_restarts && engine_ && engine_->ready();
    v.session->reset(bridge_error::view_reset, now, true);
    retire(std::move(v.engine));
    v.engine_created = false;
    restack();
    if (focused_ == v.id) {
        focused_.reset();
        if (events_) events_->on_focus_changed(std::nullopt);
    }
    if (!can) {
        set_state(v, ViewState::failed);
        if (events_) events_->on_view_failure(v.id, kind, false);
        return;
    }
    v.restarts.push_back(now);
    ++v.restart_count;
    set_state(v, ViewState::recovering);
    if (events_) events_->on_view_failure(v.id, kind, true);
    const ViewId id = v.id;
    defer([this, id] {
        if (auto* r = find(id); r && r->state == ViewState::recovering && engine_ && engine_->ready())
            start_engine_view(*r);
    });
}

void HostImpl::restack() {
    if (!engine_) return;
    std::vector<ViewRecord*> order;
    for (auto& [id, v] : views_)
        if (v->engine && v->engine_created) order.push_back(v.get());
    std::stable_sort(order.begin(), order.end(),
                     [](const ViewRecord* a, const ViewRecord* b) { return a->cfg.z_order < b->cfg.z_order; });
    std::vector<detail::EngineView*> ev;
    for (auto* v : order) ev.push_back(v->engine.get());
    engine_->restack(ev);
}

void HostImpl::destroy_view(ViewRecord& v, bool now) {
    v.session->reset(bridge_error::view_reset, Clock::now());
    if (now && v.engine) v.engine->close();
    if (now) v.engine.reset();
    else retire(std::move(v.engine));
    v.engine_created = false;
}

void HostImpl::retire(std::unique_ptr<detail::EngineView> ev) {
    // Engine objects are never destroyed inside their own callbacks: stop callbacks now,
    // release on the next message-loop turn.
    if (!ev) return;
    ev->detach();
    std::shared_ptr<detail::EngineView> sp(std::move(ev));
    if (!queue_->post([sp] { sp->close(); })) sp->close();
}

Result<void> HostImpl::close_view(ViewId id) {
    if (!on_thread()) return wrong_thread();
    auto it = views_.find(id);
    if (it == views_.end()) return make_error(Errc::not_found, "no such view");
    if (it->second->state == ViewState::closed) return make_error(Errc::not_found, "view already closed");
    ViewRecord& v = *it->second;
    destroy_view(v, false);
    if (focused_ == id) {
        focused_.reset();
        if (events_) events_->on_focus_changed(std::nullopt);
    }
    set_state(v, ViewState::closed);
    // The record is deleted on the next turn so callbacks already on the stack stay valid.
    defer([this, id] { views_.erase(id); });
    restack();
    publish_snapshot();
    return {};
}

Result<void> HostImpl::reload(ViewId id) {
    if (!on_thread()) return wrong_thread();
    auto* v = find(id);
    if (!v || v->state == ViewState::closed) return make_error(Errc::not_found, "no such view");
    if (v->state == ViewState::failed) {
        // Manual recovery after the automatic budget was spent.
        if (!engine_ || !engine_->ready()) return make_error(Errc::engine_failed, "engine not running");
        v->restarts.clear();
        set_state(*v, ViewState::recovering);
        start_engine_view(*v);
        return {};
    }
    if (v->engine && v->engine_created) v->engine->navigate(v->entry_url);
    return {};
}

#define MSIX_UI_FIND_VIEW(id)                                                         \
    if (!on_thread()) return wrong_thread();                                          \
    auto* v = find(id);                                                               \
    if (!v || v->state == ViewState::closed) return make_error(Errc::not_found, "no such view")

Result<void> HostImpl::set_visible(ViewId id, bool visible) {
    MSIX_UI_FIND_VIEW(id);
    if (visible && !v->cfg.visible) {
        v->last_ping = Clock::now();
        v->session->touch_liveness(v->last_ping);
    }
    v->cfg.visible = visible;
    if (v->engine && v->engine_created) v->engine->set_visible(visible);
    if (!visible && focused_ == id) clear_focus();
    publish_snapshot();
    return {};
}

Result<void> HostImpl::set_bounds(ViewId id, Rect bounds) {
    MSIX_UI_FIND_VIEW(id);
    if (bounds.width <= 0 || bounds.height <= 0 || bounds.width > 16384 || bounds.height > 16384)
        return make_error(Errc::invalid_argument, "bounds must be 1..16384 pixels");
    v->cfg.bounds = bounds;
    if (v->engine && v->engine_created) v->engine->set_bounds(bounds);
    publish_snapshot();
    return {};
}

Result<void> HostImpl::set_scale(ViewId id, float scale) {
    MSIX_UI_FIND_VIEW(id);
    if (!(scale >= 0.25f && scale <= 8.0f)) return make_error(Errc::invalid_argument, "scale out of range");
    v->cfg.scale = scale;
    if (v->engine && v->engine_created) v->engine->set_scale(scale);
    return {};
}

Result<void> HostImpl::set_z_order(ViewId id, int z) {
    MSIX_UI_FIND_VIEW(id);
    v->cfg.z_order = z;
    restack();
    publish_snapshot();
    return {};
}

Result<void> HostImpl::set_input_enabled(ViewId id, bool enabled) {
    MSIX_UI_FIND_VIEW(id);
    v->cfg.input_enabled = enabled;
    publish_snapshot();
    return {};
}

Result<ViewInfo> HostImpl::view_info(ViewId id) const {
    const auto it = views_.find(id);
    if (it == views_.end() || it->second->state == ViewState::closed) return make_error(Errc::not_found, "no such view");
    const ViewRecord& v = *it->second;
    return ViewInfo{v.id,         v.cfg.resource_id,  v.cfg.view_name, v.cfg.partition, v.state,
                    v.cfg.bounds, v.cfg.scale,        v.cfg.visible,   v.cfg.input_enabled, v.cfg.z_order,
                    v.restart_count};
}

std::vector<ViewInfo> HostImpl::views() const {
    std::vector<ViewInfo> out;
    for (const auto& [id, v] : views_)
        if (v->state != ViewState::closed) out.push_back(view_info(id).value());
    return out;
}

std::optional<ViewId> HostImpl::hit_test(int x, int y) const {
    const ViewRecord* best = nullptr;
    for (const auto& [id, v] : views_) {
        if (v->state != ViewState::ready || !v->cfg.visible || !v->cfg.input_enabled) continue;
        if (!v->cfg.bounds.contains(x, y)) continue;
        // Higher z wins; on ties the newer (higher id) view is on top, matching restack().
        if (!best || v->cfg.z_order >= best->cfg.z_order) best = v.get();
    }
    return best ? std::optional<ViewId>(best->id) : std::nullopt;
}

Result<void> HostImpl::send_mouse(ViewId id, const MouseEvent& e) {
    MSIX_UI_FIND_VIEW(id);
    if (v->state != ViewState::ready || !v->engine_created) return make_error(Errc::invalid_state, "view not ready");
    if (e.kind == MouseEventKind::down && focused_ != id && v->cfg.input_enabled) {
        (void)focus(id);
        v = find(id); // on_focus_changed may have closed the view (audit R-M3)
        if (!v || !v->engine || !v->engine_created) return {};
    }
    v->engine->send_mouse(e);
    return {};
}

Result<void> HostImpl::send_key(const KeyEvent& e) {
    if (!on_thread()) return wrong_thread();
    if (!focused_) return make_error(Errc::invalid_state, "no view has focus");
    auto* v = find(*focused_);
    if (!v || v->state != ViewState::ready || !v->engine_created) return make_error(Errc::invalid_state, "view not ready");
    v->engine->send_key(e);
    return {};
}

Result<void> HostImpl::focus(ViewId id) {
    MSIX_UI_FIND_VIEW(id);
    if (focused_ == id) return {};
    if (focused_)
        if (auto* old = find(*focused_); old && old->engine && old->engine_created) old->engine->set_focused(false);
    focused_ = id;
    if (v->engine && v->engine_created) v->engine->set_focused(true);
    if (events_) events_->on_focus_changed(focused_);
    publish_snapshot();
    return {};
}

void HostImpl::clear_focus() {
    if (!focused_) return;
    if (auto* old = find(*focused_); old && old->engine && old->engine_created) old->engine->set_focused(false);
    focused_.reset();
    if (events_) events_->on_focus_changed(std::nullopt);
    publish_snapshot();
}

Result<std::size_t> HostImpl::emit_impl(detail::EventSource src, std::string_view event, const json::Value& data,
                                        const EventTarget& target) {
    if (!on_thread()) return wrong_thread();
    if (!is_valid_bridge_name(event)) return make_error(Errc::invalid_argument, "invalid event name");
    std::size_t n = 0;
    for (auto& [id, v] : views_) {
        if (v->state != ViewState::ready && v->state != ViewState::loading) continue;
        if (!target.resource_id.empty() && v->cfg.resource_id != target.resource_id) continue;
        if (!target.partition.empty() && v->cfg.partition != target.partition) continue;
        if (target.view != invalid_view && id != target.view) continue;
        if (v->session->deliver_event(src, event, data)) ++n;
    }
    return n;
}

void HostImpl::tick() {
    const auto now = Clock::now();
    if (engine_ && !engine_->ready() && now - engine_started_ > cfg_.startup_timeout && !engine_failed_) {
        engine_failed_ = true;
        for (auto& [id, v] : views_)
            if (v->state == ViewState::creating || v->state == ViewState::recovering) {
                set_state(*v, ViewState::failed);
                if (events_) events_->on_view_failure(id, FailureKind::creation_failed, false);
            }
    }
    std::vector<ViewId> hung;
    for (auto& [id, v] : views_) {
        if (v->state == ViewState::closed) continue;
        v->session->poll(now);
        // A page that hangs while loading never becomes ready (audit R-M2).
        if (v->state == ViewState::loading && now - v->loading_since > cfg_.load_timeout) {
            hung.push_back(id);
            continue;
        }
        // Hidden pages are throttled by the engine and answer pings late, so only visible
        // views are watched; showing a view restarts its liveness clock (set_visible).
        if (!cfg_.watchdog.enabled || v->state != ViewState::ready || !v->cfg.visible) continue;
        if (now - v->last_ping >= cfg_.watchdog.interval) {
            v->last_ping = now;
            v->session->send_ping(++ping_seq_, now);
        }
        if (now - v->session->last_pong() > cfg_.watchdog.timeout) hung.push_back(id);
    }
    for (ViewId id : hung)
        if (auto* v = find(id)) recover(*v, FailureKind::watchdog_timeout);
    // Safety net: run queued tasks even if a wake message was lost (audit R-L5).
    if (queue_) run_queue();
}

void HostImpl::shutdown(std::chrono::milliseconds timeout) {
    if (shut_down_) return;
    if (!on_thread()) return; // must be destroyed on the UI thread
    shut_down_ = true;
    for (auto& [id, v] : views_) {
        destroy_view(*v, true);
        if (v->state != ViewState::closed) set_state(*v, ViewState::closed);
    }
    focused_.reset();
    const bool engine_keeps_folder = engine_ && engine_->holds_user_data_dir();
    if (engine_) engine_->shutdown(timeout);
    engine_.reset();
    if (owns_user_data_ && !engine_keeps_folder) {
        std::error_code ec;
        std::filesystem::remove_all(cfg_.user_data_dir, ec); // in-private: nothing to keep
    }
    if (queue_) queue_->close();
    views_.clear();
    if (msg_window_) {
        KillTimer(msg_window_, kTimerId);
        SetWindowLongPtrW(msg_window_, GWLP_USERDATA, 0);
        DestroyWindow(msg_window_);
        msg_window_ = nullptr;
    }
    if (com_initialized_) {
        CoUninitialize();
        com_initialized_ = false;
    }
}

} // namespace

Result<std::unique_ptr<Host>> Host::create(HostConfig config, HostEvents* events) {
    auto h = std::make_unique<HostImpl>(std::move(config), events);
    auto r = h->start();
    if (!r) {
        h->shutdown(std::chrono::milliseconds(0));
        return r.error();
    }
    return std::unique_ptr<Host>(std::move(h));
}

} // namespace msix::ui
