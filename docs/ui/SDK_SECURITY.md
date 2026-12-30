# MSix UI SDK security guidance

For people who write UI resources, and for server owners who install them. The host's own
threat model and controls are in UI_SECURITY.md; this document says what that means for
your page.

## The model in one paragraph

A UI page is **untrusted content**. It runs in a sandboxed browser renderer (WebView2's,
or Chromium's under CEF at Untrusted integrity) on its own origin
`https://<resource>.invalid`, with a strict Content-Security-Policy, no network, no
navigation away, no popups, downloads or device permissions, and storage private to its
resource and partition. It can only ask the host to do things through the bridge, and
every request is checked: rate and size first, then strict JSON, the envelope, the
method, the **permission** the server owner granted, the parameter schema, and finally the
server's own handler. The server is authoritative; the page only displays.

## For page authors

**Never trust the page, including your own.**
- Treat everything shown to the player as a suggestion until the server confirms it. Do
  not compute prices, balances, ownership or permissions in the page.
- The server re-validates every parameter; schema checks are a first line, not the only one.

**Handle untrusted data safely.**
- Insert text with `textContent` or framework bindings, never `innerHTML` with data from the
  server, another player, or the URL. Player names, chat and item labels are attacker
  controlled.
- Do not build URLs, CSS or HTML from data without escaping. Do not use `eval`,
  `new Function` or `setTimeout(string)` (the CSP blocks them anyway).

**Ask for the least.**
- List exact permissions. `app.call:bank.*` is a namespace grant: prefer
  `app.call:bank.deposit` when you need one method.
- Do not request `net.connect`, `content.inline-scripts` or `content.eval`; server owners
  are told to refuse them.

**Money and items.**
- Send integer minor units, never floats, and include a `request_key` (a new random id per
  player action) when the API supports it, so a double click or retry is not charged twice.
- Show the server's refusal (`e.message`) instead of guessing.

**Secrets.** Do not put tokens, keys or passwords in a resource: every player who has the
resource can read it. Storage is not encrypted and may be wiped when the game closes.

**Supply chain.**
- Pin and review npm dependencies; do not load anything from a CDN (it is blocked anyway).
- Ship build output, not `node_modules`.
- Check the build for `eval`.

**Do not try to escape.** Floods, malformed messages and violations are rate-limited and
counted. Too many reset the page, and repeated resets leave it closed. The server owner
receives security events (blocked navigation, refused permissions, network attempts).

## For server owners

- **Review the manifest before installing a resource.** Grant only what its purpose needs.
  Use a `PermissionPolicy` that refuses whole-capability grants, `content.*` and
  `net.connect` (the default policy already does).
- **Network**: `net.connect` needs both the permission and your `HostConfig::network_origins`
  allow-list. Keep the list empty unless you control the origin.
- **Method handlers are your attack surface.**
  - Give every method a schema.
  - Check authorisation in the handler: which character, which account, whether it owns
    the item.
  - Use stable error codes; never put internal details in messages, since exception text
    is never forwarded.
- **Scripting runtime**: the same applies to script functions a page can call
  (`script.call:<fn>`). Expose resource functions, not raw natives, and check ownership on
  the server.
- **Persistent storage** keeps page data on disk; leave it off unless a resource needs it.
- **CEF backend**: ship the application started through CEF's bootstrap so renderers are
  sandboxed. `HostConfig::allow_unsandboxed_engine` is for development only.
  - CEF 150's network service is **not sandboxed**. Pages cannot reach it with the default
    settings: network is closed and content is served by the host.
  - A game should still host CEF in a separate UI-host process inside an AppContainer or
    at Low integrity. RENDERING_INPUT_CONTRACT.md §8, and the runtime's
    UI_PROCESS_CONTRACT, make this a requirement before shipping untrusted content.
- **Keep the browser engines updated**: WebView2 Evergreen updates itself; CEF must be
  rebuilt and redistributed. The bootstrap is replaced with `libcef.dll`.

## Reporting a vulnerability

Report problems in msix_ui itself to the MSix maintainers with a minimal resource that
reproduces it. Do not publish working exploits for unpatched hosts.
