# MSix UI security model

msix_ui renders interfaces written by community server operators and downloaded by players from servers they do not control. **UI content is untrusted.** The design goal: a malicious or buggy interface can do no more than its granted permissions allow. Through those permissions it can only reach methods the host application chose to expose, and their handlers validate everything again.

## 1. Trust boundaries

| Party | Trust | Can do |
|---|---|---|
| Host application (game client, demo host) | Trusted | Registers resources and methods, decides permissions, owns state |
| Scripting runtime (adapter) | Trusted (its scripts are server code, sandboxed by the scripting workstream) | Answers `script.call`, emits script events |
| UI resource (HTML/CSS/JS) | **Untrusted** | Render inside its view; send bridge messages; load its own resource's files |
| Other UI resources | Untrusted, and mutually isolated | Nothing across resources |
| Network | Untrusted, denied by default | — |

The boundary sits between the browser engine (renderer processes running page code) and the Host core. Everything that crosses it is checked by engine-neutral code with unit tests: bridge messages, requests for files, navigations, permission prompts.

## 2. Threats considered

| Threat | Example | Mitigation (§) |
|---|---|---|
| Unauthorised native invocation | Page calls `bank.transfer` without a grant; calls a method that does not exist; tries `eval` on host objects | §4, §5 |
| Malformed or hostile messages | Deep JSON, duplicate keys, lone surrogates, 10 MB strings, floods | §5 |
| Forged authority | Page claims to be another resource or view; forges a dialog id; sends `ok:true` itself | §5.3 |
| Escape to the filesystem | `fetch('/../../Windows/win.ini')`, `%2e%2e`, `file://`, ADS, device names, junctions | §3 |
| Network exfiltration / C2 | `fetch`, XHR, WebSocket, WebRTC, beacons, prefetch, images to remote hosts | §6 |
| Cross-resource attacks | Read another resource's files, storage, cookies; script another view; open another resource's UI | §3, §7 |
| Cross-server data leakage | Server A's inventory UI reads what server B's UI stored | §7 |
| Navigation hijack / phishing | Navigate the view to a look-alike login page | §6 |
| Browser features abuse | Pop-ups, downloads, camera/mic/geolocation prompts, external protocol launch, auth dialogs, `alert()` storms | §6 |
| Resource exhaustion | Infinite loop, memory bloat, message floods, spawning views | §8 |
| Native-side bugs reachable from pages | Exceptions leaking text; handlers forgetting to answer | §5.2 |

## 3. Origin, content and path isolation

- **One origin per resource.** `https://<id>.invalid`, where `<id>` is a validated DNS label (`[a-z0-9-]`, 1–40 characters, no leading or trailing `-`, no `--`, so no punycode). Each resource is its own site, so it gets its own storage, cookie jar and renderer process.
- **Every request is intercepted.** `AddWebResourceRequestedFilterWithRequestSourceKinds("*", ALL, ALL)` covers documents, subresources, iframes, service workers and shared workers. The engine-neutral `classify_request` decides:
  - own origin → served from the `ContentProvider` (GET/HEAD only, otherwise 405);
  - `/_msix/…` → embedded SDK;
  - another resource's origin → **403** + `request_blocked` event;
  - any other host → **403** unless `net.connect:<origin>` was granted (§6);
  - `http:`, `ws:`, `file:`, `ftp:` and unknown schemes → 403;
  - `data:`, `blob:` and `about:` are handled inside the engine and never touch the network.
- **Path normalisation** (`normalise_resource_path`, unit-tested with 26 hostile cases) runs before any provider sees a path. It rejects:
  - `.`/`..` segments;
  - encoded separators and dots (`%2f`, `%5c`, `%2e`) **before** decoding;
  - NUL and control characters;
  - `\`, `:` (drive letters, `::$DATA` streams), `*?"<>|`;
  - Windows device names (`CON`, `NUL`, `COM1`…`LPT9`, with or without extension);
  - trailing dots and spaces;
  - paths over 1024 characters.
- **`DirectoryContentProvider` re-checks after resolving links.** The canonical path must stay inside `<root>/<resource>`; a junction pointing elsewhere is refused (tested). It serves regular files only, up to 32 MiB.
- **MIME types come from an allow-list**; everything else is `application/octet-stream`, with `X-Content-Type-Options: nosniff`. `.ts` sources are never served as script.

## 4. Permission-based native access

Pages can reach exactly three kinds of native code:

1. **Methods the application registered**, each with a required permission (default `app.call:<method>`), an optional JSON schema and a timeout.
2. **The scripting runtime**, through `script.call` (permission `script.call:<function>`). The runtime receives only the function name and a JSON array of arguments, never raw page messages.
3. **msix_ui built-ins** (`ui.*`), which act only on the requesting view or its own resource.

msix_ui never uses `AddHostObjectToScript`, and `AreHostObjectsAllowed` is false (tested: `chrome.webview.hostObjects` is unreachable). No API evaluates page-supplied code natively.

### 4.1 Provisional permission namespace

Format: `<capability>[:<scope>]`.

- **Capability.** A lowercase dotted name.
- **Scope.** Dotted segments of `[A-Za-z0-9_-]`. In grants, the last segment may be `*` (`bank.*`), or the whole scope may be `*`.
- **Matching.** `bank.*` matches `bank.transfer` and `bank.account.list`, but not `bank` or `banking.x`. Required permissions never contain wildcards. Unknown capabilities are rejected when a manifest is parsed.

| Capability | Scope | Grants |
|---|---|---|
| `app.call` | method name | Call an application method |
| `app.events` | event name | Subscribe to an application event |
| `script.call` | function name | Call a scripting-runtime function |
| `script.events` | event name | Subscribe to a scripting-runtime event |
| `ui.open` | view name | Ask the application to open another view **of the same resource** |
| `ui.focus` | — | Take keyboard focus programmatically |
| `net.connect` | `https://host[:port]` or `wss://…` origin, exact | Network access to that origin (also added to CSP `connect-src`) |
| `content.inline-scripts` | — | CSP `'unsafe-inline'` for scripts (only the page's own behaviour changes) |
| `content.eval` | — | CSP `'unsafe-eval'` |

### 4.2 Granting

- A resource **requests** permissions in its manifest (`manifest.json`, see `manifest.hpp`).
- The application **grants** a subset with `HostConfig::permission_policy(manifest, permission)`. Applications should supply their own policy. The **default policy** grants namespaced permissions (`app.call:bank.*`) but refuses `net.connect`, `content.inline-scripts`, `content.eval` and whole-capability grants (`app.call:*`, `script.call:*`, …), so a manifest cannot give itself every method. `net.connect` is additionally granted only for origins listed in `HostConfig::network_origins` (§6).
- Grants are fixed when the resource is registered; `granted_permissions()` returns them.
- **Server-side checks are still required.** A grant allows a call; it does not make the call's arguments trustworthy. Handlers still validate business rules: the demo's server refuses forged dialog ids, unaffordable purchases and invalid names even from fully permitted pages.

### 4.3 Integration requirements (coordination)

This namespace is **msix_ui's own** until a shared contract exists. It imposes nothing on the transport, scripting or resource components. To integrate:

- **The resource system** must deliver, per UI resource: a stable resource id (DNS-label form), the entry path, the requested permissions in this syntax (or a mapping), and file access through a `ContentProvider` implementation.
- **Server identity** (the pinned certificate fingerprint from signed discovery) should be passed as `ViewConfig::partition`, so storage is separated per server.
- **The scripting runtime** implements `ScriptBridge`. Script functions callable from UIs should be namespaced (`jobs.*`) so that grants can be scoped.
- **A shared vocabulary**, if adopted, should keep the `<capability>:<scope>` shape. msix_ui can then map shared names to its capabilities in `parse_permission` without changing pages.

## 5. Bridge hardening

### 5.1 Malformed input

Validation order and limits are in BRIDGE_PROTOCOL.md §7. The JSON parser is strict RFC 8259 and rejects:

- comments, trailing commas, NaN/Infinity and leading zeros;
- duplicate keys, which would otherwise be ambiguous between validators and handlers;
- invalid UTF-8 (overlongs, surrogates, values above U+10FFFF);
- unpaired surrogate escapes;
- control characters in strings;
- input beyond its limits: depth 32, 4096 members, 64 KiB strings.

Page strings that are not valid UTF-16 are rejected before parsing. The schema subset rejects unknown keywords when it is compiled, so typos fail at registration. `pattern` is deliberately unsupported, to avoid backtracking-regex denial of service on untrusted input.

### 5.2 Handler isolation

- Handler exceptions are caught; the page gets `handler_failed` without the exception text.
- A dropped `Responder` answers `handler_failed`, so pages never hang.
- Late answers after a timeout are discarded.
- Application error codes are restricted to `[a-z][a-z0-9_-]{0,47}`; anything else becomes `handler_failed`.

### 5.3 Identity

- `RequestInfo` (view, resource, view name, partition) comes from the Host's own records, never from the message. A page cannot claim to be another resource.
- Messages from documents not on the view's own origin are dropped.
- Only responses produced by the session reach the page. A page that fakes a response object talks only to itself.

## 6. Network, navigation and browser features

| Feature | Control | Tested |
|---|---|---|
| fetch / XHR / images / scripts to other hosts | Request interception → 403, plus CSP `default-src 'self'`, `connect-src 'self' [granted origins]`, plus the closed proxy below | `network_is_denied_by_default`, `cross_resource_requests_are_blocked` |
| WebSocket / WebTransport | Not interceptable in WebView2 (WebView2Feedback #4303), so blocked by CSP `connect-src` | `network_is_denied_by_default` (wss) |
| WebRTC and anything else interception cannot see | **Closed proxy.** The browser runs with `--proxy-server=http://127.0.0.1:9 --proxy-bypass-list=<-loopback>`, so every connection msix_ui does not answer itself goes to a closed local port. That includes loopback and WebRTC TURN over TCP, which reached a test TURN server before this change. Only `HostConfig::network_origins` bypass it. Also `--force-webrtc-ip-handling-policy=disable_non_proxied_udp` (no UDP). | `webrtc_gathers_no_network_candidates`, `webrtc_cannot_reach_a_turn_server_over_tcp` (loopback; LAN address via `MSIX_UI_TEST_LAN_IP`) |
| Service workers | Registration scripts (`Service-Worker:` request header) are refused, so no worker can answer navigations with CSP-less responses | `service_worker_registration_is_refused` |
| Views being torn down | A detached view (after `ui.close`, a reset or a failure) refuses every request, navigation, pop-up, permission, download, external launch and authentication prompt until it is released, and its page is stopped | code review (race) |
| Top-level and frame navigation | Only the view's own origin (frames may also use `about:blank`/`about:srcdoc`); otherwise cancelled + `navigation_blocked` event. `file:` and `data:` top-level navigations are refused by Chromium itself. | `navigation_away_is_blocked` |
| New windows / `window.open` | `NewWindowRequested` → handled, no window | `network_is_denied_by_default` |
| Downloads | `DownloadStarting` → cancelled | — |
| Camera, microphone, geolocation, notifications, clipboard read… | `PermissionRequested` → deny, plus `Permissions-Policy` header | `dangerous_page_features_are_disabled` (geolocation) |
| External protocols (`mailto:`, custom URI schemes) | `LaunchingExternalUriScheme` → cancel | — |
| HTTP auth dialogs | `BasicAuthenticationRequested` → cancel | — |
| `alert`/`confirm`/`prompt` | Default dialogs disabled; not accepted (returns false/null immediately) | `dangerous_page_features_are_disabled` |
| Inline script / eval | CSP `script-src 'self'` unless `content.*` granted | `dangerous_page_features_are_disabled`, `content_permissions_relax_csp_only_when_granted` |
| DevTools, context menus, accelerator keys, zoom, pinch, swipe, autofill, password saving, status bar, SmartScreen calls | Off (DevTools and context menus only with `HostConfig::developer_tools`) | — |
| Framing by others | CSP `frame-ancestors 'self'`, COOP/CORP same-origin | — |

## 7. Cross-resource and cross-server isolation

| Separation | How | Tested |
|---|---|---|
| Resources | Distinct sites: no shared storage or cookies (`Domain=invalid` cookies are rejected), separate renderer processes, cross-origin requests blocked with 403 | `storage_is_isolated_between_resources_and_partitions`, `cross_resource_requests_are_blocked` |
| Views of different resources | Communicate only through the application (events are addressed by the host; there is no page-to-page channel). `ui.open` can open only the requester's own resource. | `ui_open_creates_view_of_same_resource` |
| Servers (partitions) | One WebView2 profile per `ViewConfig::partition`, in-private by default | `storage_is_isolated_between_resources_and_partitions` |
| Events | Delivered only to subscribed views holding `app.events:`/`script.events:`. `EventTarget` narrows by resource, partition or view. | `multiple_independent_views`, `bridge_subscriptions_require_permission` |

## 8. Process lifecycle and resource limits

| Risk | Control | Tested |
|---|---|---|
| Hung page (infinite loop) | Heartbeat watchdog for visible `ready` views (no pong for 10 s → recreate); `load_timeout` (30 s) for pages that hang while loading; `RENDER_PROCESS_UNRESPONSIVE` also handled. Hidden views are not watched (throttled pages answer late). | `hung_page_is_recovered_by_watchdog`, `a_page_hanging_while_loading_is_recovered`, `hidden_views_are_not_mistaken_for_hung_pages` |
| Message floods and huge messages | Token bucket; violation budget → view reset; messages longer than the size limit are refused before UTF-16 → UTF-8 conversion; JSON duplicate-key check is linear | `message_flood_triggers_rate_limit_and_reset`, `huge_messages_are_refused_before_conversion` |
| Focus theft | A page may take keyboard focus (`ui.focus`) only while its view is ready, visible and input-enabled | `hidden_or_input_disabled_views_cannot_take_focus` |
| Crashing the host | Invalid paths, provider exceptions and any exception in an engine callback become refusals (400/403/500), never crashes | `bad_paths_and_provider_exceptions_do_not_crash_the_host` |
| Hung page (infinite loop) | Heartbeat watchdog (no pong for 10 s → recreate); `RENDER_PROCESS_UNRESPONSIVE` also handled | `hung_page_is_recovered_by_watchdog` |
| Message floods | Token bucket; violation budget → view reset | `message_flood_triggers_rate_limit_and_reset` |
| Too many views | `max_views` (16); pages can only *ask* for views (`ui.open` with permission, application decides) | `create_view_validates_config` |
| Memory of hidden views | `MemoryUsageTargetLevel = LOW` when hidden | — |
| Leaks across create/close cycles | 20-cycle test checks handles and renderer processes | `repeated_create_and_close_releases_resources` |

## 9. Residual risks and limitations

1. **Browser flags as security controls.** The WebRTC policy and the closed proxy are Chromium command-line switches, which Microsoft does not support for production use (BROWSER_RESEARCH.md §2). Tests verify both against the installed runtime, so a runtime change that breaks them would show up as a failing test, not go unnoticed.
2. **DNS prefetch and preconnect** to hosts named in page markup are not covered by request interception. With a fixed proxy, Chromium normally leaves name resolution to the proxy, but this was not measured. Audit open item.
3. **The browser engine itself.** A renderer exploit escapes the page sandbox into the WebView2 renderer sandbox. That is Microsoft's boundary; the Evergreen runtime patches it automatically. msix_ui adds no native attack surface to the renderer.
4. **`keep_active_when_occluded`** uses Chromium feature flags (`--disable-features=CalculateNativeWinOcclusion`), like the WebRTC flag. It is opt-in, for tests and special hosts.
5. **`WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS`** (environment variable) can override msix_ui's browser arguments. Anyone able to set the game's environment already controls the process.
6. **Storage persistence.** With `persistent_storage = true`, pages can keep data between sessions, per partition and per resource. That is intended for "remember my settings", not secrets.
7. **Application handlers are the real security boundary for business rules.** msix_ui guarantees who is calling and in what shape; it cannot know whether a purchase is fair.
8. **The permission namespace is provisional**, pending a shared contract (§4.3).
9. **WebView2 native dialogs.** `<input type=file>` (after a click) and `window.print()` open WebView2's own windows. WebView2 offers no event to refuse the file picker. The CEF backend refuses both (§10).
10. **WebView2 proxy bypass list** is process-wide: it holds every origin in `HostConfig::network_origins`. Request interception and CSP still apply per resource; only a compromised renderer could use another resource's origin over a channel interception cannot see (WebSocket). The CEF backend scopes the bypass list per resource (§10).

## 10. CEF off-screen backend (B002)

The CEF backend applies the same Host policy: every navigation, request, message and
permission decision is the Host's. Controls specific to CEF:

| Area | Control | Tested (both suites run the same 53 integration tests) |
|---|---|---|
| Renderer sandbox | The application starts through CEF's bootstrap and calls `run_engine_subprocess(sandbox_info)` first. The Host refuses CEF without sandbox info unless `HostConfig::allow_unsandboxed_engine` is set. Renderers and the storage service run at Untrusted integrity, the GPU process at Low. | `cef_renderers_run_in_the_sandbox` (checks every child process by type), `ui.demo.cef.selftest` |
| Command line | `command_line_args_disabled`: switches on the process command line cannot weaken the configuration. The backstop switches are set in code (WebRTC policy, no component updates, no background networking, no extensions). | — |
| Network | One request context per partition and set of granted origins: `proxy = fixed_servers 127.0.0.1:9`, bypass only `<-loopback>` plus the origins **those resources** were granted (`net.connect`), WebRTC `disable_non_proxied_udp`, printing off. If a preference cannot be set the context fails closed (all requests refused). Every view request goes through `OnBeforeResourceLoad` → Host decision; requests no view handled (service or shared workers) are refused by the context. External protocols are never launched. | `network_is_denied_by_default`, `webrtc_*`, `cross_resource_requests_are_blocked`, `service_worker_registration_is_refused` |
| Bridge | The `chrome.webview` shim is installed in the **main frame only**. The browser process accepts `msix.post` only from the main frame and takes the origin from its own record of that frame, never from the message. Size is checked before UTF-16 → UTF-8 conversion. | `huge_messages_are_refused_before_conversion`, `invalid_messages_are_rejected_and_page_survives`, the bridge tests |
| Popups, downloads, permissions, dialogs, auth | `OnBeforePopup` → no window; `CanDownload` → no; media and permission prompts → deny; JS dialogs suppressed; file pickers cancelled (`OnFileDialog`); client-certificate picker never shown; printing disabled; `GetAuthCredentials` → cancel; context menu cleared (unless developer tools) | `dangerous_page_features_are_disabled`, `navigation_away_is_blocked`, `cef_native_dialogs_are_refused` |
| Detached views | `ViewClient::detach()` nulls the owner, so every later callback refuses (403, cancel) and never reaches a destroyed view. Browsers close asynchronously, and shutdown waits for `OnBeforeClose`. | `repeated_create_and_close_releases_resources`, recovery tests |
| Storage | Partitions are in-memory request contexts; page data never reaches disk. The process-wide root is removed at `shutdown_engine_process`. A few Chromium-internal files stay locked until exit and are swept at next start. | `storage_is_isolated_between_resources_and_partitions` (scans the folder for stored values), check in `tests/cef_main.cpp` |
| Frames | Shared texture handles are valid only during `on_frame`; consumers copy them. Popup frames are a separate layer and never replace the view's frame. | `composition_order_and_transparency_are_rendered`, `cef_select_popup_is_a_separate_layer` |

**Residual risks (CEF):**
1. **Network service unsandboxed** at the application's integrity in the normal layout (CEF
   150 does not enable Chromium's network-service sandbox). Pages cannot reach the network
   with the default settings, but a network-service exploit would run at the host's level.
2. **CEF's sandbox cannot run inside an AppContainer or at Low integrity**
   (UI_HOST_ISOLATION.md). A game must choose between:
   - per-renderer sandboxing in a Medium UI-host, which does not meet the runtime's P-1;
   - an AppContainer UI-host with CEF's sandbox off. All pages in one UI-host then share
     one container, so one UI-host means one trust domain.
3. **Updates.** CEF is not evergreen. Every Chromium security fix needs a rebuilt and
   redistributed CEF, and the bootstrap must be replaced together with `libcef.dll`.
4. **Plugin loading.** `msix_ui_cef.dll` is loaded only from `msix_ui.dll`'s own folder,
   with a restricted DLL search path. Anyone who can write that folder already controls the
   application.
5. **Low-integrity persistent storage.** At Low integrity the default persistent folder is
   in `LocalLow`, which other Low-integrity processes of the same user can read and write.
   Use persistent storage only in an AppContainer UI-host, whose folder is private to the
   container.

An independent review found no critical or high problems here; the medium ones are fixed.
