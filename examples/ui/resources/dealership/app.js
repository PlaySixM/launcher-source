// Dealership: the page proposes a purchase; the server checks stock, ownership and funds,
// takes the money and reports the new state. Nothing here changes a balance by itself.
'use strict';
const { h, $ } = mx;
const store = msix.createStore({ vehicles: [], wallet: { cash: 0, bank: 0 }, filter: 'All', selected: null, payment: 'bank', busy: false, receipt: null });
// Maps without a prototype: vehicle classes come from the server.
const CLASS_ICON = Object.assign(Object.create(null), { All: 'grid', Muscle: 'bolt', Compact: 'car', SUV: 'car', Van: 'box', Sports: 'gauge', Scooter: 'navigation' });

// Side-view silhouettes per class (viewBox 0 0 240 90; ground at y=78). Synthetic shapes.
const SHAPES = Object.assign(Object.create(null), {
  Compact: { body: 'M30 70 L32 52 Q36 44 50 42 L74 40 Q86 24 104 22 L150 22 Q166 22 176 40 L198 44 Q212 47 212 58 L212 70 Z', glass: 'M82 40 Q92 28 106 27 L126 27 L126 40 Z M132 27 L150 27 Q160 28 168 40 L132 40 Z', wheels: [62, 180], r: 13 },
  Muscle: { body: 'M14 70 L16 56 Q20 48 40 46 L86 42 Q100 28 124 27 L154 27 Q170 28 182 42 L216 46 Q228 48 228 58 L228 70 Z', glass: 'M94 42 Q106 31 124 31 L140 31 L140 42 Z M146 31 L154 31 Q166 32 174 42 L146 42 Z', wheels: [52, 192], r: 14 },
  SUV: { body: 'M18 70 L18 46 Q20 38 34 36 L60 34 L78 16 L176 16 Q188 16 196 30 L216 36 Q226 40 226 50 L226 70 Z', glass: 'M84 20 L124 20 L124 34 L68 34 Z M130 20 L172 20 Q180 21 186 34 L130 34 Z', wheels: [56, 188], r: 16 },
  Van: { body: 'M16 70 L16 20 Q16 12 26 12 L164 12 Q176 12 186 26 L214 40 Q226 44 226 54 L226 70 Z', glass: 'M170 18 L178 18 L200 38 L170 38 Z', wheels: [52, 190], r: 15 },
  Sports: { body: 'M12 70 L14 60 Q18 52 42 50 L92 44 Q110 30 134 29 L160 30 Q182 34 200 48 L222 52 Q232 55 232 64 L232 70 Z', glass: 'M100 44 Q116 33 136 33 L150 33 L150 44 Z M156 33 Q174 36 186 46 L156 46 Z', wheels: [54, 194], r: 14 },
  Scooter: { body: 'M70 66 L86 48 L126 48 L146 30 L156 30 L150 48 L170 52 Q180 56 178 66 Z M140 30 L150 14 L160 14', glass: '', wheels: [80, 172], r: 14 },
});
const SVG = 'http://www.w3.org/2000/svg';
function svgEl(tag, attrs) { const el = document.createElementNS(SVG, tag); for (const [k, v] of Object.entries(attrs)) el.setAttribute(k, v); return el; }
function carArt(cls) {
  const s = SHAPES[cls] || SHAPES.Compact;
  const svg = svgEl('svg', { class: 'car', viewBox: '0 0 240 90', 'aria-hidden': 'true' });
  svg.append(svgEl('ellipse', { class: 'shadow', cx: 120, cy: 80, rx: 104, ry: 5 }));
  svg.append(svgEl('path', { class: 'body', d: s.body }));
  if (s.glass) svg.append(svgEl('path', { class: 'glass', d: s.glass }));
  svg.append(svgEl('path', { class: 'accent', d: cls === 'Scooter' ? 'M92 58 L160 58' : 'M30 60 L214 60' }));
  for (const x of s.wheels) {
    svg.append(svgEl('circle', { class: 'tyre', cx: x, cy: 78 - s.r, r: s.r }));
    svg.append(svgEl('circle', { class: 'rim', cx: x, cy: 78 - s.r, r: s.r * 0.55 }));
  }
  return svg;
}

function render() {
  const s = store.get();
  mx.preserveFocus(() => {
    $('#cash').textContent = mx.money(s.wallet.cash);
    $('#bank').textContent = mx.money(s.wallet.bank);
    const classes = ['All', ...new Set(s.vehicles.map((v) => v.class))];
    $('#filters').replaceChildren(...classes.map((c) => h('button', {
      type: 'button', role: 'tab', 'data-key': 'class:' + c, 'aria-selected': String(c === s.filter), onclick: () => store.set({ filter: c }),
    }, c)));
    const list = s.vehicles.filter((v) => s.filter === 'All' || v.class === s.filter);
    $('#cars').replaceChildren(...list.map((v) => h('button', {
      type: 'button', class: 'mx-row', role: 'option', 'data-key': 'car:' + v.model, 'aria-selected': String(s.selected === v.model),
      onclick: () => store.set({ selected: v.model, receipt: null }),
    }, h('span', { class: 'mx-row-icon' }, mx.icon(CLASS_ICON[v.class] || 'car')),
      h('span', { class: 'mx-row-main' }, h('span', { class: 'mx-row-title' }, v.name), h('span', { class: 'mx-row-sub' }, v.class + ' · ' + v.seats + (v.seats === 1 ? ' seat' : ' seats'))),
      h('span', { class: 'mx-row-end' }, h('span', { class: 'mx-money price' }, mx.money(v.price)),
        h('span', { class: 'mx-small ' + (v.owned ? 'owned' : v.stock === 0 ? 'out' : 'mx-faint') }, v.owned ? 'Owned' : v.stock === 0 ? 'Sold out' : v.stock + ' in stock')))));

    const v = s.vehicles.find((x) => x.model === s.selected);
    if (!v) { $('#detail').replaceChildren(h('div', { class: 'mx-empty', style: 'flex:1' }, mx.icon('car'), 'Choose a vehicle to see it on the floor.')); return; }
    const spec = (name, value, max, text) => h('div', { class: 'spec' }, h('span', { class: 'mx-label' }, name), mx.meter(value, max), h('span', { class: 'v' }, text));
    const funds = s.payment === 'cash' ? s.wallet.cash : s.wallet.bank;
    const short = funds < v.price;
    $('#detail').replaceChildren(
      h('div', { class: 'stage' }, h('div', { class: 'watermark' }, v.class), carArt(v.class),
        h('div', { class: 'badge' }, v.owned ? h('span', { class: 'mx-chip good' }, 'Owned') : v.stock === 0 ? h('span', { class: 'mx-chip bad' }, 'Sold out')
          : h('span', { class: 'mx-chip' }, v.stock + ' in stock'))),
      h('div', { class: 'info' },
        h('div', { class: 'title-row' }, h('div', {}, h('span', { class: 'mx-overline' }, v.class), h('h2', { class: 'mx-h2' }, v.name)),
          h('span', { class: 'price' }, mx.money(v.price))),
        h('div', { class: 'specs' },
          spec('Top speed', v.topSpeed, 300, v.topSpeed + ' km/h'), spec('Seats', v.seats, 4, String(v.seats)),
          spec('In stock', v.stock, 12, String(v.stock))),
        v.owned
          ? h('div', { class: 'owned-banner' }, mx.icon('check-circle'), 'You own this vehicle' + (s.receipt && s.receipt.model === v.model ? ' · plate ' + s.receipt.plate : ''))
          : h('div', { class: 'buy' },
            h('div', { class: 'mx-field' }, h('span', { class: 'mx-label' }, 'Pay from'),
              mx.segmented([{ value: 'bank', label: 'Bank ' + mx.money(s.wallet.bank), icon: 'bank' }, { value: 'cash', label: 'Cash ' + mx.money(s.wallet.cash), icon: 'cash' }],
                s.payment, (p) => store.set({ payment: p }), { class: 'mx-seg block', 'aria-label': 'Pay from', 'data-key': 'pay' })),
            h('button', { class: 'mx-btn lg' + (short ? '' : ' primary'), 'data-key': 'buy', icon: 'tag', disabled: s.busy || v.stock === 0, onclick: () => buy(v.model).catch(() => {}) },
              v.stock === 0 ? 'Out of stock' : short ? 'Not enough funds' : 'Buy for ' + mx.money(v.price))),
        !v.owned && short && v.stock > 0 ? h('p', { class: 'mx-small mx-warn-text' }, 'You are ' + mx.money(v.price - funds) + ' short from your ' + s.payment + '. The dealer will refuse the sale.') : null));
  });
}

async function refresh() { const c = await msix.request('dealership.catalog'); store.set({ vehicles: c.vehicles, wallet: c.wallet }); }

async function buy(model) {
  store.set({ busy: true });
  try {
    const r = await msix.request('dealership.purchase', { model, payment: store.get().payment });
    store.set({ receipt: r, wallet: r.wallet });
    mx.status('Purchased. Plate ' + r.plate, 'good');
    await refresh();
    return r;
  } catch (e) {
    mx.status(mx.describe(e), 'bad');
    throw e;
  } finally { store.set({ busy: false }); }
}

store.subscribe(render);
msix.on('wallet.changed', (w) => store.set({ wallet: w }));
msix.on('dealership.stock', (d) => store.set({ vehicles: store.get().vehicles.map((v) => (v.model === d.model ? { ...v, stock: d.stock } : v)) }));
$('#close').addEventListener('click', mx.close);
mx.onEscape(() => mx.close());
mx.onPage((d) => {
  const s = store.get();
  const classes = ['All', ...new Set(s.vehicles.map((v) => v.class))];
  store.set({ filter: classes[(classes.indexOf(s.filter) + d + classes.length) % classes.length] });
});
$('#hints').append(mx.keyHints([['↑↓←→', 'Navigate'], ['PgUp PgDn', 'Class'], ['Enter', 'Select'], ['Esc', 'Close']]));
refresh().then(() => { if (!SELFTEST && !store.get().selected && store.get().vehicles[0]) store.set({ selected: store.get().vehicles[0].model }); })
  .catch((e) => mx.status(mx.describe(e), 'bad'));

selftestReport('dealership', async () => {
  await until(() => store.get().vehicles.length > 0);
  // Unaffordable: the Halcyon costs more than the cash in hand.
  store.set({ payment: 'cash' });
  const e1 = await expectReject(msix.request('dealership.purchase', { model: 'halcyon', payment: 'cash' }), 'insufficient_funds');
  expect(e1.details.price === 98000, 'server quoted the price');
  await expectReject(msix.request('dealership.purchase', { model: 'tank', payment: 'bank' }), 'unknown_model');
  await expectReject(msix.request('dealership.purchase', { model: 'pip', payment: 'credit' }), 'invalid_params');
  // Affordable from the bank: the server deducts and records ownership.
  store.set({ payment: 'bank' });
  const r = await buy('pip');
  // Other self-tests move money at the same time, so check what the server says it charged.
  expect(r.charged === 6200 && r.payment === 'bank', 'charged the price to the bank');
  expect(store.get().vehicles.find((v) => v.model === 'pip').owned, 'ownership shown');
  await expectReject(msix.request('dealership.purchase', { model: 'pip', payment: 'bank' }), 'already_owned');
  return 'purchase ' + r.plate + ', balance ' + r.wallet.bank + ', three refusals verified';
});
