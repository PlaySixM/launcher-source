# MSix client UI framework: architecture

`msix_ui` 0.1 (Assignments B001 and B002). It hosts community-written HTML/CSS/JavaScript/TypeScript interfaces inside a native application and connects them to the application through a validated, permission-checked bridge. It does not depend on any game engine or on the MSix transport. Two browser backends sit behind one API: WebView2, composed over an application window, and the optional CEF backend, which renders off-screen into the application's own Direct3D 11 renderer.


*The standalone demo host (Release build, captured off-screen with `--screenshot`). The animated scene is drawn with GDI by the application. The HUD, a toast, and the dealership and character-creation windows are four msix_ui views composed above it.*

## 1. Layers

```
┌──────────────────────────────────────────────────────────────────────────────┐
│ UI resource (untrusted)   HTML / CSS / JS / TS  +  msix-ui.js SDK            │  origin https://<id>.invalid
└──────────────────────────────▲────────────────────────────────┬──────────────┘
                 postMessage   │ JSON, BRIDGE_PROTOCOL.md       │ fetch / navigation
┌──────────────────────────────┴────────────────────────────────▼──────────────┐
│ Engine backend (engine/engine.hpp)      WebView2 today; CEF off-screen later │
│   view creation, composition, input injection, request interception hooks   │
├──────────────────────────────────────────────────────────────────────────────┤
│ Host core (engine-neutral, host/host.cpp)                                   │
│   views & state machine · z-order & hit testing · focus · recovery/watchdog │
│   ┌────────────────────┐ ┌──────────────────────┐ ┌───────────────────────┐ │
│   │ BridgeSession/view │ │ Security policy       │ │ ContentProvider       │ │
│   │ limits, perms,     │ │ origins, navigation,  │ │ (memory / directory / │ │
│   │ schema, timeouts   │ │ requests, CSP headers │ │  MSix resource system)│ │
│   └─────────▲──────────┘ └──────────────────────┘ └───────────────────────┘ │
└─────────────┼────────────────────────────────────────────────────────────────┘
              │ MethodHandler / Responder          ScriptBridge
┌─────────────┴─────────────────────────────┐ ┌───────────────────────────────┐
│ Host application (trusted, authoritative) │ │ Scripting runtime (adapter)   │
│ e.g. demo SyntheticServer; later the MSix │ │ e.g. demo jobs.*; later the   │
│ client, which talks to the server         │ │ MSix scripting runtime        │
└───────────────────────────────────────────┘ └───────────────────────────────┘
```

Rules that follow from the layering:

- **Pages never touch the network, the filesystem, the transport or game state directly.** Their only way out is the bridge. Every bridge request is checked for size, rate, shape, origin, permission and schema before any application code runs (BRIDGE_PROTOCOL.md §7).
- **The application is authoritative.** Handlers decide; pages display. In the demo, the dealership page proposes a purchase; `SyntheticServer` checks stock, ownership and funds, takes the money and pushes `wallet.changed`.
- **Everything engine-specific lives in one file**: `src/ui/src/engine/webview2/wv2_engine.cpp`. Policy, bridge, permissions, content serving, recovery and focus are engine-neutral and unit-tested without a browser.

## 2. Source layout

| Path | Contents |
|---|---|
| `src/ui/include/msix/ui/` | Public API: `host.hpp` (Host, ViewConfig, HostEvents, Capabilities), `bridge.hpp` (MethodOptions, Responder, ScriptBridge, BridgeLimits), `json.hpp`, `schema.hpp`, `permissions.hpp`, `manifest.hpp`, `content.hpp`, `input.hpp`, `result.hpp`, `export.hpp` |
| `src/ui/src/core/` | Engine-neutral core: JSON, schema, permissions, manifest, URL parsing, content providers, security policy, bridge session, method registry, task queue, key mapping |
| `src/ui/src/host/` | `Host` implementation, Win32 key translation |
| `src/ui/src/engine/` | Engine interface, WebView2 backend, bootstrap script |
| `src/ui/sdk/` | JavaScript SDK (`msix-ui.js`, `msix-ui.mjs`), TypeScript definitions, SDK tests |
| `src/ui/tests/` | Unit, WebView2 integration, SDK tests |
| `src/ui/bench/` | `msix_ui_bench` measurement tool |
| `examples/ui/` | Demo host, synthetic backend, six interfaces, external consumer |

## 3. Engine abstraction

`src/ui/src/engine/engine.hpp` is internal. Applications never see it.

| Interface | Responsibility |
|---|---|
| `Engine` | Start the runtime (asynchronously), create views, restack them, report capabilities and memory, shut down and wait for the browser to exit |
| `EngineView` | Navigate, post a message, visibility, bounds, scale, mouse and keyboard injection, focus, crash (for tests), detach/close |
| `EngineViewClient` | Implemented by the Host per view. Receives navigation decisions (allow/deny), request interception (respond/allow), page messages, load completion, process failures, cursor and blocked-action events |
| `EngineEvents` | Engine ready, engine lost (browser process died) |

The Host makes every security decision. The engine only applies them: it asks `on_engine_navigation` and `on_engine_request`, and serves the response it is given.

Two backends implement these interfaces:

| | WebView2 (`src/engine/webview2/`, built into `msix_ui.dll`) | CEF 150 (`src/engine/cef/`, optional `msix_ui_cef.dll`, B002) |
|---|---|---|
| Selected by | `RenderMode::window_composition` | `RenderMode::offscreen_frames` |
| Navigation policy | `NavigationStarting` / `FrameNavigationStarting` | `OnBeforeBrowse` |
| Request policy | `WebResourceRequested` (all source kinds) | `GetResourceRequestHandler` → `OnBeforeResourceLoad` (asynchronous, decided on the UI thread) → `GetResourceHandler` |
| Page messages | `WebMessageReceived` (top-level document) | `chrome.webview` shim in the main frame → process message `msix.post`; the browser checks `frame->IsMain()` and takes the URL from its own frame record |
| Output | DirectComposition visuals | `OnAcceleratedPaint` (shared texture) / `OnPaint` (CPU), plus popup layer → `FrameSink` |
| Process model | WebView2's own browser process | The application is CEF's browser process. It is started through CEF's bootstrap, and `run_engine_subprocess` runs the sub-processes. |

`msix_ui.dll` loads `msix_ui_cef.dll` from its own folder only when an off-screen Host is
created (`cef_loader.cpp`, ABI-checked), so WebView2 applications neither link nor ship
CEF (about 350 MB). Details: RENDERING_INPUT_CONTRACT.md.

## 4. Threading and lifetime

- **UI thread.** A `Host` lives on one STA thread with a Win32 message loop, which is the thread that owns `HostConfig::window`. Every `Host` method, every `HostEvents` callback and every `MethodHandler` runs on that thread.
- **Thread-safe entry points.** `Host::post()` and `Responder` are the only ones. A worker thread may call `responder.resolve(...)`; the answer is marshalled to the UI thread through a task queue (a message-only window with a coalesced wake message).
- **No re-entrant teardown.** Engine objects are never destroyed inside their own callbacks. `retire()` detaches a view immediately, so no more callbacks arrive, and releases it on the next message-loop turn. The integration tests found crashes without this, for example when a browser process died while one of its views was raising `ProcessFailed`.
- **Shutdown.** `Host::shutdown()`, which the destructor calls, closes every view and then pumps messages until the browser process has exited (up to 5 s), so the user-data folder is released.
- **Timer.** A 50 ms tick enforces request timeouts and the watchdog.
- **CEF.** CEF runs on the Host's UI thread with an external message pump, a message-only
  window that `OnScheduleMessagePumpWork` posts to.
  - Request decisions arrive on CEF's IO thread and are posted to the UI thread
    (`EngineConfig::post_ui`), so policy always runs on one thread.
  - CEF is process-global: one UI thread, one storage root, and one
    `shutdown_engine_process()` at exit. It cannot be restarted.
  - The window is optional in off-screen mode; the UI thread only has to pump messages.
- **Input snapshot.** `Host::input_snapshot()` is the only state readable from other threads.
  It is an immutable layout republished on the UI thread after every change.

## 5. View lifecycle

```
create_view ──► creating ──(controller created)──► loading ──(navigation completed, 2xx)──► ready
                   │                                  ▲    │                                 │
                   │                                  │    └─(entry page failed)──► failed   │
                   │                       reload/navigate                                     │
                   └──(engine/controller error)──► failed                                      │
ready ──(renderer exit / unresponsive / watchdog / too many violations)──► recovering ──► loading ...
recovering ──(restart budget spent)──► failed ──(Host::reload)──► recovering
any ──(close_view / ui.close)──► closed
```

- **Recovery budget.** `RecoveryPolicy::max_restarts` (3) per view within `window` (60 s). The browser process dying affects every view: the Host recreates the engine, then every view that still has budget left.
- **Watchdog.** `ping` every 2 s to `ready` views; no `pong` for 10 s means the page is recreated. This catches hung pages (an infinite loop in page script) that the engine does not report.
- **Bridge state on reset.** Pending requests fail with `view_reset` and subscriptions are dropped. The reloaded page subscribes again.

## 6. Rendering, render targets and capabilities

| `RenderMode` | Meaning | Backend |
|---|---|---|
| `window_composition` | Each view is a DirectComposition visual in a tree targeting `HostConfig::window` (topmost), above whatever the application renders into that window (D3D swap chain or GDI). Per view: bounds, rasterisation scale (DPI), visibility, z-order, transparent background. | WebView2 |
| `offscreen_frames` | Views render off-screen and deliver frames (shared D3D11 textures, or CPU BGRA) to a `FrameSink`, which the integration draws inside its own renderer. Pacing is optional (`external_begin_frame` / `begin_frame()`); `<select>` lists arrive as a separate popup layer. | CEF (B002) |

`Host::capabilities()` reports what the active engine can do, so integrations can check instead of assuming (bits in this order: `capability_bits()`):

| Capability | WebView2 | CEF | Notes |
|---|---|---|---|
| `window_composition` | yes | no | DirectComposition visual hosting |
| `offscreen_frames`, `shared_texture_frames` | no | yes | Frames valid only during `on_frame` (RENDERING_INPUT_CONTRACT §3) |
| `transparency` | yes | yes | Alpha 0 page background; premultiplied alpha. Pixel-tested on both engines. |
| `mouse_injection` | yes | yes | WebView2 `SendMouseInput`; CEF `SendMouse*Event` (DIP conversion, click counting) |
| `keyboard_injection` | yes | yes | WebView2 DevTools `Input.*`; CEF `SendKeyEvent` with derived scan codes; committed text on both |
| `ime_composition` | **no** | **no** | Committed text only; composition needs a native IME bridge |
| `per_view_process_isolation` | yes | yes | Each resource is its own site with its own renderer |
| `storage_partitions` | yes | yes | WebView2: in-private profile per partition. CEF: in-memory request context per partition. |

Cursor shapes reach the application as a stable `CursorShape` (`HostEvents::on_cursor_shape`) on both engines.

### 6.1 Supported now versus future runtime integration

| Feature | Status after B002 | Needs future runtime integration |
|---|---|---|
| Views over an application-owned window | WebView2 | — |
| Views inside an application's own D3D11 swap chain | CEF + `FrameSink`. Shown by the sandboxed `msix_ui_d3d11_demo`. | Game renderer adapter |
| UI in a separate sandboxed process | Contract agreed: RENDERING_INPUT_CONTRACT §8, C's UI_IPC_PROTOCOL 1.0. Isolation measured: UI_HOST_ISOLATION.md. | UI-host process and game-side channel (not implemented) |
| Input from a game's input system | `send_mouse`, `send_key`, `hit_test`, thread-safe `input_snapshot` | A game adapter |
| Game-driven frame pacing | `external_begin_frame` + `begin_frame()` (CEF) | Calling it from the game loop |
| Full-screen exclusive games | CEF off-screen frames | Game adapter |
| D3D12 games | — | 11on12 or a shared fence (C's P-3) |
| In-game IME (composition UI) | committed text only | Native IME bridge |

## 7. Input and focus model

The application owns OS input and forwards it; msix_ui never takes Win32 focus. This is exactly what an in-game integration has to do, so the same code works in both settings.

- **Mouse.** `hit_test(x, y)` returns the topmost visible, `ready`, input-enabled view under the point. The application converts to view coordinates and calls `send_mouse`. A `down` gives that view keyboard focus. Views with `input_enabled = false`, such as the HUD, are click-through. The demo host also does capture (button held), leave events and cursor shapes (`HostEvents::on_cursor`).
- **Keyboard.** `send_key` goes to the focused view. `key_event_from_win32()` translates `WM_KEYDOWN/UP/CHAR`, including surrogate pairs; `current_modifiers()` reads modifier state.
- **Focus.** One focused view at a time (`focus`, `clear_focus`, `focused_view`). The focused view gets focus emulation (WebView2) or `SetFocus` (CEF), so `document.hasFocus()` is true there and false elsewhere. Hiding the focused view clears focus. Pages may ask with `ui.focus` (permission `ui.focus`) once they are ready, visible and accept input; `HostEvents::on_focus_request` lets the application grant it later or not at all (a game that owns focus).
- **First frame.** Chromium drops input that arrives before a view's first frame is presented (there is no hit-test data yet). Tests wait for a painted frame. Applications rarely notice, because users act seconds after opening a view.

## 8. Content and origins

- **Origins.** Each resource is served from its own origin, `https://<resource-id>.invalid`. Two labels make every resource its own *site*: separate storage and cookies, a separate renderer process, and no shared cookie domain. `.invalid` (RFC 6761) never resolves, so a request that somehow escaped interception fails closed.
- **ContentProvider.** Every request to the view's own origin is answered by msix_ui from the application's `ContentProvider`, after path normalisation (UI_SECURITY.md §3). Responses carry a strict CSP and security headers.
- **Reserved path.** `/_msix/` on every origin serves the SDK, embedded in `msix_ui.dll`: `msix-ui.js`, `msix-ui.mjs` and `msix-ui.d.ts`.
- **Partitions.** `ViewConfig::partition`, for example the server's certificate fingerprint, selects a WebView2 profile. Profiles are in-private by default (`HostConfig::persistent_storage = false`), so nothing a page stores outlives the Host, and two servers' copies of the same resource never share storage.

## 9. Build and integration

### Standalone build (this workstream)

Requires Visual Studio 2022 Build Tools (MSVC, CMake ≥ 3.25, Ninja) and the WebView2 Runtime (part of Windows 11).

```bat
cd src\ui
..\..\scripts\msix.cmd cmake --preset ui-x64
..\..\scripts\msix.cmd cmake --build --preset ui-release
..\..\scripts\msix.cmd ctest --preset ui-release -j 3
..\..\build\ui-x64\bin\Release\msix_ui_demo_host.exe
```

(`scripts\msix.cmd` loads the MSVC environment; presets are read from the current directory.)

- **Presets.** `src/ui/CMakePresets.json` has `ui-x64` (configure), `ui-debug`/`ui-release` (build and test). The build tree is `build/ui-x64`.
- **First configure.** It downloads `microsoft.web.webview2.1.0.4370.26.nupkg` (9.8 MB) into `build/_downloads` and checks its SHA-256. For offline builds, set `MSIX_UI_WEBVIEW2_SDK_DIR` to an extracted package.
- **TypeScript check.** It needs `npm install` in `src/ui/sdk` once (TypeScript 7.0.2, dev-only). Without it, `ui.sdk.typecheck` is skipped.
- **Options.**
  - `MSIX_UI_BUILD_TESTS`, `MSIX_UI_BUILD_EXAMPLES`, `MSIX_UI_BUILD_BENCH` (all ON).
  - `MSIX_WARNINGS_AS_ERRORS` (ON when standalone).
  - Inside the MSix tree, `msix::compiler_options` is reused.

### Using msix_ui from an application

```cmake
find_package(msix_ui 0.1 CONFIG REQUIRED)
target_link_libraries(game_client PRIVATE msix::ui)
msix_ui_copy_runtime_dlls(game_client)     # copies msix_ui.dll
```

```cpp
#include <msix/ui/msix_ui.hpp>

msix::ui::HostConfig cfg;
cfg.window  = hwnd;                                              // UI thread's window
cfg.content = std::make_shared<msix::ui::DirectoryContentProvider>(L"ui");
auto host = msix::ui::Host::create(std::move(cfg), &events).value();
host->register_resource(msix::ui::parse_manifest_text(manifest_json).value());
msix::ui::MethodOptions opts;
opts.params = msix::ui::Schema::compile_text(R"({"type":"object","required":["amount"],
    "properties":{"amount":{"type":"integer","minimum":1}}})").value();
host->register_method("bank.deposit", opts, [&](auto& req, auto& params, msix::ui::Responder r) {
    if (!economy.deposit(req.partition, params.get_int("amount"))) return r.reject("insufficient_funds", "not enough cash");
    r.resolve(economy.wallet_json());
});
host->create_view({.resource_id = "bank", .bounds = {0, 0, 900, 600}});
// window procedure: forward mouse (hit_test + send_mouse) and keys (send_key)
```

- **Install.** `cmake --install build/ui-x64 --config Release --prefix <dir>` installs headers, `msix_ui.dll` + import library, the CMake package, the SDK (`share/msix_ui/sdk`) and the WebView2 SDK licence.
- **Example and test.** `examples/ui/external_consumer` is a complete minimal application. CTest `ui.consumer.install_build_run` builds it against the installed package only.
- **ABI.** The C++ API crosses the DLL boundary (`std::string`, `std::function`), like `msix_transport`. Consumers must use MSVC v143+ and the same CRT flavour (`/MD` for Release, `/MDd` for Debug, matching the package).

### Integrating into the MSix tree (coordination, not done on this branch)

- **Root build.** One root `CMakeLists.txt` hook: `option(MSIX_BUILD_UI "Build the client UI framework" ON)` + `if(MSIX_BUILD_UI AND WIN32) add_subdirectory(src/ui) endif()`. msix_ui then reuses `msix::compiler_options`.
- **Dependencies.** No vcpkg dependency is needed (the WebView2 SDK is fetched by `src/ui/cmake/WebView2Sdk.cmake`). If you prefer vcpkg, the `webview2` port can replace it behind the same `msix_ui::webview2_sdk` target.
- **Packaging.** Either a separate `msix-ui` ZIP or a `ui` component of the MSix package (WORKSTREAM_B.md).

## 10. Limits and defaults

| Setting | Default | Where |
|---|---|---|
| Message size, page → host | 64 KiB | `BridgeLimits::max_message_bytes` |
| Message size, host → page | 1 MiB | `max_outbound_bytes` |
| JSON depth / members / string | 32 / 4096 / 64 KiB | `ParseLimits`, `max_json_depth` |
| Rate | 200 msg/s, burst 400 | `messages_per_second`, `message_burst` |
| Pending requests / subscriptions | 64 / 128 per view | |
| Violations before reset | 64 in 10 s | `max_violations`, `violation_window` |
| Handler timeout | 10 s (max 60 s) | `MethodOptions::timeout`, `max_timeout` |
| Views per host | 16 | `HostConfig::max_views` |
| Load timeout | 30 s (a view stuck loading is recovered) | `HostConfig::load_timeout` |
| Network | none; only `HostConfig::network_origins` bypass the closed proxy | `network_origins` + `net.connect` |
| Recovery | 3 restarts per view per 60 s | `RecoveryPolicy` |
| Watchdog | ping 2 s, timeout 10 s | `WatchdogPolicy` |
| File size served by `DirectoryContentProvider` | 32 MiB | constructor |
