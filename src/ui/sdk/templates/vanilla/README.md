# Vanilla template

Plain HTML, CSS and JavaScript; no build step. Copy the folder, rename `id` in
`manifest.json` (1–40 characters of `a-z 0-9 -`) and replace the `example.*` calls with
your server's API.

- Develop in a browser: serve the folder (`npx serve .` or any static server) with the SDK
  copied to `/_msix/msix-ui.js`; `dev-mocks.js` answers the requests.
- Run in the host: put the folder where the server loads UI resources.

See `AGENTS.md` (rules) and `docs/ui/SDK_API_REFERENCE.md` (API).
