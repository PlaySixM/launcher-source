// Harness for integration tests with real WebView2 instances.
//
// Each test gets a fresh Host on an off-screen, non-activating window (it never takes
// focus from the user's desktop) and its own user-data folder. Test pages load the SDK
// and tests/pages/harness.js, which runs commands sent as "test.cmd" events and reports
// results through the "test.report" method, so tests observe pages only through the
// bridge, exactly as applications do.
#pragma once

#include "test_framework.hpp"

#include "frame_collector.hpp"
#include "msix/ui/msix_ui.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace msix::uitest {

using namespace std::chrono_literals;
using namespace msix::ui;

struct Report {
    ViewId view;
    std::string name;
    json::Value data;
};

std::string harness_js();      // tests/pages: command runner
std::string harness_html(const std::string& body_extra = {});

class Harness final : public HostEvents {
public:
    explicit Harness(std::function<void(HostConfig&)> tweak = {});
    ~Harness() override;
    Harness(const Harness&) = delete;
    Harness& operator=(const Harness&) = delete;

    /// Registers resource `id` with the standard test page and the given permissions
    /// (test.report and test.cmd are always added).
    void add_resource(const std::string& id, std::vector<std::string> permissions = {},
                      const std::string& body_extra = {});

    /// Creates a view and waits until its page reported "loaded".
    ViewId open(const std::string& resource, ViewConfig cfg = {});

    /// Pumps the message loop until `pred` holds; false on timeout.
    bool pump_until(const std::function<bool()>& pred, std::chrono::milliseconds timeout = 15s);
    void pump_for(std::chrono::milliseconds d);

    /// Sends a command to one view's page.
    void cmd(ViewId view, const std::string& name, json::Value args = json::Value::object());
    /// Waits for the next report `name` from `view` (consumes it). Fails the test on timeout.
    json::Value wait_report(ViewId view, const std::string& name, std::chrono::milliseconds timeout = 15s);
    bool has_report(ViewId view, const std::string& name) const;

    /// Captures the window client area (PrintWindow with PW_RENDERFULLCONTENT, which
    /// includes the composed views). Returns BGRA pixels, row-major; width/height out.
    std::vector<std::uint32_t> capture(int& width, int& height) const;
    std::size_t security_events(const std::string& kind) const;
    std::size_t failures(ViewId view, FailureKind kind) const;
    ViewState state(ViewId view) const;

    /// True when the suite runs against the CEF off-screen backend
    /// (environment variable MSIX_UI_TEST_ENGINE=cef); otherwise WebView2.
    static bool cef();
    /// The Host's user-data folder (CEF: the Host's default per-instance folder).
    std::filesystem::path data_dir() const;
    FrameCollector* frames() { return frames_.get(); }
    Host& host() { return *host_; }
    HWND window() const { return hwnd_; }
    MemoryContentProvider& content() { return *content_; }
    std::vector<SecurityEvent>& security() { return security_; }
    std::optional<ViewConfig> next_open;

    // HostEvents
    void on_view_state(ViewId view, ViewState s) override { states_[view] = s; }
    void on_view_failure(ViewId view, FailureKind kind, bool) override { failures_.emplace_back(view, kind); }
    void on_security_event(const SecurityEvent& e) override { security_.push_back(e); }
    void on_cursor_shape(ViewId view, CursorShape shape) override { cursors.emplace_back(view, shape); }
    bool on_focus_request(ViewId view) override {
        focus_requests.push_back(view);
        return grant_focus_requests;
    }
    std::vector<ViewId> focus_requests;
    bool grant_focus_requests = true;
    std::vector<std::pair<ViewId, CursorShape>> cursors;
    std::optional<ViewConfig> on_open_request(ViewId, const std::string&, const json::Value&) override {
        return next_open;
    }

private:
    HWND hwnd_ = nullptr;
    std::filesystem::path user_data_;
    std::unique_ptr<FrameCollector> frames_;
    std::shared_ptr<MemoryContentProvider> content_;
    std::unique_ptr<Host> host_;
    std::vector<Report> reports_;
    std::vector<SecurityEvent> security_;
    std::vector<std::pair<ViewId, FailureKind>> failures_;
    std::map<ViewId, ViewState> states_;
};

} // namespace msix::uitest
