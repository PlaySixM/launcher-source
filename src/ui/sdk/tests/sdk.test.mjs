// SDK tests in Node with a fake chrome.webview (no browser, no host).
// Run: node --test src/ui/sdk/tests/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const source = readFileSync(fileURLToPath(new URL('../msix-ui.js', import.meta.url)), 'utf8');

function load({ hosted = true } = {}) {
  const sent = [];
  const listeners = [];
  const context = { console, setTimeout, clearTimeout, Promise, Map, Set, JSON, Object, Array, Error };
  if (hosted) {
    context.chrome = {
      webview: {
        postMessage: (text) => sent.push(JSON.parse(text)),
        addEventListener: (type, fn) => type === 'message' && listeners.push(fn),
      },
    };
  }
  context.globalThis = context;
  vm.createContext(context);
  vm.runInContext(source, context);
  const deliver = (data) => listeners.forEach((fn) => fn({ data }));
  const respond = (id, ok, payload) =>
    deliver(ok ? { v: 1, type: 'response', id, ok: true, result: payload } : { v: 1, type: 'response', id, ok: false, error: payload });
  return { msix: context.msix, sent, deliver, respond };
}

const tick = () => new Promise((r) => setTimeout(r, 0));

test('request sends a protocol-1 message and resolves with the result', async () => {
  const { msix, sent, respond } = load();
  const p = msix.request('bank.balance', { account: 'main' });
  assert.equal(sent.length, 1);
  assert.deepEqual(sent[0], { type: 'request', id: sent[0].id, method: 'bank.balance', params: { account: 'main' }, v: 1 });
  respond(sent[0].id, true, { cash: 5 });
  assert.deepEqual(await p, { cash: 5 });
});

test('errors become MsixError with code, details and method', async () => {
  const { msix, sent, respond } = load();
  const p = msix.request('bank.transfer', { amount: 1 });
  respond(sent[0].id, false, { code: 'insufficient_funds', message: 'no', details: { balance: 0 } });
  await assert.rejects(p, (e) => {
    assert.equal(e.name, 'MsixError');
    assert.equal(e.code, 'insufficient_funds');
    assert.deepEqual(e.details, { balance: 0 });
    assert.equal(e.method, 'bank.transfer');
    assert.ok(e instanceof Error);
    return true;
  });
});

test('client-side timeout and abort', async () => {
  const { msix, sent, respond } = load();
  await assert.rejects(msix.request('slow.op', undefined, { timeout: 10 }), { code: 'timeout' });
  respond(sent[0].id, true, 1); // late answer is ignored
  const ac = new AbortController();
  const p = msix.request('slow.op', undefined, { signal: ac.signal });
  ac.abort();
  await assert.rejects(p, { code: 'aborted' });
});

test('invalid method names are rejected locally', async () => {
  const { msix, sent } = load();
  await assert.rejects(msix.request('bad name'), { code: 'invalid_argument' });
  assert.equal(sent.length, 0);
});

test('on() subscribes once per event and unsubscribes after the last handler', async () => {
  const { msix, sent, respond, deliver } = load();
  const got = [];
  const off1 = msix.on('wallet.changed', (d) => got.push(['a', d.cash]));
  const off2 = msix.on('wallet.changed', (d, meta) => got.push(['b', meta.event]));
  assert.equal(sent.length, 1);
  assert.deepEqual(sent[0].params, { event: 'wallet.changed', source: 'app' });
  respond(sent[0].id, true, { subscribed: true });
  deliver({ v: 1, type: 'event', source: 'app', event: 'wallet.changed', data: { cash: 9 } });
  deliver({ v: 1, type: 'event', source: 'script', event: 'wallet.changed', data: { cash: 1 } }); // other source
  assert.deepEqual(got, [['a', 9], ['b', 'wallet.changed']]);
  off1();
  assert.equal(sent.length, 1);
  off2();
  assert.equal(sent.length, 2);
  assert.equal(sent[1].method, 'ui.unsubscribe');
});

test('a refused subscription is reported and removed', async () => {
  const { msix, sent, respond } = load();
  const errors = [];
  msix.onError((e) => errors.push(e.code));
  const off = msix.on('admin.secret', () => {});
  respond(sent[0].id, false, { code: 'permission_denied', message: 'no' });
  await assert.rejects(off.ready, { code: 'permission_denied' });
  assert.deepEqual(errors, ['permission_denied']);
  msix.on('admin.secret', () => {});
  assert.equal(sent.length, 2); // subscribes again because the first one was dropped
});

test('handler exceptions do not break other handlers', async () => {
  const { msix, sent, respond, deliver } = load();
  let ok = false;
  const origError = console.error;
  console.error = () => {};
  msix.on('x.y', () => {
    throw new Error('boom');
  });
  msix.on('x.y', () => (ok = true));
  respond(sent[0].id, true, {});
  deliver({ v: 1, type: 'event', source: 'app', event: 'x.y', data: null });
  console.error = origError;
  assert.ok(ok);
});

test('protocol errors reach onError; foreign messages are ignored', async () => {
  const { msix, deliver } = load();
  const codes = [];
  msix.onError((e) => codes.push(e.code));
  deliver({ v: 1, type: 'protocol_error', error: { code: 'rate_limited', message: 'slow down' } });
  deliver('not an object');
  deliver({ v: 2, type: 'protocol_error', error: { code: 'x' } });
  deliver({ v: 1, type: 'ping', seq: 3 });
  assert.deepEqual(codes, ['rate_limited']);
});

test('ui, script and info helpers map to built-in methods', { timeout: 30000 }, async () => {
  const { msix, sent } = load();
  const quiet = (p) => p.catch(() => {});
  quiet(msix.ui.close());
  quiet(msix.ui.open('details', { id: 2 }));
  quiet(msix.ui.focus());
  quiet(msix.info());
  quiet(msix.script.call('jobs.list', 1, 'a'));
  msix.script.on('jobs.changed', () => {});
  assert.deepEqual(
    sent.map((m) => [m.method, m.params]),
    [
      ['ui.close', undefined],
      ['ui.open', { view: 'details', params: { id: 2 } }],
      ['ui.focus', undefined],
      ['ui.info', undefined],
      ['script.call', { function: 'jobs.list', args: [1, 'a'] }],
      ['ui.subscribe', { event: 'jobs.changed', source: 'script' }],
    ],
  );
});

test('outside a host: not_hosted, mocks and dev.emit', async () => {
  const { msix } = load({ hosted: false });
  assert.equal(msix.hosted, false);
  await assert.rejects(msix.request('bank.balance'), { code: 'not_hosted' });
  msix.dev.mock({ 'bank.balance': (p) => ({ cash: 10, echo: p }) });
  assert.deepEqual(await msix.request('bank.balance', { a: 1 }), { cash: 10, echo: { a: 1 } });
  let seen = null;
  msix.on('wallet.changed', (d) => (seen = d));
  msix.dev.emit('wallet.changed', { cash: 3 });
  assert.deepEqual(seen, { cash: 3 });
});

test('the global is frozen and cannot be replaced', async () => {
  const { msix } = load();
  assert.ok(Object.isFrozen(msix));
  assert.throws(() => {
    'use strict';
    msix.request = null;
  });
});

test('createStore notifies subscribers with next and previous state', async () => {
  const { msix } = load();
  const store = msix.createStore({ count: 0, name: 'a' });
  const seen = [];
  const unsub = store.subscribe((next, prev) => seen.push([prev.count, next.count]));
  store.set({ count: 1 });
  store.set((s) => ({ count: s.count + 1 }));
  unsub();
  store.set({ count: 10 });
  assert.deepEqual(seen, [[0, 1], [1, 2]]);
  assert.equal(store.get().name, 'a');
  await tick();
});

test('ids carry a per-document prefix; late answers from another document are ignored', async () => {
  const a = load();
  const b = load();
  a.msix.request('x.y').catch(() => {});
  b.msix.request('x.y').catch(() => {});
  assert.notEqual(a.sent[0].id, b.sent[0].id);
  assert.match(a.sent[0].id, /^[a-z0-9]+-1$/);
  let settled = false;
  const p = b.msix.request('x.z', undefined, { timeout: 50 }).then(() => (settled = true), () => {});
  b.respond(a.sent[0].id.replace(/-1$/, '-2'), true, 1); // another document's id
  await p;
  assert.equal(settled, false);
});

test('timeouts beyond timer range mean no client timeout; abort listeners are removed', async () => {
  const { msix, sent, respond } = load();
  let added = 0, removed = 0;
  const signal = { aborted: false, addEventListener: () => added++, removeEventListener: () => removed++ };
  const p = msix.request('slow.op', undefined, { timeout: Infinity, signal });
  await tick();
  respond(sent[0].id, true, 'late but fine');
  assert.equal(await p, 'late but fine');
  assert.equal(added, 1);
  assert.equal(removed, 1);
});

test('handlers added while a subscription is pending share its refusal', async () => {
  const { msix, sent, respond } = load();
  const first = msix.on('admin.secret', () => {});
  const second = msix.on('admin.secret', () => {});
  assert.equal(sent.length, 1);
  respond(sent[0].id, false, { code: 'permission_denied', message: 'no' });
  await assert.rejects(first.ready, { code: 'permission_denied' });
  await assert.rejects(second.ready, { code: 'permission_denied' });
});
