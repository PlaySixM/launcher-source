// SixM player list: how a ping, a voice state and an operator role are drawn. Plain functions (also run by the headless
// test examples/ui/tests/players-signal.test.mjs under Node), no DOM.
(function (root) {
  // Bars for a reported round trip: 4 up to 60 ms, 3 up to 110, 2 up to 180, 1 above; 0 when unknown.
  function bars(ping) {
    if (typeof ping !== 'number' || !Number.isFinite(ping) || ping < 0) return 0;
    if (ping <= 60) return 4;
    if (ping <= 110) return 3;
    if (ping <= 180) return 2;
    return 1;
  }
  function pingText(ping) {
    return bars(ping) ? Math.round(Math.min(ping, 9999)) + ' ms' : '—';
  }
  // unavailable (no voice chat) and off: a slashed microphone; on: grey; talking: green.
  const VOICE = {
    unavailable: { icon: 'mic-off', label: 'No voice chat' },
    off: { icon: 'mic-off', label: 'Voice off' },
    on: { icon: 'mic', label: 'Voice on' },
    talking: { icon: 'mic-talking', label: 'Talking' },
  };
  function voice(state) {
    return VOICE[Object.prototype.hasOwnProperty.call(VOICE, state) ? state : 'unavailable'];
  }
  // Server operators (the host and the team set on the website): a short tag after the name.
  const ROLE = {
    owner: { tag: 'HOST', label: 'Server host' },
    admin: { tag: 'ADMIN', label: 'Server admin' },
    developer: { tag: 'DEV', label: 'Server developer' },
    moderator: { tag: 'MOD', label: 'Server moderator' },
    viewer: { tag: 'STAFF', label: 'Server staff' },
  };
  function role(r) {
    return Object.prototype.hasOwnProperty.call(ROLE, r) ? { key: r, ...ROLE[r] } : null;
  }
  // A server row, checked: every field is untrusted.
  function row(p) {
    if (!p || typeof p !== 'object') return null;
    const name = String(p.name == null ? '' : p.name).replace(/[\u0000-\u001f]/g, ' ').trim().slice(0, 40) || 'A player';
    const ping = typeof p.ping_ms === 'number' ? p.ping_ms : null;
    return { name, ping, bars: bars(ping), pingText: pingText(ping), voice: voice(p.voice), state: VOICE[p.voice] ? p.voice : 'unavailable', me: p.me === true, role: role(p.role) };
  }
  const api = { bars, pingText, voice, role, row };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.SixMPlayers = api;
})(this);
