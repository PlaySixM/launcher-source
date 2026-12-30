# Vue template

Vue 3 (runtime-only build) bundled with esbuild into plain files. The SDK stays external:
the host serves `/_msix/msix-ui.mjs` on every resource origin.

```
npm install
npm run build        # -> dist/ is the resource folder
```

- Components use render functions (`h`), because in-browser template compilation needs
  `eval`, which the page's Content-Security-Policy forbids. Pre-compiled single-file
  components (`.vue` through Vite or a similar build) also work.
- `src/useMsix.js` has `useServerState(method, event)`.

Status: this template has not been built in the B002 environment (Vue was not available
offline); the React and vanilla templates were built and run in the host.
