// Exercise the shipped page and its real catalogue without a desktop, game, network or player profile.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const vm = require('node:vm');
const test = require('node:test');
const root = process.env.SIXM_TEST_UI || path.join(__dirname, '../launcher_ui');
const read = file => fs.readFileSync(path.join(root, file), 'utf8');
const page = read('character.js');

function open(failure) {
  const elements = new Map(), pending = [], requests = [];
  function h(tag, props, ...children) {
    const el = { tag, props, children: children.flat(), dataset: {}, style: {}, classList: { toggle() {} },
      addEventListener() {}, querySelector() { return null; } };
    if (props?.id) elements.set('#' + props.id, el);
    return el;
  }
  h('div', { id: 'page-character' });
  const ctx = vm.createContext({
    S: { page: 'character', settings: { creator_tip: false } }, ICON: {}, h, $: key => elements.get(key),
    document: { addEventListener() {}, querySelectorAll: () => [] }, navigator: {},
    window: { addEventListener() {} }, ResizeObserver: class { observe() {} },
    fill: (el, ...children) => { el.children = children.flat(); }, quiet: p => pending.push(p),
    setTimeout: (fn, ms) => setTimeout(fn, failure === 'timeout' ? 5 : ms), clearTimeout,
    fetch: async url => ({json: async () => {
      if (failure === url) throw new Error('file not found');
      return JSON.parse(read(url));
    }}),
    msix: { on() {}, async request(method, body) {
      requests.push([method, body.action]);
      if (failure === 'bridge') throw new Error('busy');
      if (failure === 'timeout') return new Promise(() => {});
      return { serial: 0, model: '' };
    } }
  });
  ctx.window = ctx;
  ctx.addEventListener = () => {};
  const scripts = [...read('index.html').matchAll(/<script src="([^"]+)"/g)].map(m => m[1]);
  assert.deepEqual(scripts, ['/_msix/msix-ui.js', 'menu-policy.js', 'stream-consent.js', 'app.js', 'creator-autosave.js', 'character.js']);
  for (const name of scripts.slice(1)) assert.ok(read(name).length);
  vm.runInContext(read('creator-autosave.js'),ctx);
  // Image decoding is a WebView concern. Capture the actual preview path that would have been loaded.
  vm.runInContext(page + '\nccShow = () => { const p = ccPerson(); globalThis.preview = p && ccImg(p.id, "full", 0); };renderCharacter();', ctx);
  return { elements, ctx, requests, async ready() { await Promise.all(pending); }, recover() { failure = null; } };
}
// A tree without the game's lists (they are not in the public source): the page says so, shows no creator and saves nothing.
const lists = JSON.parse(read('creator/catalogue.json')).people.length > 0;
test('Character without lists says where to choose', { skip: lists && 'this tree has the lists' }, async () => {
  const p = open();
  await p.ready();
  assert.equal(p.elements.get('#cc').hidden, true);
  assert.equal(p.elements.get('#cc-load').hidden, false);
  assert.match(JSON.stringify(p.elements.get('#cc-load').children.map(c => c?.children ?? c)), /Choose your character in the game/);
  await p.ctx.ccAutoSave();
  assert.ok(p.requests.every(([, action]) => action === 'get'));
});
test('Character shows selectors and requests an installed preview', { skip: !lists && 'no lists' }, async () => {
  const p = open();
  await p.ready();
  assert.ok(p.elements.get('#cc-list').children.length > 2);
  assert.ok(fs.existsSync(path.join(root, p.ctx.preview)));
  assert.equal(vm.runInContext("CC.cat.people.some(p => p.id.startsWith('ag_beu_'))", p.ctx),false);
  assert.equal(vm.runInContext("CC.cat.people.some(p => p.body === 'female')", p.ctx),true);
  assert.deepEqual(p.requests, [['launcher.look', 'get']]);
});
for (const failure of ['creator/catalogue.json', 'bridge', 'timeout']) {
  test('Character recovers after a failure in ' + failure, { skip: !lists && 'no lists' }, async () => {
    const p = open(failure);
    await p.ready();
    assert.equal(p.elements.get('#cc').hidden, true);
    assert.equal(p.elements.get('#cc-load').hidden, false);
    await p.ctx.ccAutoSave();
    assert.ok(p.requests.every(([, action]) => action === 'get'));
    p.recover();
    p.elements.get('#cc-retry').props.onclick();
    await p.ready();
    assert.equal(p.elements.get('#cc-load').hidden, true);
    assert.equal(p.elements.get('#cc').hidden, false);
    assert.ok(p.elements.get('#cc-list').children.length > 2);
  });
}
