// MSix UI — the Host: creates and manages UI views (browser instances) for one window.
//
// Typical use (standalone Win32 application, see examples/ui/demo_host):
//
//     msix::ui::HostConfig cfg;
//     cfg.window = hwnd;                                   // UI is composed over this window
//     cfg.content = std::make_shared<msix::ui::DirectoryContentProvider>(L"ui");
//     auto host = msix::ui::Host::create(std::move(cfg), &my_events).value();
//     host->register_resource(manifest);                   // grants permissions
//     host->register_method("bank.transfer", opts, handler);
//     auto view = host->create_view({.resource_id = "bank", .bounds = {0, 0, 800, 600}}).value();
//     // ... in the window procedure: forward mouse/keyboard with send_mouse/send_key
//
// Threading: create the Host on a thread that runs a Win32 message loop (an STA thread)
// and call every method on that thread. All HostEvents callbacks and MethodHandlers run
// on it too. Exceptions: Host::post() and Responder are thread-safe.
#pragma once

#include "msix/ui/bridge.hpp"
#include "msix/ui/content.hpp"
#include "msix/ui/export.hpp"
#include "msix/ui/input.hpp"
#include "msix/ui/json.hpp"
#include "msix/ui/manifest.hpp"
#include "msix/ui/permissions.hpp"
#include "msix/ui/result.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace msix::ui {

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool contains(int px, int py) const noexcept { return px >= x && py >= y && px < x + width && py < y + height; }
    friend bool operator==(const Rect&, const Rect&) = default;
};

/// How views reach the screen.
enum class RenderMode : std::uint8_t {
    /// Views are DirectComposition visuals layered above the content of HostConfig::window
    /// (which the application may render into with D3D or GDI). Supported by WebView2.
    window_composition,
    /// Views render off-screen and deliver frames to a FrameSink, for drawing inside an
    /// external renderer (a game's swap chain). Reserved for a future engine backend
    /// (CEF); the WebView2 backend reports Errc::unsupported. See UI_ARCHITECTURE.md.
    offscreen_frames,
};

/// Pixel layout of a Frame. Always 8-bit, premultiplied alpha, top-left origin.
enum class FrameFormat : std::uint8_t { bgra8_premultiplied, rgba8_premultiplied };

/// What a Frame shows: the view itself, or a popup widget (an open <select> list) that the
/// application draws above the view at Frame::popup_rect.
enum class FrameLayer : std::uint8_t { view, popup };

/// One rendered frame from an off-screen engine (RenderMode::offscreen_frames).
///
/// Lifetime and threading (docs/ui/RENDERING_INPUT_CONTRACT.md): delivered on the Host's UI
/// thread; `pixels` and `shared_texture` are valid ONLY until FrameSink::on_frame returns.
/// The engine reuses them afterwards, so the sink copies what it needs before returning.
/// There is no keyed mutex or fence: the content is complete when on_frame is called.
struct Frame {
    ViewId view = invalid_view;
    int width = 0;                  ///< Physical pixels (view bounds; popup size for popups). During a
                                    ///< resize a shared texture can briefly differ: use its own size.
    int height = 0;
    const void* pixels = nullptr;   ///< CPU path; null when shared_texture is set.
    int stride = 0;
    void* shared_texture = nullptr; ///< D3D11 shared NT handle (open with OpenSharedResource1).
    std::vector<Rect> dirty;        ///< Changed regions; empty means the whole frame.
    FrameFormat format = FrameFormat::bgra8_premultiplied;
    FrameLayer layer = FrameLayer::view;
    /// layer == popup: position within the view (pixels). A popup frame with width 0 means
    /// the popup closed.
    Rect popup_rect;
};

/// Receives frames in RenderMode::offscreen_frames (future runtime integration).
class FrameSink {
public:
    virtual ~FrameSink() = default;
    virtual void on_frame(const Frame& frame) = 0;
};

/// What the active engine supports. Anything false here needs a future engine backend
/// or runtime integration (docs/ui/UI_ARCHITECTURE.md, "Capabilities").
struct Capabilities {
    std::string engine;          ///< "webview2"
    std::string engine_version;  ///< Browser runtime version, e.g. "158.0.4370.61".
    bool window_composition = false;
    bool offscreen_frames = false;
    bool shared_texture_frames = false;
    bool transparency = false;
    bool keyboard_injection = false;
    bool mouse_injection = false;
    bool ime_composition = false; ///< Composition events (not just committed text).
    bool per_view_process_isolation = false; ///< Renderer process per origin/site.
    bool storage_partitions = false;
};

/// The capability flags as bits, in declaration order (window_composition = bit 0 ...
/// storage_partitions = bit 8). Part of the ABI: the separate UI-host process reports
/// them in msix_ui_ipc.h HELLO_ACK. New flags are only appended.
inline std::uint32_t capability_bits(const Capabilities& c) noexcept {
    const bool flags[] = {c.window_composition, c.offscreen_frames,   c.shared_texture_frames,
                          c.transparency,       c.keyboard_injection, c.mouse_injection,
                          c.ime_composition,    c.per_view_process_isolation, c.storage_partitions};
    std::uint32_t bits = 0;
    for (std::uint32_t i = 0; i < sizeof flags / sizeof flags[0]; ++i)
        if (flags[i]) bits |= 1u << i;
    return bits;
}

enum class ViewState : std::uint8_t {
    creating,   ///< Browser instance being created.
    loading,    ///< Entry page loading.
    ready,      ///< Page loaded (and its DOMContentLoaded fired).
    recovering, ///< Browser failure; being recreated.
    failed,     ///< Recovery gave up; the view stays closed until close_view/reload.
    closed,
};

MSIX_UI_API const char* to_string(ViewState s) noexcept;

enum class FailureKind : std::uint8_t {
    browser_process_exited,   ///< Every view of the host is affected.
    render_process_exited,
    render_process_unresponsive,
    watchdog_timeout,         ///< Page did not answer bridge heartbeats.
    navigation_failed,
    too_many_violations,      ///< Page kept sending invalid or excessive messages.
    creation_failed,
};

MSIX_UI_API const char* to_string(FailureKind k) noexcept;

/// A blocked action by page content (navigation, network request, cross-resource access,
/// permission request, new window, download, bridge violation).
struct SecurityEvent {
    ViewId view = invalid_view;
    std::string kind;   ///< e.g. "navigation_blocked", "request_blocked", "bridge_violation"
    std::string detail; ///< URL or reason; sanitised, never page-controlled HTML.
};

struct ViewConfig {
    std::string resource_id;          ///< Registered with Host::register_resource.
    std::string view_name = "main";   ///< Name used by ui.open and RequestInfo::view_name.
    std::string page;                 ///< Entry path override (default: manifest entry).
    std::string query;                ///< Optional query string for the entry page (no '?').
    /// Storage partition, e.g. a server identity (certificate fingerprint). Views in
    /// different partitions never share cookies, storage or caches.
    std::string partition = "default";
    Rect bounds{0, 0, 800, 600};
    float scale = 1.0f;               ///< Rasterization scale (DPI factor).
    bool visible = true;
    bool transparent = true;          ///< Page background shows what is beneath the view.
    bool input_enabled = true;        ///< Considered by hit_test (false: click-through HUDs).
    int z_order = 0;                  ///< Higher is on top; ties: newer view on top.
};

struct ViewInfo {
    ViewId id = invalid_view;
    std::string resource_id;
    std::string view_name;
    std::string partition;
    ViewState state = ViewState::closed;
    Rect bounds;
    float scale = 1.0f;
    bool visible = false;
    bool input_enabled = false;
    int z_order = 0;
    std::uint32_t restarts = 0;       ///< Recoveries performed so far.
};

/// Host-level notifications. Called on the UI thread; keep them short.
class HostEvents {
public:
    virtual ~HostEvents() = default;
    virtual void on_view_state(ViewId /*view*/, ViewState /*state*/) {}
    /// A failure happened; `recovering` says whether msix_ui is recreating the view.
    virtual void on_view_failure(ViewId /*view*/, FailureKind /*kind*/, bool /*recovering*/) {}
    virtual void on_security_event(const SecurityEvent& /*event*/) {}
    /// A page asked to open view `view_name` of its own resource (permission
    /// "ui.open:<view_name>" already checked). Return the config to create it with, or
    /// nullopt to refuse. Default: refuse.
    virtual std::optional<ViewConfig> on_open_request(ViewId /*from*/, const std::string& /*view_name*/,
                                                      const json::Value& /*params*/) {
        return std::nullopt;
    }
    /// The page under the mouse wants this cursor (an HCURSOR); apply it with SetCursor.
    virtual void on_cursor(ViewId /*view*/, void* /*hcursor*/) {}
    /// The same cursor as a stable shape (for hosts that draw their own cursor or forward it
    /// to another process). Called before on_cursor.
    virtual void on_cursor_shape(ViewId /*view*/, CursorShape /*shape*/) {}
    virtual void on_focus_changed(std::optional<ViewId> /*focused*/) {}
    /// A page asked for keyboard focus (msix.ui.focus) and may have it: it is ready, visible
    /// and accepts input. Return true to grant it now (default), or false to decide yourself
    /// and call Host::focus later; a game hosting UI in another process forwards this as
    /// FOCUS_REQUEST and grants focus only on its own terms. The page's call succeeds either
    /// way, so pages cannot probe the decision.
    virtual bool on_focus_request(ViewId /*view*/) { return true; }
};

/// Decides whether a resource gets a permission it requested in its manifest. Manifests
/// ship with untrusted content, so applications should supply their own policy. The
/// default grants namespaced permissions ("app.call:bank.*") but refuses net.connect,
/// content.inline-scripts, content.eval and whole-capability grants ("app.call:*").
/// net.connect additionally requires the origin in HostConfig::network_origins.
using PermissionPolicy = std::function<bool(const ResourceManifest& manifest, const Permission& requested)>;

struct RecoveryPolicy {
    std::uint32_t max_restarts = 3;                 ///< Per view, within `window`.
    std::chrono::milliseconds window{60000};
};

struct WatchdogPolicy {
    bool enabled = true;
    std::chrono::milliseconds interval{2000};       ///< Heartbeat period for ready views.
    std::chrono::milliseconds timeout{10000};       ///< No answer for this long: recover.
};

struct HostConfig {
    void* window = nullptr;                         ///< HWND; required for window_composition.
    RenderMode render_mode = RenderMode::window_composition;
    FrameSink* frame_sink = nullptr;                ///< offscreen_frames only.
    std::shared_ptr<ContentProvider> content;       ///< Required.
    /// Browser user-data folder; one process at a time can use a folder (exclusive access).
    /// Default: %LOCALAPPDATA%\MSix\ui\<executable name>\i-<pid>, removed at shutdown (and
    /// left-overs of dead processes at start-up), or ...\<executable name>\persistent when
    /// persistent_storage is true (then only one instance of the executable can run its UI).
    std::filesystem::path user_data_dir;
    /// false (default): every partition is an in-private profile; nothing a page stores
    /// survives the Host. true: storage persists per partition on disk.
    bool persistent_storage = false;
    bool developer_tools = false;                   ///< DevTools and context menus (development only).
    /// Keep views rendering and accepting input while Windows reports the host window as
    /// occluded (covered, off-screen). Chromium otherwise throttles occluded views and
    /// drops their input. Needed by automated tests on off-screen windows and by hosts
    /// whose own full-screen content confuses occlusion detection. Costs some CPU/GPU
    /// while the window is really hidden.
    bool keep_active_when_occluded = false;
    /// offscreen_frames only: frames are produced when the application calls
    /// Host::begin_frame() instead of on the engine's 60 Hz timer (game-loop pacing).
    bool external_begin_frame = false;
    BridgeLimits limits;
    RecoveryPolicy recovery;
    WatchdogPolicy watchdog;
    std::size_t max_views = 16;
    PermissionPolicy permission_policy;             ///< Empty: default policy (see above).
    /// Origins ("https://host[:port]", "wss://...") page content may reach at all. A
    /// net.connect permission is granted only for origins listed here; everything else,
    /// including traffic request interception cannot see (WebRTC), goes to a closed proxy.
    /// Empty (default): no network.
    std::vector<std::string> network_origins;
    /// A view still loading after this long is treated as hung and recreated.
    std::chrono::milliseconds load_timeout{30000};
    /// offscreen_frames (CEF) only: allow running without the renderer sandbox when the
    /// application was not started through CEF's bootstrap launcher. Development and
    /// diagnostics only; never for untrusted content in production.
    bool allow_unsandboxed_engine = false;
    std::chrono::milliseconds startup_timeout{30000}; ///< Browser runtime start limit.
    /// msix_ui's own diagnostics for the application's log, on the UI thread: a task given to Host::post (or posted
    /// inside msix_ui) that threw, at most once per exception type every 30 s with a count of the repeats. msix_ui
    /// carries on either way (the task is skipped). Must not throw. Every line also goes to OutputDebugString.
    std::function<void(const std::string& message)> diagnostic_log;
};

/// Immutable view layout for routing input on a thread other than the UI thread
/// (Host::input_snapshot). Republished after every change of state, bounds, visibility,
/// z-order, input-enabled flag or focus.
struct InputSnapshot {
    struct View {
        ViewId id = invalid_view;
        Rect bounds;
        int z_order = 0;
    };
    std::vector<View> views;        ///< Ready, visible, input-enabled views, topmost first.
    std::optional<ViewId> focused;
    std::uint64_t version = 0;
    std::optional<ViewId> hit_test(int x, int y) const {
        for (const auto& v : views)
            if (v.bounds.contains(x, y)) return v.id;
        return std::nullopt;
    }
};

/// Browser memory, summed over the engine's processes (private bytes).
struct MemoryReport {
    std::uint64_t total_private_bytes = 0;
    std::uint32_t process_count = 0;
    struct Process {
        std::uint32_t pid = 0;
        std::string kind; ///< "browser", "renderer", "gpu", "utility", ...
        std::uint64_t private_bytes = 0;
    };
    std::vector<Process> processes;
};

/// Restricts which views receive an emitted event. Empty fields match everything.
struct EventTarget {
    std::string resource_id;
    std::string partition;
    ViewId view = invalid_view;
};

class Host {
public:
    virtual ~Host() = default;

    /// Creates the host and starts the browser runtime asynchronously. Views created
    /// before the runtime is up are created as soon as it is. Errc::engine_unavailable
    /// if no WebView2 Runtime is installed.
    static MSIX_UI_API Result<std::unique_ptr<Host>> create(HostConfig config, HostEvents* events = nullptr);

    virtual Capabilities capabilities() const = 0;

    // ---- resources and application API ------------------------------------------------
    /// Registers a resource and computes its granted permissions (manifest ∩ policy).
    virtual Result<void> register_resource(const ResourceManifest& manifest) = 0;
    /// Permissions actually granted to a resource.
    virtual Result<std::vector<Permission>> granted_permissions(std::string_view resource_id) const = 0;
    /// Registers an application method callable from pages ("ui." and "script." are reserved).
    virtual Result<void> register_method(std::string name, MethodOptions options, MethodHandler handler) = 0;
    virtual Result<void> unregister_method(std::string_view name) = 0;
    /// Installs the scripting-runtime adapter (nullptr removes it).
    virtual void set_script_bridge(std::shared_ptr<ScriptBridge> bridge) = 0;

    // ---- views --------------------------------------------------------------------------
    virtual Result<ViewId> create_view(ViewConfig config) = 0;
    virtual Result<void> close_view(ViewId view) = 0;
    virtual Result<void> reload(ViewId view) = 0;
    virtual Result<void> set_visible(ViewId view, bool visible) = 0;
    virtual Result<void> set_bounds(ViewId view, Rect bounds) = 0;
    virtual Result<void> set_scale(ViewId view, float scale) = 0;
    virtual Result<void> set_z_order(ViewId view, int z_order) = 0;
    virtual Result<void> set_input_enabled(ViewId view, bool enabled) = 0;
    virtual Result<ViewInfo> view_info(ViewId view) const = 0;
    virtual std::vector<ViewInfo> views() const = 0;

    // ---- input and focus ------------------------------------------------------------------
    /// Topmost visible, input-enabled, ready view containing the window point.
    virtual std::optional<ViewId> hit_test(int window_x, int window_y) const = 0;
    /// Mouse event in view coordinates.
    virtual Result<void> send_mouse(ViewId view, const MouseEvent& event) = 0;
    /// Keyboard event to the focused view (Errc::invalid_state if none).
    virtual Result<void> send_key(const KeyEvent& event) = 0;
    /// Gives a view keyboard focus (the previous view loses it).
    virtual Result<void> focus(ViewId view) = 0;
    virtual void clear_focus() = 0;
    virtual std::optional<ViewId> focused_view() const = 0;

    // ---- events to pages ------------------------------------------------------------------
    /// Delivers an application event to views that subscribed to it and hold
    /// "app.events:<event>". Returns the number of views it was queued for.
    virtual Result<std::size_t> emit(std::string_view event, const json::Value& data, const EventTarget& target = {}) = 0;
    /// Same for scripting-runtime events ("script.events:<event>").
    virtual Result<std::size_t> emit_script_event(std::string_view event, const json::Value& data,
                                                  const EventTarget& target = {}) = 0;

    // ---- diagnostics and lifecycle --------------------------------------------------------
    virtual Result<MemoryReport> memory_usage() const = 0;
    /// Browser process id (0 while not running). Diagnostics and failure tests only.
    virtual std::uint32_t browser_process_id() const = 0;
    /// Asks the engine for a complete new frame of the view (offscreen_frames), e.g. after
    /// the application lost its textures. No effect in window_composition mode.
    virtual Result<void> request_repaint(ViewId view) = 0;
    /// offscreen_frames with HostConfig::external_begin_frame: asks every visible view to
    /// produce its next frame now (call once per application frame, e.g. before compositing
    /// the UI). Without external_begin_frame, frames arrive on the engine's own timer.
    virtual Result<void> begin_frame() = 0;
    /// Thread-safe: the latest published layout for input routing on another thread.
    virtual std::shared_ptr<const InputSnapshot> input_snapshot() const = 0;
    /// Crashes the view's renderer process (diagnostics and recovery tests only).
    virtual Result<void> simulate_renderer_crash(ViewId view) = 0;
    /// Runs `task` on the UI thread. Thread-safe. Tasks posted after shutdown are dropped.
    virtual void post(std::function<void()> task) = 0;
    /// Closes every view and waits (pumping messages) up to `timeout` for the browser
    /// processes to exit, so the user-data folder is released. Called by the destructor.
    virtual void shutdown(std::chrono::milliseconds timeout = std::chrono::milliseconds(5000)) = 0;
};

} // namespace msix::ui

namespace msix::ui {

/// Applications using RenderMode::offscreen_frames (CEF) call this FIRST in main(),
/// RunWinMain or RunConsoleMain, before anything else: CEF starts its renderer, GPU and
/// utility processes from the same executable, and those processes run their work here.
/// `sandbox_info` is the value CEF's bootstrap launcher passes to RunWinMain/RunConsoleMain
/// (nullptr when not started through the bootstrap: then the Host refuses CEF unless
/// HostConfig::allow_unsandboxed_engine is set). Returns the exit code to return from main
/// in a sub-process, or -1 in the application process. Returns -1 and does nothing when the
/// CEF backend (msix_ui_cef.dll) is not installed.
MSIX_UI_API int run_engine_subprocess(void* sandbox_info) noexcept;

/// Shuts the CEF runtime down for the process. Call once before exit, after every Host was
/// destroyed, on the thread that ran them. CEF cannot be restarted in the same process.
MSIX_UI_API void shutdown_engine_process() noexcept;

} // namespace msix::ui
