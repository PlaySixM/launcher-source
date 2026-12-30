// SixM Online menu (F6 in game). The game's own pause menu cannot be extended through a supported
// interface (its pages are game data), so this is SixM's own window, opened by the game like F2/F4.
// It shows only what works: profile and rank, joinable activities, the session (with latency from
// the client's own measurements) and Leave Online. Every reply is untrusted (OnlineState parsers).
'use strict';
(() => {
  const T = window.OnlineState;
  const $ = (id) => document.getElementById(id);
  const TIMEOUT_MS = 6000;
  const tabs = [
    { id: 'profile', label: 'Profile' },
    { id: 'activities', label: 'Activities' },
    { id: 'session', label: 'Session' },
    { id: 'home', label: 'Home' },
  ];
  // online.home.get: {home: {id, name}, spawn_at_home, apartments: [{id, name, current}]}, untrusted.
  const parseHome = (r) => {
    if (!r || typeof r !== 'object') return null;
    const home = r.home && typeof r.home.id === 'string' ? { id: r.home.id.slice(0, 64), name: T.text(r.home.name, 40) || 'Apartment' } : null;
    const apartments = (Array.isArray(r.apartments) ? r.apartments : []).filter((a) => a && typeof a.id === 'string' && a.id.length <= 64)
      .slice(0, 12).map((a) => ({ id: a.id, name: T.text(a.name, 40) || 'Apartment', current: a.current === true }));
    return { home, spawn: r.spawn_at_home === true, apartments };
  };
  const st = { tab: 0, row: 0, profile: null, activities: null, session: null, modes: null, home: null, status: null, busy: false, error: '', confirmLeave: false };
  // online.sessions.get: {mode, players: [{name, session}], invites: [{host, from}], can_invite?: [{name, session}]}, untrusted.
  const parseModes = (r) => {
    if (!r || typeof r !== 'object' || !['public', 'solo', 'invite_only'].includes(r.mode)) return null;
    const people = (a, n) => (Array.isArray(a) ? a : []).filter((p) => p && typeof p === 'object' && typeof p.session === 'string' && p.session.length <= 64)
      .slice(0, n).map((p) => ({ name: T.text(p.name, 32) || 'A player', session: p.session }));
    const invites = (Array.isArray(r.invites) ? r.invites : []).filter((i) => i && typeof i.host === 'string' && i.host.length <= 64)
      .slice(0, 8).map((i) => ({ host: i.host, from: T.text(i.from, 32) || 'A player' }));
    return { mode: r.mode, players: people(r.players, 32), invites, canInvite: Array.isArray(r.can_invite) ? people(r.can_invite, 16) : null };
  };

  const call = (name, arg) => Promise.race([arg === undefined ? msix.request(name) : msix.request(name, arg),
    new Promise((_, reject) => setTimeout(() => reject(new Error('No answer from the server.')), TIMEOUT_MS))]);
  const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text !== undefined) e.textContent = text; return e; };
  const row = (k, v, cls) => { const r = el('div', 'om-row' + (cls ? ' ' + cls : '')); r.append(el('span', '', k), el('span', 'v', v)); return r; };

  function load() {
    call('online.profile').then((r) => { st.profile = T.parseProfile(r); render(); }, () => { st.profile = null; render(); });
    call('online.activities.list').then((r) => { st.activities = T.parseActivities(r); render(); }, () => { st.activities = null; render(); });
    call('online.session').then((r) => { st.session = T.parseSession(r); render(); }, () => { st.session = null; render(); });
    call('online.sessions.get').then((r) => { st.modes = parseModes(r); render(); }, () => { st.modes = null; render(); });
    call('online.home.get').then((r) => { st.home = parseHome(r); render(); }, () => { st.home = null; render(); });
  }
  const stateText = (s) => {
    const k = s && typeof s.state === 'string' ? s.state : '';
    return { connected: 'Online', connecting: 'Connecting', authenticating: 'Signing in', loading_character: 'Loading character',
      synchronising_world: 'Synchronising', spawning: 'Entering', reconnecting: 'Reconnecting', disconnected: 'Offline', failed: 'Offline' }[k] || '';
  };
  // Rows of the current tab: [{label, value, action?, dim?}]
  function rows() {
    const t = tabs[st.tab].id, out = [];
    if (t === 'profile') {
      const p = st.profile;
      if (!p) return [{ label: 'Profile unavailable on this server', value: '', dim: true }];
      if (p.rank !== null) out.push({ label: 'Rank', value: String(p.rank) });
      if (p.rp !== null) out.push({ label: 'RP', value: p.rp.toLocaleString('en-GB') + (p.rp_to_next ? '  (' + p.rp_to_next.toLocaleString('en-GB') + ' to next)' : '') });
      if (p.cash !== null) out.push({ label: 'Cash', value: '$' + Math.round(p.cash).toLocaleString('en-GB') });
      for (const [k, v] of p.stats.slice(0, 6)) out.push({ label: k, value: String(v) });
    } else if (t === 'activities') {
      const list = st.activities;
      if (!list) return [{ label: 'Activities unavailable on this server', value: '', dim: true }];
      if (!list.length) return [{ label: 'No activity open right now', value: '', dim: true }];
      for (const a of list.slice(0, 8)) {
        const who = a.players === null ? '' : a.players + (a.max_players ? '/' + a.max_players : '');
        out.push({ label: (a.mode === 'foot' ? 'Trial: ' : a.mode === 'vehicle' ? 'Race: ' : '') + a.name, value: a.joined ? 'LEAVE  ' + who : 'JOIN  ' + who,
          action: () => act(a.joined ? 'online.activities.leave' : 'online.activities.join', a.joined ? undefined : { instance_id: String(a.id) }) });
      }
    } else if (t === 'session') {
      const s = st.session, ss = st.status;
      if (s && s.server) out.push({ label: 'Server', value: s.server });
      if (s && s.players !== null) out.push({ label: 'Players', value: s.players + (s.capacity ? ' / ' + s.capacity : '') });
      const rtt = ss && ss.rtt && typeof ss.rtt.ms === 'number' ? Math.round(ss.rtt.ms) : null;
      if (rtt !== null) out.push({ label: 'Ping', value: rtt + ' ms' });
      if (ss && ss.rtt && typeof ss.rtt.lost === 'number' && ss.rtt.lost > 0) out.push({ label: 'Lost probes', value: String(ss.rtt.lost) });
      const m = st.modes;
      if (m) {
        const label = { public: 'Public', solo: 'Solo', invite_only: 'Invite-only' }[m.mode];
        out.push({ label: 'Who you play with', value: label + (m.players.length ? '  (' + m.players.length + ' here)' : '') });
        if (m.mode !== 'public') out.push({ label: 'Play in public', value: '', action: () => act('online.sessions.public') });
        if (m.mode !== 'solo') out.push({ label: 'Play solo', value: '', action: () => act('online.sessions.solo') });
        if (m.mode !== 'invite_only') out.push({ label: 'Start an invite-only session', value: '', action: () => act('online.sessions.invite_only') });
        for (const i of m.invites) out.push({ label: 'Join ' + i.from + "'s session", value: 'ACCEPT', action: () => act('online.sessions.accept', { host: i.host }) });
        if (m.canInvite) for (const p of m.canInvite.slice(0, 6)) out.push({ label: 'Invite ' + p.name, value: 'INVITE', action: () => act('online.sessions.invite', { session: p.session }) });
        out.push({ label: 'Same server; your game world stays your own', value: '', dim: true });
      }
      out.push({ label: st.confirmLeave ? 'Press ENTER again to leave' : 'Leave Online', value: '', action: leave });
    } else if (t === 'home') {
      const h = st.home;
      if (!h || !h.home) return [{ label: 'Homes are not available on this server', value: '', dim: true }];
      out.push({ label: 'Your apartment', value: h.home.name });
      out.push({ label: 'Set a GPS route home', value: '', action: () => act('online.home.route') });
      out.push({ label: 'Start at home', value: h.spawn ? 'ON' : 'OFF', action: () => act('online.home.spawn', { enabled: !h.spawn }) });
      for (const a of h.apartments) if (!a.current) out.push({ label: 'Move to ' + a.name, value: '', action: () => act('online.home.move', { home_id: a.id }) });
      out.push({ label: 'You start outside your building; going inside comes next', value: '', dim: true });
    }
    return out;
  }
  function act(name, arg) {
    if (st.busy) return;
    st.busy = true; st.error = ''; render();
    call(name, arg).then((r) => { st.busy = false; if (name.startsWith('online.sessions.')) { const m = parseModes(r); if (m) st.modes = m; } if (name.startsWith('online.home.')) { const hh = parseHome(r); if (hh) st.home = hh; } load(); }, (e) => { st.busy = false; st.error = T.text(e && e.message, 80) || 'Not possible right now.'; render(); });
  }
  function leave() {
    if (!st.confirmLeave) { st.confirmLeave = true; render(); return; }
    st.busy = true; render();
    call('sixm.session.leave').catch(() => { st.busy = false; st.error = 'Could not leave.'; render(); });
  }
  function render() {
    $('state').textContent = stateText(st.status);
    const nav = $('tabs');
    nav.replaceChildren(...tabs.map((t, i) => { const b = el('button', i === st.tab ? 'on' : '', t.label); b.onclick = () => { st.tab = i; st.row = 0; st.confirmLeave = false; render(); }; return b; }));
    const list = rows();
    st.row = Math.max(0, Math.min(st.row, list.length - 1));
    const body = $('body');
    body.replaceChildren(...list.map((r, i) => { const d = row(r.label, r.value, (i === st.row && r.action ? 'sel' : '') + (r.dim ? ' dim' : '')); if (r.action) d.onclick = () => { st.row = i; r.action(); }; return d; }));
    if (tabs[st.tab].id === 'profile' && st.profile && st.profile.rp !== null && st.profile.next_rank_rp) {
      const span = st.profile.next_rank_rp - (st.profile.rank_rp || 0), done = st.profile.rp - (st.profile.rank_rp || 0);
      const bar = el('div', 'om-bar'), fill = el('i');
      fill.style.width = Math.max(0, Math.min(100, span > 0 ? (100 * done) / span : 100)) + '%';
      bar.append(fill);
      body.insertBefore(bar, body.children[2] || null);
    }
    if (st.busy) body.append(el('div', 'om-note', 'Working...'));
    if (st.error) body.append(el('div', 'om-note om-err', st.error));
  }
  document.addEventListener('keydown', (e) => {
    const list = rows();
    if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') { st.tab = (st.tab + (e.key === 'ArrowRight' ? 1 : tabs.length - 1)) % tabs.length; st.row = 0; st.confirmLeave = false; }
    else if (e.key === 'ArrowDown') st.row = Math.min(list.length - 1, st.row + 1);
    else if (e.key === 'ArrowUp') st.row = Math.max(0, st.row - 1);
    else if (e.key === 'Enter') { const r = list[st.row]; if (r && r.action) r.action(); return; }
    else return;
    e.preventDefault();
    render();
  });
  msix.on('sixm.session.changed', (s) => { if (s && typeof s === 'object') { st.status = s; render(); } });
  msix.on('online.rank.changed', () => load());
  msix.request('sixm.session.get').then((s) => { if (s && typeof s === 'object') st.status = s; render(); }, () => {});
  render();
  load();
})();
