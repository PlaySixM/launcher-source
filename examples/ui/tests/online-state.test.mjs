// SixM Online: the HUD's online.* event logic (resources/hud/online-state.js) with a fake clock.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const OnlineState = require('../resources/hud/online-state.js');
const HudState = require('../resources/hud/state.js');

function make() {
  const clock = { t: 1_000_000 };
  const s = new OnlineState(() => clock.t);
  return { s, clock };
}
const rank = (r, rp, lo, hi, gained = 0, reason = 'race') => ({ rank: r, rp, rank_rp: lo, next_rank_rp: hi, gained, reason });

test('every contract event is handled and mapped to its module', () => {
  assert.deepEqual(OnlineState.EVENTS.sort(), [
    'online.activity.result', 'online.kill', 'online.lock', 'online.missile', 'online.notify', 'online.objective', 'online.race.checkpoint', 'online.race.countdown',
    'online.race.ended', 'online.race.finished', 'online.race.lobby', 'online.race.position', 'online.rank.changed', 'online.weapon']);
  assert.equal(OnlineState.MODULE_OF['online.race.lobby'], 'race');
  assert.equal(OnlineState.MODULE_OF['online.weapon'], 'combat');
  assert.equal(OnlineState.MODULE_OF['online.rank.changed'], 'rank');
  assert.equal(OnlineState.MODULE_OF['online.objective'], 'objective');
});

test('the HUD knows the online modules; freeroam still defaults to vitals and vehicle', () => {
  for (const m of ['cash', 'rank', 'objective', 'race', 'combat', 'menu']) assert.ok(HudState.MODULES.includes(m), m);
  const h = new HudState();
  h.applySession({ state: 'connected', generation: 1, profile: { name: 'online', hud_modules: ['vitals', 'rank', 'race', 'combat', 'objective', 'nope'] } });
  assert.deepEqual(h.modules(), ['vitals', 'rank', 'race', 'combat', 'objective']);
  const f = new HudState();
  f.applySession({ state: 'connected', generation: 1 });
  assert.equal(f.has('rank'), false);
});

test('unknown events, non-object data and prototype names are ignored', () => {
  const { s } = make();
  assert.equal(s.apply('online.telepathy', { x: 1 }), null);
  assert.equal(s.apply('toString', {}), null);
  assert.equal(s.apply('__proto__', {}), null);
  assert.equal(s.apply('constructor', {}), null);
  assert.equal(s.apply(42, {}), null);
  for (const bad of [null, undefined, 'x', 7, [], true]) assert.equal(s.apply('online.rank.changed', bad), null);
  assert.equal(s.rank, null);
});

// ---- rank -----------------------------------------------------------------------------------
test('rank: login shows the rank without a gain or a rank-up', () => {
  const { s } = make();
  assert.equal(s.apply('online.rank.changed', rank(12, 15000, 12000, 18000, 0, 'login')), 'rank');
  assert.deepEqual(s.rank, { rank: 12, rp: 15000, rank_rp: 12000, next_rank_rp: 18000 });
  assert.equal(s.rpGain, null);
  assert.equal(s.rankUp, null, 'the first rank seen is never a rank-up');
  assert.equal(s.rankPercent(), 50);
});

test('rank: a gain shows +N RP for a short time; rank-up is detected and lasts about 3 s', () => {
  const { s, clock } = make();
  s.apply('online.rank.changed', rank(3, 900, 800, 1000));
  s.apply('online.rank.changed', rank(3, 950, 800, 1000, 50));
  assert.equal(s.rpGain.amount, 50);
  assert.equal(s.rankUp, null, 'same rank: no banner');
  s.apply('online.rank.changed', rank(4, 1100, 1000, 1500, 150));
  assert.equal(s.rankUp.rank, 4);
  assert.equal(s.rankUp.until - clock.t, 3000);
  assert.equal(s.rpGain.amount, 150);
  assert.ok(s.animating());
  clock.t += 3001;
  assert.ok(!s.animating(), 'banner and gain are over');
  s.apply('online.rank.changed', rank(2, 500, 400, 800, 0, 'reset'));
  assert.equal(s.rank.rank, 2);
  assert.equal(s.rankUp.rank, 4, 'a lower rank is not a rank-up (the old one has expired)');
});

test('rank: max rank (next = current) shows a full bar; bad data is refused whole', () => {
  const { s } = make();
  s.apply('online.rank.changed', rank(120, 5000000, 5000000, 5000000));
  assert.equal(s.rankPercent(), 100);
  const before = JSON.stringify(s.rank);
  for (const bad of [rank('9', 1, 0, 10), rank(-1, 1, 0, 10), rank(1.5, 1, 0, 10), rank(1, NaN, 0, 10), rank(1, 5, 10, 2),
    rank(1, Infinity, 0, 10), rank(100000, 1, 0, 10), { rank: 1 }])
    assert.equal(s.apply('online.rank.changed', bad), null, JSON.stringify(bad));
  assert.equal(JSON.stringify(s.rank), before);
  assert.ok(s.apply('online.rank.changed', rank(121, 5000100, 5000000, 5100000, -50)), 'a bad gain alone does not drop the rank');
  assert.equal(s.rpGain, null);
  s.apply('online.rank.changed', rank(121, 4000000, 5000000, 5100000));
  assert.equal(s.rankPercent(), 0, 'rp below the rank floor clamps to an empty bar');
});

// ---- objective ------------------------------------------------------------------------------
test('objective: text, optional position, distance from a known player position, empty clears', () => {
  const { s } = make();
  assert.equal(s.apply('online.objective', { text: 'Go to the race start.', x: 100, y: 200, z: 10 }), 'objective');
  assert.deepEqual(s.objective.target, { x: 100, y: 200, z: 10 });
  assert.equal(s.objectiveDistance({ x: 100, y: 230, z: 50 }), 50);
  assert.equal(s.objectiveDistance(null), null, 'no player position: no distance, nothing invented');
  assert.equal(s.objectiveDistance({ x: 'a', y: 0, z: 0 }), null);
  s.apply('online.objective', { text: 'Wait for the others.' });
  assert.equal(s.objective.target, null);
  assert.equal(s.objectiveDistance({ x: 0, y: 0, z: 0 }), null);
  s.apply('online.objective', { text: 'Half a point', x: 1, y: 2 });
  assert.equal(s.objective.target, null, 'an incomplete position is no position');
  assert.equal(s.apply('online.objective', { text: '' }), 'objective');
  assert.equal(s.objective, null);
  assert.equal(s.apply('online.objective', { text: '' }), null, 'clearing twice changes nothing');
  assert.equal(s.apply('online.objective', { text: 5 }), null);
});

test('objective: control and bidi characters are removed and the text is clipped to 120', () => {
  const { s } = make();
  s.apply('online.objective', { text: 'Go\u0000 to\n the ‮port​.' });
  assert.equal(s.objective.text, 'Go to the port.');
  s.apply('online.objective', { text: 'x'.repeat(5000) });
  assert.equal(s.objective.text.length, 120);
  s.apply('online.objective', { text: '\u{1F697}'.repeat(200) });
  assert.equal(Array.from(s.objective.text).length, 120, 'clipped by code points, no half surrogate');
  s.apply('online.objective', { text: 'Reach <b>the</b> & "dock"' });
  assert.equal(s.objective.text, 'Reach <b>the</b> & "dock"', 'markup is kept as text; the view uses textContent');
  assert.equal(OnlineState.distance(850.4), '850 m');
  assert.equal(OnlineState.distance(1234), '1.2 km');
});

// ---- race -----------------------------------------------------------------------------------
const lobby = (extra = {}) => Object.assign({ race_id: 'r1', name: 'Harbour Sprint', players: 3, max_players: 8, starts_in_ms: 20000 }, extra);

test('race: lobby, countdown 3-2-1-GO, checkpoints, positions with a live clock, finish', () => {
  const { s, clock } = make();
  assert.equal(s.apply('online.race.lobby', lobby()), 'race');
  assert.equal(s.race.phase, 'lobby');
  assert.equal(s.lobbySecondsLeft(), 20);
  clock.t += 4500;
  assert.equal(s.lobbySecondsLeft(), 16, 'rounded up');
  s.apply('online.race.lobby', lobby({ players: 5, starts_in_ms: 15000 }));
  assert.equal(s.race.players, 5);
  clock.t += 20000;
  assert.equal(s.lobbySecondsLeft(), 0, 'never negative');

  const labels = [];
  for (const n of [3, 2, 1, 0]) {
    assert.equal(s.apply('online.race.countdown', { seconds: n }), 'race');
    labels.push(s.countdownLabel());
    clock.t += 1000;
  }
  assert.deepEqual(labels, ['3', '2', '1', 'GO']);
  assert.equal(s.countdownLabel(), null, 'GO disappears after a second');
  assert.equal(s.race.phase, 'racing');
  assert.equal(s.lobbySecondsLeft(), null);

  s.apply('online.race.checkpoint', { index: 1, total: 12, lap: 1, laps: 2, next: { x: 1, y: 2, z: 3, radius: 8 }, after: null });
  assert.deepEqual(s.progress, { index: 1, total: 12, lap: 1, laps: 2 });
  s.apply('online.race.position', { position: 2, racers: 5, elapsed_ms: 12340 });
  assert.equal(s.raceElapsed(), 12340);
  clock.t += 250;
  assert.equal(s.raceElapsed(), 12590, 'the clock runs between updates');
  assert.equal(OnlineState.raceTime(s.raceElapsed()), '0:12.59');

  assert.equal(s.apply('online.race.finished', { position: 1, racers: 5, time_ms: 95432, cash: 5000, rp: 250 }), 'race');
  assert.equal(s.race.phase, 'finished');
  assert.deepEqual(s.result, { position: 1, racers: 5, time_ms: 95432, cash: 5000, rp: 250 });
  assert.equal(s.apply('online.race.position', { position: 3, racers: 5, elapsed_ms: 99999 }), null, 'late position after the finish');
  clock.t += 5000;
  assert.equal(s.raceElapsed(), 12340, 'the clock stops after the finish');
  assert.equal(OnlineState.ordinal(1) + OnlineState.ordinal(2) + OnlineState.ordinal(3) + OnlineState.ordinal(11) + OnlineState.ordinal(22), '1st2nd3rd11th22nd');
});

test('race: online.race.ended clears everything; a late end of another race does not', () => {
  const { s } = make();
  s.apply('online.race.lobby', lobby());
  s.apply('online.race.countdown', { seconds: 2 });
  s.apply('online.race.checkpoint', { index: 3, total: 10, lap: 1, laps: 1, next: null, after: null });
  s.apply('online.race.position', { position: 1, racers: 3, elapsed_ms: 1000 });
  s.apply('online.race.finished', { position: 1, racers: 3, time_ms: 60000, cash: 100, rp: 10 });
  assert.equal(s.apply('online.race.ended', { race_id: 'r0', reason: 'finished' }), null, 'another race');
  assert.ok(s.result);
  assert.equal(s.apply('online.race.ended', { race_id: 'r1', reason: 'finished' }), 'race');
  assert.deepEqual([s.race, s.countdown, s.progress, s.standing, s.result], [null, null, null, null, null]);
  assert.equal(s.apply('online.race.ended', { race_id: 'r1', reason: 'left' }), null, 'nothing left to clear');

  // Joined mid-race (no lobby seen): the end still clears, whatever its id.
  s.apply('online.race.position', { position: 2, racers: 2, elapsed_ms: 5 });
  assert.equal(s.race.race_id, null);
  assert.equal(s.apply('online.race.ended', { race_id: 'r9', reason: 'cancelled' }), 'race');
  assert.equal(s.standing, null);
});

test('race: a new lobby replaces the previous race; bad race data is refused', () => {
  const { s } = make();
  s.apply('online.race.lobby', lobby());
  s.apply('online.race.checkpoint', { index: 2, total: 5, lap: 1, laps: 1 });
  s.apply('online.race.lobby', lobby({ race_id: 'r2', name: 'Airport Loop' }));
  assert.equal(s.progress, null);
  assert.equal(s.race.name, 'Airport Loop');
  const refused = [
    ['online.race.lobby', lobby({ name: 7 })], ['online.race.lobby', lobby({ max_players: 0 })], ['online.race.lobby', lobby({ starts_in_ms: -5 })],
    ['online.race.lobby', lobby({ players: 'many' })],
    ['online.race.countdown', { seconds: -1 }], ['online.race.countdown', { seconds: 11 }], ['online.race.countdown', { seconds: '3' }], ['online.race.countdown', { seconds: 2.5 }],
    ['online.race.checkpoint', { index: 6, total: 5, lap: 1, laps: 1 }], ['online.race.checkpoint', { index: 1, total: 5, lap: 3, laps: 2 }],
    ['online.race.checkpoint', { index: 1, total: 0, lap: 1, laps: 1 }],
    ['online.race.position', { position: 9, racers: 8, elapsed_ms: 0 }], ['online.race.position', { position: 0, racers: 8, elapsed_ms: 0 }],
    ['online.race.position', { position: 1, racers: 8, elapsed_ms: -1 }],
    ['online.race.finished', { position: 1, racers: 8, time_ms: 'fast', cash: 1, rp: 1 }],
  ];
  for (const [n, d] of refused) assert.equal(s.apply(n, d), null, n + ' ' + JSON.stringify(d));
  assert.equal(s.race.phase, 'lobby');
  s.apply('online.race.lobby', lobby({ race_id: 'r2', name: 'x'.repeat(300), players: 12, max_players: 8, starts_in_ms: null }));
  assert.equal(s.race.name.length, 48);
  assert.equal(s.race.players, 8, 'never more players than places');
  assert.equal(s.lobbySecondsLeft(), null, 'unknown start time: no countdown invented');
  s.apply('online.race.finished', { position: 2, racers: 8, time_ms: 70000, cash: -5, rp: 'x' });
  assert.deepEqual([s.result.cash, s.result.rp], [0, 0], 'bad rewards show as none');
});

// ---- combat ---------------------------------------------------------------------------------
test('kill feed: last 5 entries, each for 6 s, with an injected clock; crashes have no killer', () => {
  const { s, clock } = make();
  for (let i = 1; i <= 7; i++) {
    assert.equal(s.apply('online.kill', { killer: 'Ace' + i, victim: 'Bo' + i, weapon: 'missile', killer_vehicle: 'jet' }), 'combat');
    clock.t += 500;
  }
  let feed = s.killFeed();
  assert.equal(feed.length, 5);
  assert.deepEqual(feed.map((k) => k.killer), ['Ace3', 'Ace4', 'Ace5', 'Ace6', 'Ace7']);
  clock.t += 4100; // Ace3 and Ace4 (added at +1000 and +1500) are over 6 s old, Ace5 (+2000) is not
  feed = s.killFeed();
  assert.deepEqual(feed.map((k) => k.killer), ['Ace5', 'Ace6', 'Ace7']);
  s.apply('online.kill', { killer: '', victim: 'Cy', weapon: '' });
  assert.equal(s.killFeed().at(-1).killer, '');
  s.apply('online.kill', { victim: 'Dee' });
  assert.equal(s.killFeed().at(-1).killer, '', 'a missing killer is a crash');
  clock.t += 6000;
  assert.deepEqual(s.killFeed(), []);
  assert.ok(!s.animating());
});

test('kill feed: bad entries are refused and names are clipped', () => {
  const { s } = make();
  for (const bad of [{ killer: 'A', victim: '' }, { killer: 'A' }, { killer: 3, victim: 'B' }, { killer: 'A', victim: ['B'] }])
    assert.equal(s.apply('online.kill', bad), null, JSON.stringify(bad));
  s.apply('online.kill', { killer: 'K'.repeat(100), victim: 'V‮\u0007ictim', weapon: 7 });
  const k = s.killFeed()[0];
  assert.equal(k.killer.length, 32);
  assert.equal(k.victim, 'Victim');
  assert.equal(k.weapon, '', 'a non-string weapon is left out, the entry kept');
});

test('lock and missile warnings', () => {
  const { s, clock } = make();
  assert.equal(s.apply('online.lock', { state: 'locking', by: 'Ace' }), 'combat');
  assert.deepEqual(s.lock, { state: 'locking', by: 'Ace' });
  s.apply('online.lock', { state: 'locked', by: 42 });
  assert.deepEqual(s.lock, { state: 'locked', by: '' });
  assert.equal(s.apply('online.lock', { state: 'LOCKED' }), null);
  assert.equal(s.apply('online.lock', { state: 'none' }), 'combat');
  assert.equal(s.lock, null);

  assert.equal(s.apply('online.missile', { state: 'incoming' }), 'combat');
  assert.ok(s.missileIncoming());
  assert.equal(s.apply('online.missile', { state: 'clear' }), 'combat');
  assert.ok(!s.missileIncoming());
  assert.equal(s.apply('online.missile', { state: 'boom' }), null);
  s.apply('online.missile', { state: 'incoming' });
  clock.t += 15000;
  assert.ok(!s.missileIncoming(), 'a lost "clear" cannot leave the warning on');
});

test('weapon box: weapon, ammo, own lock state; empty weapon hides it; bad data refused', () => {
  const { s } = make();
  assert.equal(s.apply('online.weapon', { weapon: 'cannon', ammo: 480, max_ammo: 500, lock_state: 'none' }), 'combat');
  assert.deepEqual(s.weapon, { weapon: 'cannon', ammo: 480, max_ammo: 500, lock_state: 'none' });
  s.apply('online.weapon', { weapon: 'missile', ammo: 2, max_ammo: 4, lock_state: 'locked' });
  assert.equal(s.weapon.lock_state, 'locked');
  s.apply('online.weapon', { weapon: 'missile', ammo: 2, max_ammo: 4, lock_state: 'weird' });
  assert.equal(s.weapon.lock_state, 'none', 'an unknown lock state shows no lock');
  for (const bad of [{ weapon: 'missile', ammo: 5, max_ammo: 4 }, { weapon: 'missile', ammo: -1, max_ammo: 4 }, { weapon: 'missile', ammo: 1 },
    { weapon: 9, ammo: 1, max_ammo: 4 }, { ammo: 1, max_ammo: 4 }])
    assert.equal(s.apply('online.weapon', bad), null, JSON.stringify(bad));
  assert.equal(s.apply('online.weapon', { weapon: '' }), 'combat');
  assert.equal(s.weapon, null);
});

test('a new connection or character clears the race, objective and combat but keeps the rank', () => {
  const { s } = make();
  s.apply('online.rank.changed', rank(5, 10, 0, 100));
  s.apply('online.objective', { text: 'Fly to the airfield.' });
  s.apply('online.race.lobby', lobby());
  s.apply('online.kill', { killer: 'A', victim: 'B' });
  s.apply('online.lock', { state: 'locked', by: 'A' });
  s.apply('online.missile', { state: 'incoming' });
  s.apply('online.weapon', { weapon: 'cannon', ammo: 1, max_ammo: 2, lock_state: 'none' });
  s.resetTransient();
  assert.deepEqual([s.objective, s.race, s.lock, s.missile, s.weapon, s.kills.length], [null, null, null, null, null, 0]);
  assert.equal(s.rank.rank, 5);
});

// ---- scope update: on-foot trials, results card, menu replies -----------------------------------
test('race mode: an on-foot lobby reads TRIAL, a vehicle or unknown mode reads RACE', () => {
  const { s } = make();
  assert.equal(s.raceLabel(), 'RACE', 'no race');
  s.apply('online.race.lobby', lobby({ mode: 'foot', name: 'Marina Steps' }));
  assert.equal(s.race.mode, 'foot');
  assert.equal(s.raceLabel(), 'TRIAL');
  s.apply('online.race.countdown', { seconds: 0 });
  s.apply('online.race.checkpoint', { index: 2, total: 6, lap: 1, laps: 1 });
  assert.equal(s.raceLabel(), 'TRIAL', 'the mode survives the start');
  s.apply('online.race.finished', { position: 1, racers: 1, time_ms: 41230, cash: 250, rp: 40 });
  assert.equal(s.resultCard().title, 'TRIAL COMPLETE');
  s.apply('online.race.lobby', lobby({ race_id: 'r2', mode: 'vehicle' }));
  assert.equal(s.raceLabel(), 'RACE');
  s.apply('online.race.lobby', lobby({ race_id: 'r3', mode: 'hovercraft' }));
  assert.equal(s.race.mode, null);
  assert.equal(s.raceLabel(), 'RACE');
});

test('results card: a race result until the race ends; a generic activity result for 10 s', () => {
  const { s, clock } = make();
  assert.equal(s.resultCard(), null);
  s.apply('online.race.lobby', lobby({ mode: 'vehicle' }));
  s.apply('online.race.finished', { position: 2, racers: 4, time_ms: 80000, cash: 1200, rp: 90 });
  assert.deepEqual(s.resultCard(), { title: 'RACE FINISHED', position: 2, racers: 4, time_ms: 80000, cash: 1200, rp: 90 });
  clock.t += 60000;
  assert.ok(s.resultCard(), 'stays until online.race.ended');
  s.apply('online.race.ended', { race_id: 'r1', reason: 'finished' });
  assert.equal(s.resultCard(), null);

  assert.equal(s.apply('online.activity.result', { title: 'Delivery done', cash: 300, rp: 25, position: 5, racers: 3 }), 'race');
  const c = s.resultCard();
  assert.equal(c.title, 'Delivery done');
  assert.deepEqual([c.position, c.racers, c.time_ms, c.cash, c.rp], [null, null, null, 300, 25], 'a position beyond the racers is left out');
  assert.ok(s.animating());
  clock.t += 10000;
  assert.equal(s.resultCard(), null);
  assert.equal(s.apply('online.activity.result', { title: '' }), null);
  assert.equal(s.apply('online.activity.result', { cash: 5 }), null);
});

test('menu: profile reply is checked field by field', () => {
  assert.equal(OnlineState.parseProfile(null), null);
  assert.equal(OnlineState.parseProfile({}), null, 'nothing usable');
  assert.equal(OnlineState.parseProfile([1, 2]), null);
  const p = OnlineState.parseProfile({ name: 'Ana\u202e', rank: 12, rp: 15000, rank_rp: 12000, next_rank_rp: 18000, cash: 2500,
    stats: { races_won: 3, best_trial: '0:41.23', bad: { x: 1 }, nan: NaN } });
  assert.deepEqual(p, { name: 'Ana', rank: 12, rp: 15000, rank_rp: 12000, next_rank_rp: 18000, rp_to_next: 3000, cash: 2500,
    stats: [{ label: 'races won', value: 3 }, { label: 'best trial', value: '0:41.23' }] });
  const q = OnlineState.parseProfile({ rank: 'x', rp: 10, stats: [{ label: 'Kills', value: 4 }, 'junk', { label: '', value: 1 }] });
  assert.deepEqual([q.rank, q.rp, q.rp_to_next, q.stats], [null, 10, null, [{ label: 'Kills', value: 4 }]]);
  const many = OnlineState.parseProfile({ stats: Object.fromEntries(Array.from({ length: 50 }, (_, i) => ['s' + i, i])) });
  assert.equal(many.stats.length, 8);
});

test('menu: activities list keeps valid entries only (at most 20)', () => {
  assert.equal(OnlineState.parseActivities('no'), null);
  assert.equal(OnlineState.parseActivities({ activities: 'no' }), null);
  assert.deepEqual(OnlineState.parseActivities([]), []);
  const l = OnlineState.parseActivities({ activities: [
    { id: 'trial-1', name: 'Marina Steps', kind: 'trial', mode: 'foot', players: 9, max_players: 4, state: 'lobby', joined: true },
    { id: 7, name: 'Harbour Sprint', mode: 'boat', players: 'x', joinable: false },
    { id: { a: 1 }, name: 'bad id' }, { id: 'no-name' }, null, 'junk'] });
  assert.deepEqual(l, [
    { id: 'trial-1', name: 'Marina Steps', kind: 'trial', mode: 'foot', players: 4, max_players: 4, state: 'lobby', joined: true, joinable: true },
    { id: 7, name: 'Harbour Sprint', kind: '', mode: null, players: null, max_players: null, state: '', joined: false, joinable: false }]);
  const big = OnlineState.parseActivities(Array.from({ length: 100 }, (_, i) => ({ id: i, name: 'A' + i })));
  assert.equal(big.length, 20);
});

test('menu: session reply', () => {
  assert.equal(OnlineState.parseSession({}), null);
  assert.equal(OnlineState.parseSession('x'), null);
  assert.deepEqual(OnlineState.parseSession({ server: 'SixM Online Test', players: 3, capacity: 16, rtt_ms: 41, jitter_ms: -2, loss_pct: 0.5, region: 'eu' }),
    { server: 'SixM Online Test', players: 3, capacity: 16, rtt_ms: 41, jitter_ms: null, loss_pct: 0.5, region: 'eu' });
  assert.equal(OnlineState.parseSession({ loss_pct: 140 }), null, 'out of range is unknown');
});

test('online.notify: short notifications, clipped to 120, 6 s each, at most 3', () => {
  const { s, clock } = make();
  assert.equal(OnlineState.MODULE_OF['online.notify'], 'notify');
  assert.equal(s.apply('online.notify', { text: 'You joined Marina Steps.' }), 'notify');
  assert.deepEqual(s.notifications().map((n) => n.text), ['You joined Marina Steps.']);
  for (const bad of [{ text: '' }, { text: 7 }, {}, { text: '\u0000\u202e' }]) assert.equal(s.apply('online.notify', bad), null, JSON.stringify(bad));
  s.apply('online.notify', { text: 'y'.repeat(400) });
  assert.equal(s.notifications().at(-1).text.length, 120);
  clock.t += 1000;
  s.apply('online.notify', { text: 'b' }); s.apply('online.notify', { text: 'c' });
  assert.deepEqual(s.notifications().map((n) => n.text), ['y'.repeat(120), 'b', 'c'], 'the oldest goes first');
  assert.ok(s.animating());
  clock.t += 5000;
  assert.deepEqual(s.notifications().map((n) => n.text), ['b', 'c'], 'expired after 6 s');
  clock.t += 1000;
  assert.deepEqual(s.notifications(), []);
  assert.ok(!s.animating());
});

test('menu: the server activity list ({instances: [{instance_id, type, ...}]})', () => {
  const list = OnlineState.parseActivities({ instances: [
    { instance_id: 'trial.marina#3', type: 'race', name: 'Marina Sprint', mode: 'foot', state: 'lobby', players: 2, max_players: 8, joined: true },
    { instance_id: 7, name: '' },
  ] });
  assert.equal(list.length, 1);
  assert.equal(list[0].id, 'trial.marina#3');
  assert.equal(list[0].kind, 'race');
  assert.equal(list[0].mode, 'foot');
  assert.equal(list[0].joined, true);
});

test('colour codes from the server are stripped on the page', () => {
  assert.equal(OnlineState.text('Go to the ~y~trial start~s~.', 120), 'Go to the trial start.');
});
