// HUD: read-only overlay. It displays what the game client and the server report and never decides
// anything.
//
// Core (always): the multiplayer status line, from the SixM client's own session lifecycle
// (sixm.session.get / sixm.session.changed): server, state, round-trip latency, players. Pages and
// server scripts cannot send it.
// Optional modules, chosen by the server (gameplay.toml [ui] hud_modules, default "vitals" and
// "vehicle"): vitals (health, armour), location, needs, voice, vehicle, economy (cash, bank, job),
// cash (cash only, shown for a few seconds when it changes). SixM Online adds rank, objective,
// race, combat and menu (online.js). With the menu module the status line stays minimal (state
// and ping); server name, players and latency details are in the menu's Session section.
// A block appears only once its data arrives; unknown values show as unknown, never as zero.
// Without a SixM session host (the demo host) every module is on and the status line is hidden.
'use strict';
const { h, $ } = mx;
const DIRS = ['N', 'NE', 'E', 'SE', 'S', 'SW', 'W', 'NW'];
const STATES = {
  connecting: 'Connecting', authenticating: 'Signing in', loading_character: 'Loading character',
  synchronising_world: 'Synchronising world', spawning: 'Spawning', connected: 'Connected',
  reconnecting: 'Reconnecting', disconnected: 'Disconnected', failed: 'Connection failed'
};
const hud = new HudState();
let lastCash = null;
let updates = 0;
let snapshotTimer = 0, compactTimer = 0, cashTimer = 0;
// online.js adds functions here: called with the applySession result on a session change, and with
// null when the modules change.
const hudHooks = [];
const CASH_SHOW_MS = 6000;

// ---- vitals -----------------------------------------------------------------------------------
const bars = {};
for (const [kind, ico] of [['health', 'heart'], ['armor', 'shield']]) {
  const fill = h('span', { class: 'fill' });
  const value = h('span', { class: 'value' }, '—');
  const el = h('div', { class: 'stat unknown', 'data-kind': kind, title: mx.titleCase(kind) + ' unknown' },
    h('span', { class: 'ico' }, mx.icon(ico)), h('span', { class: 'track' }, fill), value);
  bars[kind] = { el, fill, value };
  $('#bars').append(el);
}
function setBar(kind, value, max) {
  const b = bars[kind], p = HudState.percent(value, max);
  b.el.classList.toggle('unknown', p === null);
  b.fill.style.width = (p === null ? 0 : p) + '%';
  b.value.textContent = p === null ? '—' : String(Math.round(value));
  b.el.classList.toggle('low', kind === 'health' && p !== null && p <= 25);
  b.el.title = mx.titleCase(kind) + (p === null ? ' unknown' : ' ' + Math.round(value) + ' / ' + Math.round(max));
}
function renderVitals() {
  const v = hud.vitals;
  // Hidden until there is something to show: the player is in, or the server already sent vitals.
  // Not drawn here when the game shows health and armour itself (session native.health).
  $('#vitals').hidden = !hud.has('vitals') || !hud.cef('health') || (!v && !hud.connected());
  setBar('health', v ? v.health : null, v ? v.max_health : null);
  setBar('armor', v ? v.armor : null, v ? v.max_armor : null);
  $('#vitals').classList.toggle('dead', !!v && v.state === 'dead');
}

// ---- needs and voice ---------------------------------------------------------------------------
const needs = {};
for (const [kind, ico] of [['hunger', 'food'], ['thirst', 'drop'], ['stamina', 'bolt']]) {
  const level = h('span', { class: 'level' });
  const el = h('div', { class: 'need', 'data-kind': kind, title: mx.titleCase(kind), hidden: true }, level, mx.icon(ico));
  needs[kind] = { el, level };
  $('#needs').append(el);
}
const voice = h('div', { class: 'need voice', hidden: true }, mx.icon('mic'), h('span', {}, 'normal'));
$('#needs').append(voice);
const pct = (v) => Math.max(0, Math.min(100, Number(v) || 0));
function setNeed(kind, v) {
  const n = needs[kind];
  n.el.hidden = false;
  n.level.style.height = pct(v) + '%';
  n.el.classList.toggle('low', kind !== 'stamina' && pct(v) <= 20);
  n.el.title = mx.titleCase(kind) + ' ' + Math.round(pct(v)) + '%';
}

// ---- hud.status / wallet / jobs (optional modules) ---------------------------------------------
function render(s) {
  if (hud.has('vitals') && (typeof s.health === 'number' || typeof s.armor === 'number') && hud.standalone) {
    hud.applyVitalsEvent(s); // the demo host's hud.status carries the vitals
    renderVitals();
  }
  if (hud.has('needs')) for (const kind of Object.keys(needs)) if (typeof s[kind] === 'number') setNeed(kind, s[kind]);
  if (hud.has('cash') && !hud.has('economy') && typeof s.cash === 'number' && Number.isFinite(s.cash)) {
    // Cash only, while relevant: a few seconds after it changes (and once at the start).
    if (lastCash !== s.cash) {
      showDelta(lastCash, s.cash);
      $('#cash').textContent = mx.money(s.cash);
      $('#wallet').hidden = false;
      clearTimeout(cashTimer);
      cashTimer = setTimeout(() => { $('#wallet').hidden = true; }, CASH_SHOW_MS);
    }
    lastCash = s.cash;
  }
  if (hud.has('economy')) {
    if (typeof s.cash === 'number') {
      $('#wallet').hidden = false;
      $('#cash').textContent = mx.money(s.cash);
      showDelta(lastCash, s.cash);
      lastCash = s.cash;
    }
    if (typeof s.bank === 'number') { $('#wallet').hidden = false; $('#bank').textContent = mx.money(s.bank); }
    if (s.job) { $('#job').parentElement.hidden = false; $('#job').textContent = mx.titleCase(s.job); }
  }
  if (hud.has('location')) {
    if (typeof s.heading === 'number') { $('#location').hidden = false; $('#heading').textContent = DIRS[Math.round((((s.heading % 360) + 360) % 360) / 45) % 8]; }
    if (s.street) { $('#location').hidden = false; $('#street').textContent = s.street; }
    if (s.time) $('#time').textContent = s.time;
  }
  if (hud.has('voice')) {
    if (typeof s.voice === 'string') { voice.hidden = false; voice.lastChild.textContent = s.voice; }
    if (typeof s.talking === 'boolean') voice.classList.toggle('talking', s.talking);
  }
  if (hud.has('vehicle')) {
    if (typeof s.speed === 'number') {
      $('#vehicle').hidden = false;
      $('#speed').textContent = String(Math.max(0, Math.round(s.speed)));
      if (s.speed_unit) $('#speed-unit').textContent = String(s.speed_unit).toUpperCase();
      if (s.gear !== undefined && s.gear !== null) $('#gear').textContent = String(s.gear);
      if (typeof s.fuel === 'number') { $('#fuel-fill').style.width = pct(s.fuel) + '%'; $('.fuel').classList.toggle('low', pct(s.fuel) <= 15); }
      if (typeof s.seatbelt === 'boolean') $('#belt').classList.toggle('on', s.seatbelt);
    } else if (s.speed === null) {
      $('#vehicle').hidden = true; // the server says the player left the vehicle
    }
  }
}
function showDelta(from, to) {
  if (from === null || from === to) return;
  const d = to - from, delta = $('#delta');
  delta.textContent = (d > 0 ? '+' : '−') + mx.money(Math.abs(d));
  delta.className = 'delta ' + (d > 0 ? 'plus' : 'minus');
  void delta.offsetWidth;
  delta.classList.add('show');
}
function applyModules() {
  const cashOnly = hud.has('cash') && !hud.has('economy');
  $('#wallet').classList.toggle('cash-only', cashOnly);
  if (!hud.has('economy')) { if (!cashOnly) $('#wallet').hidden = true; $('#job').parentElement.hidden = true; }
  if (!hud.has('location')) $('#location').hidden = true;
  if (!hud.has('needs')) for (const n of Object.values(needs)) n.el.hidden = true;
  if (!hud.has('voice')) voice.hidden = true;
  if (!hud.has('vehicle')) $('#vehicle').hidden = true;
  renderVitals();
  for (const f of hudHooks) f(null);
}

// ---- session status (core) ---------------------------------------------------------------------
function renderSession() {
  const s = hud.session, el = $('#session');
  // SixM Online: the game draws the session card itself (native.session), with the same states and reasons.
  if (hud.standalone || !s || (s.native && s.native.session === true)) { el.hidden = true; return; }
  el.hidden = false;
  el.dataset.state = s.state;
  el.classList.toggle('minimal', hud.has('menu')); // details live in the menu
  $('#session-state').textContent = STATES[s.state] || s.state;
  $('#session-server').textContent = s.server || 'SixM';
  const rtt = s.rtt || {};
  const ping = $('#session-ping');
  ping.textContent = rtt.state === 'unavailable' || typeof rtt.ms !== 'number' ? '— ms' : rtt.ms + ' ms';
  ping.classList.toggle('stale', rtt.state === 'stale');
  ping.title = rtt.state === 'stale' ? 'No reply from the server recently' : rtt.state === 'unavailable' ? 'Latency not measured yet' : 'Round trip to the server';
  const players = $('#session-players');
  players.hidden = typeof s.players !== 'number';
  if (typeof s.players === 'number') players.textContent = s.players + '/' + s.capacity;
  $('#session-message').textContent = s.message || '';
  $('#session-message').hidden = !s.message;
  // Expanded while joining or after a problem; compact a few seconds after the player is in. The
  // timer starts on the change to connected only: latency updates every 2 s must not restart it.
  if (s.state !== 'connected') { clearTimeout(compactTimer); compactTimer = 0; el.classList.remove('compact'); }
  else if (!compactTimer && !el.classList.contains('compact')) compactTimer = setTimeout(() => { compactTimer = 0; if (hud.session && hud.session.state === 'connected') el.classList.add('compact'); }, 4000);
}

// ---- data flow ---------------------------------------------------------------------------------
function requestSnapshot() {
  clearTimeout(snapshotTimer);
  const seq = hud.eventSeq;
  msix.request('hud.snapshot').then((r) => {
    if (hud.has('vitals') && hud.applySnapshot(r, seq)) renderVitals();
    if (!hud.standalone) return;
    updates++;
    render(r);
  }, (e) => {
    if (e.code === 'loading') {
      const wait = hud.retryAfterLoading(); // bounded; the next session change asks again
      if (wait !== null) snapshotTimer = setTimeout(requestSnapshot, wait);
    } else console.warn('hud.snapshot failed', e.code);
  });
}
function onSession(s) {
  const r = hud.applySession(s);
  if (!r.changed) return;
  applyModules();
  renderSession();
  for (const f of hudHooks) f(r);
  if (r.refetch) requestSnapshot();
}

msix.on('sixm.session.changed', onSession);
msix.on('player.vitals', (v) => { if (hud.applyVitalsEvent(v)) renderVitals(); });
msix.on('player.respawned', (v) => { if (hud.applyVitalsEvent(Object.assign({ state: 'alive' }, v))) renderVitals(); });
msix.on('player.died', () => { if (hud.applyDied()) renderVitals(); });
msix.on('hud.status', (s) => { updates++; render(s); });
msix.on('wallet.changed', (w) => render(w));
msix.script.on('jobs.changed', (d) => render({ job: d.job }));

// A HUD opened late (or reloaded by CEF) asks for the current session instead of waiting for a change.
msix.request('sixm.session.get').then((s) => {
  if (s && typeof s === 'object') onSession(s); // else the game has no status yet: sixm.session.changed follows
}, () => { hud.standalone = true; applyModules(); renderSession(); requestSnapshot(); });
applyModules();

selftestReport('hud', async () => {
  await until(() => updates >= 2, 6000);
  expect(hud.standalone, 'the demo host has no SixM session: the HUD shows every module');
  expect(/^\$[\d,]+$/.test($('#cash').textContent), 'cash rendered');
  expect(parseFloat(bars.health.fill.style.width) > 0, 'health bar filled');
  expect(needs.hunger.el.hidden, 'only the blocks the server sends are shown');
  expect($('#session').hidden, 'no status line without a SixM session');
  return updates + ' status updates rendered';
});
