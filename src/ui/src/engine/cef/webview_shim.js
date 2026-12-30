// msix_ui CEF backend: gives pages the same window.chrome.webview surface WebView2 has
// (postMessage + "message" events), so the SDK, the bootstrap script and every page run
// unchanged on both engines. Evaluated by the renderer process in each new top-level
// document before page scripts; `nativePost` is a native function that sends a string
// (or null for a non-string value, which the host rejects as malformed) to the browser
// process. Returns the dispatcher the renderer calls for host -> page messages.
(function (nativePost) {
  'use strict';
  const target = new EventTarget();
  const add = target.addEventListener.bind(target);
  const remove = target.removeEventListener.bind(target);
  const dispatchEvent = target.dispatchEvent.bind(target);
  const parse = JSON.parse;
  const webview = Object.freeze({
    postMessage(message) {
      nativePost(typeof message === 'string' ? message : null);
    },
    addEventListener(type, listener, options) {
      add(type, listener, options);
    },
    removeEventListener(type, listener, options) {
      remove(type, listener, options);
    },
  });
  let chromeObject = window.chrome;
  if (chromeObject === undefined || chromeObject === null) {
    chromeObject = {};
    Object.defineProperty(window, 'chrome', { value: chromeObject, writable: false, configurable: false });
  }
  Object.defineProperty(chromeObject, 'webview', { value: webview, writable: false, configurable: false });
  return function dispatch(json) {
    let data;
    try {
      data = parse(json);
    } catch (e) {
      return;
    }
    dispatchEvent(new MessageEvent('message', { data }));
  };
});
