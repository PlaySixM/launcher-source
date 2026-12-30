# MSix UI SDK troubleshooting

Symptom → likely cause → fix. Turn on DevTools in development (`msix_ui_demo_host.exe
--devtools`, right-click → Inspect, or `HostConfig::developer_tools`) and register
`msix.onError` while developing.

## The page does not appear

| Cause | How to tell | Fix |
|---|---|---|
| Manifest rejected | The host logs `manifest: …` on registration | Check `id` (`a-z 0-9 -`, 1–40), `entry` (relative, no `..`), permissions syntax. `schemas/bridge-v1.json` → `manifest`. |
| Entry page not found | View state `loading` then `failed`; a 404 in DevTools | `entry` must match a file in the resource folder (case matters) |
| Body background covers the game, or the page is invisible | Opaque `body` or white text on nothing | Keep `html, body` transparent; give panels their own background |
| A script error before the first render | Console error in DevTools | Fix the error; wrap start-up in `try/catch` and show a message |
| Inline script blocked | Console: *Refused to execute inline script … Content Security Policy* | Move the code to a `.js` file. Do not ask for `content.inline-scripts`. |
| Bundle uses `eval` | Console: *Refused to evaluate a string as JavaScript* | Use production builds; Vue: runtime-only build with render functions or pre-compiled SFCs |
| External asset blocked | Network error for `https://…` | Bundle fonts, images and scripts into the resource |

## Calls fail

| Code | Cause | Fix |
|---|---|---|
| `not_hosted` | Running in a normal browser | Add `msix.dev.mock` handlers for development (§ Develop without the game) |
| `permission_denied` | Not in the manifest, or the server's policy refused it | Add the exact permission (`app.call:bank.deposit` or `app.call:bank.*`); check `msix.info().permissions` for what was granted |
| `unknown_method` | Typo, or the server does not provide it | Check the server's API document; use `msix.script.call` for script functions, not `msix.request` |
| `invalid_params` | Params do not match the method's schema | `e.details.path` / `e.details.reason` say where; methods without params want nothing, `null` or `{}` |
| `timeout` | Handler slow or never answered | Show a retry; if it is your server, answer every request (also on errors) |
| `rate_limited`, `too_many_pending` | Sending in a loop or on every keystroke/frame | Debounce; await calls; batch. Repeated floods reset the page (`view_reset`). |
| `too_large` | A message over 64 KiB | Page through data; send ids, not blobs |
| `view_reset` | The page was reloaded (crash recovery, flood, hung page) | Ignore: the new page starts fresh |
| `unavailable` from `script.call` | No scripting runtime attached to this host | Expected in tools without a server; mock it |
| `unavailable` from `ui.focus` | The view is not ready/visible yet, or input is disabled | Retry briefly after start-up (`takeFocus()` in the templates) |
| `handler_failed` | The server's handler threw or used an invalid error code | Server bug; the details are in the server's log, never in the page |
| Hyphenated codes (`invalid-argument`, `not-found`) | The scripting runtime's codes, passed through unchanged | Compare `e.code` with the hyphenated form; the reason is at the start of `e.message` (`insufficient-funds: …`) |

## Events never arrive

- Subscribe **before** asking for state, and do not wait for events that happened before
  the page loaded: events are not replayed.
- Check `await off.ready`: a refused subscription rejects with `permission_denied` (also
  reported to `msix.onError`).
- App events need `app.events:<name>` and `msix.on`; script events (including every
  `gameplay.*` event) need `script.events:<name>` and `msix.script.on`.
- The application emits to specific views or resources; ask the server owner whether your
  resource is a target.

## Keyboard and mouse

- **Typing does nothing:** the view is not focused. Call `msix.ui.focus()` (permission
  `ui.focus`) after the view is ready, or let the player click into it; the host may also
  move focus back to the game (Escape, clicking outside).
- **`alert`/`confirm` return immediately:** dialogs are suppressed; build them in HTML.
- **Hover cursors:** set CSS `cursor`; the host maps it to the game's cursor
  (`CursorShape`). Custom cursor images fall back to the default arrow.
- **IME composition** (Chinese, Japanese, Korean input) shows committed text only; inline
  composition is not supported yet.

## Looks wrong

- Blurry or tiny text: use CSS pixels and `rem`; the host passes the device scale
  (`window.devicePixelRatio`). Test at 100% and 200%.
- Colours wrong at the edges over the game: the frame is composited with premultiplied
  alpha; avoid semi-transparent text on transparent backgrounds.
- `<select>` drop-downs render as a separate popup layer in off-screen (CEF) mode; this is
  handled by the host and needs nothing from the page.

## Develop without the game

```js
if (!msix.hosted) {
  msix.dev.mock({ 'wallet.get': () => ({ cash: 1, bank: 2 }) });
  msix.dev.emit('wallet.changed', { cash: 5, bank: 2 });
}
```

Serve the folder with a static server and put the SDK files at `/_msix/`. Mocks only run
outside the host.

## Storage disappears

Storage (`localStorage`, IndexedDB, cookies) is private to the resource and partition and
is kept **in memory** unless the server enables persistent storage: it is gone when the
game closes. Keep important state on the server.

## Reporting a bug in the host

Include: the engine (`webview2` or `cef`, from the host log or `Host::capabilities()`),
the resource's manifest, the failing call with its `code` and `message`, and whether
`msix_ui_demo_host --selftest` passes on the same machine.
