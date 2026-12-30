// SixM lobby chat (0.2.41): scrolling, following new lines, recalling sent messages and the history answer
// (resources/chat/chat-model.js).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { readFileSync } from 'node:fs';
const require = createRequire(import.meta.url);
const C = require('../resources/chat/chat-model.js');

test('keys that scroll the history, and the ones left to the input', () => {
  assert.deepEqual(C.scrollAction('PageUp'), { by: 'page', n: -1 });
  assert.deepEqual(C.scrollAction('PageDown', {}), { by: 'page', n: 1 });
  assert.deepEqual(C.scrollAction('ArrowUp', { shift: true }), { by: 'line', n: -1 });
  assert.deepEqual(C.scrollAction('ArrowDown', { shift: true }), { by: 'line', n: 1 });
  assert.deepEqual(C.scrollAction('Home', { ctrl: true }), { by: 'top' });
  assert.deepEqual(C.scrollAction('End', { ctrl: true }), { by: 'bottom' });
  for (const k of ['ArrowUp', 'ArrowDown', 'Home', 'End', 'Enter', 'a']) assert.equal(C.scrollAction(k, {}), null, k + ' is the input\'s');
  assert.equal(C.scrollAction('PageUp', { alt: true }), null, 'Alt combinations are left alone');
});

test('scroll targets stay inside the box', () => {
  const box = { top: 500, height: 1000, view: 100, line: 20 }; // max scrollTop 900
  assert.equal(C.scrollTarget({ by: 'page', n: -1 }, box), 420, 'a page keeps one line in view');
  assert.equal(C.scrollTarget({ by: 'page', n: 1 }, box), 580);
  assert.equal(C.scrollTarget({ by: 'line', n: -1 }, box), 480);
  assert.equal(C.scrollTarget({ by: 'top' }, box), 0);
  assert.equal(C.scrollTarget({ by: 'bottom' }, box), 900);
  assert.equal(C.scrollTarget({ by: 'page', n: -1 }, { ...box, top: 30 }), 0, 'not above the oldest line');
  assert.equal(C.scrollTarget({ by: 'page', n: 1 }, { ...box, top: 880 }), 900, 'not below the newest');
  assert.equal(C.scrollTarget({ by: 'page', n: 1 }, { top: 0, height: 50, view: 100, line: 20 }), 0, 'nothing to scroll');
  assert.equal(C.atBottom({ top: 900, height: 1000, view: 100 }), true);
  assert.equal(C.atBottom({ top: 897.5, height: 1000, view: 100 }), true, 'fractional positions count as the bottom');
  assert.equal(C.atBottom({ top: 880, height: 1000, view: 100 }), false);
});

test('new lines follow the bottom, and wait while you read older ones', () => {
  const f = C.createFollow();
  assert.equal(C.arrived(f), true, 'at the bottom: the view moves to the new line');
  assert.equal(C.indicator(f), '');
  C.scrolled(f, false);
  assert.equal(C.indicator(f), 'Scrolled up');
  assert.equal(C.arrived(f), false, 'scrolled up: the view stays');
  assert.equal(C.indicator(f), '1 new message');
  C.arrived(f);
  C.arrived(f);
  assert.equal(C.indicator(f), '3 new messages');
  for (let i = 0; i < 200; i++) C.arrived(f);
  assert.equal(C.indicator(f), '99+ new messages');
  C.scrolled(f, true);
  assert.equal(f.pinned, true, 'back at the bottom: following again');
  assert.equal(f.unread, 0, 'the count is cleared');
  assert.equal(C.arrived(f), true);
});

test('only moving up stops following: lines that grow under the view do not', () => {
  const f = C.createFollow();
  C.moved(f, { top: 400, height: 500, view: 100 });
  assert.equal(f.pinned, true, 'the page went to the bottom');
  C.moved(f, { top: 400, height: 540, view: 100 });
  assert.equal(f.pinned, true, 'the lines grew (a new line, the font): still following');
  C.moved(f, { top: 300, height: 540, view: 100 });
  assert.equal(f.pinned, false, 'the wheel or Page Up moved it up');
  assert.equal(C.arrived(f), false);
  C.moved(f, { top: 350, height: 540, view: 100 });
  assert.equal(f.pinned, false, 'down a little, not yet at the bottom');
  C.moved(f, { top: 440, height: 540, view: 100 });
  assert.equal(f.pinned, true, 'at the bottom again');
  assert.equal(C.indicator(f), '');
});

test('Up and Down recall what you sent, keeping what you were typing', () => {
  const r = C.createRecall(['one', '', 5, 'two']);
  assert.deepEqual(r.list, ['one', 'two'], 'the history answer is checked');
  assert.equal(C.older(r, 'half typ'), 'two');
  assert.equal(C.older(r, 'two'), 'one');
  assert.equal(C.older(r, 'one'), null, 'nothing older');
  assert.equal(C.newer(r), 'two');
  assert.equal(C.newer(r), 'half typ', 'back to the draft');
  assert.equal(C.newer(r), null, 'nothing newer');
  C.remember(r, '  three ');
  C.remember(r, 'three');
  assert.deepEqual(r.list, ['one', 'two', 'three'], 'trimmed, an immediate repeat once');
  assert.equal(C.older(r, ''), 'three', 'recall starts from the newest again');
  const empty = C.createRecall(undefined);
  assert.equal(C.older(empty, 'x'), null);
  assert.equal(C.newer(empty), null);
  const many = C.createRecall([]);
  for (let i = 0; i < 40; i++) C.remember(many, 'm' + i);
  assert.equal(many.list.length, C.MAX_SENT);
  assert.equal(many.list[0], 'm10');
});

test('what a line shows', () => {
  assert.deepEqual(C.line({ from: 'Ana', text: 'hi' }), { from: 'Ana', text: 'hi', tag: '', role: '', kind: '', earlier: false });
  assert.equal(C.line({ from: 'Bo', text: 'x', role: 'moderator' }).tag, 'MOD');
  assert.equal(C.line({ from: 'H', text: 'x', role: 'owner' }).tag, 'HOST');
  assert.equal(C.line({ text: 'x', role: 'constructor' }).tag, '', 'no inherited names');
  assert.equal(C.line({ text: 'x', role: 'toString' }).role, '');
  assert.equal(C.line({ text: 'x' }).from, 'A player');
  assert.equal(C.line({ from: 'SERVER', text: 'x', kind: 'notice' }).kind, 'notice');
  assert.equal(C.line({ text: 'x', kind: 'shout' }).kind, '');
  assert.equal(C.line({ text: 'x', earlier: true }).earlier, true);
  assert.equal(C.line({ text: 'x', earlier: 'yes' }).earlier, false);
  assert.equal(C.line({ text: 5 }).text, '5');
  assert.equal(C.line(null).text, '');
});

test('the history answer is checked and bounded', () => {
  assert.equal(C.history(null), null, 'an older client answers nothing usable');
  assert.equal(C.history({ lines: 'x' }), null);
  const lines = Array.from({ length: 130 }, (_, i) => ({ seq: i + 1, at: 0, from: 'A', text: 'l' + i }));
  const h = C.history({ lines: [...lines, null, { from: 'no text' }], sent: ['a'] });
  assert.equal(h.lines.length, C.MAX_LINES);
  assert.equal(h.lines[0].text, 'l30', 'the newest 100');
  assert.deepEqual(h.sent, ['a']);
  assert.deepEqual(C.history({ lines: [] }).sent, []);
});

test('the page asks for the history method, and the host table has it', () => {
  const m = JSON.parse(readFileSync(new URL('../resources/chat/manifest.json', import.meta.url), 'utf8'));
  assert.ok(m.permissions.includes('app.call:sixm.chat.history'));
  const api = JSON.parse(readFileSync(new URL('../demo_api.json', import.meta.url), 'utf8'));
  const method = api.methods['sixm.chat.history'];
  assert.equal(method.permission, 'app.call:sixm.chat.history');
  assert.equal(method.result.properties.lines.maxItems, C.MAX_LINES);
  assert.equal(method.result.properties.sent.maxItems, C.MAX_SENT);
  for (const e of method.examples) assert.ok(C.history(e.result));
  assert.equal(api.script_events['online.chat'].schema.properties.earlier.type, 'boolean');
  const html = readFileSync(new URL('../resources/chat/index.html', import.meta.url), 'utf8');
  assert.ok(html.indexOf('chat-model.js') > 0 && html.indexOf('chat-model.js') < html.indexOf('chat.js"'), 'the model loads first');
});
