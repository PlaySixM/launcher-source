# MSix UI SDK: JavaScript and TypeScript API reference

SDK 0.1.0, bridge protocol 1. The SDK is served by the host at `/_msix/msix-ui.js`
(classic script, global `msix`) and `/_msix/msix-ui.mjs` (ES module). Types:
`msix-ui.d.ts` (global) and `msix-ui.d.mts` (module). Machine-readable protocol reference:
`src/ui/sdk/schemas/bridge-v1.json`. Guide: DEVELOPER_SDK.md; agent instructions:
`src/ui/sdk/AGENTS.md`.

```js
import msix, { request, on, once, onError, info, ui, script, createStore, dev,
               MsixError, version, protocol, hosted } from '/_msix/msix-ui.mjs';
```

## Properties

| Name | Type | Meaning |
|---|---|---|
| `msix.version` | `string` | SDK version (`"0.1.0"`) |
| `msix.protocol` | `number` | Bridge protocol (`1`) |
| `msix.hosted` | `boolean` | `true` inside a host; `false` in a normal browser (then use `msix.dev`) |
| `msix.MsixError` | class-like | `e instanceof msix.MsixError` identifies SDK errors |

## Errors: `MsixError`

Every promise rejects with an `MsixError`:

| Member | Type | Meaning |
|---|---|---|
| `name` | `'MsixError'` | |
| `code` | `string` | Stable code: a bridge code (`permission_denied`, `invalid_params`, `timeout`, …), an SDK code (`not_hosted`, `aborted`, `invalid_argument`, `invalid_state`) or an application code matching `[a-z][a-z0-9_-]{0,47}` (`insufficient_funds`, `invalid-argument`) |
| `message` | `string` | Human-readable; safe to show |
| `details` | `unknown` | Optional structured data, e.g. `{path, reason}` for `invalid_params`, `{bank: 120}` for an application refusal |
| `method` | `string \| null` | The method that failed |

Full code list with meanings: `bridge-v1.json` → `errors`, and DEVELOPER_SDK.md §6.

## `msix.request(method, params?, options?) → Promise<result>`

Calls a host application method (permission `app.call:<method>`).

| Argument | Rules |
|---|---|
| `method` | Dotted name, segments of `[A-Za-z0-9_-]`, ≤ 96 characters. Invalid names reject with `invalid_argument` without sending. |
| `params` | Any JSON value; validated by the method's schema on the host (`invalid_params` with `details.path`). Methods without a schema accept only nothing, `null` or `{}`. |
| `options.timeout` | Client-side timeout in ms (default 15 000; `Infinity` disables). The host has its own handler timeout (10 s default). |
| `options.signal` | An `AbortSignal`; aborting rejects with `aborted` (the host may still run the handler). |

At most 64 requests may be pending per page (`too_many_pending`); messages are limited to
64 KiB and 200/s (burst 400).

```ts
const w = await msix.request('bank.deposit', { amount: 100 });
const ac = new AbortController();
msix.request('slow.report', {}, { timeout: 30_000, signal: ac.signal });
```

## `msix.on(event, handler) → Unsubscribe` / `msix.once(event, handler) → Unsubscribe`

Subscribes to an application event (permission `app.events:<event>`). `handler(data, meta)`
with `meta = {event, source: 'app'}`. Throws `invalid_argument` synchronously for a bad
event name or a non-function handler.

The returned function unsubscribes; its `ready` promise settles when the host accepted (or
refused, `permission_denied`) the subscription. Events are delivered only after `ready` and
are **never replayed**: request the current state after subscribing. `once` unsubscribes
after the first delivery.

```js
const off = msix.on('wallet.changed', (w) => render(w));
await off.ready;
off();
```

## `msix.onError(handler) → () => void`

Receives errors the host reported without a request: `rate_limited`, malformed-message
notices, refused subscriptions. Returns an unsubscribe function.

## `msix.info() → Promise<Info>`

`{resource, view, protocol, permissions}`: the resource id, the view's name, the protocol
and the permissions actually **granted** (which may be fewer than requested).

## `msix.ui`

| Function | Permission | Result | Notes |
|---|---|---|---|
| `ui.close()` | none | `null` | Closes this view on the next message-loop turn |
| `ui.focus()` | `ui.focus` | `null` | Takes keyboard focus. Refused with `unavailable` unless the view is ready, visible and accepts input: retry briefly after start-up (templates: `takeFocus()`) |
| `ui.open(view, params?)` | `ui.open:<view>` | `{view: number}` | Another view of the same resource and partition, if the host application agrees; `unavailable` otherwise |

## `msix.script`

| Function | Permission | Notes |
|---|---|---|
| `script.call(fn, ...args) → Promise` | `script.call:<fn>` | Runs a scripting-runtime function with up to 64 arguments. Gameplay services take one map: `script.call('property.purchase', {character_id, property_id, payment, request_key})`. Rejects with the runtime's own codes (`invalid-argument`, `not-found`, …) or `unavailable` when no runtime is attached. |
| `script.on(event, handler) → Unsubscribe` | `script.events:<event>` | Like `msix.on`, for script-source events (`meta.source === 'script'`). Gameplay events carry `v: 1`. |

## `msix.createStore(initial) → Store`

A tiny observable store, usable with or without a framework.

| Method | Meaning |
|---|---|
| `get()` | Current state (do not mutate) |
| `set(patch \| (state) => patch)` | Shallow-merges and notifies; returns the new state |
| `subscribe((next, prev) => void) → () => void` | Listener errors are caught and reported to the console |

## `msix.dev` (outside a host only)

| Function | Meaning |
|---|---|
| `dev.mock({method: (params) => result})` | Answers requests locally; a handler may return a value or a promise. A thrown error rejects the call as is, so give it a `code` property to imitate a server refusal. Mock `script.call` as `({function, args}) => …`. |
| `dev.emit(event, data?, source = 'app')` | Delivers an event to local handlers |

Both throw `invalid_state` inside a host.

## TypeScript

Augment the interfaces to type your server's API:

```ts
declare global {
  namespace MsixUI {
    interface Methods {
      'bank.deposit': { params: { amount: number }; result: { cash: number; bank: number } };
    }
    interface Events { 'wallet.changed': { cash: number; bank: number } }
    interface ScriptFunctions {
      'property.purchase': {
        args: [{ character_id: string; property_id: string; payment: 'cash' | 'bank'; request_key?: string }];
        result: { property: unknown; wallet: { cash: number; bank: number } };
      };
    }
    interface ScriptEvents { 'gameplay.property.purchased': { v: 1; property_id: string; price: number } }
  }
}
```

Unlisted names still work, typed `unknown`. Module users import types from
`msix-ui.d.mts`; the SDK's own type tests are `src/ui/sdk/tests/typecheck*.ts`.

## Engines

The same SDK runs on both backends; pages cannot tell them apart except through
performance:

| | WebView2 (window composition) | CEF (off-screen frames) |
|---|---|---|
| Transport | `chrome.webview.postMessage` | The same API, provided by msix_ui's shim in the top-level document |
| Page sandbox | WebView2 renderer sandbox | Chromium renderer sandbox (Untrusted integrity), started through CEF's bootstrap |
| Storage | In-memory per resource and partition unless the host enables persistence | Same |
