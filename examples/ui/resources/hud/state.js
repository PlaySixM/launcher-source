// HUD state (C016): merges the session status, hud.snapshot replies and vitals events so that late,
// duplicate or out-of-order data never overwrites newer data. No DOM here: tests/hud-state.test.mjs
// runs it under node.
'use strict';
(function (root) {
  const MODULES = ['vitals', 'location', 'needs', 'voice', 'vehicle', 'economy', 'cash', 'rank', 'objective', 'race', 'combat', 'menu'];
  const num = (v) => (typeof v === 'number' && Number.isFinite(v) ? v : null);

  class HudState {
    constructor() {
      this.session = null;       // the latest sixm.session.changed / sixm.session.get data
      this.standalone = false;   // no SixM session host (the demo host): every module, no status line
      this.vitals = null;        // {character_id, health, max_health, armor, max_armor, state} or null (unknown)
      this.eventSeq = 0;         // bumps on every accepted vitals event
      this.snapshotAttempts = 0; // bounded retries after a "loading" reply
      this.localOff = new Set(); // modules the player hid in the menu's settings (this PC only)
    }

    /// Modules the server enabled (ui.profile), or all of them without a session host.
    modules() {
      if (this.standalone) return MODULES.slice();
      const m = this.session && this.session.profile && Array.isArray(this.session.profile.hud_modules) ? this.session.profile.hud_modules : ['vitals', 'vehicle'];
      return m.filter((x) => MODULES.includes(x));
    }
    has(module) { return !this.localOff.has(module) && this.modules().includes(module); }
    /// Modules the player may hide locally: the enabled ones, except the menu that holds the switch.
    hideable() { return this.modules().filter((m) => m !== 'menu'); }
    /// Hides or shows an enabled module on this PC only. Returns whether anything changed.
    setLocal(module, on) {
      if (module === 'menu' || !MODULES.includes(module)) return false;
      const had = this.localOff.has(module);
      if (on) this.localOff.delete(module); else this.localOff.add(module);
      return had !== !on;
    }
    /// Whether the CEF HUD draws a presentation element ('objective', 'race', 'notifications',
    /// 'health'): false when the game client reports that the game itself presents it.
    cef(element) { return HudState.cefDraws(this.session, element); }
    connected() { return this.standalone || (this.session !== null && this.session.state === 'connected'); }

    /// Returns {changed, refetch}: refetch = ask hud.snapshot again (the character became ready, or
    /// it changed). An older generation is ignored.
    applySession(s) {
      if (!s || typeof s !== 'object' || typeof s.state !== 'string') return { changed: false, refetch: false };
      const prev = this.session;
      if (prev && typeof s.generation === 'number' && typeof prev.generation === 'number' && s.generation < prev.generation)
        return { changed: false, refetch: false };
      this.session = s;
      const wasConnected = prev !== null && prev.state === 'connected';
      const selectionChanged = prev !== null && (s.selection || '') !== (prev.selection || '');
      if (selectionChanged || (s.state !== 'connected' && wasConnected && s.state !== 'disconnected' && s.state !== 'failed')) {
        this.vitals = null; // another character, or loading again: what we showed is no longer known
      }
      if (s.state === 'connected' && (!wasConnected || selectionChanged)) this.snapshotAttempts = 0;
      const refetch = s.state === 'connected' && (!wasConnected || selectionChanged);
      return { changed: JSON.stringify(prev) !== JSON.stringify(s), refetch };
    }

    /// A vitals event (player.vitals or player.respawned). Always newer than any snapshot in flight.
    applyVitalsEvent(v) {
      const next = this.normalise(v, this.vitals);
      if (!next) return false;
      this.eventSeq++;
      return this.replace(next);
    }
    /// player.died: the state changes; the numbers follow in player.vitals.
    applyDied() {
      if (!this.vitals) return false;
      this.eventSeq++;
      return this.replace(Object.assign({}, this.vitals, { state: 'dead' })); // the server's numbers follow; none are invented
    }
    /// A hud.snapshot reply for a request sent when eventSeq was `seqAtRequest`. Ignored when an
    /// event arrived meanwhile (newer), or when it names another character than the one shown.
    applySnapshot(r, seqAtRequest) {
      if (seqAtRequest !== this.eventSeq) return false;
      const next = this.normalise(r, null);
      if (!next) return false;
      if (this.vitals && this.vitals.character_id && next.character_id && next.character_id !== this.vitals.character_id) return false;
      return this.replace(next);
    }
    /// After a "loading" reply: whether to ask again, and after how many ms (1 s, 2 s, 4 s, then stop;
    /// the next session change asks again).
    retryAfterLoading() {
      if (!this.connected() || this.snapshotAttempts >= 3) return null;
      return 1000 * Math.pow(2, this.snapshotAttempts++);
    }

    normalise(v, base) {
      if (!v || typeof v !== 'object') return null;
      const health = num(v.health), armor = num(v.armor);
      if (health === null && armor === null) return null;
      const out = Object.assign({ character_id: null, health: null, max_health: 100, armor: null, max_armor: 100, state: 'alive' }, base || {});
      if (typeof v.character_id === 'string' && v.character_id) {
        if (base && base.character_id && base.character_id !== v.character_id) {
          // another character: start from nothing rather than mixing two characters' values
          out.max_health = 100; out.max_armor = 100; out.health = null; out.armor = null; out.state = 'alive';
        }
        out.character_id = v.character_id;
      }
      if (health !== null) out.health = health;
      if (armor !== null) out.armor = armor;
      if (num(v.max_health) !== null && v.max_health > 0) out.max_health = v.max_health;
      if (num(v.max_armor) !== null && v.max_armor > 0) out.max_armor = v.max_armor;
      if (v.state === 'alive' || v.state === 'dead') out.state = v.state;
      return out;
    }
    replace(next) {
      if (JSON.stringify(next) === JSON.stringify(this.vitals)) return false; // a duplicate
      this.vitals = next;
      return true;
    }
  }

  /// Percent 0-100 of value/max, or null when unknown.
  HudState.percent = (value, max) => (num(value) === null || !(num(max) > 0) ? null : Math.max(0, Math.min(100, (value / max) * 100)));
  HudState.MODULES = MODULES;
  /// Native-first presentation: sixm.session.changed may carry
  /// native: {objective, race, notifications, health, gps}. A flag that is exactly true means the game
  /// draws that element, so the CEF HUD does not. A missing field or any other value: CEF draws it.
  HudState.NATIVE = ['objective', 'race', 'notifications', 'health', 'gps'];
  HudState.cefDraws = (session, element) => {
    const n = session && typeof session === 'object' ? session.native : null;
    return !(n && typeof n === 'object' && !Array.isArray(n) && HudState.NATIVE.includes(element) && n[element] === true);
  };

  if (typeof module !== 'undefined' && module.exports) module.exports = HudState;
  else root.HudState = HudState;
})(typeof window !== 'undefined' ? window : globalThis);
