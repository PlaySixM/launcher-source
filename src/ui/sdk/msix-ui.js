/*!
 * MSix UI SDK 0.1.0 (bridge protocol 1). No dependencies, no framework required.
 *
 * Load it as a classic script (defines the global `msix`):
 *     <script src="/_msix/msix-ui.js"></script>
 * or as an ES module:
 *     import msix from '/_msix/msix-ui.mjs';
 * The host serves both from every UI resource origin. The file is also published in the
 * SDK folder (share/msix_ui/sdk) for bundlers and type checking.
 *
 * Reference: docs/ui/DEVELOPER_SDK.md. Wire protocol: docs/ui/BRIDGE_PROTOCOL.md.
 */
(function (global) {
  'use strict';

  if (global.msix && global.msix.version) return; // loaded twice (script + module)

  var PROTOCOL = 1;
  var VERSION = '0.1.0';
  var DEFAULT_TIMEOUT_MS = 15000; // client-side guard; the host enforces its own timeouts
  var NAME_RE = /^[A-Za-z0-9_-]+(\.[A-Za-z0-9_-]+)*$/;

  /** Error thrown for every failed request. `code` is stable; see BRIDGE_PROTOCOL.md §6. */
  function MsixError(code, message, details, method) {
    var e = new Error(message || code);
    Object.setPrototypeOf(e, MsixError.prototype);
    e.name = 'MsixError';
    e.code = code;
    e.details = details === undefined ? null : details;
    e.method = method || null;
    return e;
  }
  MsixError.prototype = Object.create(Error.prototype, {
    constructor: { value: MsixError, writable: true, configurable: true },
  });

  // ---- transport -----------------------------------------------------------------------
  var webview = global.chrome && global.chrome.webview;
  var hosted = !!(webview && typeof webview.postMessage === 'function');
  var mockHandlers = null; // dev mode (not hosted): method -> function(params)

  var nextId = 1;
  // Ids carry a random per-document prefix, so a late answer meant for a previous page
  // (after a reload) can never settle a request of this page.
  var ID_PREFIX = Math.random().toString(36).slice(2, 10) + '-';
  var MAX_TIMER_MS = 2147483647;
  var readyByKey = new Map(); // "app:<event>" -> Promise of the host's subscription answer
  var pending = new Map(); // id -> {resolve, reject, timer, method}
  var listeners = new Map(); // "app:<event>" / "script:<event>" -> Set<handler>
  var errorHandlers = new Set();

  function send(message) {
    message.v = PROTOCOL;
    webview.postMessage(JSON.stringify(message));
  }

  function settle(id, ok, value) {
    var p = pending.get(id);
    if (!p) return; // answer to a request from a previous page or already timed out
    pending.delete(id);
    clearTimeout(p.timer);
    if (p.signal && p.onAbort) p.signal.removeEventListener('abort', p.onAbort);
    if (ok) p.resolve(value);
    else p.reject(value);
  }

  function reportError(error) {
    errorHandlers.forEach(function (h) {
      try {
        h(error);
      } catch (e) {
        console.error('[msix] error handler threw', e);
      }
    });
  }

  function dispatchEvent(source, name, data) {
    var set = listeners.get(source + ':' + name);
    if (!set) return;
    Array.from(set).forEach(function (h) {
      try {
        h(data, { event: name, source: source });
      } catch (e) {
        console.error('[msix] handler for "' + name + '" threw', e);
      }
    });
  }

  function onMessage(event) {
    var m = event.data;
    if (m === null || typeof m !== 'object' || m.v !== PROTOCOL) return;
    if (m.type === 'response' && typeof m.id === 'string') {
      if (m.ok) settle(m.id, true, m.result === undefined ? null : m.result);
      else {
        var err = m.error || {};
        var p = pending.get(m.id);
        settle(m.id, false, MsixError(err.code || 'unknown', err.message, err.details, p && p.method));
      }
    } else if (m.type === 'event' && typeof m.event === 'string') {
      dispatchEvent(m.source === 'script' ? 'script' : 'app', m.event, m.data === undefined ? null : m.data);
    } else if (m.type === 'protocol_error') {
      var pe = m.error || {};
      reportError(MsixError(pe.code || 'protocol_error', pe.message, pe.details, null));
    }
    // 'ping' is answered by the host-injected bootstrap script.
  }

  if (hosted) webview.addEventListener('message', onMessage);

  // ---- requests ------------------------------------------------------------------------

  /**
   * Sends a request to the native application. Resolves with its result or rejects
   * with an MsixError.
   */
  function request(method, params, options) {
    options = options || {};
    if (typeof method !== 'string' || !NAME_RE.test(method)) {
      return Promise.reject(MsixError('invalid_argument', 'method must be a dotted name', null, method));
    }
    if (!hosted) {
      if (mockHandlers && Object.prototype.hasOwnProperty.call(mockHandlers, method)) {
        return new Promise(function (resolve) {
          resolve(mockHandlers[method](params === undefined ? null : params));
        });
      }
      return Promise.reject(MsixError('not_hosted', 'not running inside an MSix UI host', null, method));
    }
    var id = ID_PREFIX + nextId++;
    var timeout = typeof options.timeout === 'number' ? options.timeout : DEFAULT_TIMEOUT_MS;
    // Infinity or anything a browser timer cannot hold means "no client-side timeout".
    var useTimer = timeout > 0 && timeout <= MAX_TIMER_MS;
    return new Promise(function (resolve, reject) {
      var entry = { resolve: resolve, reject: reject, timer: 0, method: method, signal: null, onAbort: null };
      if (useTimer)
        entry.timer = setTimeout(function () {
          settle(id, false, MsixError('timeout', 'no answer within ' + timeout + ' ms', null, method));
        }, timeout);
      pending.set(id, entry);
      if (options.signal) {
        if (options.signal.aborted) {
          settle(id, false, MsixError('aborted', 'request aborted', null, method));
          return;
        }
        entry.signal = options.signal;
        entry.onAbort = function () {
          settle(id, false, MsixError('aborted', 'request aborted', null, method));
        };
        options.signal.addEventListener('abort', entry.onAbort);
      }
      try {
        var message = { type: 'request', id: id, method: method };
        if (params !== undefined) message.params = params;
        send(message);
      } catch (e) {
        settle(id, false, MsixError('bad_message', 'params are not serialisable: ' + e.message, null, method));
      }
    });
  }

  // ---- events --------------------------------------------------------------------------

  function subscribe(source, name, handler) {
    if (typeof name !== 'string' || !NAME_RE.test(name)) throw MsixError('invalid_argument', 'invalid event name');
    if (typeof handler !== 'function') throw MsixError('invalid_argument', 'handler must be a function');
    var key = source + ':' + name;
    var set = listeners.get(key);
    var first = !set;
    if (!set) {
      set = new Set();
      listeners.set(key, set);
    }
    set.add(handler);
    // Every handler of one event shares the host's answer to the single subscription, so a
    // refusal reaches all of them, including handlers added while it was pending.
    var ready = readyByKey.get(key) || Promise.resolve(null);
    if (first && hosted) {
      ready = request('ui.subscribe', { event: name, source: source }).catch(function (e) {
        if (listeners.get(key) === set) listeners.delete(key);
        readyByKey.delete(key);
        reportError(e);
        throw e;
      });
      ready.catch(function () {}); // handled here; callers awaiting `ready` still see the rejection
      readyByKey.set(key, ready);
    }
    var off = function () {
      var s = listeners.get(key);
      if (!s || !s.delete(handler)) return;
      if (s.size === 0) {
        listeners.delete(key);
        readyByKey.delete(key);
        if (hosted) request('ui.unsubscribe', { event: name, source: source }).catch(function () {});
      }
    };
    off.ready = ready; // resolves when the host accepted the subscription
    return off;
  }

  // ---- state store ---------------------------------------------------------------------

  /** A tiny observable store for interface state; works with any framework or none. */
  function createStore(initial) {
    var state = Object.assign({}, initial || {});
    var subs = new Set();
    return Object.freeze({
      get: function () {
        return state;
      },
      set: function (patch) {
        var next = Object.assign({}, state, typeof patch === 'function' ? patch(state) : patch);
        var prev = state;
        state = next;
        subs.forEach(function (fn) {
          try {
            fn(next, prev);
          } catch (e) {
            console.error('[msix] store subscriber threw', e);
          }
        });
        return next;
      },
      subscribe: function (fn) {
        subs.add(fn);
        return function () {
          subs.delete(fn);
        };
      },
    });
  }

  // ---- public object -------------------------------------------------------------------

  var msix = {
    version: VERSION,
    protocol: PROTOCOL,
    hosted: hosted,
    MsixError: MsixError,
    request: request,
    on: function (event, handler) {
      return subscribe('app', event, handler);
    },
    once: function (event, handler) {
      var off = subscribe('app', event, function (data, meta) {
        off();
        handler(data, meta);
      });
      return off;
    },
    onError: function (handler) {
      errorHandlers.add(handler);
      return function () {
        errorHandlers.delete(handler);
      };
    },
    info: function () {
      return request('ui.info');
    },
    ui: Object.freeze({
      close: function () {
        return request('ui.close');
      },
      open: function (view, params) {
        var p = { view: view };
        if (params !== undefined) p.params = params;
        return request('ui.open', p);
      },
      focus: function () {
        return request('ui.focus');
      },
    }),
    script: Object.freeze({
      call: function (fn) {
        var args = Array.prototype.slice.call(arguments, 1);
        return request('script.call', { function: fn, args: args });
      },
      on: function (event, handler) {
        return subscribe('script', event, handler);
      },
    }),
    createStore: createStore,
    dev: Object.freeze({
      /** Outside a host (plain browser), answer requests with local functions. */
      mock: function (handlers) {
        if (hosted) throw MsixError('invalid_state', 'mocks are only available outside a host');
        mockHandlers = Object.assign(mockHandlers || {}, handlers);
      },
      /** Outside a host, deliver an event to local handlers. */
      emit: function (event, data, source) {
        if (hosted) throw MsixError('invalid_state', 'dev.emit is only available outside a host');
        dispatchEvent(source === 'script' ? 'script' : 'app', event, data === undefined ? null : data);
      },
    }),
  };

  Object.defineProperty(global, 'msix', { value: Object.freeze(msix), writable: false, configurable: false });
})(typeof globalThis !== 'undefined' ? globalThis : window);
