# MSix UI bridge protocol (version 1)

How a UI page and the native host talk. The JavaScript SDK (`msix-ui.js`, DEVELOPER_SDK.md) implements the page side. The native side is `BridgeSession` (`src/ui/src/core/bridge_session.cpp`), one per view. This document is the contract between the two; anything not described here is rejected.

## 1. Transport

| Direction | Mechanism (WebView2 backend) | Payload |
|---|---|---|
| Page → host | `chrome.webview.postMessage(string)` | A **string** containing one JSON object, UTF-8 after conversion. Non-string values are rejected. |
| Host → page | `PostWebMessageAsJson` | One JSON object, delivered as `event.data` of a `message` event on `chrome.webview` |

The CEF backend gives pages the same `chrome.webview` API. msix_ui's shim is installed in
the **top-level document only**, and travels over CEF process messages:
- **Page → host:** `msix.post`. The browser process checks the frame is the main frame and
  takes the origin from its own record of the frame's URL, not from the message.
- **Host → page:** `msix.deliver`.

Message rules and limits are identical on both engines.

- Only the view's top-level document can send. Messages whose sender document is not on the view's own origin (`https://<resource>.invalid`) are dropped and counted as violations. msix_ui listens only to `CoreWebView2::WebMessageReceived` (the top-level document). In WebView2, iframe messages are raised on per-frame `CoreWebView2Frame` events, and msix_ui never subscribes to those. Iframes can only show content from their own resource anyway (UI_SECURITY.md §3).
- Messages are processed in arrival order on the host's UI thread.
- Responses may arrive in any order, because handlers can answer asynchronously.

## 2. Envelope

Every message is a JSON object with these members:

| Member | Required | Meaning |
|---|---|---|
| `v` | yes | Protocol version: integer `1` |
| `type` | yes | `request`, `response`, `event`, `protocol_error`, `ping`, `pong` |

No other members are allowed except those listed per type. A request with an unknown member is answered with `bad_message`; any other message with one is a violation.

## 3. Page → host messages

### 3.1 `request`

```json
{"v":1,"type":"request","id":"r17","method":"bank.transfer","params":{"to":"p-1041","amount":250}}
```

| Member | Rules |
|---|---|
| `id` | String, 1–64 characters from `[A-Za-z0-9_.:-]`. Unique among the page's **pending** requests; it may be reused after the response arrives. |
| `method` | Dotted name. Segments are `[A-Za-z0-9_-]`, 96 characters at most. |
| `params` | Optional. Any JSON value, validated against the method's schema. |

### 3.2 `pong`

```json
{"v":1,"type":"pong","seq":42}
```

The answer to a host `ping`. It is sent by the bootstrap script the host injects into every top-level document, so pages do not need the SDK for this.

## 4. Host → page messages

### 4.1 `response`

```json
{"v":1,"type":"response","id":"r17","ok":true,"result":{"bank":41650,"to":"Sam Okafor"}}
{"v":1,"type":"response","id":"r18","ok":false,"error":{"code":"insufficient_funds","message":"not enough money in the account","details":{"bank":120}}}
```

Every accepted request gets exactly one response:

- **success**: `ok` is `true`, with a `result`;
- **error**: `ok` is `false`, with `error.code`, `error.message` and an optional `error.details`.

### 4.2 `event`

```json
{"v":1,"type":"event","source":"app","event":"wallet.changed","data":{"cash":2400,"bank":41650}}
```

- `source` is `app` (emitted by the host application) or `script` (emitted by the scripting runtime).
- An event is delivered only to pages that subscribed to it (§5.1) and are still allowed to receive it.
- Events are not queued for pages that have not subscribed yet. A page that loads after an event was emitted must ask for the current state; the demo pages do this with `wallet.get` and `hud.snapshot`.

### 4.3 `protocol_error`

```json
{"v":1,"type":"protocol_error","error":{"code":"rate_limited","message":"message rate limit exceeded"}}
```

Sent when a message cannot be answered as a request: it was unparseable, had no usable id, or was rejected by the rate limiter. These notices are themselves throttled to one per 250 ms per view.

### 4.4 `ping`

```json
{"v":1,"type":"ping","seq":42}
```

The host's liveness heartbeat. It is answered by the bootstrap script (§3.2).

## 5. Built-in methods

The `ui.*` and `script.call` methods are implemented by msix_ui itself. Applications cannot register methods in the `ui.`, `script.` or `msix.` namespaces.

| Method | Params | Permission | Result |
|---|---|---|---|
| `ui.subscribe` | `{"event": name, "source"?: "app"\|"script"}` (default `app`) | `app.events:<event>` or `script.events:<event>` | `{"event", "source", "subscribed": true}` |
| `ui.unsubscribe` | same as `ui.subscribe` | none | `{"event", "source", "subscribed": false}` |
| `ui.info` | none | none | `{"resource", "view", "protocol": 1, "permissions": [...]}` |
| `ui.close` | none | none (a page may always close itself) | `null`; the view closes on the next message-loop turn |
| `ui.open` | `{"view": name, "params"?: any}` | `ui.open:<view>` | `{"view": <id>}` if the host application agreed (`HostEvents::on_open_request`) |
| `ui.focus` | none | `ui.focus` | `null` |
| `script.call` | `{"function": name, "args"?: [...]}` (at most 64 arguments) | `script.call:<function>` | Whatever the scripting runtime returns |

`ui.open` always opens a view of the **requesting** resource in the **same** partition, whatever the application's `ViewConfig` says. Pages cannot open other resources.

### 5.1 Subscriptions

- A subscription lasts until `ui.unsubscribe`, page navigation or reload, or a view reset (browser failure recovery).
- Each view may hold up to `BridgeLimits::max_subscriptions` subscriptions (128 by default).

## 6. Error codes

### 6.1 Codes produced by the bridge

| Code | When |
|---|---|
| `bad_message` | Not JSON, not an object, unexpected members, bad id or method name, non-string or invalid-UTF-16 message |
| `unsupported_version` | `v` is not `1` |
| `too_large` | Message over `max_message_bytes` (64 KiB), or a response over `max_outbound_bytes` (1 MiB) |
| `rate_limited` | Token bucket empty: `messages_per_second` 200, burst 400 |
| `too_many_pending` | More than `max_pending_requests` (64) unanswered requests, or too many subscriptions |
| `duplicate_id` | `id` equals a pending request's id |
| `unknown_method` | No such method |
| `permission_denied` | The resource lacks the permission |
| `invalid_params` | Schema validation failed. `details` = `{"path": "/amount", "reason": "must be >= 1"}` |
| `timeout` | The handler did not answer within its timeout (10 s by default, at most 60 s) |
| `handler_failed` | The handler threw, dropped the responder, or used an invalid error code. Exception text is never forwarded. |
| `unavailable` | No scripting runtime attached, the host refused `ui.open`, or a focus/open failure |
| `view_reset` | The page was replaced (navigation, reload, failure recovery) while the request was pending |

### 6.2 Codes produced by the SDK only

| Code | When |
|---|---|
| `not_hosted` | The page is not inside a host |
| `aborted` | `AbortSignal` fired |
| `timeout` | The SDK's own guard, 15 s by default |
| `invalid_argument` | Bad method or event name, detected locally |

### 6.3 Application codes

Handlers may reject with their own codes, matching `[a-z][a-z0-9_-]{0,47}`; for example `insufficient_funds`, `already_owned`, `invalid_name`, or the scripting runtime's `invalid-argument`. Codes that do not match are replaced by `handler_failed`, so a handler cannot inject arbitrary strings into the page's error handling.

## 7. Validation order

For each page message, the host checks, in this order:

1. **Rate.** A token bucket is checked before any parsing, so floods cost almost nothing.
2. **Size**, in UTF-8 bytes.
3. **Strict JSON.** RFC 8259 with depth ≤ 32, no duplicate keys, valid UTF-8, no lone surrogates and no NaN.
4. **Envelope:** `v`, `type`, allowed members.
5. **Request shape:** `id`, `method`, pending limit, duplicate id.
6. **Method lookup** → `unknown_method`.
7. **Permission** → `permission_denied`. This is checked before params, so params of forbidden methods are never examined.
8. **Schema** → `invalid_params`. Methods without a schema accept only absent, `null` or `{}` params.
9. **Handler.**

Failures at steps 1–4 are violations. When more than `max_violations` (64) occur within `violation_window` (10 s), the view is reset: it reloads and its pending requests fail with `view_reset`. Repeated resets use up the recovery budget, after which the view stays `failed`.

## 8. Timeouts and liveness

- Handler timeouts are enforced by the host every 50 ms. A late `resolve()` returns `false` and sends nothing.
- The SDK has an independent 15 s guard per request, so a page never waits forever, even if its view is reset.
- Heartbeat: for `ready` views the host sends `ping` every 2 s. No `pong` for 10 s (`WatchdogPolicy`) means the page is hung, and the view is recreated.

## 9. Versioning

- `v` is checked on every message.
- Incompatible changes get a new version number. A host may later accept several versions; version 1 hosts reject everything else with `unsupported_version`.
- Additive changes within version 1 are new built-in methods, new error codes and new optional members in **host → page** messages. The SDK ignores unknown members of host messages. Page → host messages stay strict.

## 10. Example session

```text
page → {"v":1,"type":"request","id":"r1","method":"ui.subscribe","params":{"event":"wallet.changed","source":"app"}}
host → {"v":1,"type":"response","id":"r1","ok":true,"result":{"event":"wallet.changed","source":"app","subscribed":true}}
page → {"v":1,"type":"request","id":"r2","method":"dealership.purchase","params":{"model":"pip","payment":"bank"}}
host → {"v":1,"type":"event","source":"app","event":"wallet.changed","data":{"cash":2500,"bank":41800}}
host → {"v":1,"type":"response","id":"r2","ok":true,"result":{"model":"pip","plate":"MSX 690","wallet":{"cash":2500,"bank":41800}}}
host → {"v":1,"type":"ping","seq":12}
page → {"v":1,"type":"pong","seq":12}
```
