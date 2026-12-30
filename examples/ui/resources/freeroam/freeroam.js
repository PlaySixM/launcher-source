// SixM Freeroam menu (F8). Each action is a server request made with this player's own session: the server
// decides and limits (one vehicle each: a new spawn replaces your previous one; your own vehicle only).
(() => {
  const nice = (c) => c.replace(/-/g, ' ');
  const main = [
    { label: 'Spawn vehicle', hint: 'Any car, bike, helicopter, plane or boat. Replaces your previous one.', open: 'cats' },
    { label: 'Repair my vehicle', hint: 'Fixes your spawned vehicle.', method: 'online.freeroam.repair' },
    { label: 'Lock my vehicle', hint: 'Only you can drive it.', method: 'online.freeroam.lock' },
    { label: 'Unlock my vehicle', hint: 'Friends can get in.', method: 'online.freeroam.unlock' },
    { label: 'Get out', hint: 'Leave the vehicle you are in.', method: 'online.freeroam.getout' },
    { label: 'Delete my vehicle', hint: 'Removes your spawned vehicle.', method: 'online.freeroam.delete' },
    { label: 'Heal', hint: 'Restore your health.', method: 'online.freeroam.heal' },
    { label: 'Player', hint: 'God mode, never wanted, infinite ammo, stamina.', open: 'player' },
    { label: 'Weapons', hint: 'The game\'s weapon loadouts.', open: 'weapons' },
  ];
  const submenus = {
    player: { title: 'PLAYER', items: [
      { label: 'God mode', hint: 'You cannot be hurt. On your game only.', method: 'online.freeroam.god' },
      { label: 'Never wanted', hint: 'The police never chase you.', method: 'online.freeroam.never_wanted' },
      { label: 'Clear wanted & heat', hint: 'Lose the stars and the police search.', method: 'online.freeroam.clear_wanted' },
      { label: 'Clear identification', hint: 'The police forget your look, clothes and vehicle.', method: 'online.freeroam.clear_identification' },
      { label: 'Infinite ammo', hint: 'Never reload.', method: 'online.freeroam.infinite_ammo' },
      { label: 'Unlimited stamina', hint: 'Sprint without tiring.', method: 'online.freeroam.stamina' },
    ] },
    weapons: { title: 'WEAPONS', items: [
      { label: 'Basic loadout', hint: 'The game\'s basic weapons cheat.', method: 'online.freeroam.weapons_basic' },
      { label: 'Gunslinger loadout', hint: 'The game\'s gunslinger weapons cheat.', method: 'online.freeroam.weapons_gunslinger' },
      { label: 'Heavy loadout', hint: 'The game\'s heavy weapons cheat.', method: 'online.freeroam.weapons_heavy' },
      { label: 'Stealth loadout', hint: 'The game\'s stealth weapons cheat.', method: 'online.freeroam.weapons_stealth' },
    ] },
  };
  const cats = (window.SIXM_VEHICLES || []).map(([c, list]) => ({ label: nice(c), hint: list.length + ' vehicles', open: c }));
  const head = document.querySelector('.fr-head'), list = document.getElementById('list'), msg = document.getElementById('msg');
  let stack = [{ title: 'FREEROAM', items: main, sel: 0 }], busy = false, filter = '';
  const top = () => stack[stack.length - 1];
  const say = (t, bad) => { msg.textContent = t; msg.className = 'fr-msg' + (bad ? ' bad' : ''); };
  const text = (e) => String((e && (e.message || e.code)) || e || 'Not available').replace(/^[a-z-]+: /, '');
  function shown() {
    const t = top();
    return filter ? t.items.filter((i) => (i.label + ' ' + (i.model || '')).toLowerCase().includes(filter)) : t.items;
  }
  function render() {
    const t = top(), items = shown();
    if (t.sel >= items.length) t.sel = Math.max(0, items.length - 1);
    head.textContent = t.title + (filter ? '  ·  ' + filter : '');
    list.replaceChildren(...items.map((it, i) => {
      const li = document.createElement('li');
      li.className = i === t.sel ? 'sel' : '';
      li.append(it.label + (it.open ? '  ›' : ''));
      if (it.hint) { const s = document.createElement('small'); s.textContent = it.hint; li.append(s); }
      li.onclick = () => { t.sel = i; render(); choose(); };
      return li;
    }));
    const sel = list.children[t.sel]; if (sel) sel.scrollIntoView({ block: 'nearest' });
  }
  function open(key) {
    filter = '';
    if (submenus[key]) stack.push({ title: submenus[key].title, items: submenus[key].items, sel: 0 });
    else if (key === 'cats') stack.push({ title: 'SPAWN VEHICLE', items: cats, sel: 0 });
    else {
      const entry = (window.SIXM_VEHICLES || []).find(([c]) => c === key);
      stack.push({ title: nice(key).toUpperCase(), items: entry[1].map(([model, label]) => ({ label, hint: model, model })), sel: 0 });
    }
    render();
  }
  async function request(method, params, label) {
    if (busy) return;
    busy = true; say(label + '…');
    try {
      const r = await Promise.race([params ? msix.request(method, params) : msix.request(method),
        new Promise((_, no) => setTimeout(() => no(new Error('The server did not answer')), 8000))]);
      say(typeof r === 'string' ? r.replace(/^\w/, (c) => c.toUpperCase()) : label + ': done');
    } catch (e) { say(text(e), true); }
    busy = false;
  }
  function choose() {
    const it = shown()[top().sel];
    if (!it) return;
    if (it.open) open(it.open);
    else if (it.model) request('online.freeroam.spawn', { model: it.model }, 'Spawning ' + it.label);
    else request(it.method, null, it.label);
  }
  // Backspace or Left at the top level closes the menu (GTA Online's Back), so the key never has to reach the game.
  function back() { if (filter) filter = ''; else if (stack.length > 1) stack.pop(); else if (window.msix && msix.ui) { msix.ui.close().catch(() => {}); return; } render(); }
  document.addEventListener('keydown', (e) => {
    const t = top(), n = shown().length || 1;
    if (e.key === 'ArrowDown') { t.sel = (t.sel + 1) % n; render(); }
    else if (e.key === 'ArrowUp') { t.sel = (t.sel + n - 1) % n; render(); }
    else if (e.key === 'Enter' || e.key === 'ArrowRight') choose();
    else if (e.key === 'Backspace' || e.key === 'ArrowLeft') { if (filter && e.key === 'Backspace') filter = filter.slice(0, -1); else back(); render(); }
    else if (e.key.length === 1 && /[a-z0-9 ]/i.test(e.key) && stack.length > 1) { filter += e.key.toLowerCase(); t.sel = 0; render(); }
    else return;
    e.preventDefault();
  });
  render();
})();
