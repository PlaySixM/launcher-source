// msix_ui bootstrap: injected by the host into every top-level document before page
// scripts run. Its only job is to answer the host's liveness heartbeat, so the watchdog
// works even for pages that do not load the SDK. It exposes nothing to the page.
(() => {
  'use strict';
  if (window !== window.top) return;
  const wv = window.chrome && window.chrome.webview;
  if (!wv) return;
  const post = wv.postMessage.bind(wv);
  const stringify = JSON.stringify;
  wv.addEventListener('message', (event) => {
    const m = event.data;
    if (m !== null && typeof m === 'object' && m.v === 1 && m.type === 'ping') {
      post(stringify({ v: 1, type: 'pong', seq: m.seq }));
    }
  });
})();
