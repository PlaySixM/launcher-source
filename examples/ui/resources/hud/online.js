// SixM Online HUD modules: rank, objective, race, combat (events) and menu (server calls).
// Loaded after app.js and uses its `hud` (HudState) and `hudHooks`. The logic and every input
// check live in online-state.js; this file only draws, always through textContent.
//
// Events: the online.* script events of SixM's Online resources (contract v1), plus
// online.notify and the proposed online.activity.result. Every module stays hidden until its data
// arrives and while the server's ui profile leaves it off.
//
// Native first: when the game presents an element itself (sixm.session.changed native.*, see
// HudState.cefDraws), it is not drawn here: objective -> the objective line; race -> lobby,
// countdown, race box and results card; notifications -> toasts, "+RP" and the rank-up banner.
// The rank badge and bar, the menu, the status line and combat are always CEF's.
//
// Menu (module "menu"): the UI SDK has no hotkey API; the game owns the keyboard. The page opens
// the menu on the app event online.menu {open} (the game binds M and gives the HUD view input, as
// it does for dialog.show) and, when the view already has focus, on the M key itself. Closing
// (M, Esc, Backspace) tells the game with online.menu.close so it takes input back.
'use strict';
(function () {
  const { h, $ } = mx;
  const online = new OnlineState();
  const T = OnlineState;
  const RANK_FILL_MS = 450;
  const CALL_TIMEOUT_MS = 5000;
  const set = (el, text) => { const s = String(text); if (el.textContent !== s) el.textContent = s; };
  const show = (el, on) => { if (el.hidden === !!on) el.hidden = !on; };
  const fmt = (n) => (typeof n === 'number' && Number.isFinite(n) ? Math.round(n).toLocaleString('en-US') : '—');

  // ---- elements ---------------------------------------------------------------------------------
  const rank = {
    badge: h('span', { class: 'rank-badge' }), fill: h('span', { class: 'fill' }), gain: h('span', { class: 'rp-gain' }),
  };
  rank.el = h('div', { class: 'rank', hidden: true, title: 'Rank' }, rank.gain, rank.badge, h('span', { class: 'rank-bar' }, rank.fill));
  $('.stack').append(rank.el);

  const banner = { num: h('span', { class: 'banner-num' }) };
  banner.el = h('div', { class: 'banner', hidden: true }, h('span', { class: 'banner-tag' }, 'RANK UP'), banner.num);

  const objective = { text: h('span', { class: 'objective-text' }), dist: h('span', { class: 'objective-dist', hidden: true }) };
  objective.el = h('div', { class: 'objective', hidden: true }, objective.text, objective.dist);

  const lobby = { tag: h('span', { class: 'tag' }), name: h('span', { class: 'lobby-name' }), players: h('span', { class: 'lobby-val' }), starts: h('span', { class: 'lobby-val' }) };
  lobby.startsRow = h('div', { class: 'lobby-row' }, h('span', { class: 'lobby-key' }, 'Starts in'), lobby.starts);
  lobby.el = h('div', { class: 'lobby', hidden: true },
    h('div', { class: 'lobby-head' }, lobby.tag, lobby.name),
    h('div', { class: 'lobby-row' }, h('span', { class: 'lobby-key' }, 'Players'), lobby.players), lobby.startsRow);

  const row = (key, big) => {
    const val = h('span', { class: 'rb-val' + (big ? ' big' : '') });
    const el = h('div', { class: 'rb-row' + (big ? ' big' : '') }, h('span', { class: 'rb-key' }, key), val);
    return { el, val };
  };
  const box = { tag: h('div', { class: 'rb-tag' }), pos: row('Position', true), lap: row('Lap'), cp: row('Checkpoint'), time: row('Time') };
  box.el = h('div', { class: 'race-box', hidden: true }, box.tag, box.pos.el, box.lap.el, box.cp.el, box.time.el);
  const side = h('div', { class: 'side' }, lobby.el, box.el);

  const countdown = h('div', { class: 'countdown', hidden: true });

  const card = { title: h('div', { class: 'card-title' }), place: h('div', { class: 'card-place' }), rows: h('div', { class: 'card-rows' }) };
  card.el = h('div', { class: 'result', hidden: true }, card.title, card.place, card.rows);

  const feed = h('div', { class: 'feed', hidden: true });
  const toasts = h('div', { class: 'toasts', hidden: true });

  const weapon = { name: h('span', { class: 'wp-name' }), ammo: h('span', { class: 'wp-ammo' }), lock: h('span', { class: 'wp-lock', hidden: true }) };
  weapon.el = h('div', { class: 'weapon', id: 'weapon', hidden: true }, weapon.name, weapon.ammo, weapon.lock);
  $('.br').prepend(weapon.el);

  const warn = { lock: h('div', { class: 'warn lock', hidden: true }, h('span', { class: 'warn-main' }, 'LOCK'), h('span', { class: 'warn-by' })),
    missile: h('div', { class: 'warn missile', hidden: true }, h('span', { class: 'warn-main' }, 'MISSILE INCOMING')) };
  const warnings = h('div', { class: 'warnings' }, warn.lock, warn.missile);

  document.body.append(banner.el, objective.el, side, countdown, card.el, feed, warnings, toasts);

  // ---- rank -------------------------------------------------------------------------------------
  let lastRankUp = null, lastGain = null, fillTimer = 0;
  function renderRank() {
    const on = hud.has('rank') && online.rank !== null;
    show(rank.el, on);
    const t = online.now();
    const notes = hud.cef('notifications'); // the game shows its own rank-up and RP feedback
    show(banner.el, on && notes && online.rankUp !== null && t < online.rankUp.until);
    if (!on) return;
    const r = online.rank, p = online.rankPercent();
    set(rank.badge, r.rank);
    rank.el.title = 'Rank ' + r.rank + ' · ' + fmt(r.rp) + ' RP' + (r.next_rank_rp > r.rank_rp ? ' · ' + fmt(r.next_rank_rp - r.rp) + ' to rank ' + (r.rank + 1) : '');
    if (online.rankUp && online.rankUp !== lastRankUp) {
      // Rank up: fill to the end, then start the new rank's bar from empty.
      lastRankUp = online.rankUp;
      set(banner.num, online.rankUp.rank);
      rank.el.classList.remove('up'); void rank.el.offsetWidth; rank.el.classList.add('up');
      rank.fill.style.width = '100%';
      clearTimeout(fillTimer);
      fillTimer = setTimeout(() => {
        rank.fill.classList.add('instant'); rank.fill.style.width = '0%'; void rank.fill.offsetWidth;
        rank.fill.classList.remove('instant'); rank.fill.style.width = (online.rankPercent() || 0) + '%';
        fillTimer = 0;
      }, RANK_FILL_MS + 150);
    } else if (!fillTimer) {
      rank.fill.style.width = p + '%';
    }
    if (!notes) { lastGain = online.rpGain; rank.gain.classList.remove('show'); }
    else if (online.rpGain && online.rpGain !== lastGain) {
      lastGain = online.rpGain;
      set(rank.gain, '+' + fmt(online.rpGain.amount) + ' RP');
      rank.gain.classList.remove('show'); void rank.gain.offsetWidth; rank.gain.classList.add('show');
    }
  }

  // ---- objective --------------------------------------------------------------------------------
  function renderObjective() {
    const o = online.objective;
    show(objective.el, hud.has('objective') && hud.cef('objective') && o !== null);
    if (!o) return;
    set(objective.text, o.text);
    // No player position reaches the HUD yet (see the report), so the distance shows only when one does.
    const d = online.objectiveDistance(playerPosition);
    show(objective.dist, d !== null);
    if (d !== null) set(objective.dist, T.distance(d));
  }
  const playerPosition = null;

  // ---- race -------------------------------------------------------------------------------------
  function renderRace() {
    const on = hud.has('race') && hud.cef('race'), r = online.race, label = online.raceLabel();
    show(lobby.el, on && r !== null && r.phase === 'lobby');
    if (on && r && r.phase === 'lobby') {
      set(lobby.tag, label);
      set(lobby.name, r.name);
      set(lobby.players, r.players + ' / ' + r.max_players);
      const left = online.lobbySecondsLeft();
      show(lobby.startsRow, left !== null);
      if (left !== null) set(lobby.starts, Math.floor(left / 60) + ':' + String(left % 60).padStart(2, '0'));
    }
    const cd = on ? online.countdownLabel() : null;
    show(countdown, cd !== null);
    if (cd !== null && countdown.textContent !== cd) {
      countdown.textContent = cd;
      countdown.classList.toggle('go', cd === 'GO');
      countdown.classList.remove('pop'); void countdown.offsetWidth; countdown.classList.add('pop');
    }
    const racing = on && r !== null && r.phase === 'racing' && (online.progress || online.standing);
    show(box.el, !!racing);
    if (racing) {
      set(box.tag, label === 'TRIAL' ? 'TIME TRIAL' : 'RACE');
      const s = online.standing, p = online.progress;
      show(box.pos.el, !!s && s.racers > 1); // a solo trial has no position
      if (s) set(box.pos.val, s.position + '/' + s.racers);
      show(box.lap.el, !!p && p.laps > 1);
      if (p) set(box.lap.val, Math.min(p.lap, p.laps) + '/' + p.laps);
      show(box.cp.el, !!p);
      if (p) set(box.cp.val, p.index + '/' + p.total);
      show(box.time.el, !!s);
      if (s) set(box.time.val, T.raceTime(online.raceElapsed()));
    }
    const c = on ? online.resultCard() : null;
    show(card.el, c !== null);
    if (c) {
      set(card.title, c.title);
      show(card.place, c.position !== null);
      if (c.position !== null) set(card.place, T.ordinal(c.position) + (c.racers > 1 ? ' / ' + c.racers : ''));
      const rows = [];
      if (c.time_ms !== null) rows.push(['Time', T.raceTime(c.time_ms), '']);
      if (c.cash > 0) rows.push(['Cash', '+' + mx.money(c.cash), 'cash']);
      if (c.rp > 0) rows.push(['RP', '+' + fmt(c.rp), 'rp']);
      const key = JSON.stringify(rows);
      if (card.rows.dataset.key !== key) {
        card.rows.dataset.key = key;
        card.rows.replaceChildren(...rows.map(([k, v, cls]) => h('div', { class: 'card-row' }, h('span', {}, k), h('span', { class: 'v ' + cls }, v))));
      }
    }
  }

  // ---- combat -----------------------------------------------------------------------------------
  function renderCombat() {
    const on = hud.has('combat');
    const kills = on ? online.killFeed() : [];
    show(feed, kills.length > 0);
    const key = JSON.stringify(kills.map((k) => [k.killer, k.weapon, k.victim, k.at]));
    if (feed.dataset.key !== key) {
      feed.dataset.key = key;
      feed.replaceChildren(...kills.map((k) => k.killer
        ? h('div', { class: 'kill' }, h('span', { class: 'who' }, k.killer), k.weapon ? h('span', { class: 'wpn' }, k.weapon) : null, h('span', { class: 'who victim' }, k.victim))
        : h('div', { class: 'kill' }, h('span', { class: 'who victim' }, k.victim), h('span', { class: 'wpn' }, 'crashed'))));
    }
    const w = online.weapon;
    show(weapon.el, on && w !== null);
    if (on && w) {
      set(weapon.name, w.weapon);
      set(weapon.ammo, w.ammo + ' / ' + w.max_ammo);
      weapon.ammo.classList.toggle('empty', w.ammo === 0);
      show(weapon.lock, w.lock_state !== 'none');
      set(weapon.lock, w.lock_state === 'locked' ? 'LOCKED' : 'LOCKING');
      weapon.lock.dataset.state = w.lock_state;
    }
    show(warn.lock, on && online.lock !== null);
    if (on && online.lock) {
      warn.lock.dataset.state = online.lock.state;
      set(warn.lock.lastChild, online.lock.by);
    }
    show(warn.missile, on && online.missileIncoming());
  }

  // ---- notifications (online.notify) ----------------------------------------------------------------
  function renderNotify() {
    const list = hud.cef('notifications') ? online.notifications() : [];
    show(toasts, list.length > 0);
    const key = JSON.stringify(list.map((n) => [n.text, n.at]));
    if (toasts.dataset.key !== key) {
      toasts.dataset.key = key;
      toasts.replaceChildren(...list.map((n) => h('div', { class: 'toast' }, n.text)));
    }
  }

  function renderAll() { renderRank(); renderObjective(); renderRace(); renderCombat(); renderNotify(); }
  const RENDER = { rank: renderRank, objective: renderObjective, race: renderRace, combat: renderCombat, notify: renderNotify };

  // Time-based parts (countdowns, the race clock, expiries) tick only while something runs.
  let ticker = 0;
  function tick() {
    renderAll();
    if (!online.animating()) { clearInterval(ticker); ticker = 0; }
  }
  function wake() { if (!ticker && online.animating()) ticker = setInterval(tick, 100); }

  for (const name of T.EVENTS) {
    msix.script.on(name, (data) => {
      const m = online.apply(name, data);
      if (!m) return;
      RENDER[m]();
      if (m === 'rank' && menu.open) renderMenu();
      wake();
    });
  }
  hudHooks.push((r) => {
    if (r && r.refetch) online.resetTransient(); // another connection or character
    renderAll();
    if (!hud.has('menu') && menu.open) closeMenu(false);
    if (menu.open) renderMenu();
  });

  // ---- menu -------------------------------------------------------------------------------------
  const SECTIONS = [['profile', 'Profile'], ['activities', 'Activities'], ['session', 'Session'], ['settings', 'Settings']];
  const MODULE_LABELS = { vitals: 'Health and armour', location: 'Location', needs: 'Needs', voice: 'Voice', vehicle: 'Vehicle',
    economy: 'Money and job', cash: 'Cash', rank: 'Rank and RP', objective: 'Objective line', race: 'Races and trials', combat: 'Air combat' };
  const STORE_KEY = 'sixm.hud.local_off';
  const menu = { open: false, tab: 'profile', data: {}, state: {}, pending: new Set(), errors: new Map(), seq: 0 };
  menu.tabs = h('div', { class: 'menu-tabs', role: 'tablist' });
  menu.body = h('div', { class: 'menu-body' });
  menu.el = h('div', { class: 'menu', hidden: true, role: 'dialog', 'aria-label': 'SixM Online menu' },
    h('div', { class: 'menu-head' }, h('span', { class: 'menu-title' }, 'SixM Online'), h('span', { class: 'menu-key' }, 'M')),
    menu.tabs, menu.body,
    h('div', { class: 'menu-foot' }, h('span', {}, '◀ ▶ Section'), h('span', {}, '▲ ▼ Select'), h('span', {}, 'Enter'), h('span', {}, 'M Close')));
  document.body.append(menu.el);

  // Local settings: kept on this PC when the page may store data, otherwise for this session.
  try { for (const m of JSON.parse(localStorage.getItem(STORE_KEY) || '[]')) if (typeof m === 'string') hud.setLocal(m, false); } catch { /* no storage */ }
  const saveLocal = () => { try { localStorage.setItem(STORE_KEY, JSON.stringify([...hud.localOff])); } catch { /* no storage */ } };

  function call(name, arg) {
    // Server UI methods (sixm-server answers online.* for the connection's own session).
    const p = arg === undefined ? msix.request(name) : msix.request(name, arg);
    return Promise.race([p, new Promise((_, reject) => setTimeout(() => reject(Object.assign(new Error('no answer'), { code: 'timeout' })), CALL_TIMEOUT_MS))]);
  }
  function load(section, fn, parse) {
    const seq = menu.seq;
    menu.state[section] = menu.state[section] === 'ok' ? 'ok' : 'loading';
    return call(fn).then((r) => {
      if (seq !== menu.seq) return;
      const v = parse(r);
      menu.data[section] = v;
      menu.state[section] = v === null ? 'unavailable' : 'ok';
    }, () => { if (seq === menu.seq) { menu.state[section] = menu.data[section] ? 'ok' : 'unavailable'; } })
      .then(() => { if (menu.open) renderMenu(); });
  }
  function refresh() {
    menu.seq++;
    load('profile', 'online.profile', T.parseProfile);
    load('activities', 'online.activities.list', T.parseActivities);
    load('session', 'online.session', T.parseSession);
    renderMenu();
  }

  // Which sections have working data: Profile with a profile reply or a known rank; Activities with
  // a list reply; Session with a reply or the client's own session; Settings always.
  function available(id) {
    if (id === 'profile') return !!menu.data.profile || online.rank !== null;
    if (id === 'activities') return Array.isArray(menu.data.activities);
    if (id === 'session') return !!menu.data.session || !!hud.session;
    return true;
  }
  // The section shown: the chosen one when it has data, else the first that has (the choice is kept,
  // so a section still loading opens as soon as its reply arrives).
  function current() { return available(menu.tab) ? menu.tab : (SECTIONS.find(([id]) => available(id)) || ['settings'])[0]; }
  function renderTabs() {
    const cur = current();
    menu.tabs.replaceChildren(...SECTIONS.map(([id, label]) => {
      const ok = available(id), loading = !ok && menu.state[id] === 'loading';
      return h('button', { class: 'menu-tab' + (id === cur ? ' on' : '') + (ok ? '' : ' off'), role: 'tab', 'aria-selected': String(id === cur),
        disabled: !ok, title: ok ? label : loading ? label + ': loading' : label + ': not available on this server', tabindex: '-1',
        onclick: () => { menu.tab = id; renderMenu(); } }, label);
    }));
  }
  const kv = (k, v, cls) => h('div', { class: 'kv' + (cls ? ' ' + cls : '') }, h('span', { class: 'k' }, k), h('span', { class: 'v' }, v));
  const note = (text) => h('div', { class: 'menu-note' }, text);

  function profileBody() {
    const p = menu.data.profile || {}, r = online.rank || {};
    const rk = p.rank !== null && p.rank !== undefined ? p.rank : r.rank;
    const rp = p.rp !== null && p.rp !== undefined ? p.rp : r.rp;
    const next = p.next_rank_rp !== null && p.next_rank_rp !== undefined ? p.next_rank_rp : r.next_rank_rp;
    const lo = p.rank_rp !== null && p.rank_rp !== undefined ? p.rank_rp : r.rank_rp;
    const cash = p.cash !== null && p.cash !== undefined ? p.cash : (typeof lastCash === 'number' ? lastCash : null);
    const out = [];
    if (p.name) out.push(h('div', { class: 'menu-name' }, p.name));
    if (rk !== undefined && rk !== null) {
      const pct = typeof rp === 'number' && typeof lo === 'number' && typeof next === 'number' ? (next > lo ? Math.max(0, Math.min(100, ((rp - lo) / (next - lo)) * 100)) : 100) : null;
      out.push(h('div', { class: 'menu-rank' }, h('span', { class: 'rank-badge' }, String(rk)),
        h('span', { class: 'menu-rank-bar' }, h('span', { class: 'fill', style: { width: (pct === null ? 0 : pct) + '%' } }))));
      if (typeof rp === 'number') out.push(kv('RP', fmt(rp)));
      if (typeof rp === 'number' && typeof next === 'number') out.push(kv('To next rank', next > lo ? fmt(Math.max(0, next - rp)) + ' RP' : 'Top rank'));
    }
    if (cash !== null) out.push(kv('Cash', mx.money(cash), 'cash'));
    if (p.stats && p.stats.length) {
      out.push(h('div', { class: 'menu-sub' }, 'Stats'));
      for (const s of p.stats) out.push(kv(mx.titleCase(s.label), typeof s.value === 'number' ? fmt(s.value) : s.value));
    }
    return out;
  }
  function activitiesBody() {
    const list = menu.data.activities || [];
    if (!list.length) return [note('No activities are open right now.')];
    return list.map((a) => {
      const key = String(a.id), busy = menu.pending.has(key), err = menu.errors.get(key);
      const kind = a.mode === 'foot' ? 'Trial' : a.mode === 'vehicle' ? 'Race' : mx.titleCase(a.kind || 'Activity');
      const meta = [kind, a.players !== null ? a.players + (a.max_players ? '/' + a.max_players : '') + ' players' : '', a.state ? mx.titleCase(a.state) : '']
        .filter(Boolean).join(' · ');
      const can = a.joined || a.joinable;
      const btn = h('button', { class: 'menu-act' + (a.joined ? ' leave' : ''), 'data-item': '', disabled: busy || !can,
        onclick: () => joinLeave(a) }, busy ? '…' : a.joined ? 'Leave' : can ? 'Join' : 'Full');
      return h('div', { class: 'menu-item' + (a.joined ? ' joined' : '') },
        h('div', { class: 'mi-main' }, h('span', { class: 'mi-name' }, a.name), h('span', { class: 'mi-meta' }, meta),
          err ? h('span', { class: 'mi-err' }, err) : null), btn);
    });
  }
  function joinLeave(a) {
    const key = String(a.id);
    if (menu.pending.has(key)) return;
    menu.pending.add(key); menu.errors.delete(key);
    renderMenu();
    call(a.joined ? 'online.activities.leave' : 'online.activities.join', a.joined ? undefined : { instance_id: String(a.id) }).then(() => {
      menu.pending.delete(key);
      load('activities', 'online.activities.list', T.parseActivities);
    }, (e) => {
      menu.pending.delete(key);
      menu.errors.set(key, T.text(e && e.message, 80) || 'Not possible right now.');
      renderMenu();
    });
  }
  function sessionBody() {
    const d = menu.data.session || {}, s = hud.session || {};
    const rtt = s.rtt && typeof s.rtt === 'object' ? s.rtt : {};
    const out = [];
    const server = d.server || (typeof s.server === 'string' ? T.text(s.server, 64) : null);
    if (server) out.push(h('div', { class: 'menu-name' }, server));
    const players = d.players !== null && d.players !== undefined ? d.players : typeof s.players === 'number' ? s.players : null;
    const cap = d.capacity || (typeof s.capacity === 'number' ? s.capacity : null);
    if (players !== null) out.push(kv('Players', players + (cap ? ' / ' + cap : '')));
    if (d.region) out.push(kv('Region', d.region));
    if (typeof rtt.ms === 'number') out.push(kv('Ping', rtt.ms + ' ms' + (rtt.state === 'stale' ? ' (stale)' : '')));
    else if (d.rtt_ms !== null && d.rtt_ms !== undefined) out.push(kv('Ping', d.rtt_ms + ' ms'));
    if (typeof rtt.last_ms === 'number') out.push(kv('Last sample', rtt.last_ms + ' ms'));
    if (d.jitter_ms !== null && d.jitter_ms !== undefined) out.push(kv('Jitter', d.jitter_ms + ' ms'));
    if (d.loss_pct !== null && d.loss_pct !== undefined) out.push(kv('Packet loss', (Math.round(d.loss_pct * 10) / 10) + ' %'));
    if (typeof rtt.samples === 'number') out.push(kv('Samples', rtt.samples + (typeof rtt.lost === 'number' ? ', ' + rtt.lost + ' lost' : '')));
    return out.length ? out : [note('No session details yet.')];
  }
  function settingsBody() {
    const mods = hud.hideable();
    if (!mods.length) return [note('Nothing to set on this server.')];
    return [note('Only on this PC.'), ...mods.map((m) => {
      const on = !hud.localOff.has(m);
      return h('button', { class: 'menu-toggle', 'data-item': '', role: 'switch', 'aria-checked': String(on),
        onclick: () => { hud.setLocal(m, !on); saveLocal(); applyModules(); renderMenu(); } },
      h('span', {}, MODULE_LABELS[m] || mx.titleCase(m)), h('span', { class: 'sw' + (on ? ' on' : '') }, on ? 'On' : 'Off'));
    })];
  }
  const BODY = { profile: profileBody, activities: activitiesBody, session: sessionBody, settings: settingsBody };

  function renderMenu() {
    const focused = document.activeElement && menu.body.contains(document.activeElement)
      ? [...menu.body.querySelectorAll('[data-item]')].indexOf(document.activeElement) : -1;
    renderTabs();
    menu.body.replaceChildren(...BODY[current()]());
    const items = menu.body.querySelectorAll('[data-item]');
    if (focused >= 0 && items.length) items[Math.min(focused, items.length - 1)].focus();
  }
  function openMenu() {
    if (!hud.has('menu') || menu.open) return;
    menu.open = true;
    show(menu.el, true);
    refresh();
    msix.ui.focus().catch(() => {}); // refused unless the game gave the view input; it then focuses it itself
  }
  function closeMenu(tellGame) {
    if (!menu.open) return;
    menu.open = false;
    show(menu.el, false);
    if (tellGame) msix.request('online.menu.close').catch(() => {}); // the game takes input back
  }
  function moveTab(step) {
    const ids = SECTIONS.map(([id]) => id).filter(available);
    const i = ids.indexOf(current());
    menu.tab = ids[(i + step + ids.length) % ids.length] || menu.tab;
    renderMenu();
  }
  function moveItem(step) {
    const items = [...menu.body.querySelectorAll('[data-item]')].filter((b) => !b.disabled);
    if (!items.length) return;
    const i = items.indexOf(document.activeElement);
    items[i < 0 ? (step > 0 ? 0 : items.length - 1) : (i + step + items.length) % items.length].focus();
  }
  document.addEventListener('keydown', (e) => {
    if (e.repeat && (e.code === 'KeyM' || e.key === 'Escape')) return;
    if (e.code === 'KeyM' && !e.ctrlKey && !e.altKey && !e.metaKey) { e.preventDefault(); if (menu.open) closeMenu(true); else openMenu(); return; }
    if (!menu.open) return;
    const k = e.key;
    if (k === 'Escape' || k === 'Backspace') { e.preventDefault(); closeMenu(true); }
    else if (k === 'ArrowLeft' || k === 'q' || k === 'Q') { e.preventDefault(); moveTab(-1); }
    else if (k === 'ArrowRight' || k === 'e' || k === 'E') { e.preventDefault(); moveTab(1); }
    else if (k === 'ArrowDown') { e.preventDefault(); moveItem(1); }
    else if (k === 'ArrowUp') { e.preventDefault(); moveItem(-1); }
  });
  msix.on('online.menu', (d) => {
    if (!d || typeof d !== 'object' || typeof d.open !== 'boolean') return;
    if (d.open) openMenu(); else closeMenu(false);
  });

  renderAll();
  // Preview only: the browser preview opens the menu with ?menu=<section>.
  const qs = new URLSearchParams(location.search);
  if (!msix.hosted && qs.has('menu')) setTimeout(() => { const t = qs.get('menu'); if (BODY[t]) menu.tab = t; openMenu(); }, 400);
})();
