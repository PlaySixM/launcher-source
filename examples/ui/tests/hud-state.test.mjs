// C016: the HUD's state logic (resources/hud/state.js): session status, vitals ordering, modules.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const HudState = require('../resources/hud/state.js');

const session = (state, generation, extra = {}) =>
  Object.assign({ state, generation, server: 'SixM Freeroam Alpha', message: '', selection: '1', players: 1, capacity: 8,
    rtt: { state: 'live', ms: 40 }, profile: { name: 'freeroam', known: true, hud_modules: ['vitals', 'vehicle'] } }, extra);
const vitals = (health, armor, extra = {}) =>
  Object.assign({ character_id: 'c1', health, max_health: 100, armor, max_armor: 100, state: 'alive' }, extra);

test('vitals are unknown, not zero, before anything arrives', () => {
  const h = new HudState();
  assert.equal(h.vitals, null);
  assert.equal(HudState.percent(null, 100), null);
  assert.equal(HudState.percent(100, 100), 100);
  assert.equal(HudState.percent(0, 100), 0);
});

test('HUD created before session readiness: a loading reply retries a bounded number of times', () => {
  const h = new HudState();
  h.applySession(session('synchronising_world', 2));
  assert.equal(h.retryAfterLoading(), null, 'no retry while not connected: the connected change asks again');
  const r = h.applySession(session('connected', 3));
  assert.ok(r.refetch, 'becoming connected asks for the snapshot');
  assert.deepEqual([h.retryAfterLoading(), h.retryAfterLoading(), h.retryAfterLoading(), h.retryAfterLoading()], [1000, 2000, 4000, null]);
});

test('initial 100/100 health and 0/100 armour are shown exactly', () => {
  const h = new HudState();
  h.applySession(session('connected', 3));
  assert.ok(h.applySnapshot(vitals(100, 0), h.eventSeq));
  assert.equal(HudState.percent(h.vitals.health, h.vitals.max_health), 100);
  assert.equal(HudState.percent(h.vitals.armor, h.vitals.max_armor), 0);
});

test('an early player.vitals (before the HUD asked) is kept; an older snapshot does not overwrite a newer event', () => {
  const h = new HudState();
  assert.ok(h.applyVitalsEvent(vitals(100, 0)), 'activation event before connected');
  const seq = h.eventSeq;
  assert.ok(h.applyVitalsEvent(vitals(70, 0)), 'damage while the snapshot is in flight');
  assert.equal(h.applySnapshot(vitals(100, 0), seq), false, 'the snapshot predates the event');
  assert.equal(h.vitals.health, 70);
});

test('health, armour, max-health changes, death and respawn', () => {
  const h = new HudState();
  h.applyVitalsEvent(vitals(100, 0));
  assert.ok(h.applyVitalsEvent(vitals(100, 50)), 'armour change');
  assert.ok(h.applyVitalsEvent(vitals(60, 50, { max_health: 200 })), 'max health change');
  assert.equal(HudState.percent(h.vitals.health, h.vitals.max_health), 30);
  assert.ok(h.applyDied());
  assert.equal(h.vitals.state, 'dead');
  assert.ok(h.applyVitalsEvent({ health: 200, armor: 0, state: 'alive' }), 'respawn (player.respawned carries no character)');
  assert.equal(h.vitals.state, 'alive');
  assert.equal(h.vitals.character_id, 'c1');
});

test('duplicate events change nothing', () => {
  const h = new HudState();
  assert.ok(h.applyVitalsEvent(vitals(80, 10)));
  assert.equal(h.applyVitalsEvent(vitals(80, 10)), false);
  assert.equal(h.applySession(session('connected', 4)).changed, true);
  assert.equal(h.applySession(session('connected', 4)).changed, false);
});

test('stale session generations are ignored', () => {
  const h = new HudState();
  h.applySession(session('connected', 9));
  assert.equal(h.applySession(session('spawning', 8)).changed, false);
  assert.equal(h.session.state, 'connected');
});

test('character switch: old vitals are dropped and another character\'s snapshot is refused', () => {
  const h = new HudState();
  h.applySession(session('connected', 3));
  h.applyVitalsEvent(vitals(40, 20));
  h.applySession(session('loading_character', 4));
  assert.equal(h.vitals, null, 'loading again: the previous values are no longer known');
  h.applyVitalsEvent(vitals(100, 0, { character_id: 'c2' }));
  const seq = h.eventSeq;
  assert.equal(h.applySnapshot(vitals(40, 20, { character_id: 'c1' }), seq), false);
  assert.equal(h.vitals.character_id, 'c2');
  const r = h.applySession(session('connected', 5, { selection: '2' }));
  assert.ok(r.refetch, 'a new selection asks again');
});

test('reconnect (a new client) starts from a clean state; disconnect keeps the last values for display', () => {
  const h = new HudState();
  h.applySession(session('connected', 3));
  h.applyVitalsEvent(vitals(90, 0));
  h.applySession(session('failed', 4, { message: 'The connection to the server was lost.' }));
  assert.equal(h.vitals.health, 90);
  const fresh = new HudState();
  assert.equal(fresh.session, null);
  assert.equal(fresh.vitals, null);
});

test('freeroam modules: no economy; a roleplay server can enable it; unknown modules are ignored', () => {
  const h = new HudState();
  h.applySession(session('connected', 3));
  assert.equal(h.has('economy'), false);
  assert.equal(h.has('vitals'), true);
  h.applySession(session('connected', 4, { profile: { name: 'rp', hud_modules: ['vitals', 'economy', 'telepathy'] } }));
  assert.equal(h.has('economy'), true);
  assert.deepEqual(h.modules(), ['vitals', 'economy']);
  const demo = new HudState();
  demo.standalone = true;
  assert.deepEqual(demo.modules(), HudState.MODULES);
});

test('local settings hide an enabled module on this PC only; the menu cannot hide itself', () => {
  const h = new HudState();
  h.applySession(session('connected', 3, { profile: { name: 'online', hud_modules: ['vitals', 'cash', 'rank', 'menu'] } }));
  assert.deepEqual(h.hideable(), ['vitals', 'cash', 'rank']);
  assert.ok(h.setLocal('rank', false));
  assert.equal(h.has('rank'), false);
  assert.deepEqual(h.modules(), ['vitals', 'cash', 'rank', 'menu'], 'the server profile is unchanged');
  assert.equal(h.setLocal('rank', false), false, 'no change');
  assert.ok(h.setLocal('rank', true));
  assert.equal(h.has('rank'), true);
  assert.equal(h.setLocal('menu', false), false);
  assert.equal(h.setLocal('telepathy', false), false);
  assert.equal(h.has('menu'), true);
});

test('native-first: an element the game presents itself is not drawn by the CEF HUD', () => {
  const draws = (native, el) => HudState.cefDraws({ state: 'connected', generation: 1, native }, el);
  for (const el of ['objective', 'race', 'notifications', 'health']) {
    assert.equal(draws({ [el]: true }, el), false, el + ' native');
    assert.equal(draws({ [el]: false }, el), true, el + ' false');
    assert.equal(draws({}, el), true, el + ' missing flag');
    assert.equal(draws(undefined, el), true, el + ' no native field (other hosts, tests)');
    assert.equal(draws({ [el]: 'true' }, el), true, el + ' only a real true counts');
    assert.equal(draws({ [el]: 1 }, el), true);
  }
  assert.equal(draws({ objective: true }, 'race'), true, 'flags are independent');
  assert.equal(draws([true], 'health'), true, 'an array is not a flag object');
  assert.equal(draws(null, 'health'), true);
  assert.equal(HudState.cefDraws(null, 'health'), true, 'no session yet');
  assert.equal(draws({ telepathy: true }, 'telepathy'), true, 'unknown elements are never suppressed');
  const h = new HudState();
  assert.equal(h.cef('health'), true);
  h.applySession(session('connected', 3, { native: { health: true, objective: true, race: false, notifications: true, gps: true } }));
  assert.deepEqual(['objective', 'race', 'notifications', 'health'].map((e) => h.cef(e)), [false, true, false, false]);
  h.applySession(session('connected', 4));
  assert.equal(h.cef('health'), true, 'a later status without the field draws again');
});
