# React template

React 19 bundled with esbuild into plain files. The SDK stays external: the host serves
`/_msix/msix-ui.mjs` on every resource origin.

```
npm install
npm run build        # -> dist/ is the resource folder (manifest.json, index.html, app.js, style.css)
```

- Production React needs no `eval`, so the default Content-Security-Policy is enough.
- `src/useMsix.js` has two hooks: `useServerState(method, event)` and `useMsixEvent(event)`.
- In a normal browser, serve `dist/` with the SDK at `/_msix/`; `src/dev-mocks.js` answers.

Rename `id` in `manifest.json` and replace the `example.*` calls with your server's API.
