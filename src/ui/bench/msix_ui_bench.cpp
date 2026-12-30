// msix_ui_bench: startup time, memory per view, bridge and input latency, throughput.
//
//   msix_ui_bench [--out results.md] [--views 8] [--samples 1000] [--startups 10] [--verbose]
//
// Runs on an off-screen window with keep_active_when_occluded, like the integration tests.
// It never pauses background services; it records whether the transport benchmark
// (msix_bench.exe) was running, because that disturbs timings.
#include "msix/ui/msix_ui.hpp"

#include <windows.h>

#include <d3d11_1.h>
#include <wrl/client.h>

#include <tlhelp32.h>

#include <algorithm>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

namespace ui = msix::ui;
using ui::json::Value;
using Clock = std::chrono::steady_clock;

namespace {

double ms_since(Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); }

struct Stats {
    double p50 = 0, p95 = 0, p99 = 0, max = 0, mean = 0;
    std::size_t n = 0;
};

Stats stats(std::vector<double> v) {
    Stats s;
    if (v.empty()) return s;
    std::sort(v.begin(), v.end());
    auto pct = [&](double p) { return v[std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<double>(v.size())))]; };
    s.p50 = pct(0.50);
    s.p95 = pct(0.95);
    s.p99 = pct(0.99);
    s.max = v.back();
    s.mean = std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
    s.n = v.size();
    return s;
}

std::string fmt(const char* f, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

bool process_running(const wchar_t* exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe{sizeof pe};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe))
        found = _wcsicmp(pe.szExeFile, exe) == 0;
    CloseHandle(snap);
    return found;
}

// ---- CEF (off-screen frames): a sink that measures frame delivery ------------------------

/// FrameSink for the CEF runs: counts frames, times the per-frame copy a renderer would do
/// (CopyResource of the shared texture into its own texture plus Flush), and, when armed,
/// reads the centre pixel to detect when a requested colour change reaches a frame.
struct Sampler final : ui::FrameSink {
    Microsoft::WRL::ComPtr<ID3D11Device1> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> copy, staging;
    std::uint64_t frames = 0, shared = 0;
    std::vector<double> copy_ms;
    bool armed = false;
    std::uint32_t want = 0;             // 0x00RRGGBB
    Clock::time_point armed_at{};
    std::vector<double> paint_ms;

    Sampler() {
        Microsoft::WRL::ComPtr<ID3D11Device> d;
        if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                        nullptr, 0, D3D11_SDK_VERSION, &d, nullptr, &context)))
            d.As(&device);
        D3D11_TEXTURE2D_DESC td{};
        td.Width = td.Height = 1;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_STAGING;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (device) device->CreateTexture2D(&td, nullptr, &staging);
    }
    void on_frame(const ui::Frame& f) override {
        if (f.layer != ui::FrameLayer::view || f.width <= 0) return;
        ++frames;
        if (!f.shared_texture || !device) return;
        ++shared;
        const auto t0 = Clock::now();
        Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
        if (FAILED(device->OpenSharedResource1(static_cast<HANDLE>(f.shared_texture), IID_PPV_ARGS(&tex)))) return;
        D3D11_TEXTURE2D_DESC sd{};
        tex->GetDesc(&sd);
        D3D11_TEXTURE2D_DESC cd{};
        if (copy) copy->GetDesc(&cd);
        if (!copy || cd.Width != sd.Width || cd.Height != sd.Height || cd.Format != sd.Format) {
            sd.MiscFlags = 0;
            sd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            copy.Reset();
            device->CreateTexture2D(&sd, nullptr, &copy);
        }
        context->CopyResource(copy.Get(), tex.Get());
        context->Flush();
        copy_ms.push_back(ms_since(t0));
        if (!armed) return;
        D3D11_BOX box{sd.Width / 2, sd.Height / 2, 0, sd.Width / 2 + 1, sd.Height / 2 + 1, 1};
        context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, copy.Get(), 0, &box);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) {
            const std::uint32_t px = *static_cast<const std::uint32_t*>(m.pData) & 0x00FFFFFFu; // BGRA -> 0xRRGGBB
            context->Unmap(staging.Get(), 0);
            if (px == want) {
                paint_ms.push_back(ms_since(armed_at));
                armed = false;
            }
        }
    }
};

bool g_cef = false;
Sampler* g_sampler = nullptr;

const char* kPage = R"(<!doctype html><meta charset="utf-8"><body style="margin:0;width:100vw;height:100vh">
<script src="/_msix/msix-ui.js"></script><script src="bench.js"></script></body>)";

const char* kScript = R"JS(
'use strict';
const done = (name, data) => msix.request('bench.report', { name, data });
let flood = 0;
msix.on('bench.flood', () => { flood++; });
msix.on('bench.ping', (d) => { msix.request('bench.pong', { seq: d.seq }); });
document.addEventListener('mousemove', (e) => { msix.request('bench.input', { x: e.clientX }); });
msix.on('bench.cmd', async (c) => {
  if (c.name === 'rtt') {
    const blob = 'x'.repeat(c.size || 0);
    const t = [];
    for (let i = 0; i < c.n; i++) {
      const t0 = performance.now();
      await msix.request('bench.echo', { blob });
      t.push(performance.now() - t0);
    }
    done('rtt', t);
  } else if (c.name === 'burst') {
    const t0 = performance.now();
    const all = [];
    for (let i = 0; i < c.n; i++) all.push(msix.request('bench.echo', { blob: '' }));
    await Promise.all(all);
    done('burst', { ms: performance.now() - t0 });
  } else if (c.name === 'flood_wait') {
    const t0 = performance.now();
    (function wait() { if (flood >= c.n) done('flood', { ms: performance.now() - t0, n: flood }); else setTimeout(wait, 1); })();
  }
});
msix.on('bench.color', (c) => { document.body.style.background = c.css; });
let animating = false;
msix.on('bench.animate', (c) => {
  animating = c.on;
  let n = 0;
  const step = () => { if (!animating) return; document.body.style.background = 'rgb(' + (n++ % 200) + ',40,90)'; requestAnimationFrame(step); };
  if (animating) requestAnimationFrame(step);
});
msix.on('bench.flood_start', () => {}).ready.then(() => done('loaded', null));
)JS";

struct Bench final : ui::HostEvents {
    Clock::time_point epoch = Clock::now();
    bool verbose = false;
    void on_view_state(ui::ViewId v, ui::ViewState s) override {
        if (verbose) std::fprintf(stderr, "diag: view %u %s at %.0f ms\n", v, ui::to_string(s), ms_since(epoch));
    }
    HWND hwnd = nullptr;
    std::unique_ptr<ui::Host> host;
    std::shared_ptr<ui::MemoryContentProvider> content = std::make_shared<ui::MemoryContentProvider>();
    std::map<ui::ViewId, std::map<std::string, Value>> reports;
    std::vector<double> pong_ms, input_ms;
    std::map<std::int64_t, Clock::time_point> ping_sent;
    Clock::time_point input_sent{};
    bool input_pending = false;
    std::filesystem::path data_dir;

    void pump_until(const std::function<bool()>& pred, std::chrono::milliseconds limit = std::chrono::seconds(60)) {
        const auto end = Clock::now() + limit;
        MSG msg;
        while (!pred() && Clock::now() < end) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (pred()) break;
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 1, QS_ALLINPUT);
        }
    }

    Value wait(ui::ViewId v, const std::string& name) {
        pump_until([&] { return reports[v].count(name) > 0; });
        Value out = reports[v][name];
        reports[v].erase(name);
        return out;
    }

    bool start(const std::filesystem::path& dir) {
        ui::HostConfig cfg;
        cfg.window = hwnd;
        cfg.content = content;
        cfg.user_data_dir = dir;
        cfg.keep_active_when_occluded = true;
        if (g_cef) {
            cfg.render_mode = ui::RenderMode::offscreen_frames;
            cfg.frame_sink = g_sampler;
        }
        // Raise bridge limits so throughput is measured, not the default rate limiter.
        cfg.limits.messages_per_second = 1e6;
        cfg.limits.message_burst = 1e6;
        cfg.limits.max_pending_requests = 4096;
        auto h = ui::Host::create(std::move(cfg), this);
        if (!h) {
            std::fprintf(stderr, "Host::create: %s\n", h.error().message.c_str());
            return false;
        }
        host = std::move(h).value();
        for (int i = 0; i < 16; ++i) {
            ui::ResourceManifest m;
            m.id = "r" + std::to_string(i);
            for (const char* p : {"app.call:bench.*", "app.events:bench.*"}) m.permissions.push_back(ui::parse_permission(p).value());
            (void)host->register_resource(m);
        }
        ui::MethodOptions any;
        any.params = ui::Schema::compile_text("true").value();
        (void)host->register_method("bench.report", any, [this](const ui::RequestInfo& r, const Value& p, ui::Responder resp) {
            reports[r.view][p.get_string("name")] = p.find("data") ? *p.find("data") : Value();
            resp.resolve();
        });
        (void)host->register_method("bench.echo", any, [](const ui::RequestInfo&, const Value& p, ui::Responder r) { r.resolve(p); });
        (void)host->register_method("bench.pong", any, [this](const ui::RequestInfo&, const Value& p, ui::Responder r) {
            const auto it = ping_sent.find(p.get_int("seq"));
            if (it != ping_sent.end()) {
                pong_ms.push_back(ms_since(it->second));
                ping_sent.erase(it);
            }
            r.resolve();
        });
        (void)host->register_method("bench.input", any, [this](const ui::RequestInfo&, const Value&, ui::Responder r) {
            if (input_pending) {
                input_ms.push_back(ms_since(input_sent));
                input_pending = false;
            }
            r.resolve();
        });
        return true;
    }

    ui::ViewId open(int resource, ui::Rect bounds = {0, 0, 800, 600}) {
        ui::ViewConfig c;
        c.resource_id = "r" + std::to_string(resource);
        c.view_name = "v" + std::to_string(resource);
        c.bounds = bounds;
        auto v = host->create_view(c);
        if (!v) return ui::invalid_view;
        wait(v.value(), "loaded");
        return v.value();
    }

    double memory_mib() {
        auto m = host->memory_usage();
        return m ? static_cast<double>(m->total_private_bytes) / (1024.0 * 1024.0) : -1.0;
    }

    void cmd(ui::ViewId v, Value c) {
        ui::EventTarget t;
        t.view = v;
        (void)host->emit("bench.cmd", c, t);
    }
};

} // namespace


void bench_use_cef(bool on) {
    g_cef = on;
    static Sampler sampler; // lives until process exit, after every Host
    g_sampler = on ? &sampler : nullptr;
}

int bench_main(int argc, char** argv) {
    std::string out_path;
    int views = 8;
    int samples = 1000;
    int startups = 10;
    bool verbose = false;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        if (a == "--out") out_path = argv[i + 1];
        else if (a == "--views") views = std::max(2, std::min(16, std::atoi(argv[i + 1])));
        else if (a == "--samples") samples = std::max(50, std::atoi(argv[i + 1]));
        else if (a == "--startups") startups = std::max(2, std::atoi(argv[i + 1]));
    }
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--verbose") verbose = true;

    const bool transport_bench_before = process_running(L"msix_bench.exe");

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"msix_ui_bench", WS_POPUP, -6000, -6000,
                                1280, 800, nullptr, nullptr, nullptr, nullptr);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    const auto base = std::filesystem::path(tmp) / (L"msix_ui_bench_" + std::to_wstring(GetCurrentProcessId()));

    Bench b;
    b.hwnd = hwnd;
    b.verbose = verbose;
    for (int i = 0; i < 16; ++i) {
        b.content->add("r" + std::to_string(i), "index.html", kPage);
        b.content->add("r" + std::to_string(i), "bench.js", kScript);
    }
    std::vector<std::string> lines;
    auto row = [&](const std::string& s) {
        lines.push_back(s);
        std::printf("%s\n", s.c_str());
        std::fflush(stdout);
    };

    row("# msix_ui measurements");
    row("");

    // ---- startup: Host::create -> first page ready, repeated (browser restarted each time) --
    std::vector<double> create_ms, first_ready_ms;
    std::string runtime;
    for (int run = 0; run < startups; ++run) {
        const auto dir = base / L"profile"; // run 0 creates it (cold), later runs reuse it (warm)
        const auto t0 = Clock::now();
        if (!b.start(dir)) return 2;
        create_ms.push_back(ms_since(t0));
        runtime = b.host->capabilities().engine_version;
        const ui::ViewId v = b.open(0);
        if (v == ui::invalid_view) return 3;
        first_ready_ms.push_back(ms_since(t0));
        if (verbose) std::fprintf(stderr, "diag: startup %d %.0f ms\n", run, first_ready_ms.back());
        if (run + 1 < startups) b.host.reset(); // shutdown waits for the browser process to exit
    }
    row(fmt("- %s %s, msix_ui %d.%d.%d, %s build", g_cef ? "CEF" : "WebView2 Runtime", runtime.c_str(), MSIX_UI_VERSION_MAJOR,
            MSIX_UI_VERSION_MINOR, MSIX_UI_VERSION_PATCH,
#ifdef NDEBUG
            "Release"
#else
            "Debug"
#endif
            ));
    row(fmt("- Background load at start: transport benchmark (msix_bench.exe) %s",
            transport_bench_before ? "running" : "not running"));
    row("");
    row("## Startup");
    row("");
    row("| Measure | Value |");
    row("|---|---|");
    row(fmt("| Host::create, synchronous part (first run) | %.1f ms |", create_ms[0]));
    row(fmt("| Host::create to first page ready, cold (new user-data folder) | %.0f ms |", first_ready_ms[0]));
    std::vector<double> warm(first_ready_ms.begin() + 1, first_ready_ms.end());
    const Stats ws = stats(warm);
    std::size_t stalls = 0;
    for (double t : first_ready_ms)
        if (t > 2000) ++stalls;
    row(fmt("| Host::create to first page ready, warm (n=%zu) | median %.0f ms, p90 %.0f ms, max %.0f ms |", ws.n,
            stats(warm).p50, [&] { auto s = warm; std::sort(s.begin(), s.end()); return s[std::min(s.size() - 1, s.size() * 9 / 10)]; }(), ws.max));
    row(fmt("| Starts that took over 2 s | %zu of %zu |", stalls,
            first_ready_ms.size()));

    // ---- views: creation time and memory ------------------------------------------------
    const double mem1 = b.memory_mib();
    std::vector<double> view_ms;
    std::vector<ui::ViewId> extra;
    for (int i = 1; i < views; ++i) {
        const auto t0 = Clock::now();
        extra.push_back(b.open(i, {40 * i, 30 * i, 600, 400}));
        view_ms.push_back(ms_since(t0));
    }
    b.pump_until([] { return false; }, std::chrono::milliseconds(1500));
    const double memN = b.memory_mib();
    const auto procs = b.host->memory_usage();
    for (ui::ViewId v : extra) (void)b.host->close_view(v);
    b.pump_until([] { return false; }, std::chrono::milliseconds(3000));
    const double memAfter = b.memory_mib();
    if (auto mr = b.host->memory_usage(); mr && verbose)
        for (const auto& p : mr->processes) std::fprintf(stderr, "diag: after close pid %u %s %.1f MiB\n", p.pid, p.kind.c_str(), p.private_bytes / 1048576.0);
    const Stats vs = stats(view_ms);
    row("");
    row("## Views and memory");
    row("");
    row("| Measure | Value |");
    row("|---|---|");
    row(fmt("| Additional view create_view to page ready (median / p95 / max, n=%zu) | %.0f / %.0f / %.0f ms |", vs.n,
            vs.p50, vs.p95, vs.max));
    row(fmt("| Browser private memory, 1 view | %.1f MiB |", mem1));
    row(fmt("| Browser private memory, %d views (different resources) | %.1f MiB (%u processes) |", views, memN,
            procs ? procs->process_count : 0));
    row(fmt("| Marginal memory per additional view | %.1f MiB |", (memN - mem1) / (views - 1)));
    row(fmt("| Browser private memory after closing back to 1 view | %.1f MiB |", memAfter));

    // ---- bridge latency ---------------------------------------------------------------------
    const ui::ViewId v0 = b.host->views().front().id;
    row("");
    row("## Bridge latency (page-measured round trip, sequential requests)");
    row("");
    row("| Payload | n | p50 | p95 | p99 | max |");
    row("|---|---|---|---|---|---|");
    for (int size : {0, 4096, 60000}) {
        b.cmd(v0, Value::object({{"name", "rtt"}, {"n", size == 60000 ? samples / 5 : samples}, {"size", size}}));
        const Value r = b.wait(v0, "rtt");
        std::vector<double> t;
        if (r.is_array())
            for (const auto& x : r.as_array()) t.push_back(x.as_number());
        const Stats s = stats(t);
        row(fmt("| %d bytes | %zu | %.3f ms | %.3f ms | %.3f ms | %.3f ms |", size, s.n, s.p50, s.p95, s.p99, s.max));
    }

    // native event -> page -> native request
    for (int i = 0; i < samples; ++i) {
        b.ping_sent[i] = Clock::now();
        (void)b.host->emit("bench.ping", Value::object({{"seq", i}}));
        b.pump_until([&] { return b.ping_sent.count(i) == 0; }, std::chrono::seconds(5));
    }
    const Stats ps = stats(b.pong_ms);
    row("");
    row("## Native-measured latency");
    row("");
    row("| Path | n | p50 | p95 | p99 | max |");
    row("|---|---|---|---|---|---|");
    row(fmt("| Event (native) -> page handler -> request back to native | %zu | %.3f ms | %.3f ms | %.3f ms | %.3f ms |",
            ps.n, ps.p50, ps.p95, ps.p99, ps.max));

    // input: native mouse move -> DOM mousemove -> request back
    for (int i = 0; i < samples / 2; ++i) {
        ui::MouseEvent m;
        m.x = 100 + (i % 2) * 3;
        m.y = 100;
        b.input_pending = true;
        b.input_sent = Clock::now();
        (void)b.host->send_mouse(v0, m);
        b.pump_until([&] { return !b.input_pending; }, std::chrono::seconds(2));
        b.input_pending = false;
    }
    const Stats is = stats(b.input_ms);
    row(fmt("| Mouse move (send_mouse) -> DOM mousemove -> request back to native | %zu | %.3f ms | %.3f ms | %.3f ms | %.3f ms |",
            is.n, is.p50, is.p95, is.p99, is.max));


    // ---- CEF: frames ---------------------------------------------------------------------------
    if (g_cef && g_sampler) {
        row("");
        row("## Frames (CEF off-screen, shared textures)");
        row("");
        row("| Measure | Value |");
        row("|---|---|");
        // Idle: a static page produces no frames.
        b.pump_until([] { return false; }, std::chrono::milliseconds(500));
        auto f0 = g_sampler->frames;
        b.pump_until([] { return false; }, std::chrono::milliseconds(2000));
        row(fmt("| Frames from a static page in 2 s | %llu |", static_cast<unsigned long long>(g_sampler->frames - f0)));
        // Animating page (requestAnimationFrame): the engine's own 60 Hz pacing.
        ui::EventTarget only;
        only.view = v0;
        (void)b.host->emit("bench.animate", Value::object({{"on", true}}), only);
        b.pump_until([] { return false; }, std::chrono::milliseconds(500));
        g_sampler->copy_ms.clear();
        f0 = g_sampler->frames;
        const auto a0 = Clock::now();
        b.pump_until([] { return false; }, std::chrono::milliseconds(5000));
        const double secs = ms_since(a0) / 1000.0;
        const auto animated = g_sampler->frames - f0;
        (void)b.host->emit("bench.animate", Value::object({{"on", false}}), only);
        const Stats cs = stats(g_sampler->copy_ms);
        row(fmt("| Animating 800x600 page: frames per second | %.1f |", static_cast<double>(animated) / secs));
        row(fmt("| on_frame cost (OpenSharedResource1 + CopyResource + Flush), p50 / p95 / max | %.3f / %.3f / %.3f ms |",
                cs.p50, cs.p95, cs.max));
        row(fmt("| Frames delivered as shared textures | %llu of %llu |", static_cast<unsigned long long>(g_sampler->shared),
                static_cast<unsigned long long>(g_sampler->frames)));
        // Event -> page changes colour -> first frame showing it (centre pixel sampled).
        b.pump_until([] { return false; }, std::chrono::milliseconds(300));
        for (int i = 0; i < samples / 5; ++i) {
            const int r = 10 + (i * 37) % 200, g = 20 + (i * 11) % 200, bl = 30 + (i * 53) % 200;
            g_sampler->want = (static_cast<std::uint32_t>(r) << 16) | (static_cast<std::uint32_t>(g) << 8) | static_cast<std::uint32_t>(bl);
            g_sampler->armed = true;
            g_sampler->armed_at = Clock::now();
            (void)b.host->emit("bench.color", Value::object({{"css", fmt("rgb(%d,%d,%d)", r, g, bl)}}), only);
            b.pump_until([] { return !g_sampler->armed; }, std::chrono::seconds(2));
            g_sampler->armed = false;
        }
        const Stats pl = stats(g_sampler->paint_ms);
        row(fmt("| Event -> page repaint -> frame with the new colour (n=%zu), p50 / p95 / p99 / max | %.1f / %.1f / %.1f / %.1f ms |",
                pl.n, pl.p50, pl.p95, pl.p99, pl.max));
    }

    // ---- throughput ------------------------------------------------------------------------
    row("");
    row("## Throughput");
    row("");
    row("| Measure | Value |");
    row("|---|---|");
    const int burst_n = 2000;
    b.cmd(v0, Value::object({{"name", "burst"}, {"n", burst_n}}));
    const Value br = b.wait(v0, "burst");
    row(fmt("| %d concurrent requests (raised limits), page-measured | %.0f ms, %.0f requests/s |", burst_n,
            br.get_number("ms"), burst_n / (br.get_number("ms") / 1000.0)));
    const int flood_n = 5000;
    ui::EventTarget t;
    t.view = v0;
    b.cmd(v0, Value::object({{"name", "flood_wait"}, {"n", flood_n}}));
    b.pump_until([] { return false; }, std::chrono::milliseconds(200));
    // The page counts bench.flood events (subscribed by bench.js at load).
    const auto f0 = Clock::now();
    std::size_t delivered = 0;
    for (int i = 0; i < flood_n; ++i) {
        auto n = b.host->emit("bench.flood", Value::object({{"i", i}}), t);
        if (n) delivered += n.value();
    }
    const double emit_ms = ms_since(f0);
    const Value fr = b.wait(v0, "flood");
    row(fmt("| %d events emitted (native side) | %.1f ms (%.0f events/s queued) |", flood_n, emit_ms, flood_n / (emit_ms / 1000.0)));
    row(fmt("| ... all received by the page | %.0f ms after the page started waiting (%lld received) |",
            fr.get_number("ms"), static_cast<long long>(fr.get_int("n"))));

    row("");
    row(fmt("- Background load at end: transport benchmark (msix_bench.exe) %s",
            process_running(L"msix_bench.exe") ? "running" : "not running"));

    b.host.reset();
    DestroyWindow(hwnd);
    std::error_code ec;
    std::filesystem::remove_all(base, ec);
    if (!out_path.empty()) {
        std::ofstream f(out_path, std::ios::binary);
        for (const auto& l : lines) f << l << "\n";
    }
    return 0;
}
