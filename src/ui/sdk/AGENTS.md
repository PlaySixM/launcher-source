# AGENTS.md: building MSix UI interfaces with a coding agent

You are building a **UI resource** for an MSix game server: a web page (HTML, CSS,
JavaScript, optionally React or Vue) that runs inside the game client's embedded browser and
talks to the server through the MSix UI SDK. Read this file before writing code. Follow it
literally; the host enforces most of these rules and silently blocks what breaks them.

Machine-readable references (prefer these to guessing):

| File | What it gives you |
|---|---|
| `schemas/bridge-v1.json` | Every bridge message, built-in method, error code, permission and the manifest schema |
| `msix-ui.d.ts`, `msix-ui.d.mts` | TypeScript types for the whole SDK |
| `templates/vanilla`, `templates/react`, `templates/vue` | Working starting points (vanilla and React are tested in the host) |
| `examples/ui/demo_api.json` (repository) | A complete example server API: methods, events, script functions, script events |
| `docs/ui/SDK_API_REFERENCE.md` | The API, function by function |
| `docs/ui/SDK_TROUBLESHOOTING.md` | Symptom → cause → fix |
| `docs/ui/SDK_SECURITY.md` | What a page may and may not do, and why |

## 1. Start from a template

1. Copy `templates/vanilla` (no build) or `templates/react` / `templates/vue` (esbuild).
2. Set `manifest.json` → `id`: 1–40 characters of `a-z 0-9 -`, no leading/trailing `-`,
   no `--`. The page runs at `https://<id>.invalid/`.
3. Replace the `example.*` calls with the server's real API. **Ask the user for the API**
   (method names, params, results, events, permissions) or read the server's API document
   (like `demo_api.json`). Never invent server methods and present them as real.
4. List exactly the permissions you use in `manifest.json` (§3).

## 2. Hard rules (the host enforces them)

- **No inline scripts, no `eval`, no `new Function`.** CSP is `script-src 'self'`. Put code
  in `.js` files. React and Vue production builds are fine; Vue's in-browser template
  compiler is not (use render functions or pre-compiled SFCs).
- **No network.** No CDN scripts, web fonts, external images, `fetch` to the internet,
  WebSocket or WebRTC. Bundle every asset. Relative `fetch('data/x.json')` of your own files
  works.
- **No popups, downloads, navigation away, service workers, camera/mic/geolocation,
  `alert`/`confirm`/`prompt`** (dialogs return immediately: build them in HTML).
- **Load the SDK from the host**: `<script src="/_msix/msix-ui.js">` (global `msix`) or
  `import msix from '/_msix/msix-ui.mjs'`. Never bundle or copy it into the resource; mark
  `/_msix/*` as external in bundlers.
- **Transparent background.** The page is composited over the game; style your panels,
  not `body`.

## 3. Permissions

Request only what you call. Format `<capability>:<name>`, namespaces with a final `*`:

```json
"permissions": ["app.call:bank.*", "app.events:wallet.changed", "script.call:jobs.join",
                "script.events:gameplay.character.*", "ui.focus"]
```

- `app.call` / `app.events`: the host application's methods and events (`msix.request`, `msix.on`).
- `script.call` / `script.events`: the server scripting runtime's functions and events
  (`msix.script.call`, `msix.script.on`). Gameplay events (`gameplay.*`) arrive here.
- `ui.focus`, `ui.open:<view>`: interface control.
- Do **not** request `app.call:*`, `content.inline-scripts`, `content.eval` or
  `net.connect:*`; default policies refuse them and the resource may be rejected.

## 4. The patterns to use

```js
// Subscribe first, then load the current state: events are never replayed.
msix.on('wallet.changed', render);
msix.request('wallet.get').then(render, showError);

// The server is authoritative: render what it answers, never what you hoped.
try {
  const r = await msix.request('bank.transfer', { to, amount });
  render(r);
} catch (e) {
  showError(e.code === 'permission_denied' ? 'Not available on this server.' : e.message);
}

// Script runtime: one map argument for gameplay services.
const caps = await msix.script.call('characters.capabilities');
msix.script.on('gameplay.character.selected', (e) => e.v === 1 && reload());

// Focus: only granted when the view is ready and visible; retry briefly at start-up.
// (templates contain takeFocus())
// Escape closes the view.
document.addEventListener('keydown', (e) => { if (e.key === 'Escape') msix.ui.close(); });
```

- Every `msix.request` / `msix.script.call` needs a `catch` that shows `e.message`.
  `e.code` is stable and machine-readable (`schemas/bridge-v1.json` → `errors`); server
  codes may contain `-` (`invalid-argument`) or `_` (`insufficient_funds`).
- Values that move money or items: send what the user chose, let the server validate, and
  pass a `request_key` (a fresh `crypto.randomUUID()` per user action) when the API takes
  one, so a retry cannot pay twice.
- Money in gameplay APIs is integer **minor units** with a currency; format with
  `amount / 100`. Never use floats for money you send.
- Build every control's range from the server's data (for example
  `characters.capabilities`), never hard-code limits.
- Keep messages small (≤ 64 KiB) and calls modest (the host rate-limits floods and resets
  the page).

## 5. Develop and test without the game

In a normal browser `msix.hosted` is `false` and calls fail with `not_hosted` until mocked:

```js
if (!msix.hosted) {
  msix.dev.mock({
    'wallet.get': () => ({ cash: 2500, bank: 48000 }),
    'script.call': ({ function: fn, args }) => fakeScriptsfn,
  });
  setTimeout(() => msix.dev.emit('wallet.changed', { cash: 1, bank: 2 }), 1000);
}
```

Serve the folder with any static server and copy the SDK to `/_msix/` next to it. Keep the
mocks in a separate file (`dev-mocks.js`) so they are easy to delete. In the host they do
nothing.

Then test in the real host when available: the demo host (`msix_ui_demo_host.exe
--devtools`, right-click → Inspect) loads resources from its `ui/` folder.

## 6. Accessibility and layout checklist

- Works at 1280×720 and at 200% scale; nothing depends on a fixed pixel size.
- Keyboard: Tab order is logical, focus is visible, Enter activates, Escape closes.
- Text has enough contrast over bright and dark scenes (use a solid or blurred panel).
- Use real `<button>`, `<label for>`, `role="status"` for messages.

## 7. Before you say you are done

- [ ] `manifest.json`: valid `id`, `entry`, only the permissions used
- [ ] No inline `<script>`, `eval`, CDN or external URLs (search the build output too)
- [ ] State requested at start-up, events subscribed before that request
- [ ] Every call has error handling that shows the server's message
- [ ] Mocks only run when `!msix.hosted`
- [ ] Built output (React/Vue) is plain files with `/_msix/*` external
- [ ] You told the user which server methods/events you assumed and where they come from

## 8. What not to do

- Do not copy names, art, text or layouts from an existing commercial game; use original
  names and your own assets.
- Do not claim a real game connection for mock data; label mocks as mocks.
- Do not try to bypass the CSP, the permission system or the rate limiter: the page is
  reset and the server owner sees security events.
- Do not store secrets or tokens in the page; storage is per resource and may be wiped
  when the game closes.
