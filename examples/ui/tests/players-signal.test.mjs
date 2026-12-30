// SixM player list (Z): ping bars, ping text, voice icons and row checks (resources/players/signal.js).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { readFileSync } from 'node:fs';
const require = createRequire(import.meta.url);
const P = require('../resources/players/signal.js');

test('signal bars follow the reported round trip', () => {
  assert.deepEqual([0, 60, 61, 110, 111, 180, 181, 5000].map(P.bars), [4, 4, 3, 3, 2, 2, 1, 1]);
  for (const unknown of [undefined, null, -1, NaN, Infinity, '40']) assert.equal(P.bars(unknown), 0, String(unknown));
  assert.equal(P.pingText(42.4), '42 ms');
  assert.equal(P.pingText(undefined), '—');
  assert.equal(P.pingText(123456), '9999 ms');
});

test('voice states: slashed, grey or green microphone', () => {
  assert.equal(P.voice('unavailable').icon, 'mic-off');
  assert.equal(P.voice('off').icon, 'mic-off');
  assert.equal(P.voice('on').icon, 'mic');
  assert.equal(P.voice('talking').icon, 'mic-talking');
  for (const odd of [undefined, 'shout', '__proto__', 'constructor', 7]) assert.equal(P.voice(odd).icon, 'mic-off', String(odd));
});

test('rows from the server are checked, never trusted', () => {
  const r = P.row({ name: 'Ana\u0007\n', ping_ms: 38, voice: 'talking', me: true });
  assert.deepEqual([r.name, r.bars, r.pingText, r.state, r.me], ['Ana', 4, '38 ms', 'talking', true]);
  const odd = P.row({ name: 'x'.repeat(90), ping_ms: '12', voice: 'loud', me: 'yes' });
  assert.equal(odd.name.length, 40);
  assert.equal(odd.bars, 0);
  assert.equal(odd.state, 'unavailable');
  assert.equal(odd.me, false);
  assert.equal(P.row({}).name, 'A player');
  assert.equal(P.row(null), null);
});

test('operator roles: a short tag, unknown roles none', () => {
  assert.deepEqual(['owner', 'admin', 'developer', 'moderator', 'viewer'].map((r) => P.role(r).tag), ['HOST', 'ADMIN', 'DEV', 'MOD', 'STAFF']);
  for (const odd of [undefined, null, 'root', '__proto__', 'constructor', 'Owner', 3]) assert.equal(P.role(odd), null, String(odd));
  assert.equal(P.row({ name: 'Host', role: 'owner' }).role.key, 'owner');
  assert.equal(P.row({ name: 'Bo' }).role, null);
});

test('the page asks only for the list method it uses', () => {
  const m = JSON.parse(readFileSync(new URL('../resources/players/manifest.json', import.meta.url), 'utf8'));
  assert.equal(m.id, 'players');
  assert.deepEqual(m.permissions, ['app.call:online.players.list']);
  const api = JSON.parse(readFileSync(new URL('../demo_api.json', import.meta.url), 'utf8'));
  const method = api.methods['online.players.list'];
  assert.equal(method.permission, 'app.call:online.players.list');
  for (const e of method.examples) for (const p of e.result.players) assert.ok(['unavailable', 'off', 'on', 'talking'].includes(p.voice));
  assert.ok(method.result.properties.players.items.properties.role.enum.includes('owner'));
});
