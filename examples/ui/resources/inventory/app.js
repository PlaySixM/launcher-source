// Inventory: the server owns the items; using or dropping one is a request it may refuse.
'use strict';
const { h, $ } = mx;
const store = msix.createStore({ items: [], weight: 0, capacity: 0, filter: 'all', selected: null, busy: false });
const SLOTS = 30;   // slots drawn (empty ones show the bag's shape); the first five are the hotbar
const CAT_ICON = Object.assign(Object.create(null), { all: 'grid', health: 'medkit', food: 'food', tools: 'wrench', materials: 'layers' });
const ITEM_ICON = Object.assign(Object.create(null), { bandage: 'plus', water: 'drop', phone: 'phone', lockpick: 'key', repair_kit: 'wrench', scrap: 'layers', sandwich: 'food', medkit: 'medkit' });
const itemIcon = (i) => ITEM_ICON[i.id] || CAT_ICON[i.category] || 'box';

function render() {
  const s = store.get();
  mx.preserveFocus(() => {
    const cats = ['all', ...new Set(s.items.map((i) => i.category))];
    $('#filters').replaceChildren(...cats.map((c) => h('button', {
      type: 'button', 'data-key': 'cat:' + c, 'aria-pressed': String(c === s.filter), title: mx.titleCase(c), onclick: () => store.set({ filter: c }),
    }, mx.icon(CAT_ICON[c] || 'box'), h('span', { class: 'label' }, mx.titleCase(c)),
      h('span', { class: 'mx-count' }, c === 'all' ? s.items.length : s.items.filter((i) => i.category === c).length))));

    const shown = s.items.filter((i) => s.filter === 'all' || i.category === s.filter);
    const slots = [];
    for (let n = 0; n < Math.max(SLOTS, shown.length); n++) {
      const i = shown[n];
      const hot = s.filter === 'all' && n < 5 ? h('span', { class: 'hotkey' }, String(n + 1)) : null;
      if (!i) { slots.push(h('div', { class: 'mx-slot empty', 'aria-hidden': 'true' }, hot)); continue; }
      slots.push(h('button', {
        type: 'button', class: 'mx-slot cat-' + i.category, role: 'option', 'data-id': i.id, 'data-key': 'item:' + i.id,
        'aria-selected': String(s.selected === i.id), title: i.name, onclick: () => store.set({ selected: i.id }),
      }, hot, h('span', { class: 'mx-slot-qty' }, '×' + i.quantity), h('span', { class: 'mx-slot-meta' }, i.weight + 'kg'),
        mx.icon(itemIcon(i), 'item-icon'), h('span', { class: 'mx-slot-name' }, i.name)));
    }
    $('#grid').replaceChildren(...slots);

    mx.setMeter($('#weight-meter'), s.weight, s.capacity);
    $('#weight-text').textContent = s.weight.toFixed(1) + ' / ' + s.capacity + ' kg';
    const ratio = s.capacity ? s.weight / s.capacity : 0;
    $('.weight').className = 'weight' + (ratio >= 0.95 ? ' full' : ratio >= 0.75 ? ' heavy' : '');

    const item = s.items.find((i) => i.id === s.selected);
    const detail = $('#detail');
    if (!item) { detail.replaceChildren(h('div', { class: 'mx-empty' }, mx.icon('hand'), 'Select an item to use or drop it.')); return; }
    const qty = mx.stepper({ id: 'drop-qty', value: 1, min: 1, max: item.quantity, label: 'Drop quantity' });
    detail.replaceChildren(
      h('div', { class: 'preview-tile cat-' + item.category }, mx.icon(itemIcon(item)), h('span', { class: 'qty' }, '×' + item.quantity)),
      h('div', {}, h('h2', { class: 'mx-h2' }, item.name), h('div', { class: 'mx-hstack', style: 'margin-top:6px' },
        h('span', { class: 'mx-chip' }, mx.titleCase(item.category)), item.usable ? h('span', { class: 'mx-chip good' }, 'Usable') : null)),
      h('div', { class: 'mx-stats' },
        h('div', { class: 'mx-stat' }, h('span', { class: 'mx-label' }, 'Each'), h('div', { class: 'mx-stat-value' }, item.weight + ' kg')),
        h('div', { class: 'mx-stat' }, h('span', { class: 'mx-label' }, 'Total'), h('div', { class: 'mx-stat-value' }, (Math.round(item.weight * item.quantity * 100) / 100) + ' kg'))),
      h('div', { class: 'push' },
        h('button', { class: 'mx-btn primary block', 'data-key': 'use', icon: 'hand', disabled: !item.usable || s.busy, onclick: () => use(item.id).catch(() => {}) },
          item.usable ? 'Use' : 'Cannot be used'),
        h('label', { class: 'mx-label', for: 'drop-qty' }, 'Drop quantity'),
        h('div', { class: 'drop-row' }, qty,
          h('button', { class: 'mx-btn danger', 'data-key': 'drop', icon: 'trash', disabled: s.busy, onclick: () => drop(item.id, Number($('#drop-qty').value)).catch(() => {}) }, 'Drop'))));
  });
}

function apply(inv) { store.set({ items: inv.items, weight: inv.weight, capacity: inv.capacity }); }

// Long inventories arrive in pages (SixM bounded replies): follow next_cursor; if the list
// changes mid-way the server answers cursor_expired and the page starts again.
async function load() {
  for (let attempt = 0; ; attempt++) {
    try {
      let page = await msix.request('inventory.list');
      let items = page.items;
      const seen = new Set();
      // At most 100 pages, and never the same cursor twice, whatever the server sends.
      while (page.next_cursor && !seen.has(page.next_cursor) && seen.size < 100) {
        seen.add(page.next_cursor);
        page = await msix.request('inventory.list', { cursor: page.next_cursor });
        items = items.concat(page.items);
      }
      apply({ items, weight: page.weight, capacity: page.capacity });
      return items.length;
    } catch (e) {
      if (e.code !== 'cursor_expired' || attempt >= 2) throw e;
    }
  }
}
// inventory.changed and inventory.drop carry the first page; fetch the rest when there is more.
function applyPage(page) {
  if (page.next_cursor) load().catch((e) => mx.status(mx.describe(e), 'bad'));
  else apply(page);
}

async function use(id) {
  store.set({ busy: true });
  try { const r = await msix.request('inventory.use', { item: id }); mx.status('Used: ' + r.effect, 'good'); return r; }
  catch (e) { mx.status(mx.describe(e), 'bad'); throw e; }
  finally { store.set({ busy: false }); }
}

async function drop(id, quantity) {
  store.set({ busy: true });
  try { applyPage(await msix.request('inventory.drop', { item: id, quantity })); mx.status('Dropped ' + quantity, 'good'); }
  catch (e) { mx.status(mx.describe(e), 'bad'); throw e; }
  finally { store.set({ busy: false }); }
}

store.subscribe(render);
msix.on('inventory.changed', applyPage);
$('#close').addEventListener('click', mx.close);
mx.onEscape(() => mx.close());
mx.onPage((d) => {
  const s = store.get();
  const cats = ['all', ...new Set(s.items.map((i) => i.category))];
  store.set({ filter: cats[(cats.indexOf(s.filter) + d + cats.length) % cats.length] });
});
$('#hints').append(mx.keyHints([['↑↓←→', 'Navigate'], ['PgUp PgDn', 'Category'], ['Enter', 'Select'], ['Esc', 'Close']]));
load().catch((e) => mx.status(mx.describe(e), 'bad'));

selftestReport('inventory', async () => {
  await until(() => store.get().items.length > 0);
  const before = store.get().items.find((i) => i.id === 'bandage').quantity;
  await use('bandage');
  await until(() => store.get().items.find((i) => i.id === 'bandage').quantity === before - 1);
  await expectReject(msix.request('inventory.use', { item: 'phone' }), 'not_usable');
  await expectReject(msix.request('inventory.use', { item: 'gold_bar' }), 'not_in_inventory');
  await expectReject(msix.request('inventory.drop', { item: 'scrap', quantity: 500 }), 'not_enough');
  await expectReject(msix.request('inventory.drop', { item: 'scrap', quantity: -3 }), 'invalid_params');
  await drop('scrap', 2);
  expect(store.get().items.find((i) => i.id === 'scrap').quantity === 10, 'scrap 12 -> 10');
  // Paged replies: small pages add up to the whole list; a stale cursor is refused.
  let page = await msix.request('inventory.list', { limit: 3 }), seen = page.items.length, pages = 1;
  while (page.next_cursor) { page = await msix.request('inventory.list', { cursor: page.next_cursor, limit: 3 }); seen += page.items.length; pages++; }
  expect(seen === page.total && seen === store.get().items.length && pages > 1, 'pages of three cover the inventory');
  const first = await msix.request('inventory.list', { limit: 2 });
  await use('water'); // changes the list, so the cursor goes stale
  await expectReject(msix.request('inventory.list', { cursor: first.next_cursor }), 'cursor_expired');
  await expectReject(msix.request('inventory.list', { limit: 0 }), 'invalid_params');
  return 'use, drop, five server-side refusals and paged lists (' + pages + ' pages of three) verified';
});
