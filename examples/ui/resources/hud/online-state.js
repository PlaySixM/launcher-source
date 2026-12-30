// SixM Online HUD state: rank, objective line, races and air combat. Merges the online.* script
// events (contract v1) into plain data the view draws.
// Every field is untrusted: wrong types, out-of-range numbers and unknown events are refused, and
// strings are stripped of control characters and clipped. Time comes from an injected clock (ms),
// so tests/online-state.test.mjs runs it under node without timers. No DOM here.
'use strict';
(function (root) {
  const RANK_MAX = 9999, RP_MAX = 1e12, MONEY_MAX = 1e10, COORD_MAX = 1e6;
  const RANK_UP_MS = 3000, RP_GAIN_MS = 2500, GO_MS = 1000, COUNT_MS = 1500;
  const KILL_MS = 6000, KILL_MAX = 5, MISSILE_SAFETY_MS = 15000, RESULT_MS = 10000, NOTE_MS = 6000, NOTE_MAX = 3;
  const RACE_TIME_MAX = 24 * 3600 * 1000;

  // ---- input checks ---------------------------------------------------------------------------
  /** A whole number in [lo, hi], or null. Fractions are refused, not rounded: they mean bad data. */
  const int = (v, lo, hi) => (typeof v === 'number' && Number.isInteger(v) && v >= lo && v <= hi ? v : null);
  const num = (v, lo, hi) => (typeof v === 'number' && Number.isFinite(v) && v >= lo && v <= hi ? v : null);
  // C0/C1 controls, zero-width and bidi formatting characters: never shown.
  const STRIP = /[\u0000-\u001f\u007f-\u009f​-‏‪-‮⁠-⁩﻿]/g;
  /** A display string: controls removed, whitespace collapsed, at most n code points; null if not a string. */
  function text(v, n) {
    if (typeof v !== 'string') return null;
    // Colour codes (~y~, ~b~, ~r~, ~g~, ~s~...) are for the game-side presenter; the page shows plain text.
    const s = v.slice(0, n * 4).replace(/~[a-z]~/g, '').replace(STRIP, '').replace(/\s+/g, ' ').trim();
    const cps = Array.from(s);
    return cps.length > n ? cps.slice(0, n).join('') : s;
  }
  function point(v) {
    if (!v || typeof v !== 'object') return null;
    const x = num(v.x, -COORD_MAX, COORD_MAX), y = num(v.y, -COORD_MAX, COORD_MAX), z = num(v.z, -COORD_MAX, COORD_MAX);
    return x === null || y === null || z === null ? null : { x, y, z };
  }
  const isObj = (v) => !!v && typeof v === 'object' && !Array.isArray(v);

  class OnlineState {
    /// now: () => milliseconds (Date.now in the page, a fake clock in tests).
    constructor(now) {
      this.now = typeof now === 'function' ? now : () => Date.now();
      this.rank = null;      // {rank, rp, rank_rp, next_rank_rp}
      this.rpGain = null;    // {amount, until}
      this.rankUp = null;    // {rank, until}
      this.objective = null; // {text, target: {x,y,z} | null}
      this.kills = [];       // [{killer, victim, weapon, at}], newest last
      this.lock = null;      // {state: 'locking'|'locked', by}
      this.missile = null;   // {since}
      this.weapon = null;    // {weapon, ammo, max_ammo, lock_state}
      this.activityResult = null; // {title, position, racers, time_ms, cash, rp, until}
      this.notes = [];       // [{text, at}], newest last
      this.clearRace();
    }

    clearRace() {
      this.race = null;      // {phase: 'lobby'|'countdown'|'racing'|'finished', race_id, name, mode, players, max_players, starts_at}
      this.countdown = null; // {seconds, until}
      this.progress = null;  // {index, total, lap, laps}
      this.standing = null;  // {position, racers, elapsed_ms, at}
      this.result = null;    // {position, racers, time_ms, cash, rp}
    }
    /// A new connection or character: what was shown belongs to the previous one. The rank stays
    /// until the server's login rank event replaces it (it may arrive before "connected").
    resetTransient() {
      this.clearRace();
      this.objective = null;
      this.kills = [];
      this.lock = null;
      this.missile = null;
      this.weapon = null;
      this.activityResult = null;
    }

    /// Applies one event. Returns the HUD module it changed ('rank', 'objective', 'race', 'combat'),
    /// or null when the event is unknown or its data is refused.
    apply(name, data) {
      const f = typeof name === 'string' && Object.prototype.hasOwnProperty.call(HANDLERS, name) ? HANDLERS[name] : null;
      if (!f || !isObj(data)) return null;
      return f.call(this, data) ? MODULE_OF[name] : null;
    }

    // ---- progression ----------------------------------------------------------------------------
    onRank(d) {
      const rank = int(d.rank, 0, RANK_MAX), rp = int(d.rp, 0, RP_MAX);
      const lo = int(d.rank_rp, 0, RP_MAX), hi = int(d.next_rank_rp, 0, RP_MAX);
      if (rank === null || rp === null || lo === null || hi === null || hi < lo) return false;
      const gained = int(d.gained, 0, RP_MAX) || 0; // a missing or bad gain is not shown, the rest still is
      const t = this.now();
      if (this.rank && rank > this.rank.rank) this.rankUp = { rank, until: t + RANK_UP_MS };
      if (gained > 0) this.rpGain = { amount: gained, until: t + RP_GAIN_MS };
      this.rank = { rank, rp, rank_rp: lo, next_rank_rp: hi };
      return true;
    }
    /// Progress through the current rank, 0-100. Full at the top rank (next = current).
    rankPercent() {
      const r = this.rank;
      if (!r) return null;
      if (r.next_rank_rp <= r.rank_rp) return 100;
      return Math.max(0, Math.min(100, ((r.rp - r.rank_rp) / (r.next_rank_rp - r.rank_rp)) * 100));
    }

    // ---- objective --------------------------------------------------------------------------------
    onObjective(d) {
      const t = text(d.text, 120);
      if (t === null) return false;
      if (t === '') { const had = this.objective !== null; this.objective = null; return had; }
      this.objective = { text: t, target: point(d) };
      return true;
    }
    /// Metres from `from` ({x,y,z}) to the objective's position, or null when either is unknown.
    objectiveDistance(from) {
      const a = this.objective && this.objective.target, b = point(from);
      if (!a || !b) return null;
      return Math.hypot(a.x - b.x, a.y - b.y, a.z - b.z);
    }

    // ---- races ------------------------------------------------------------------------------------
    onLobby(d) {
      const name = text(d.name, 48), players = int(d.players, 0, 256), max = int(d.max_players, 1, 256);
      const startsIn = d.starts_in_ms === null || d.starts_in_ms === undefined ? null : int(d.starts_in_ms, 0, 3600000);
      if (name === null || players === null || max === null) return false;
      if (d.starts_in_ms !== null && d.starts_in_ms !== undefined && startsIn === null) return false;
      const id = race_id(d.race_id);
      if (!this.race || this.race.race_id !== id || this.race.phase !== 'lobby') this.clearRace(); // another race, or a new lobby
      const mode = d.mode === 'foot' || d.mode === 'vehicle' ? d.mode : null;
      this.race = { phase: 'lobby', race_id: id, name: name || 'Race', mode, players: Math.min(players, max), max_players: max,
        starts_at: startsIn === null ? null : this.now() + startsIn };
      return true;
    }
    onCountdown(d) {
      const s = int(d.seconds, 0, 10);
      if (s === null) return false;
      this.ensureRace().phase = s === 0 ? 'racing' : 'countdown';
      this.countdown = { seconds: s, until: this.now() + (s === 0 ? GO_MS : COUNT_MS) };
      return true;
    }
    onCheckpoint(d) {
      const total = int(d.total, 1, 1000), laps = int(d.laps, 1, 100);
      if (total === null || laps === null) return false;
      const index = int(d.index, 0, total), lap = int(d.lap, 1, laps);
      if (index === null || lap === null) return false;
      this.toRacing();
      this.progress = { index, total, lap, laps };
      return true;
    }
    onPosition(d) {
      const racers = int(d.racers, 1, 256);
      if (racers === null) return false;
      const position = int(d.position, 1, racers), elapsed = int(d.elapsed_ms, 0, RACE_TIME_MAX);
      if (position === null || elapsed === null) return false;
      if (this.race && this.race.phase === 'finished') return false; // a late update after the finish card
      this.toRacing();
      this.standing = { position, racers, elapsed_ms: elapsed, at: this.now() };
      return true;
    }
    onFinished(d) {
      const racers = int(d.racers, 1, 256);
      if (racers === null) return false;
      const position = int(d.position, 1, racers), time = int(d.time_ms, 0, RACE_TIME_MAX);
      if (position === null || time === null) return false;
      const cash = int(d.cash, 0, MONEY_MAX), rp = int(d.rp, 0, RP_MAX);
      this.ensureRace().phase = 'finished';
      this.countdown = null;
      this.result = { position, racers, time_ms: time, cash: cash || 0, rp: rp || 0 };
      return true;
    }
    onEnded(d) {
      if (!this.race && !this.progress && !this.standing && !this.result && !this.countdown) return false;
      const id = race_id(d.race_id);
      // The end of another race (a late event from the previous one) leaves the current one alone.
      if (this.race && this.race.race_id !== null && id !== null && id !== this.race.race_id) return false;
      this.clearRace();
      return true;
    }
    ensureRace() {
      if (!this.race) this.race = { phase: 'racing', race_id: null, name: 'Race', mode: null, players: null, max_players: null, starts_at: null };
      return this.race;
    }
    toRacing() {
      const r = this.ensureRace();
      if (r.phase === 'lobby' || r.phase === 'countdown') r.phase = 'racing';
    }
    /// 'TRIAL' for an on-foot checkpoint trial, 'RACE' otherwise (also when the mode is unknown).
    raceLabel() { return this.race && this.race.mode === 'foot' ? 'TRIAL' : 'RACE'; }

    // ---- results card (any activity) -----------------------------------------------------------------
    /// online.activity.result (proposed, not in contract v1): a results card for any activity, 10 s.
    onActivityResult(d) {
      const title = text(d.title, 32);
      if (!title) return false;
      const card = { title, position: null, racers: null, time_ms: null, cash: int(d.cash, 0, MONEY_MAX) || 0, rp: int(d.rp, 0, RP_MAX) || 0 };
      const racers = int(d.racers, 1, 256), position = racers === null ? null : int(d.position, 1, racers);
      if (position !== null) { card.position = position; card.racers = racers; }
      card.time_ms = int(d.time_ms, 0, RACE_TIME_MAX);
      card.until = this.now() + RESULT_MS;
      this.activityResult = card;
      return true;
    }
    /// The card to show: a finished race (until online.race.ended), else a recent activity result.
    resultCard() {
      if (this.result) {
        const r = this.result;
        return { title: this.raceLabel() === 'TRIAL' ? 'TRIAL COMPLETE' : 'RACE FINISHED', position: r.position, racers: r.racers, time_ms: r.time_ms, cash: r.cash, rp: r.rp };
      }
      const a = this.activityResult;
      if (a && this.now() < a.until) return a;
      this.activityResult = null;
      return null;
    }

    /// The race clock: the last reported time plus what passed since, while racing.
    raceElapsed() {
      const s = this.standing;
      if (!s) return null;
      if (!this.race || this.race.phase !== 'racing') return s.elapsed_ms;
      return Math.min(RACE_TIME_MAX, s.elapsed_ms + Math.max(0, this.now() - s.at));
    }
    /// Lobby countdown in whole seconds (rounded up), or null when the start time is unknown.
    lobbySecondsLeft() {
      if (!this.race || this.race.phase !== 'lobby' || this.race.starts_at === null) return null;
      return Math.max(0, Math.ceil((this.race.starts_at - this.now()) / 1000));
    }
    /// The big centred number: 3, 2, 1, 'GO', or null when nothing is shown.
    countdownLabel() {
      const c = this.countdown;
      if (!c || this.now() >= c.until) return null;
      return c.seconds === 0 ? 'GO' : String(c.seconds);
    }

    // ---- air combat ---------------------------------------------------------------------------------
    onKill(d) {
      const victim = text(d.victim, 32), killer = d.killer === undefined || d.killer === null ? '' : text(d.killer, 32);
      if (!victim || killer === null) return false;
      const weapon = text(d.weapon, 24) || '';
      this.kills.push({ killer, victim, weapon, at: this.now() });
      if (this.kills.length > KILL_MAX) this.kills.splice(0, this.kills.length - KILL_MAX);
      return true;
    }
    /// The kill feed now: at most 5 entries, each for 6 s. Drops expired ones.
    killFeed() {
      const t = this.now();
      this.kills = this.kills.filter((k) => t - k.at < KILL_MS && t >= k.at);
      return this.kills.slice();
    }
    onLock(d) {
      if (d.state === 'none') { const had = this.lock !== null; this.lock = null; return had; }
      if (d.state !== 'locking' && d.state !== 'locked') return false;
      this.lock = { state: d.state, by: text(d.by, 32) || '' };
      return true;
    }
    onMissile(d) {
      if (d.state === 'clear') { const had = this.missile !== null; this.missile = null; return had; }
      if (d.state !== 'incoming') return false;
      this.missile = { since: this.now() };
      return true;
    }
    /// Whether MISSILE INCOMING shows. A lost "clear" cannot leave it on for more than 15 s.
    missileIncoming() {
      if (this.missile && this.now() - this.missile.since >= MISSILE_SAFETY_MS) this.missile = null;
      return this.missile !== null;
    }
    onWeapon(d) {
      // An empty or null weapon hides the box (the pilot left the aircraft).
      if (d.weapon === '' || d.weapon === null) { const had = this.weapon !== null; this.weapon = null; return had; }
      const weapon = text(d.weapon, 16);
      const max = int(d.max_ammo, 0, 100000);
      if (!weapon || max === null) return false;
      const ammo = int(d.ammo, 0, max);
      if (ammo === null) return false;
      const lock = d.lock_state === 'locking' || d.lock_state === 'locked' ? d.lock_state : 'none';
      this.weapon = { weapon, ammo, max_ammo: max, lock_state: lock };
      return true;
    }

    // ---- notifications ------------------------------------------------------------------------------
    /// online.notify {text}: a short notification (120 characters), shown for 6 s, at most 3 at once.
    onNotify(d) {
      const t = text(d.text, 120);
      if (!t) return false;
      this.notes.push({ text: t, at: this.now() });
      if (this.notes.length > NOTE_MAX) this.notes.splice(0, this.notes.length - NOTE_MAX);
      return true;
    }
    notifications() {
      const t = this.now();
      this.notes = this.notes.filter((n) => t - n.at < NOTE_MS && t >= n.at);
      return this.notes.slice();
    }

    /// Whether anything time-based is on screen (the view ticks only then).
    animating() {
      const t = this.now();
      return (this.rankUp && t < this.rankUp.until) || (this.rpGain && t < this.rpGain.until) || this.countdownLabel() !== null ||
        (this.race && (this.race.phase === 'lobby' || this.race.phase === 'racing')) || this.kills.length > 0 || this.notes.length > 0 || this.missile !== null ||
        this.activityResult !== null;
    }
  }

  const race_id = (v) => (typeof v === 'string' ? text(v, 64) || null : int(v, 0, Number.MAX_SAFE_INTEGER));

  const HANDLERS = {
    'online.rank.changed': OnlineState.prototype.onRank,
    'online.objective': OnlineState.prototype.onObjective,
    'online.race.lobby': OnlineState.prototype.onLobby,
    'online.race.countdown': OnlineState.prototype.onCountdown,
    'online.race.checkpoint': OnlineState.prototype.onCheckpoint,
    'online.race.position': OnlineState.prototype.onPosition,
    'online.race.finished': OnlineState.prototype.onFinished,
    'online.race.ended': OnlineState.prototype.onEnded,
    'online.activity.result': OnlineState.prototype.onActivityResult,
    'online.notify': OnlineState.prototype.onNotify,
    'online.kill': OnlineState.prototype.onKill,
    'online.lock': OnlineState.prototype.onLock,
    'online.missile': OnlineState.prototype.onMissile,
    'online.weapon': OnlineState.prototype.onWeapon,
  };
  const MODULE_OF = {};
  for (const n of Object.keys(HANDLERS)) MODULE_OF[n] = n.startsWith('online.race.') || n.startsWith('online.activity.') ? 'race' : n === 'online.rank.changed' ? 'rank' : n === 'online.objective' ? 'objective' : n === 'online.notify' ? 'notify' : 'combat';

  // ---- menu replies (online.profile, online.activities.list, online.session) -------------------------
  // Untrusted like the events: each field is checked on its own, so a partial reply shows what it can.
  /// {name, rank, rp, rank_rp, next_rank_rp, rp_to_next, cash, stats: [{label, value}]}, or null when nothing is usable.
  OnlineState.parseProfile = (r) => {
    if (!isObj(r)) return null;
    const p = { name: text(r.name, 32) || null, rank: int(r.rank, 0, RANK_MAX), rp: int(r.rp, 0, RP_MAX),
      rank_rp: int(r.rank_rp, 0, RP_MAX), next_rank_rp: int(r.next_rank_rp, 0, RP_MAX), rp_to_next: null,
      cash: num(r.cash, -MONEY_MAX, MONEY_MAX), stats: [] };
    if (p.rp !== null && p.next_rank_rp !== null) p.rp_to_next = Math.max(0, p.next_rank_rp - p.rp);
    const st = r.stats;
    const pairs = Array.isArray(st) ? st.map((x) => (isObj(x) ? [x.label, x.value] : [])) : isObj(st) ? Object.entries(st) : [];
    for (const [k, v] of pairs.slice(0, 32)) {
      if (p.stats.length >= 8) break;
      const label = text(k, 24), value = typeof v === 'number' && Number.isFinite(v) ? v : text(v, 24);
      if (label && value !== null && value !== '') p.stats.push({ label: label.replace(/_/g, ' '), value });
    }
    const any = p.name || p.rank !== null || p.rp !== null || p.cash !== null || p.stats.length;
    return any ? p : null;
  };
  /// [{id, name, kind, mode, players, max_players, state, joined, joinable}] (at most 20), or null when not a list.
  OnlineState.parseActivities = (r) => {
    const list = Array.isArray(r) ? r : isObj(r) && Array.isArray(r.instances) ? r.instances : isObj(r) && Array.isArray(r.activities) ? r.activities : null;
    if (!list) return null;
    const out = [];
    for (const a of list.slice(0, 64)) {
      if (out.length >= 20) break;
      if (!isObj(a)) continue;
      const id = race_id(a.instance_id !== undefined ? a.instance_id : a.id), name = text(a.name, 40);
      if (id === null || !name) continue;
      const max = int(a.max_players, 1, 256);
      const players = int(a.players, 0, 256);
      out.push({ id, name, kind: text(a.kind !== undefined ? a.kind : a.type, 16) || '', mode: a.mode === 'foot' || a.mode === 'vehicle' ? a.mode : null,
        players: players === null ? null : max === null ? players : Math.min(players, max), max_players: max,
        state: text(a.state, 16) || '', joined: a.joined === true, joinable: a.joinable !== false });
    }
    return out;
  };
  /// {server, players, capacity, rtt_ms, jitter_ms, loss_pct, region}, or null when nothing is usable.
  OnlineState.parseSession = (r) => {
    if (!isObj(r)) return null;
    const s = { server: text(r.server, 64) || null, players: int(r.players, 0, 4096), capacity: int(r.capacity, 1, 4096),
      rtt_ms: int(r.rtt_ms, 0, 60000), jitter_ms: int(r.jitter_ms, 0, 60000), loss_pct: num(r.loss_pct, 0, 100), region: text(r.region, 32) || null };
    return Object.values(s).some((v) => v !== null) ? s : null;
  };

  OnlineState.EVENTS = Object.keys(HANDLERS);
  OnlineState.MODULE_OF = MODULE_OF;
  OnlineState.text = text;
  /// m:ss.cc race time, from ms.
  OnlineState.raceTime = (ms) => {
    if (typeof ms !== 'number' || !Number.isFinite(ms) || ms < 0) return '--:--.--';
    const cs = Math.floor(ms / 10), m = Math.floor(cs / 6000), s = Math.floor(cs / 100) % 60;
    return m + ':' + String(s).padStart(2, '0') + '.' + String(cs % 100).padStart(2, '0');
  };
  /// 1st, 2nd, 3rd, 4th, 11th, 12th, 13th, 21st...
  OnlineState.ordinal = (n) => {
    const t = n % 100;
    return n + (t >= 11 && t <= 13 ? 'th' : ['th', 'st', 'nd', 'rd'][n % 10] || 'th');
  };
  /// 850 m, 1.2 km.
  OnlineState.distance = (m) => (m === null || !Number.isFinite(m) ? '' : m < 1000 ? Math.round(m) + ' m' : (m / 1000).toFixed(1) + ' km');

  if (typeof module !== 'undefined' && module.exports) module.exports = OnlineState;
  else root.OnlineState = OnlineState;
})(typeof window !== 'undefined' ? window : globalThis);
