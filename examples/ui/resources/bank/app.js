// Bank: every amount is validated twice: here for convenience, on the server for real.
'use strict';
const { h, $, $$, money } = mx;
const store = msix.createStore({ cash: 0, bank: 0, transactions: [], payees: [], busy: false, mode: 'cash' });
// Label, icon and direction by kind (a map without a prototype: kinds come from the server).
const KIND = Object.assign(Object.create(null), {
  deposit: ['Deposit', 'arrow-in', true], withdraw: ['Withdrawal', 'arrow-out', false],
  transfer_out: ['Transfer', 'send', false], purchase: ['Purchase', 'tag', false],
});
const MAX_PAGES = 100; // a page cap, in case a server keeps sending next_cursor

function render() {
  const s = store.get();
  mx.preserveFocus(() => {
    $('#bank').textContent = money(s.bank);
    $('#cash').textContent = money(s.cash);
    $('#cash-chip').textContent = money(s.cash);
    // Rebuild when the payees change, not only their number (in a game they are other players).
    const ids = s.payees.map((p) => p.id).join('\n');
    if ($('#payee').dataset.ids !== ids) {
      const keep = $('#payee').value;
      $('#payee').replaceChildren(...s.payees.map((p) => h('option', { value: p.id }, p.name + ' · ' + p.id)));
      $('#payee').dataset.ids = ids;
      if (s.payees.some((p) => p.id === keep)) $('#payee').value = keep;
    }
    $('#payee-list').replaceChildren(...s.payees.map((p) => h('button', {
      class: 'mx-row', type: 'button', 'data-key': 'payee:' + p.id, title: 'Send money to ' + p.name,
      onclick: () => { store.set({ mode: 'transfer' }); $('#payee').value = p.id; $('#t-amount').focus(); },
    }, h('span', { class: 'mx-row-icon' }, mx.icon('user')),
      h('span', { class: 'mx-row-main' }, h('span', { class: 'mx-row-title' }, p.name), h('span', { class: 'mx-row-sub' }, p.id)),
      h('span', { class: 'mx-row-end mx-faint' }, mx.icon('send')))));
    for (const b of $$('#modes button')) b.setAttribute('aria-selected', String(b.dataset.mode === s.mode));
    $('#cash-form').hidden = s.mode !== 'cash';
    $('#transfer-form').hidden = s.mode !== 'transfer';
    const shown = s.transactions.slice(0, 12);
    let inSum = 0, outSum = 0;
    $('#tx').replaceChildren(...shown.map((t) => {
      // Servers may send signed amounts (SixM does) or positive amounts with a kind (the demo).
      const [label, ico, kindIn] = KIND[t.kind] || [mx.titleCase(t.kind), 'cash', true];
      const incoming = t.amount < 0 ? false : kindIn;
      const amount = Math.abs(Number(t.amount) || 0);
      if (incoming) inSum += amount; else outSum += amount;
      return h('li', { class: incoming ? 'in' : 'out' }, h('div', { class: 'mx-row' },
        h('span', { class: 'mx-row-icon' }, mx.icon(ico)),
        h('span', { class: 'mx-row-main' }, h('span', { class: 'mx-row-title' }, t.detail), h('span', { class: 'mx-row-sub' }, label)),
        h('span', { class: 'mx-row-end mx-money amount' }, (incoming ? '+' : '−') + money(amount))));
    }));
    if (!shown.length) $('#tx').replaceChildren(h('li', { class: 'mx-empty' }, mx.icon('history'), 'No activity yet.'));
    $('#tx-count').textContent = shown.length ? '· ' + shown.length : '';
    $('#flow-in').textContent = '+' + money(inSum);
    $('#flow-out').textContent = '−' + money(outSum);
    for (const id of ['deposit', 'withdraw', 'transfer']) $('#' + id).disabled = s.busy;
  });
}

// Payees beyond the summary's first page come from bank.payees (SixM bounded replies).
async function payeePages(cursor) {
  const out = [], seen = new Set();
  for (let n = 0; n < MAX_PAGES; n++) {
    const r = await msix.request('bank.payees', cursor ? { cursor } : null);
    out.push(...r.payees);
    if (!r.next_cursor || seen.has(r.next_cursor)) return out;
    seen.add(r.next_cursor);
    cursor = r.next_cursor;
  }
  return out;
}
// The summary carries the first page of payees; the rest come from bank.payees. If the list
// changes mid-way (cursor_expired) start again, and after three tries keep the first page.
async function allPayees(s) {
  if (!s.payees_next_cursor) return s.payees;
  try { return s.payees.concat(await payeePages(s.payees_next_cursor)); }
  catch (e) { if (e.code !== 'cursor_expired') throw e; }
  for (let attempt = 0; attempt < 3; attempt++) {
    try { return await payeePages(null); }
    catch (e) { if (e.code !== 'cursor_expired') throw e; }
  }
  return s.payees;
}
async function refresh() {
  const s = await msix.request('bank.summary');
  store.set({ cash: s.cash, bank: s.bank, transactions: s.transactions, payees: await allPayees(s) });
}

function amountFrom(id) {
  const n = Number($(id).value);
  if (!Number.isInteger(n) || n <= 0) { mx.status('Enter a whole amount above zero', 'bad'); $(id).focus(); return null; }
  return n;
}

async function run(method, params, message) {
  store.set({ busy: true });
  try { const r = await msix.request(method, params); mx.status(message, 'good'); await refresh(); return r; }
  catch (e) { mx.status(mx.describe(e), 'bad'); throw e; }
  finally { store.set({ busy: false }); }
}

// Order matters for keyboard and pad users (and the game's tests): amount, four quick
// amounts, then Deposit.
$('#quick').append(...[100, 500, 1000, 5000].map((v) => h('button', {
  class: 'mx-btn sm', type: 'button', onclick: () => { $('#amount').value = v; $('#amount').focus(); },
}, money(v))));
$('#deposit').addEventListener('click', () => { const a = amountFrom('#amount'); if (a) run('bank.deposit', { amount: a }, 'Deposited ' + money(a)).catch(() => {}); });
$('#withdraw').addEventListener('click', () => { const a = amountFrom('#amount'); if (a) run('bank.withdraw', { amount: a }, 'Withdrew ' + money(a)).catch(() => {}); });
$('#transfer').addEventListener('click', () => {
  const a = amountFrom('#t-amount');
  if (!a) return;
  const params = { to: $('#payee').value, amount: a };
  if ($('#t-ref').value) params.reference = $('#t-ref').value;
  run('bank.transfer', params, 'Sent ' + money(a)).catch(() => {});
});
for (const b of $$('#modes button')) b.addEventListener('click', () => store.set({ mode: b.dataset.mode }));
mx.onPage((d) => {
  store.set({ mode: d > 0 ? 'transfer' : 'cash' });
  // The focused control may now be hidden: keep focus on the visible tab.
  if (!document.activeElement || document.activeElement === document.body || document.activeElement.closest('[hidden]')) $('#modes [aria-selected=true]').focus();
});
$('#close').addEventListener('click', mx.close);
mx.onEscape(() => mx.close());
$('#hints').append(mx.keyHints([['↑↓←→', 'Navigate'], ['PgUp PgDn', 'Tabs'], ['Enter', 'Select'], ['Esc', 'Close']]));
store.subscribe(render);
msix.on('wallet.changed', (w) => store.set(w));
refresh().catch((e) => mx.status(mx.describe(e), 'bad'));

selftestReport('bank', async () => {
  await until(() => store.get().payees.length > 0);
  const dep = await run('bank.deposit', { amount: 100 }, 'Deposited');
  expect(dep.bank >= 100, 'deposit applied');
  const big = await expectReject(msix.request('bank.transfer', { to: 'p-1041', amount: 9000000 }), 'insufficient_funds');
  expect(typeof big.details.bank === 'number', 'server returned the balance');
  await expectReject(msix.request('bank.transfer', { to: 'nobody', amount: 5 }), 'unknown_payee');
  await expectReject(msix.request('bank.deposit', { amount: 1.5 }), 'invalid_params');
  await expectReject(msix.request('bank.withdraw', { amount: 20000 }), 'limit_exceeded');
  const t = await run('bank.transfer', { to: 'p-2287', amount: 250, reference: 'Self-test' }, 'Sent');
  expect(t.to === 'Sam Okafor', 'payee resolved by server');
  expect(store.get().transactions.some((x) => x.detail.includes('Self-test')), 'history updated');
  // Paged payees: pages of one, sorted by name, add up to the summary's total.
  const sum = await msix.request('bank.summary');
  let pg = await msix.request('bank.payees', { limit: 1 }), names = pg.payees.map((p) => p.name);
  while (pg.next_cursor) { pg = await msix.request('bank.payees', { cursor: pg.next_cursor, limit: 1 }); names.push(...pg.payees.map((p) => p.name)); }
  expect(names.length === sum.payees_total && names.join() === [...names].sort().join(), 'payees paged and sorted');
  await expectReject(msix.request('bank.payees', { cursor: 'nonsense' }), 'invalid_params');
  // Layout contract the game's scripted tests rely on: amount, four quick amounts, Deposit.
  const order = $$('button, input, select').filter((e) => !e.closest('[hidden]') && e.tabIndex >= 0);
  const i = order.indexOf($('#amount'));
  expect(order[i + 5] === $('#deposit'), 'Tab x5 from the amount field reaches Deposit');
  return 'deposit, transfer, four server-side refusals and the focus order verified';
});
