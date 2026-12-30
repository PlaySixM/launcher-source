# MSix UI developer guide and SDK reference

For community developers building interfaces (HUDs, inventories, shops, menus, dialogs) for MSix servers with ordinary web technology: HTML, CSS, JavaScript or TypeScript, with any framework or none.

| Document | Use it for |
|---|---|
| This guide | Concepts, rules, permissions, frameworks, checklist |
| [SDK_API_REFERENCE.md](SDK_API_REFERENCE.md) | Every function, argument and error, JS and TS |
| [`src/ui/sdk/AGENTS.md`](../../src/ui/sdk/AGENTS.md) | Instructions for coding agents (and a compact rule sheet for people) |
| [`src/ui/sdk/schemas/bridge-v1.json`](../../src/ui/sdk/schemas/bridge-v1.json) | Machine-readable protocol: messages, built-in methods, errors, permissions, manifest schema |
| [`examples/ui/demo_api.json`](../../examples/ui/demo_api.json) | A complete example server API (requests, events, script functions, script events) |
| [`src/ui/sdk/templates/`](../../src/ui/sdk/templates) | Starting points: `vanilla`, `react`, `vue` |
| [SDK_TROUBLESHOOTING.md](SDK_TROUBLESHOOTING.md) | Symptom → cause → fix |
| [SDK_SECURITY.md](SDK_SECURITY.md) | Security guidance for page authors and server owners |
| GAMEPLAY_API_MOCKS.md | The character and property service calls the demo mocks |

## 1. Your interface is a resource

A UI resource is a folder:

```
dealership/
  manifest.json      required: id, entry page, permissions
  index.html         entry page
  app.js, style.css, images/, fonts/ ...
```

```json
{
  "id": "dealership",
  "version": "1.0.0",
  "title": "Vehicle dealership",
  "entry": "index.html",
  "permissions": ["app.call:dealership.*", "app.events:wallet.changed"]
}
```

| Field | Rules |
|---|---|
| `id` | 1–40 characters of `a-z 0-9 -`, no leading or trailing `-`, no `--`. Your page runs at `https://<id>.invalid/`. |
| `entry` | A relative path inside the folder (no `..`) |
| `permissions` | What your page needs (§4). The server owner's application decides what is actually granted; ask only for what you use. |

> **Status:** this manifest is msix_ui's stand-in until the MSix resource system defines the shared resource manifest. The fields will carry over.

## 2. Loading the SDK

The host serves the SDK from every resource origin; you do not ship it:

```html
<script src="/_msix/msix-ui.js"></script>      <!-- classic script: global `msix` -->
<script type="module">
  import msix, { request, on } from '/_msix/msix-ui.mjs';   // or as an ES module
</script>
```

For bundlers (Vite, webpack, esbuild):

- copy `msix-ui.mjs`, `msix-ui.js`, `msix-ui.d.ts` and `msix-ui.d.mts` from the SDK folder (`src/ui/sdk`, installed as `share/msix_ui/sdk`);
- or keep the import as an external URL (`/_msix/msix-ui.mjs`).

The SDK has no dependencies and no framework.

## 3. Rules your page lives by

- **No inline scripts and no `eval`** (Content-Security-Policy `script-src 'self'`). Put code in `.js` files. Inline `<style>` and `style=""` are fine. Inline scripts and eval need the `content.inline-scripts` / `content.eval` permissions, which a server may refuse.
- **No network.** `fetch`, XHR, WebSocket, WebRTC and external images or fonts are blocked unless the application grants `net.connect:<origin>` and allow-lists that origin. Bundle your assets. Fetch your own files with relative URLs (`fetch('data/items.json')`).
- **No service workers.** Registration is refused.
- **Keyboard focus.** `ui.focus` works only once your view is loaded, visible and accepts input (it is refused with `unavailable` before that: retry briefly at start-up, as the templates' `takeFocus()` does), and the host application may still decide not to grant it (a game owns focus).
- **Either engine.** The same page runs on WebView2 (over a window) or CEF (rendered into the game's own frames). The SDK and every rule here are identical on both; do not detect the engine from the user agent.
- **No navigation away from your origin**: no pop-ups, no downloads, no camera/mic/geolocation prompts. `alert`/`confirm`/`prompt` return immediately. Build dialogs in HTML.
- **Background.** The default page background is **transparent** (your view is composed over the game). Set a background on your own elements.
- **Storage.** `localStorage`, IndexedDB and cookies work, are private to your resource and to the server (partition), and are **wiped when the game closes** unless the host enables persistent storage.
- **You are not authoritative.** Never assume a request succeeded; show what the server answers. The server re-validates everything.
- **Viewport and DPI.** Your page gets a viewport size and device-pixel ratio from the host (`window.devicePixelRatio`). Use responsive CSS.

## 4. Permissions

| Permission | Lets your page |
|---|---|
| `app.call:<method>` | call a server/application method, e.g. `app.call:bank.deposit`, or `app.call:bank.*` for all `bank.` methods |
| `app.events:<event>` | receive an application event, e.g. `app.events:wallet.changed` |
| `script.call:<function>` | call a server script function, e.g. `script.call:jobs.*` |
| `script.events:<event>` | receive a script event |
| `ui.open:<view>` | ask for another view of your own resource |
| `ui.focus` | take keyboard focus programmatically |
| `net.connect:https://host` | network access to that exact origin. It is granted only if the application allow-lists the origin and its policy agrees, so expect it to be denied. |
| `content.inline-scripts`, `content.eval` | relax your own page's CSP |

Ask for exact names or namespaces (`app.call:bank.*`). Hosts refuse whole-capability grants such as `app.call:*` and the `content.*` permissions by default.

A call without the permission fails with `permission_denied`.

## 5. API reference

All functions return Promises that reject with an `MsixError`:

| Property | Meaning |
|---|---|
| `code` | stable string (§6) |
| `message` | human-readable text |
| `details` | optional data, e.g. `{balance: 120}` |
| `method` | the method that failed |

### Requests

```js
const result = await msix.request('bank.deposit', { amount: 500 });
const result2 = await msix.request('slow.thing', {}, { timeout: 5000, signal: abortController.signal });
```

### Events

```js
const off = msix.on('wallet.changed', (wallet, meta) => render(wallet));   // meta: {event, source}
await off.ready;          // optional: resolves when the host accepted the subscription
off();                    // unsubscribe
msix.once('dialog.show', (d) => showDialog(d));
```

Subscribing to an event without the permission rejects `off.ready` with `permission_denied` and is also reported to `msix.onError`. Events are not replayed: request the current state when your page starts, then listen for changes.

### Interface control

```js
await msix.ui.close();                      // close this view
await msix.ui.open('details', { id: 7 });   // another view of this resource (permission ui.open:details)
await msix.ui.focus();                      // take keyboard focus (permission ui.focus)
const info = await msix.info();             // { resource, view, protocol, permissions: [...] }
```

### Scripting runtime

```js
const jobs = await msix.script.call('jobs.list');
await msix.script.call('jobs.join', 'mechanic');
msix.script.on('jobs.changed', (d) => setJob(d.job));
```

`script.call` sends `{function, args}`. The server's scripting runtime runs the function and answers, or rejects with its own error code.

### State helper

A tiny observable store. You can use it with or without a framework:

```js
const store = msix.createStore({ cash: 0, items: [] });
store.subscribe((next, prev) => render(next));
store.set({ cash: 10 });
store.set((s) => ({ items: [...s.items, x] }));
store.get();
```

### Errors without a request

```js
msix.onError((e) => console.warn('bridge:', e.code, e.message));   // rate_limited, refused subscriptions...
```

### Developing in a normal browser

Open `index.html` from a local web server. `msix.hosted` is `false` and requests fail with `not_hosted` until you mock them:

```js
if (!msix.hosted) {
  msix.dev.mock({
    'bank.summary': () => ({ cash: 2500, bank: 48000, transactions: [], payees: [] }),
    'bank.deposit': ({ amount }) => ({ cash: 2500 - amount, bank: 48000 + amount }),
  });
  setTimeout(() => msix.dev.emit('wallet.changed', { cash: 1, bank: 2 }), 1000);
}
```

The demo host can enable DevTools (`msix_ui_demo_host.exe --devtools`; right-click → Inspect).

## 6. Error codes

| Code | Meaning | Typical handling |
|---|---|---|
| `permission_denied` | Not granted | Hide the feature |
| `invalid_params` | Your params failed the method's schema; `details.path`/`details.reason` say where | Fix the call, or show a validation message |
| `unknown_method` | The server has no such method | Feature not available on this server |
| `timeout` | No answer in time | Allow a retry |
| `rate_limited`, `too_many_pending` | You are sending too fast | Debounce; await before sending more |
| `too_large` | Message over 64 KiB | Page through data |
| `view_reset` | Your page was reloaded while waiting | Ignore |
| `handler_failed` | Server-side error | Show a generic error |
| `unavailable` | No script runtime, or the server refused (`ui.open`) | |
| `not_hosted` | Running in a normal browser | Use `msix.dev.mock` |
| anything else | Application codes defined by the server, e.g. `insufficient_funds`, `already_owned`, or the scripting runtime's hyphenated codes (`invalid-argument`, `not-found`; the reason starts the message) | Show `message` |

## 7. TypeScript

`msix-ui.d.ts` declares the global `msix`; `msix-ui.d.mts` types the module. Describe your server's API once and get checked calls:

```ts
declare global {
  namespace MsixUI {
    interface Methods {
      'bank.deposit': { params: { amount: number }; result: { cash: number; bank: number } };
    }
    interface Events { 'wallet.changed': { cash: number; bank: number } }
    interface ScriptFunctions { 'jobs.join': { args: [job: string]; result: { job: string } } }
  }
}

const w = await msix.request('bank.deposit', { amount: 100 }); // w: { cash; bank }
msix.on('wallet.changed', (d) => d.cash.toFixed());
// msix.request('bank.deposit', { amount: '100' })  -> compile error
```

Names not listed in these interfaces still work, typed as `unknown`. The SDK's own type tests are in `src/ui/sdk/tests/typecheck.ts`.

## 8. Frameworks

The SDK has no framework hooks; use it from whatever you like.

**React**

```jsx
import msix from '/_msix/msix-ui.mjs';
function useMsixEvent(name, initial) {
  const [v, setV] = React.useState(initial);
  React.useEffect(() => msix.on(name, setV), [name]);   // on() returns the unsubscribe function
  return v;
}
function Wallet() {
  const w = useMsixEvent('wallet.changed', null);
  return <span>{w ? w.cash : '…'}</span>;
}
```

**Vue**

```js
import msix from '/_msix/msix-ui.mjs';
export default {
  data: () => ({ wallet: null }),
  mounted() { this.off = msix.on('wallet.changed', (w) => (this.wallet = w)); msix.request('wallet.get').then((w) => (this.wallet = w)); },
  unmounted() { this.off(); },
};
```

Build output must be plain files: ES modules, CSS, assets. Avoid frameworks or builds that need `eval` (for example Vue's in-browser template compiler), or ask the server for `content.eval`. Production builds of React, Vue, Svelte, Solid and Preact do not need it.

## 9. Examples

`examples/ui/resources/` contains seven complete interfaces in vanilla JavaScript:

| Resource | Shows |
|---|---|
| `hud` | Read-only overlay fed by events (`hud.status`, `wallet.changed`, script `jobs.changed`); click-through |
| `notifications` | Toasts and modal dialogs; the answer is validated by the server (`dialog.respond`) |
| `inventory` | Filtered grid, use/drop requests, server refusals (`not_usable`, `not_enough`) |
| `bank` | Balances, deposit/withdraw/transfer, history, structured errors with details |
| `dealership` | Catalogue, purchase request; the server checks funds, stock and ownership and updates the wallet |
| `character` | Character select and creation; an appearance editor built from the service's capabilities (heritage, facial features, skin, eyes, hair, body, clothing, accessories), outfits and profiles, job selection; all through `msix.script.call` and `gameplay.character.*` events |
| `property` | Listings and filters, purchase and rent with `request_key`, selling, entry checks, access grants; integer minor-unit money |

The last two use mocks of the gameplay services (GAMEPLAY_API_MOCKS.md). For framework projects start from `src/ui/sdk/templates/` (vanilla, React, Vue).

Each one has a self-test flow (`?selftest=1`), which is a useful reference for request and error patterns.

## 10. Checklist before publishing

- [ ] `manifest.json` lists only the permissions you use
- [ ] No inline `<script>`, no `eval`, no external URLs
- [ ] The page renders from state requested at start-up, not only from events
- [ ] Every request has error handling (`catch`) that shows the server's answer
- [ ] Works at 1280×720 and at 200% scale
- [ ] Keyboard: Escape closes, focus is visible, forms are usable without a mouse
- [ ] Transparent where the game should show through; readable over bright and dark scenes
