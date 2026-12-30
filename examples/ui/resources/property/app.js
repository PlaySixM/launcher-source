// Property: listings, purchase and rent, selling, entry checks and access permissions.
// Every decision is the property service's (msix.script.call 'property.*'); the demo
// answers with synthetic mock listings. Money is integer minor units plus a currency.
'use strict';
const { h, $ } = mx;
const fmt = mx.money, setStatus = mx.status, describe = mx.describe;
const KIND_ICON = { apartment: 'building', house: 'home', garage: 'garage', business: 'store' };

const store = msix.createStore({
  me: null, myName: '', wallet: null, listings: [], selected: null,
  kind: '', state: '', access: [], query: '', found: [], entry: null, busy: false,
});

const money = (minor, currency = 'USD') => (currency === 'USD' ? '$' : currency + ' ') +
  (Number(minor) / 100).toLocaleString('en-US', { minimumFractionDigits: 0, maximumFractionDigits: 2 });
const days = (s) => Math.round(s / 86400) + (Math.round(s / 86400) === 1 ? ' day' : ' days');
const newKey = () => (crypto.randomUUID ? crypto.randomUUID() : String(Date.now()) + Math.random().toString(16).slice(2));
const call = (fn, args) => msix.script.call(fn, args);

function mine(p) { return !!store.get().me && p.owners.some((o) => o.character_id === store.get().me); }
function shownState(p) { return mine(p) ? 'mine' : p.state; }
const STATE_TEXT = { available: 'Available', owned: 'Owned', rented: 'Rented', mine: 'Yours' };

function renderList() {
  const st = store.get();
  const rows = st.listings.filter((p) => !st.state || shownState(p) === st.state);
  $('#list').replaceChildren(...rows.map((p) => h('button', {
    type: 'button', class: 'mx-row', role: 'option', 'data-key': 'listing:' + p.id, 'aria-selected': st.selected === p.id ? 'true' : 'false',
    onclick: () => openDetail(p.id).catch(() => {}),
  }, h('span', { class: 'mx-row-icon' }, mx.icon(KIND_ICON[p.kind] || 'home')),
    h('span', { class: 'mx-row-main' }, h('span', { class: 'mx-row-title' }, p.name), h('span', { class: 'mx-row-sub' }, mx.titleCase(p.kind) + (p.rent ? ' · rent ' + money(p.rent.price, p.currency) + '/wk' : ''))),
    h('span', { class: 'mx-row-end' }, h('span', { class: 'mx-money price' }, p.price ? money(p.price, p.currency) : '—'),
      h('span', { class: 'mx-small state-' + shownState(p) }, STATE_TEXT[shownState(p)])))));
  if (!rows.length) $('#list').replaceChildren(h('div', { class: 'mx-empty' }, mx.icon('search'), 'No listings match.'));
}

function fact(label, value) { return h('div', { class: 'mx-stat' }, h('span', { class: 'mx-label' }, label), h('div', { class: 'mx-stat-value' }, value)); }
function box(icon, title, ...children) { return h('div', { class: 'box' }, h('div', { class: 'box-head' }, mx.icon(icon), h('span', { class: 'mx-overline' }, title)), ...children); }

function renderDetail() {
  const st = store.get();
  const p = st.listings.find((x) => x.id === st.selected);
  const d = $('#detail');
  if (!p) return d.replaceChildren(h('div', { class: 'mx-empty', style: 'flex:1' }, mx.icon('map-pin'), 'Choose a listing.'));
  const owned = mine(p);
  const level = st.entry ? st.entry.level : 'none';
  const canManage = ['manager', 'tenant', 'co_owner', 'owner'].includes(level);
  const stateChip = { available: 'good', owned: '', rented: 'warn', mine: 'accent' }[shownState(p)];
  const parts = [
    h('div', { class: 'hero' }, h('span', { class: 'kind-tile' }, mx.icon(KIND_ICON[p.kind] || 'home')),
      h('div', { class: 'hero-main' }, h('h2', { class: 'mx-h2' }, p.name),
        h('span', { class: 'mx-small mx-faint' }, mx.titleCase(p.kind) + ' · ' + p.id + ' · interior ' + p.interior_id + ' (' + p.instance_mode.replace('_', ' ') + ')')),
      h('span', { class: 'mx-chip ' + stateChip }, STATE_TEXT[shownState(p)])),
    h('div', { class: 'mx-stats facts' },
      fact('Price', p.price ? money(p.price, p.currency) : '—'),
      fact('Rent', p.rent ? money(p.rent.price, p.currency) + ' / ' + days(p.rent.period_s) : 'Not for rent'),
      fact('Buy-back', p.resale_percent + '%'),
      fact('Status', STATE_TEXT[shownState(p)] + (p.rented_until ? ' until ' + new Date(p.rented_until * 1000).toISOString().slice(0, 10) : '')),
      fact('Storage', p.storage_slots ? p.storage_slots + ' slots' : 'None'),
      fact('Your access', mx.titleCase(level))),
  ];
  if (!st.me) parts.push(h('div', { class: 'box' }, h('span', { class: 'mx-muted' }, 'Select a character in the Characters window to buy, rent or manage property.')));
  if (st.me && p.state === 'available') {
    const pay = h('select', { id: 'pay', class: 'mx-select', 'aria-label': 'Pay with' }, h('option', { value: 'bank' }, 'Bank'), h('option', { value: 'cash' }, 'Cash'));
    const periods = h('input', { id: 'periods', class: 'mx-input', type: 'number', min: 1, max: 52, value: 1, 'aria-label': 'Rent periods' });
    parts.push(box('key', 'Buy or rent',
      h('div', { class: 'inline' }, h('label', { class: 'mx-label', for: 'pay' }, 'Pay with'), pay,
        p.price ? h('button', { class: 'mx-btn primary', 'data-key': 'buy', icon: 'tag', disabled: st.busy, onclick: () => purchase(p, pay.value).catch(() => {}) }, 'Buy for ' + money(p.price, p.currency)) : null),
      p.rent ? h('div', { class: 'inline' }, h('label', { class: 'mx-label', for: 'periods' }, 'Weeks'), periods,
        h('button', { class: 'mx-btn', 'data-key': 'rent', icon: 'calendar', disabled: st.busy, onclick: () => rent(p, Number(periods.value), pay.value).catch(() => {}) }, 'Rent')) : null));
  }
  if (owned) {
    parts.push(box('cash', 'Sell',
      h('div', { class: 'inline' }, h('span', { class: 'mx-muted mx-grow' }, 'The market pays ' + money(p.price * p.resale_percent / 100, p.currency) + '.'),
        h('button', { class: 'mx-btn danger', 'data-key': 'sell', icon: 'logout', disabled: st.busy, onclick: () => sell(p).catch(() => {}) }, 'Sell to market'))));
  }
  if (canManage) {
    // Find the character to grant access to (characters.find; at least two letters).
    const search = h('input', { id: 'find', class: 'mx-input', placeholder: 'Find a character', 'aria-label': 'Find a character', value: st.query || '' });
    search.addEventListener('change', () => find(search.value.trim()).catch(() => {}));
    const who = h('select', { id: 'grantee', class: 'mx-select', 'aria-label': 'Character' }, ...st.found.map((c) => h('option', { value: c.character_id }, c.name)));
    const lvl = h('select', { id: 'level', class: 'mx-select', 'aria-label': 'Access level' }, ...['guest', 'resident', 'manager'].map((l) => h('option', { value: l }, mx.titleCase(l))));
    const exp = h('select', { id: 'expiry', class: 'mx-select', 'aria-label': 'Expires' }, h('option', { value: '0' }, 'Never expires'), h('option', { value: '86400' }, '1 day'), h('option', { value: '604800' }, '7 days'));
    parts.push(box('users', 'Access',
      st.access.length ? h('div', {}, ...st.access.map((g) => h('div', { class: 'grant' },
        h('span', {}, h('strong', {}, g.name), h('span', { class: 'mx-faint' }, ' · ' + g.level + (g.expires_at ? ' · until ' + new Date(g.expires_at).toISOString().slice(0, 10) : ''))),
        h('button', { class: 'mx-btn sm ghost', 'data-key': 'revoke:' + g.character_id, icon: 'x', onclick: () => revoke(p, g.character_id).catch(() => {}) }, 'Revoke'))))
        : h('p', { class: 'mx-faint mx-small' }, 'Nobody else has access.'),
      h('div', { class: 'inline' }, search, who, lvl, exp,
        h('button', { class: 'mx-btn', 'data-key': 'grant', icon: 'plus', disabled: !st.found.length, onclick: () => grant(p, who.value, lvl.value, Number(exp.value)).catch(() => {}) }, 'Grant'))));
  }
  if (st.me) {
    const ok = st.entry && st.entry.allowed;
    parts.push(box('door', 'Entry',
      h('div', { class: 'entry ' + (ok ? 'yes' : 'no') }, mx.icon(ok ? 'check-circle' : 'lock'), h('strong', {}, ok ? 'You may enter (' + st.entry.level + ').' : 'You may not enter.')),
      h('span', { class: 'mx-small mx-faint' }, 'Moving into the interior is the game runtime’s job; this demo only asks the service.')));
  }
  d.replaceChildren(...parts);
}

function render() {
  const st = store.get();
  mx.preserveFocus(() => {
    $('#who').textContent = st.me ? 'Playing as ' + st.myName : 'No character selected';
    $('#wallet').textContent = st.wallet ? fmt(st.wallet.cash) + ' · ' + fmt(st.wallet.bank) : '—';
    renderList();
    renderDetail();
  });
}

// ---- service calls ---------------------------------------------------------------------------
function report(e) { setStatus(describe(e), 'bad'); store.set({ busy: false }); throw e; }
async function loadMe() {
  // The resource asks for the session's active character; the page never chooses one.
  try {
    const me = await call('session.character');
    store.set({ me: me.character_id, myName: me.name });
  } catch (e) {
    if (e.message.startsWith('no-session')) store.set({ me: null, myName: '' });
    else throw e;
  }
}
async function loadListings() {
  const filter = store.get().kind ? { kind: store.get().kind } : undefined;
  store.set({ listings: await call('property.list', filter ? { filter } : {}) });
}
async function openDetail(id) {
  store.set({ selected: id });
  const st = store.get();
  const entry = st.me ? await call('property.can_enter', { property_id: id, character_id: st.me }) : null;
  const canManage = entry && ['manager', 'tenant', 'co_owner', 'owner'].includes(entry.level);
  const access = canManage ? await call('property.access_list', { property_id: id }) : [];
  store.set({ entry, access });
}
async function refresh() {
  await loadListings();
  if (store.get().selected) await openDetail(store.get().selected);
}
async function purchase(p, payment, key = newKey()) {
  store.set({ busy: true });
  try {
    const r = await call('property.purchase', { property_id: p.id, payment, request_key: key });
    store.set({ wallet: r.wallet, busy: false });
    await refresh();
    setStatus(p.name + ' is yours.', 'good');
    return r;
  } catch (e) { return report(e); }
}
async function rent(p, periods, payment) {
  store.set({ busy: true });
  try {
    const r = await call('property.rent', { property_id: p.id, periods, payment, request_key: newKey() });
    store.set({ wallet: r.wallet, busy: false });
    await refresh();
    setStatus('Rented ' + p.name + ' for ' + periods + ' week(s).', 'good');
    return r;
  } catch (e) { return report(e); }
}
async function sell(p) {
  store.set({ busy: true });
  try {
    const r = await call('property.sell', { property_id: p.id, request_key: newKey() });
    store.set({ wallet: r.wallet, busy: false });
    await refresh();
    setStatus('Sold ' + p.name + ' for ' + money(r.refund, r.currency) + '.', 'good');
    return r;
  } catch (e) { return report(e); }
}
async function find(query) {
  store.set({ query });
  if (query.length < 2) return store.set({ found: [] });
  try { store.set({ found: await call('characters.find', { query, limit: 10 }) }); }
  catch (e) { report(e); }
  return store.get().found;
}
async function grant(p, target_id, level, seconds) {
  try {
    const args = { property_id: p.id, target_id, level };
    if (seconds) args.expires_at = Date.now() + seconds * 1000; // Unix milliseconds
    const r = await call('property.grant_access', args);
    await openDetail(p.id);
    setStatus('Granted ' + level + ' access.', 'good');
    return r;
  } catch (e) { return report(e); }
}
async function revoke(p, target_id) {
  try {
    const r = await call('property.revoke_access', { property_id: p.id, target_id });
    await openDetail(p.id);
    setStatus('Access revoked.', 'good');
    return r;
  } catch (e) { return report(e); }
}

$('#kind').addEventListener('change', (e) => { store.set({ kind: e.target.value }); loadListings().catch((x) => setStatus(describe(x), 'bad')); });
$('#state').addEventListener('change', (e) => store.set({ state: e.target.value }));
$('#close').addEventListener('click', mx.close);
mx.onEscape(() => mx.close());
$('#hints').append(mx.keyHints([['↑↓←→', 'Navigate'], ['Enter', 'Select'], ['Esc', 'Close']]));
const events = [];
for (const name of ['purchased', 'sold', 'rented', 'access_changed'])
  msix.script.on('gameplay.property.' + name, () => { events.push(name); refresh().catch(() => {}); });
msix.script.on('gameplay.character.selected', () => loadMe().then(refresh).catch(() => {}));
msix.on('wallet.changed', (w) => store.set({ wallet: w }));
store.subscribe(render);

(async () => {
  try {
    store.set({ wallet: await msix.request('wallet.get') });
    await loadMe();
    await loadListings();
    if (!SELFTEST && store.get().listings.length) await openDetail(store.get().listings[0].id);
  } catch (e) { setStatus(describe(e), 'bad'); }
})();

selftestReport('property', async () => {
  // Needs a selected character: the Characters page's self-test creates one.
  await until(() => store.get().listings.length === 6, 8000);
  await until(() => { loadMe().catch(() => {}); return !!store.get().me; }, 30000);
  const me = store.get().me;
  const byId = (id) => store.get().listings.find((p) => p.id === id);
  // Other characters are found by name (characters.find); a one-letter query is refused.
  await expectReject(call('characters.find', { query: 'a' }), 'invalid-argument');
  const found = await find('alex');
  expect(found.length === 1 && found[0].name === 'Alex Moreno', 'found by name');
  const other = found[0].character_id;
  // Filters are applied by the service.
  store.set({ kind: 'apartment' }); await loadListings();
  expect(store.get().listings.length === 3 && store.get().listings.every((p) => p.kind === 'apartment'), 'kind filter');
  store.set({ kind: '' }); await loadListings();
  // Refusals decided by the service.
  await expectReject(call('property.purchase', { property_id: 'apt.harbor.4', payment: 'bank' }), 'invalid-state');
  const poor = await expectReject(call('property.purchase', { property_id: 'house.quarry.3', payment: 'cash' }), 'invalid-state');
  expect(poor.message.startsWith('insufficient-funds'), 'reason in the message');
  await expectReject(call('property.purchase', { property_id: 'garage.orchard.b', payment: 'credit' }), 'invalid-argument');
  await expectReject(call('property.purchase', { property_id: 'nowhere', payment: 'cash' }), 'not-found');
  // Purchase with cash, idempotent by key.
  const key = newKey();
  const first = await purchase(byId('garage.orchard.b'), 'cash', key);
  const again = await call('property.purchase', { property_id: 'garage.orchard.b', payment: 'cash', request_key: key });
  expect(JSON.stringify(again) === JSON.stringify(first), 'repeat with the same request_key returns the first result');
  const reused = await expectReject(call('property.purchase', { property_id: 'garage.orchard.b', payment: 'bank', request_key: key }), 'invalid-state');
  expect(reused.message.startsWith('request-reused'), 'a key is bound to its parameters');
  await expectReject(call('property.purchase', { property_id: 'garage.orchard.b', payment: 'cash' }), 'invalid-state');
  await openDetail('garage.orchard.b');
  expect(store.get().entry.allowed && store.get().entry.level === 'owner', 'owner may enter');
  expect(!(await call('property.can_enter', { property_id: 'garage.orchard.b', character_id: other })).allowed, 'others may not');
  // Access permissions.
  await expectReject(call('property.grant_access', { property_id: 'garage.orchard.b', target_id: other, level: 'owner' }), 'invalid-argument');
  await expectReject(call('property.grant_access', { property_id: 'garage.orchard.b', target_id: other, level: 'guest', expires_at: 'tomorrow' }), 'invalid-argument');
  // A page cannot act for another character, whatever id it sends.
  await expectReject(call('property.grant_access', { character_id: other, property_id: 'garage.orchard.b', target_id: me, level: 'guest' }), 'permission-denied');
  await grant(byId('garage.orchard.b'), other, 'guest', 0);
  expect((await call('property.can_enter', { property_id: 'garage.orchard.b', character_id: other })).level === 'guest', 'guest may enter');
  expect(store.get().access.length === 1 && store.get().access[0].granted_by === me, 'access list shown, with who granted it');
  await revoke(byId('garage.orchard.b'), other);
  expect(!(await call('property.can_enter', { property_id: 'garage.orchard.b', character_id: other })).allowed, 'revoked');
  // Selling: the market pays back resale_percent.
  const sold = await sell(byId('garage.orchard.b'));
  expect(sold.refund === 120000, 'refund is 60% of what was paid, into the bank');
  await expectReject(call('property.sell', { property_id: 'garage.orchard.b' }), 'permission-denied');
  await until(() => ['purchased', 'access_changed', 'sold'].every((n) => events.includes(n)));
  expect(byId('garage.orchard.b').state === 'available', 'listing available again');
  return 'session character, listing filters, idempotent cash purchase, entry checks, find, grant and revoke, sale; twelve refusals verified';
});
