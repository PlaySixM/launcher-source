// Preview-only mock of the demo server (examples/ui/demo_host/synthetic_*.cpp), appended to
// msix-ui.js by preview/serve.mjs. It answers the example resources' methods in a normal
// browser so their layouts can be checked without the game. It is never shipped in a
// resource and does nothing inside an MSix UI host. Rules are simplified; the C++ synthetic
// server stays the reference for behaviour (the demo host's --selftest runs against it).
(function () {
  'use strict';
  if (msix.hosted) return;
  const id = (location.pathname.match(/^\/r\/([^/]+)\//) || [])[1] || '';
  const q = new URLSearchParams(location.search);
  const fail = (code, message, details) => { const e = new Error(message); e.code = code; e.details = details || null; throw e; };
  const emit = (event, data, source) => setTimeout(() => msix.dev.emit(event, data, source), 0);

  // ---- wallet, inventory, bank, dealership ---------------------------------------------
  const w = { cash: 2500, bank: 48000 };
  const wallet = () => ({ cash: w.cash, bank: w.bank });
  const walletChanged = () => emit('wallet.changed', wallet());
  const items = [
    ['medkit', 'Medical kit', 'health', 3, 0.8, true], ['bandage', 'Bandage', 'health', 6, 0.1, true],
    ['water', 'Bottle of water', 'food', 4, 0.5, true], ['sandwich', 'Sandwich', 'food', 2, 0.3, true],
    ['phone', 'Phone', 'tools', 1, 0.2, false], ['lockpick', 'Lockpick', 'tools', 5, 0.05, false],
    ['repair_kit', 'Repair kit', 'tools', 1, 2.5, true], ['scrap', 'Scrap metal', 'materials', 12, 0.6, false],
  ].map(([id, name, category, quantity, weight, usable]) => ({ id, name, category, quantity, weight, usable }));
  const inventory = () => ({
    items: items.filter((i) => i.quantity > 0).map((i) => ({ ...i })),
    weight: Math.round(items.reduce((s, i) => s + i.weight * i.quantity, 0) * 100) / 100, capacity: 30,
  });
  const tx = [
    { id: 4, kind: 'purchase', amount: 6200, detail: 'Pip (MSX 214)' },
    { id: 3, kind: 'transfer_out', amount: 250, detail: 'To Sam Okafor: Rent share' },
    { id: 2, kind: 'deposit', amount: 1200, detail: 'Cash deposit' },
    { id: 1, kind: 'withdraw', amount: 300, detail: 'Cash withdrawal' },
  ];
  let nextTx = 5;
  const record = (kind, amount, detail) => tx.unshift({ id: nextTx++, kind, amount, detail });
  const payees = [{ id: 'p-1041', name: 'Alex Moreno' }, { id: 'p-2287', name: 'Sam Okafor' }, { id: 'p-3310', name: 'Jordan Lee' }];
  const catalog = [
    ['strata', 'Strata GT', 'Muscle', 18500, 3, 228, 2], ['pip', 'Pip', 'Compact', 6200, 8, 152, 2],
    ['ridgeback', 'Ridgeback LE', 'SUV', 42000, 2, 196, 4], ['courier_van', 'Courier Van', 'Van', 26500, 4, 160, 2],
    ['halcyon', 'Halcyon S2', 'Sports', 98000, 1, 286, 2], ['zip50', 'Zip 50', 'Scooter', 1800, 12, 96, 1],
  ].map(([model, name, cls, price, stock, topSpeed, seats]) => ({ model, name, class: cls, price, stock, topSpeed, seats, owned: false }));
  let health = 72, armor = 15, job = 'unemployed';

  // ---- characters and property (script functions) ---------------------------------------
  const caps = {
    archetypes: ['base_a', 'base_b'], skin_tones: 12, eye_colors: 10, hair_styles: 16, hair_colors: 12,
    facial_hair_styles: 8, face_shapes: 20,
    face_morphs: ['nose_width', 'nose_length', 'brow_height', 'cheek_width', 'jaw_width', 'chin_length', 'eye_size', 'lip_fullness'],
    body_parameters: ['height', 'build', 'shoulders'],
    clothing: { top: { max_drawable: 12, max_texture: 4 }, legs: { max_drawable: 10, max_texture: 4 }, shoes: { max_drawable: 8, max_texture: 3 }, jacket: { max_drawable: 6, max_texture: 3 } },
    accessories: { hat: { max_drawable: 6, max_texture: 3 }, glasses: { max_drawable: 5, max_texture: 2 }, watch: { max_drawable: 4, max_texture: 2 }, earrings: { max_drawable: 3, max_texture: 2 } },
  };
  const look = (o) => Object.assign({
    schema: 1, archetype: 'base_a', skin_tone: 4, eye_color: 2, hair: { style: 3, color: 1, highlight: 5 },
    facial_hair: { style: 0, color: 1, opacity: 0 }, face: { shape: { mother: 2, father: 5, mix: 0.4 }, morphs: {} },
    body: { height: 0.2, build: 0, shoulders: 0.1 },
    clothing: [{ slot: 'top', drawable: 2, texture: 0 }, { slot: 'legs', drawable: 1, texture: 0 }, { slot: 'shoes', drawable: 0, texture: 0 }],
    accessories: [],
  }, o);
  const account = '5d0c1a7e-0000-4000-8000-00000000a001';
  let seq = 1;
  const characters = q.get('chars') === '0' ? [] : [
    { character_id: 'c-' + seq++, name: 'Ana O\'Neill', appearance: look({ skin_tone: 7, hair: { style: 9, color: 8, highlight: 9 }, accessories: [{ slot: 'glasses', drawable: 1, texture: 0 }], clothing: [{ slot: 'top', drawable: 5, texture: 1 }, { slot: 'legs', drawable: 3, texture: 0 }, { slot: 'shoes', drawable: 2, texture: 0 }, { slot: 'jacket', drawable: 1, texture: 0 }] }), metadata: {}, retired: false, job: 'mechanic' },
    { character_id: 'c-' + seq++, name: 'Ben Ito', appearance: look({ archetype: 'base_b', skin_tone: 3, hair: { style: 2, color: 0, highlight: 0 }, facial_hair: { style: 3, color: 0, opacity: 0.8 }, body: { height: 0.5, build: 0.4, shoulders: 0.5 } }), metadata: {}, retired: false, job: 'courier' },
  ];
  let selected = characters[0] ? characters[0].character_id : null;
  const charJson = (c) => ({ character_id: c.character_id, account_id: account, name: c.name, appearance: c.appearance, metadata: c.metadata, retired: false, selected: c.character_id === selected });
  const live = () => characters.filter((c) => !c.retired);
  const sets = { outfits: new Map(), profiles: new Map() };
  const setsOf = (kind, cid) => { if (!sets[kind].has(cid)) sets[kind].set(cid, []); return sets[kind].get(cid); };
  const directory = [{ character_id: 'x-1', name: 'Alex Moreno' }, { character_id: 'x-2', name: 'Sam Okafor' }, { character_id: 'x-3', name: 'Jordan Lee' }];
  const P = (pid, kind, name, price, rent, resale, interior, mode, storage) => ({ id: pid, kind, name, price, currency: 'USD', rent: rent ? { price: rent, period_s: 604800 } : null,
    resale_percent: resale, state: 'available', owners: [], tenant: null, rented_until: null, interior_id: interior, instance_mode: mode, storage_slots: storage, grants: new Map() });
  const props = [
    P('apt.harbor.1', 'apartment', 'Harbor Street, flat 1', 1250000, 45000, 70, 'interior.apartment.small', 'per_owner', 20),
    P('apt.harbor.4', 'apartment', 'Harbor Street, flat 4', 1480000, 52000, 70, 'interior.apartment.small', 'per_owner', 20),
    P('apt.linden.12', 'apartment', 'Linden Court 12', 3200000, 0, 75, 'interior.apartment.loft', 'per_owner', 40),
    P('house.quarry.3', 'house', '3 Quarry Road', 8900000, 0, 80, 'interior.house.medium', 'per_owner', 80),
    P('garage.orchard.b', 'garage', 'Orchard lock-up B', 200000, 8000, 60, 'interior.garage.two', 'per_owner', 0),
    P('biz.route9.diner', 'business', 'Route 9 diner', 12500000, 0, 65, 'interior.business.diner', 'shared', 60),
  ];
  props[1].state = 'owned'; props[1].owners = [{ character_id: 'x-1', role: 'owner' }];
  if (selected) { props[4].state = 'owned'; props[4].owners = [{ character_id: selected, role: 'owner' }]; props[4].grants.set('x-2', { level: 'guest', expires_at: 0, granted_by: selected }); }
  const propJson = (p) => { const { grants, ...rest } = p; void grants; return JSON.parse(JSON.stringify(rest)); };
  const level = (p, cid) => !cid ? 'none' : p.owners.some((o) => o.character_id === cid) ? 'owner' : p.tenant === cid ? 'tenant' : (p.grants.get(cid) || {}).level || 'none';
  const charge = (payment, minor) => {
    const d = Math.ceil(minor / 100);
    if (w[payment] < d) fail('invalid-state', 'insufficient-funds: ' + payment + ' balance is too low');
    w[payment] -= d; walletChanged();
  };
  const findProp = (pid) => props.find((p) => p.id === pid) || fail('not-found', 'no such property');

  const script = {
    'characters.capabilities': () => caps,
    'characters.account': () => ({ account_id: account }),
    'characters.list': () => ({ account_id: account, characters: live().map(charJson), max_characters: 3 }),
    'characters.create': (a) => {
      if (!/^[A-Za-z][A-Za-z' -]{0,19} [A-Za-z][A-Za-z' -]{0,19}$/.test(a.name || '')) fail('invalid-argument', 'name: first and last name, letters only');
      if (live().length >= 3) fail('limit-exceeded', 'slot-limit: an account has at most 3 characters');
      const c = { character_id: 'c-' + seq++, name: a.name, appearance: a.appearance, metadata: {}, retired: false };
      characters.push(c); emit('gameplay.character.created', { v: 1 }, 'script'); return charJson(c);
    },
    'characters.select': (a) => { const c = live().find((x) => x.character_id === a.character_id) || fail('not-found', 'no such character'); selected = c.character_id; job = c.job || 'unemployed'; emit('gameplay.character.selected', { v: 1, character_id: selected }, 'script'); return charJson(c); },
    'characters.retire': (a) => { const c = live().find((x) => x.character_id === a.character_id) || fail('not-found', 'no such character'); c.retired = true; if (selected === c.character_id) selected = null; emit('gameplay.character.retired', { v: 1 }, 'script'); return { retired: true }; },
    'characters.set_appearance': (a) => { const c = live().find((x) => x.character_id === a.character_id); if (!c || c.character_id !== selected) fail('permission-denied', 'no-session: not the active character'); c.appearance = a.appearance; emit('gameplay.character.appearance_changed', { v: 1 }, 'script'); return charJson(c); },
    'characters.find': (a) => { if (!a || String(a.query || '').length < 2) fail('invalid-argument', 'query: at least two letters'); return directory.filter((d) => d.name.toLowerCase().includes(a.query.toLowerCase())); },
    'session.character': () => { const c = live().find((x) => x.character_id === selected) || fail('permission-denied', 'no-session: no character selected'); return { character_id: c.character_id, name: c.name }; },
    'jobs.list': () => [{ id: 'taxi', name: 'Taxi driver', pay: 120 }, { id: 'mechanic', name: 'Mechanic', pay: 150 }, { id: 'courier', name: 'Courier', pay: 95 }],
    'jobs.join': (a) => { job = a; const c = live().find((x) => x.character_id === selected); if (c) c.job = a; emit('jobs.changed', { job: a }, 'script'); return { job: a }; },
    'property.list': (a) => props.filter((p) => !(a && a.filter && a.filter.kind) || p.kind === a.filter.kind).map(propJson),
    'property.can_enter': (a) => { const l = level(findProp(a.property_id), a.character_id); return { allowed: l !== 'none', level: l }; },
    'property.access_list': (a) => [...findProp(a.property_id).grants].map(([cid, g]) => ({ character_id: cid, name: (directory.find((d) => d.character_id === cid) || {}).name || cid, level: g.level, expires_at: g.expires_at || null, granted_by: g.granted_by })),
    'property.purchase': (a) => { const p = findProp(a.property_id); if (p.state !== 'available') fail('invalid-state', 'not for sale'); charge(a.payment, p.price); p.state = 'owned'; p.owners = [{ character_id: selected, role: 'owner' }]; p.paid = p.price; emit('gameplay.property.purchased', {}, 'script'); return { property: propJson(p), wallet: wallet() }; },
    'property.rent': (a) => { const p = findProp(a.property_id); charge(a.payment, p.rent.price * a.periods); p.state = 'rented'; p.tenant = selected; p.rented_until = Math.floor(Date.now() / 1000) + a.periods * 604800; emit('gameplay.property.rented', {}, 'script'); return { property: propJson(p), wallet: wallet() }; },
    'property.sell': (a) => { const p = findProp(a.property_id); const refund = Math.floor((p.paid || p.price) * p.resale_percent / 100); w.bank += Math.floor(refund / 100); walletChanged(); p.state = 'available'; p.owners = []; p.grants.clear(); emit('gameplay.property.sold', {}, 'script'); return { refund, currency: 'USD', wallet: wallet() }; },
    'property.grant_access': (a) => { findProp(a.property_id).grants.set(a.target_id, { level: a.level, expires_at: a.expires_at || 0, granted_by: selected }); emit('gameplay.property.access_changed', {}, 'script'); return { ok: true }; },
    'property.revoke_access': (a) => { findProp(a.property_id).grants.delete(a.target_id); emit('gameplay.property.access_changed', {}, 'script'); return { ok: true }; },
  };
  // ---- SixM Online menu (script functions of the server's online resources) -------------------
  const activities = [
    { id: 'trial-marina', name: 'Marina Steps', kind: 'trial', mode: 'foot', players: 1, max_players: 8, state: 'lobby', joined: false },
    { id: 'race-harbour', name: 'Harbour Sprint', kind: 'race', mode: 'vehicle', players: 3, max_players: 8, state: 'running', joined: false, joinable: false },
  ];
  Object.assign(script, {
    'online.profile': () => ({ name: characters[0] ? characters[0].name : 'Player', rank: 12, rp: 15400, rank_rp: 12000, next_rank_rp: 18000, cash: w.cash,
      stats: { trials_completed: 7, races_won: 2, best_marina_steps: '0:41.23' } }),
    'online.activities.list': () => ({ activities: activities.map((a) => ({ ...a })) }),
    'online.activities.join': (a) => { const x = activities.find((y) => y.id === (a && a.id)) || fail('not-found', 'that activity has closed'); if (x.joinable === false) fail('invalid-state', 'already running'); activities.forEach((y) => { y.joined = false; }); x.joined = true; x.players++; return { joined: x.id }; },
    'online.activities.leave': (a) => { const x = activities.find((y) => y.id === (a && a.id)) || fail('not-found', 'that activity has closed'); x.joined = false; x.players--; return { left: x.id }; },
    'online.session': () => ({ server: 'SixM Online Test', players: 4, capacity: 32, rtt_ms: 38, jitter_ms: 3, loss_pct: 0.2, region: 'EU Central' }),
  });

  for (const kind of ['outfits', 'profiles']) {
    const field = kind === 'outfits' ? 'outfit' : 'profile';
    script[kind + '.list'] = (a) => setsOf(kind, a.character_id).map((s) => ({ name: s.name }));
    script[kind + '.save'] = (a) => { const l = setsOf(kind, a.character_id).filter((s) => s.name !== a.name); l.push({ name: a.name, value: a[field] }); sets[kind].set(a.character_id, l); return { saved: a.name }; };
    script[kind + '.delete'] = (a) => { sets[kind].set(a.character_id, setsOf(kind, a.character_id).filter((s) => s.name !== a.name)); return { deleted: a.name }; };
    script[kind + '.apply'] = (a) => { const c = live().find((x) => x.character_id === a.character_id); const s = setsOf(kind, a.character_id).find((x) => x.name === a.name) || fail('not-found', 'no such ' + field); c.appearance = kind === 'outfits' ? { ...c.appearance, ...s.value } : s.value; return charJson(c); };
  }

  // ?profile=online: a connected SixM session with the online HUD profile (else the demo host: every module).
  const onlineProfile = q.get('profile') === 'online';
  const session = () => ({ state: 'connected', generation: 3, server: 'SixM Online Test', message: '', selection: '1', players: 4, capacity: 32,
    rtt: { state: 'live', ms: 38, last_ms: 36, samples: 40, lost: 0 }, packet_loss: null,
    // ?native=objective,race,...: what the game draws itself (the CEF HUD leaves those out)
    native: Object.fromEntries(['objective', 'race', 'notifications', 'health', 'gps'].map((k) => [k, (q.get('native') || '').split(',').includes(k)])),
    profile: { name: 'online', known: true, hud_modules: ['vitals', 'cash', 'rank', 'objective', 'race', 'menu'].concat(q.has('combat') ? ['combat'] : []) } });
  if (onlineProfile) msix.dev.mock({ 'sixm.session.get': session });

  msix.dev.mock({
    'ui.close': () => null, 'ui.focus': () => null, 'online.menu.close': () => null,
    'wallet.get': wallet,
    'hud.snapshot': () => ({ health, armor, cash: w.cash, bank: w.bank, job }),
    'inventory.list': inventory,
    'inventory.use': ({ item }) => {
      const i = items.find((x) => x.id === item && x.quantity > 0) || fail('not_in_inventory', 'you do not have that item');
      if (!i.usable) fail('not_usable', i.name + ' cannot be used');
      i.quantity--; health = Math.min(100, health + 15); emit('inventory.changed', inventory());
      return { effect: i.category === 'tools' ? 'vehicle repaired' : '+15 health', health };
    },
    'inventory.drop': ({ item, quantity }) => {
      const i = items.find((x) => x.id === item);
      if (!i || i.quantity < quantity) fail('not_enough', 'you do not have that many');
      i.quantity -= quantity; emit('inventory.changed', inventory()); return inventory();
    },
    'bank.summary': () => ({ cash: w.cash, bank: w.bank, transactions: tx.slice(), payees }),
    'bank.deposit': ({ amount }) => { if (amount > w.cash) fail('insufficient_funds', 'not enough cash'); w.cash -= amount; w.bank += amount; record('deposit', amount, 'Cash deposit'); walletChanged(); return wallet(); },
    'bank.withdraw': ({ amount }) => { if (amount > w.bank) fail('insufficient_funds', 'not enough money in the account'); if (amount > 10000) fail('limit_exceeded', 'the cash machine limit is 10000'); w.bank -= amount; w.cash += amount; record('withdraw', amount, 'Cash withdrawal'); walletChanged(); return wallet(); },
    'bank.transfer': ({ to, amount, reference }) => { const p = payees.find((x) => x.id === to) || fail('unknown_payee', 'no such account'); if (amount > w.bank) fail('insufficient_funds', 'not enough money in the account'); w.bank -= amount; record('transfer_out', amount, 'To ' + p.name + (reference ? ': ' + reference : '')); walletChanged(); return { bank: w.bank, to: p.name }; },
    'dealership.catalog': () => ({ vehicles: catalog.map((v) => ({ ...v })), wallet: wallet() }),
    'dealership.purchase': ({ model, payment }) => {
      const v = catalog.find((x) => x.model === model) || fail('unknown_model', 'that vehicle is not sold here');
      if (v.owned) fail('already_owned', 'you already own a ' + v.name);
      if (w[payment] < v.price) fail('insufficient_funds', 'you cannot afford the ' + v.name, { price: v.price, available: w[payment] });
      w[payment] -= v.price; v.stock--; v.owned = true; const plate = 'MSX ' + String(Math.floor(Math.random() * 1000)).padStart(3, '0');
      record('purchase', v.price, v.name + ' (' + plate + ')'); walletChanged(); emit('dealership.stock', { model, stock: v.stock });
      return { model, plate, charged: v.price, payment, wallet: wallet() };
    },
    'dialog.respond': () => ({ accepted: true }),
    'script.call': ({ function: fn, args }) => {
      const f = script[fn] || fail('unknown_function', 'no such script function');
      return f(...(Array.isArray(args) ? args : []));
    },
  });

  // ---- pushed events ------------------------------------------------------------------------
  if (id === 'hud') {
    const streets = ['Harbor St', 'Linden Ave', 'Quarry Rd', 'Orchard Blvd', 'Route 9'];
    let minutes = 14 * 60 + 32, heading = 40;
    const vehicle = q.has('vehicle');
    const tick = () => {
      minutes = (minutes + 1) % 1440; heading = (heading + 7.5) % 360;
      const s = { health, armor, cash: w.cash, bank: w.bank, job, heading, street: streets[Math.floor(minutes / 3) % 5],
        time: String(Math.floor(minutes / 60)).padStart(2, '0') + ':' + String(minutes % 60).padStart(2, '0') };
      if (q.has('extras')) Object.assign(s, { hunger: 64, thirst: 41, stamina: 88, voice: 'normal' });
      if (vehicle) Object.assign(s, { speed: 87 + Math.round(Math.sin(minutes) * 6), fuel: 62, gear: 4, seatbelt: true });
      msix.dev.emit('hud.status', s);
    };
    setTimeout(tick, 100); setInterval(tick, 1000);
    if (q.has('online')) onlineScene(q.get('online'));
  }
  // ?online=<scene>: SixM Online events as the server's resources send them (script events).
  function onlineScene(scene) {
    const ev = (name, data, ms) => setTimeout(() => msix.dev.emit(name, data, 'script'), ms || 0);
    const all = scene === 'all';
    if (scene === 'rank' || all) {
      ev('online.rank.changed', { rank: 11, rp: 11400, rank_rp: 9000, next_rank_rp: 12000, gained: 0, reason: 'login' }, 200);
      ev('online.rank.changed', { rank: 12, rp: 12650, rank_rp: 12000, next_rank_rp: 18000, gained: 1250, reason: 'race' }, 900);
    } else ev('online.rank.changed', { rank: 12, rp: 15400, rank_rp: 12000, next_rank_rp: 18000, gained: 0, reason: 'login' }, 200);
    if (scene === 'notify' || all) {
      ev('online.notify', { text: 'You joined Marina Steps. Walk into the start area.' }, 500);
      ev('online.notify', { text: 'Trial record: 0:41.23 by Ana O\'Neill.' }, 700);
    }
    if (scene === 'objective' || all) ev('online.objective', { text: 'Go to the start of Marina Steps.', x: 120, y: -340, z: 8 }, 300);
    const lobby = (mode, name) => ({ race_id: 'r1', name, mode, players: mode === 'foot' ? 1 : 3, max_players: 8, starts_in_ms: 24000 });
    if (scene === 'lobby') ev('online.race.lobby', lobby('foot', 'Marina Steps'), 300);
    if (scene === 'countdown') {
      ev('online.race.lobby', lobby('vehicle', 'Harbour Sprint'), 300);
      let n = 3; setInterval(() => { msix.dev.emit('online.race.countdown', { seconds: n }, 'script'); n = n === 0 ? 3 : n - 1; }, 1000);
    }
    if (scene === 'race' || scene === 'trial' || all) {
      const foot = scene !== 'race';
      ev('online.race.lobby', lobby(foot ? 'foot' : 'vehicle', foot ? 'Marina Steps' : 'Harbour Sprint'), 300);
      ev('online.race.countdown', { seconds: 0 }, 400);
      ev('online.race.checkpoint', { index: 4, total: foot ? 9 : 12, lap: foot ? 1 : 2, laps: foot ? 1 : 3, next: { x: 1, y: 2, z: 3, radius: 6 }, after: null }, 450);
      let t = 31240;
      setInterval(() => { t += 500; msix.dev.emit('online.race.position', { position: foot ? 1 : 2, racers: foot ? 1 : 5, elapsed_ms: t }, 'script'); }, 500);
    }
    if (scene === 'result' || scene === 'trial-result') {
      const foot = scene === 'trial-result';
      ev('online.race.lobby', lobby(foot ? 'foot' : 'vehicle', foot ? 'Marina Steps' : 'Harbour Sprint'), 300);
      ev('online.race.finished', { position: foot ? 1 : 2, racers: foot ? 1 : 5, time_ms: foot ? 41230 : 95432, cash: foot ? 250 : 1200, rp: foot ? 40 : 150 }, 500);
    }
    if (scene === 'combat') {
      [['Ace_Pilot', 'Bo', 'missile'], ['', 'Rook', ''], ['Viper', 'Ace_Pilot', 'cannon']].forEach(([k, v, wp], i) =>
        ev('online.kill', { killer: k, victim: v, weapon: wp, killer_vehicle: 'jet' }, 300 + i * 150));
      ev('online.weapon', { weapon: 'missile', ammo: 2, max_ammo: 4, lock_state: 'locked' }, 400);
      ev('online.lock', { state: 'locked', by: 'Viper' }, 500);
      ev('online.missile', { state: 'incoming' }, 600);
      setInterval(() => msix.dev.emit('online.kill', { killer: 'Viper', victim: 'Bo', weapon: 'cannon' }, 'script'), 5000);
    }
  }
  if (id === 'notifications') {
    const samples = [
      ['success', 'Vehicle purchased', 'Pip is waiting outside. Plate MSX 042.'],
      ['info', 'Paycheck', 'You received $150 from Linden Motors.'],
      ['warning', 'Low fuel', 'Your vehicle has 10% fuel left.'],
      ['error', 'Transfer failed', 'The receiving account does not exist.'],
    ];
    const n = Number(q.get('toasts') || 0);
    samples.slice(0, n).forEach(([kind, title, text], i) => setTimeout(() => msix.dev.emit('notify.push', { kind, title, text }), 150 + i * 120));
    if (q.has('dialog')) setTimeout(() => msix.dev.emit('dialog.show', { id: 7, title: 'Sell vehicle?', text: 'Sell the Strata GT to Linden Motors for $11,100? This cannot be undone.', buttons: ['Sell', 'Cancel'] }), 300);
  }
})();
