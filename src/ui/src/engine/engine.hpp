// Internal browser-engine interface. The Host (engine-neutral) owns policy, bridge
// sessions, recovery and focus; an Engine only creates browser instances and applies
// the Host's decisions. WebView2 implements it today; a CEF off-screen backend would
// implement the same interface (docs/ui/UI_ARCHITECTURE.md, section 3).
#pragma once

#include "msix/ui/host.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace msix::ui::detail {

struct EngineConfig {
    void* window = nullptr;          ///< HWND (composition target and input parent).
    RenderMode render_mode = RenderMode::window_composition;
    FrameSink* frame_sink = nullptr; ///< offscreen_frames: receives every frame (UI thread).
    /// Thread-safe: runs a task on the Host's UI thread; false after shutdown.
    std::function<bool(std::function<void()>)> post_ui;
    std::filesystem::path user_data_dir;
    bool developer_tools = false;
    bool persistent_storage = false;
    bool keep_active_when_occluded = false;
    bool external_begin_frame = false;
    bool allow_unsandboxed_engine = false;
    bool user_data_owned = false; ///< The Host created user_data_dir and removes it when done.
    std::string bootstrap_script;    ///< Injected into every top-level document.
    /// Page messages longer than this (UTF-16 units) are refused before conversion.
    std::size_t max_message_units = 64 * 1024;
    /// Origins ("https://host[:port]") reachable without the closed lockdown proxy.
    std::vector<std::string> network_origins;
};

/// A response the Host wants the engine to return for an intercepted request.
struct EngineResponse {
    int status = 200;
    std::string reason = "OK";
    std::string headers;             ///< "Name: value\r\n" lines.
    std::string body;
};

enum class EngineFailure : std::uint8_t {
    browser_exited,       ///< Whole engine is gone (reported to EngineEvents, not views).
    renderer_exited,
    renderer_unresponsive,
    frame_renderer_exited,
    gpu_exited,
    other,
};

/// Per-view callbacks from the engine. Called on the UI thread.
class EngineViewClient {
public:
    virtual ~EngineViewClient() = default;
    virtual void on_engine_view_created(Result<void> result) = 0;
    /// Return false to cancel the navigation.
    virtual bool on_engine_navigation(std::string_view url, bool is_frame, bool is_redirect) = 0;
    /// Return a response to answer the request, or nullopt to let the engine fetch it.
    /// `service_worker_script` is true for a service-worker registration fetch.
    virtual std::optional<EngineResponse> on_engine_request(std::string_view url, std::string_view method,
                                                            bool service_worker_script) = 0;
    /// `text` is nullopt when the posted value was not a valid string; `oversized_units` is
    /// non-zero (and text nullopt) when the message was refused before conversion.
    virtual void on_engine_message(std::optional<std::string> text, std::string_view source_url,
                                   std::size_t oversized_units) = 0;
    /// A new document committed (after any navigation that really replaced the page).
    virtual void on_engine_content_loading() = 0;
    virtual void on_engine_navigation_completed(bool success, int http_status) = 0;
    virtual void on_engine_failure(EngineFailure kind) = 0;
    virtual void on_engine_cursor(void* hcursor, CursorShape shape) = 0;
    /// The engine blocked something on its own (new window, download, permission prompt,
    /// external protocol, authentication prompt).
    virtual void on_engine_blocked(std::string_view kind, std::string_view detail) = 0;
};

struct EngineViewParams {
    ViewId id = invalid_view;
    std::string profile;             ///< Storage partition name (engine-safe characters).
    bool transparent = true;
    Rect bounds;
    float scale = 1.0f;
    bool visible = true;
    std::vector<std::string> network_origins; ///< Origins this resource was granted (net.connect).
};

class EngineView {
public:
    virtual ~EngineView() = default;
    virtual void navigate(const std::string& url) = 0;
    virtual void reload() = 0;
    virtual bool post_message(const std::string& json) = 0;
    virtual void set_visible(bool visible) = 0;
    virtual void set_bounds(Rect bounds) = 0;
    virtual void set_scale(float scale) = 0;
    virtual void send_mouse(const MouseEvent& event) = 0;
    virtual void send_key(const KeyEvent& event) = 0;
    virtual void set_focused(bool focused) = 0;
    /// Crashes the renderer process (failure-recovery tests and diagnostics).
    virtual void crash_renderer() = 0;
    /// Requests a complete new frame (off-screen engines); no-op otherwise.
    virtual void repaint() {}
    /// Produces the next frame now (external begin-frame mode); no-op otherwise.
    virtual void begin_frame() {}
    /// Stops reporting to the client immediately (safe inside callbacks). Until close(),
    /// the engine refuses everything on the view's behalf: requests, navigations,
    /// pop-ups, permissions, downloads (audit R-H2).
    virtual void detach() = 0;
    /// Stops callbacks and releases the browser instance.
    virtual void close() = 0;
};

/// Engine-level callbacks. Called on the UI thread.
class EngineEvents {
public:
    virtual ~EngineEvents() = default;
    virtual void on_engine_ready(Result<void> result) = 0;
    /// The browser process died; every EngineView is dead. The Host recreates the engine.
    virtual void on_engine_lost() = 0;
};

class Engine {
public:
    virtual ~Engine() = default;
    virtual Capabilities capabilities() const = 0;
    virtual bool ready() const = 0;
    /// Creation completes asynchronously through client.on_engine_view_created().
    virtual std::unique_ptr<EngineView> create_view(const EngineViewParams& params, EngineViewClient& client) = 0;
    /// Restacks views bottom-to-top (window_composition z-order).
    virtual void restack(const std::vector<EngineView*>& bottom_to_top) = 0;
    virtual Result<MemoryReport> memory_usage() const = 0;
    virtual std::uint32_t browser_process_id() const = 0;
    /// Releases every browser resource and waits (pumping messages) for the browser
    /// process to exit, up to `timeout`.
    virtual void shutdown(std::chrono::milliseconds timeout) = 0;
    /// True when the engine keeps using user_data_dir after shutdown (CEF: its cache root
    /// lives until the process shuts CEF down). The engine then removes it if owned.
    virtual bool holds_user_data_dir() const { return false; }
};

/// WebView2 implementation (engine/webview2/wv2_engine.cpp). Errc::engine_unavailable if
/// no WebView2 Runtime is installed.
Result<std::unique_ptr<Engine>> create_webview2_engine(const EngineConfig& config, EngineEvents& events);

/// Runtime version string without creating an engine (empty if none).
std::string webview2_runtime_version();

/// CEF backend (RenderMode::offscreen_frames), loaded at run time from msix_ui_cef.dll next
/// to msix_ui.dll, so applications that only use WebView2 never load or ship CEF.
/// Errc::engine_unavailable when the plugin or its CEF runtime files are missing.
Result<std::unique_ptr<Engine>> create_cef_engine(const EngineConfig& config, EngineEvents& events);

/// Plugin ABI shared by msix_ui and msix_ui_cef (both built from this tree with the same
/// compiler and CRT; this is an internal interface, not a public one).
inline constexpr int engine_plugin_abi = 1;
extern "C" {
using EnginePluginAbiFn = int (*)();
using EnginePluginCreateFn = Engine* (*)(const EngineConfig* config, EngineEvents* events, char* error,
                                         std::size_t error_size);
}

} // namespace msix::ui::detail
