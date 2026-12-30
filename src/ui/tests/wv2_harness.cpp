#include "wv2_harness.hpp"

#include <atomic>
#include <cstdio>

namespace msix::uitest {

std::string harness_js() {
    return R"JS(
'use strict';
const report = (name, data) => msix.request('test.report', { name, data: data === undefined ? null : data }).catch(() => {});
const settle = async (name, fn) => {
  try { report(name, { ok: true, result: await fn() }); }
  catch (e) { report(name, { ok: false, code: e.code || e.name || String(e) }); }
};
const cmds = {
  info: () => settle('info', () => msix.info()),
  call: (a) => settle('call', () => msix.request(a.method, a.params, a.timeout ? { timeout: a.timeout } : undefined)),
  script: (a) => settle('script', () => msix.script.call(a.fn, ...(a.args || []))),
  subscribe: (a) => {
    const off = (a.source === 'script' ? msix.script.on : msix.on)(a.event, (d) => report('event', { event: a.event, data: d }));
    off.ready.then(() => report('subscribed', { ok: true }), (e) => report('subscribed', { ok: false, code: e.code }));
  },
  fetch: async (a) => {
    try { const r = await fetch(a.url); report('fetch', { status: r.status, body: (await r.text()).slice(0, 200) }); }
    catch (e) { report('fetch', { error: e.name }); }
  },
  xhr_status: (a) => {
    const x = new XMLHttpRequest();
    x.onload = () => report('xhr_status', { status: x.status });
    x.onerror = () => report('xhr_status', { error: true });
    x.open('GET', a.url); x.send();
  },
  navigate: (a) => { location.href = a.url; setTimeout(() => report('navigate', { still: location.href }), 500); },
  storage_set: (a) => { localStorage.setItem(a.key, a.value); report('storage_set', {}); },
  storage_get: (a) => report('storage_get', { value: localStorage.getItem(a.key) }),
  cookie_set: (a) => { document.cookie = a.cookie; report('cookie_set', { cookie: document.cookie }); },
  cookie_get: () => report('cookie_get', { cookie: document.cookie }),
  garbage: () => {
    const wv = chrome.webview;
    wv.postMessage('not json');
    wv.postMessage({ an: 'object' });
    wv.postMessage('{"v":1,"type":"request","id":"bad id!","method":"x.y"}');
    wv.postMessage('{"v":1,"type":"request","id":"g1","method":"test.noop","params":1,"extra":true}');
    wv.postMessage('[' .repeat(100) + ']'.repeat(100));
    wv.postMessage('"\ud800"');
    report('garbage', {});
  },
  flood: (a) => {
    for (let i = 0; i < a.n; i++) chrome.webview.postMessage('{"v":1,"type":"request","id":"f' + i + '","method":"test.noop"}');
    report('flood', {});
  },
  big: (a) => settle('big', () => msix.request('test.noop', { blob: 'x'.repeat(a.n) })),
  hang: () => { const end = Date.now() + 120000; while (Date.now() < end) {} },
  focus_state: () => report('focus_state', { hasFocus: document.hasFocus() }),
  add_file_input: () => { const i = document.createElement('input'); i.type = 'file'; i.style.cssText = 'position:absolute;left:400px;top:120px;width:200px;height:30px'; document.body.append(i); requestAnimationFrame(() => requestAnimationFrame(() => report('add_file_input', {}))); },
  print: () => { window.print(); report('print', {}); },
  add_select: () => { const s = document.createElement('select'); s.id = 'sel'; s.style.cssText = 'position:absolute;left:400px;top:60px;width:160px;height:28px'; for (let i = 0; i < 12; i++) { const o = document.createElement('option'); o.textContent = 'Option ' + i; s.append(o); } document.body.append(s); requestAnimationFrame(() => requestAnimationFrame(() => report('add_select', {}))); },
  cursor: (a) => { document.documentElement.style.cursor = a.value; document.body.style.cursor = a.value; report('cursor', {}); },
  animate: () => { let n = 0; const step = () => { document.body.style.backgroundColor = 'rgb(' + (n++ % 255) + ',0,0)'; requestAnimationFrame(step); }; requestAnimationFrame(step); report('animate', {}); },
  window_open: () => { let w = null; try { w = window.open('https://example.com/'); } catch (e) {} report('window_open', { opened: !!w }); },
  websocket: (a) => {
    try {
      const ws = new WebSocket(a.url);
      ws.onopen = () => report('websocket', { open: true });
      ws.onerror = () => report('websocket', { open: false });
    } catch (e) { report('websocket', { thrown: e.name }); }
  },
  geolocation: () => {
    if (!navigator.geolocation) return report('geolocation', { ok: false, code: 'absent' });
    navigator.geolocation.getCurrentPosition(() => report('geolocation', { ok: true }), (e) => report('geolocation', { ok: false, code: e.code }));
  },
  open_view: (a) => settle('open_view', () => msix.ui.open(a.view, a.params)),
  focus_self: () => settle('focus_self', () => msix.ui.focus()),
  close_self: () => { msix.ui.close().catch(() => {}); },
  inline_check: () => report('inline_check', { ran: !!window.__inlineRan }),
  eval_check: () => { let allowed = false; try { allowed = eval('1 + 1') === 2; } catch (e) {} report('eval_check', { allowed }); },
  host_objects: () => {
    let reachable = false;
    try { const h = chrome.webview.hostObjects; reachable = !!(h && h.sync && Object.keys(h.sync).length); } catch (e) {}
    report('host_objects', { reachable });
  },
  dialogs: () => { const r = window.confirm('x'); report('dialogs', { confirm: r }); },
  echo_time: () => report('echo_time', { t: performance.now() }),
  sw_register: async () => {
    try { await navigator.serviceWorker.register('/sw.js'); report('sw_register', { registered: true }); }
    catch (e) { report('sw_register', { registered: false, error: e.name }); }
  },
  post_huge: (a) => { chrome.webview.postMessage('x'.repeat(a.n)); report('post_huge', {}); },
  webrtc_turn: async (a) => {
    try {
      const pc = new RTCPeerConnection({ iceServers: [{ urls: a.url, username: 'u', credential: 'p' }], iceTransportPolicy: 'relay' });
      pc.createDataChannel('probe');
      await pc.setLocalDescription(await pc.createOffer());
      setTimeout(() => { pc.close(); report('webrtc_turn', { created: true }); }, 4000);
    } catch (e) { report('webrtc_turn', { error: e.name }); }
  },
  webrtc: async () => {
    // TEST-NET-1 STUN address: nothing is ever sent anywhere real.
    try {
      const pc = new RTCPeerConnection({ iceServers: [{ urls: 'stun:192.0.2.1:3478' }] });
      const found = [];
      let done = false;
      const finish = (why) => { if (done) return; done = true; report('webrtc', { candidates: found, why }); pc.close(); };
      pc.onicecandidate = (e) => { if (e.candidate) found.push(e.candidate.type || e.candidate.candidate); else finish('complete'); };
      pc.createDataChannel('probe');
      await pc.setLocalDescription(await pc.createOffer());
      setTimeout(() => finish('timeout'), 8000);
    } catch (e) { report('webrtc', { error: e.name }); }
  },
  location: () => report('location', { origin: location.origin, href: location.href }),
  module_check: async () => {
    try { const m = await import('/_msix/msix-ui.mjs'); report('module_check', { same: m.default === msix }); }
    catch (e) { report('module_check', { error: String(e) }); }
  },
};
let clicks = 0;
document.addEventListener('DOMContentLoaded', () => {
  const btn = document.getElementById('btn');
  if (btn) btn.addEventListener('click', (e) => report('clicked', { n: ++clicks, x: e.clientX, y: e.clientY }));
  const inp = document.getElementById('inp');
  if (inp) {
    inp.addEventListener('keydown', (e) => report('keydown', { key: e.key, code: e.code }));
    inp.addEventListener('input', () => report('input', { value: inp.value }));
  }
});
const off = msix.on('test.cmd', (d) => { const f = cmds[d.name]; if (f) f(d.args || {}); });
off.ready.then(() => report('loaded', { origin: location.origin }), (e) => report('load_failed', { code: e.code }));
// Input is only hit-tested once a frame has been presented; tests wait for this.
requestAnimationFrame(() => requestAnimationFrame(() => off.ready.then(() => report('painted', {}))));
)JS";
}

std::string harness_html(const std::string& body_extra) {
    return "<!doctype html><html><head><meta charset=\"utf-8\">"
           "<script src=\"/_msix/msix-ui.js\"></script><script src=\"/harness.js\"></script>"
           "<script>window.__inlineRan = true;</script></head><body style=\"margin:0;background:transparent\">"
           "<button id=\"btn\" style=\"position:absolute;left:0;top:0;width:200px;height:100px\">btn</button>"
           "<input id=\"inp\" style=\"position:absolute;left:0;top:120px;width:200px;height:30px\">" +
           body_extra + "</body></html>";
}

namespace {

LRESULT CALLBACK test_wnd_proc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

std::atomic<int> g_counter{0};

} // namespace

Harness::Harness(std::function<void(HostConfig&)> tweak) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = test_wnd_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"MSixUiTestWindow";
    RegisterClassW(&wc);
    // Off-screen, never activated: tests must not steal focus from the desktop user.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"msix_ui test", WS_POPUP, -4000,
                            -4000, 1024, 768, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);

    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    user_data_ = std::filesystem::path(tmp) /
                 (L"msix_ui_it_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(++g_counter));

    content_ = std::make_shared<MemoryContentProvider>();
    HostConfig cfg;
    cfg.window = hwnd_;
    cfg.content = content_;
    cfg.user_data_dir = user_data_;
    cfg.keep_active_when_occluded = true; // off-screen test window
    if (cef()) {
        // CEF has one storage root per process, held until shutdown_engine_process: use the
        // Host's default per-instance folder, which the plugin removes at exit (cef_main.cpp).
        cfg.user_data_dir.clear();
        user_data_.clear();
        frames_ = std::make_unique<FrameCollector>();
        cfg.render_mode = RenderMode::offscreen_frames;
        cfg.frame_sink = frames_.get();
        cfg.allow_unsandboxed_engine = GetEnvironmentVariableA("MSIX_UI_TEST_NO_SANDBOX", nullptr, 0) > 0;
    }
    if (tweak) tweak(cfg);
    auto h = Host::create(std::move(cfg), this);
    if (!h) throw msix::test::Failure(__FILE__, __LINE__, "Host::create failed: " + h.error().message);
    host_ = std::move(h).value();

    MethodOptions o;
    o.params = Schema::compile_text(R"({"type":"object","required":["name"],"properties":{"name":{"type":"string"},"data":{}}})").value();
    (void)host_->register_method("test.report", o, [this](const RequestInfo& r, const json::Value& p, Responder resp) {
        reports_.push_back(Report{r.view, p.get_string("name"), p.find("data") ? *p.find("data") : json::Value()});
        resp.resolve();
    });
    MethodOptions any;
    any.params = Schema::compile_text("true").value();
    (void)host_->register_method("test.noop", any, [](const RequestInfo&, const json::Value&, Responder r) { r.resolve(); });
}

std::filesystem::path Harness::data_dir() const {
    if (!user_data_.empty()) return user_data_;
    wchar_t local[MAX_PATH]{}, exe[MAX_PATH]{};
    GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return std::filesystem::path(local) / L"MSix" / L"ui" / std::filesystem::path(exe).stem() /
           (L"i-" + std::to_wstring(GetCurrentProcessId()) + L"-cef"); // CEF default folder
}

Harness::~Harness() {
    host_.reset(); // waits for the browser to exit
    if (hwnd_) DestroyWindow(hwnd_);
    std::error_code ec;
    std::filesystem::remove_all(user_data_, ec);
}

void Harness::add_resource(const std::string& id, std::vector<std::string> permissions, const std::string& body_extra) {
    content_->add(id, "index.html", harness_html(body_extra));
    content_->add(id, "harness.js", harness_js());
    content_->add(id, "secret.json", "{\"secret\":\"" + id + "\"}");
    ResourceManifest m;
    m.id = id;
    permissions.push_back("app.call:test.*");
    permissions.push_back("app.events:test.cmd");
    for (const auto& p : permissions) {
        auto parsed = parse_permission(p);
        if (!parsed) throw msix::test::Failure(__FILE__, __LINE__, "bad permission " + p);
        m.permissions.push_back(parsed.value());
    }
    auto r = host_->register_resource(m);
    if (!r) throw msix::test::Failure(__FILE__, __LINE__, "register_resource: " + r.error().message);
}

ViewId Harness::open(const std::string& resource, ViewConfig cfg) {
    cfg.resource_id = resource;
    auto v = host_->create_view(cfg);
    if (!v) throw msix::test::Failure(__FILE__, __LINE__, "create_view: " + v.error().message);
    wait_report(v.value(), "loaded", 30s);
    // The page reports "loaded" from script; the view becomes ready when navigation completes.
    if (!pump_until([&] { return state(v.value()) == ViewState::ready; }, 15s))
        throw msix::test::Failure(__FILE__, __LINE__, "view did not become ready");
    return v.value();
}

bool Harness::pump_until(const std::function<bool()>& pred, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    MSG msg;
    while (!pred()) {
        if (std::chrono::steady_clock::now() > deadline) return false;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (pred()) return true;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    }
    return true;
}

void Harness::pump_for(std::chrono::milliseconds d) {
    const auto end = std::chrono::steady_clock::now() + d;
    pump_until([&] { return std::chrono::steady_clock::now() >= end; }, d + 1s);
}

void Harness::cmd(ViewId view, const std::string& name, json::Value args) {
    EventTarget t;
    t.view = view;
    auto n = host_->emit("test.cmd", json::Value::object({{"name", name}, {"args", std::move(args)}}), t);
    if (!n || n.value() != 1)
        throw msix::test::Failure(__FILE__, __LINE__, "cmd " + name + ": view " + std::to_string(view) + " not subscribed");
}

json::Value Harness::wait_report(ViewId view, const std::string& name, std::chrono::milliseconds timeout) {
    json::Value out;
    const bool ok = pump_until(
        [&] {
            for (auto it = reports_.begin(); it != reports_.end(); ++it)
                if (it->view == view && it->name == name) {
                    out = it->data;
                    reports_.erase(it);
                    return true;
                }
            return false;
        },
        timeout);
    if (!ok) {
        std::string seen;
        for (const auto& r : reports_) seen += " " + r.name + "@" + std::to_string(r.view);
        throw msix::test::Failure(__FILE__, __LINE__,
                                  "timed out waiting for report \"" + name + "\" from view " + std::to_string(view) +
                                      " (state " + to_string(state(view)) + "); pending:" + seen);
    }
    return out;
}

bool Harness::has_report(ViewId view, const std::string& name) const {
    for (const auto& r : reports_)
        if (r.view == view && r.name == name) return true;
    return false;
}

std::size_t Harness::security_events(const std::string& kind) const {
    std::size_t n = 0;
    for (const auto& e : security_)
        if (e.kind == kind) ++n;
    return n;
}

std::size_t Harness::failures(ViewId view, FailureKind kind) const {
    std::size_t n = 0;
    for (const auto& [v, k] : failures_)
        if (v == view && k == kind) ++n;
    return n;
}

ViewState Harness::state(ViewId view) const {
    const auto it = states_.find(view);
    return it == states_.end() ? ViewState::closed : it->second;
}

} // namespace msix::uitest

namespace msix::uitest {

std::vector<std::uint32_t> Harness::capture(int& width, int& height) const {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    width = rc.right;
    height = rc.bottom;
    if (frames_) {
        // Off-screen: composite the latest frames bottom-to-top over black, premultiplied,
        // exactly as a game renderer would.
        std::vector<std::uint32_t> out(static_cast<std::size_t>(width) * height, 0xFF000000u);
        auto views = host_->views();
        std::stable_sort(views.begin(), views.end(), [](const ViewInfo& a, const ViewInfo& b) { return a.z_order < b.z_order; });
        for (const auto& v : views) {
            if (!v.visible) continue;
            const auto img = frames_->latest(v.id);
            for (int y = 0; y < img.height; ++y)
                for (int x = 0; x < img.width; ++x) {
                    const int wx = v.bounds.x + x, wy = v.bounds.y + y;
                    if (wx < 0 || wy < 0 || wx >= width || wy >= height) continue;
                    const std::uint32_t s = img.bgra[static_cast<std::size_t>(y) * img.width + x];
                    std::uint32_t& d = out[static_cast<std::size_t>(wy) * width + wx];
                    const std::uint32_t a = s >> 24;
                    std::uint32_t r = 0xFF000000u;
                    for (int sh : {0, 8, 16}) {
                        const std::uint32_t c = ((s >> sh) & 0xFF) + ((((d >> sh) & 0xFF) * (255 - a)) / 255);
                        r |= (c > 255 ? 255 : c) << sh;
                    }
                    d = r;
                }
        }
        return out;
    }
    HDC wdc = GetDC(hwnd_);
    HDC mem = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, width, height);
    HGDIOBJ old = SelectObject(mem, bmp);
    PrintWindow(hwnd_, mem, PW_CLIENTONLY | PW_RENDERFULLCONTENT);
    BITMAPINFOHEADER bi{sizeof bi, width, -height, 1, 32, BI_RGB};
    std::vector<std::uint32_t> px(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    GetDIBits(mem, bmp, 0, static_cast<UINT>(height), px.data(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hwnd_, wdc);
    return px;
}

} // namespace msix::uitest

namespace msix::uitest {

bool Harness::cef() {
    char v[16]{};
    return GetEnvironmentVariableA("MSIX_UI_TEST_ENGINE", v, sizeof v) > 0 && std::string(v) == "cef";
}

} // namespace msix::uitest
