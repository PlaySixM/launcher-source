// Server-sent game content: when the launcher asks again (launcher/launcher_ui/stream-consent.js).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const C = require('../launcher/launcher_ui/stream-consent.js');

const offer = (o) => ({ digest: 'a'.repeat(64), files: 3, bytes: 1000, required_bytes: 0, sounds: 1, textures: 2, models: 0, ...o });

test('nothing remembered: ask', () => {
  assert.equal(C.remembered(null, offer()), null);
  assert.equal(C.remembered({ answer: 'maybe' }, offer()), null);
});

test('the same content keeps the answer', () => {
  const o = offer();
  for (const a of ['all', 'none']) assert.equal(C.remembered(C.record(o, a), o), a);
});

test('a changed digest, category or size requires approval again', () => {
  const saved = C.record(offer(), 'all');
  assert.equal(C.remembered(saved, offer({ digest: 'b'.repeat(64), bytes: 1250 })), null);
  assert.equal(C.remembered(saved, offer({ bytes: 999 })), null);
  assert.equal(C.remembered(saved, offer({ digest: 'b'.repeat(64) })), null);
  assert.equal(C.approval(offer()), 'a'.repeat(64) + '.1000.0.1.2.0');
  assert.equal(C.remembered(saved, offer({ digest: 'b'.repeat(64), bytes: 1251 })), null);
  assert.equal(C.remembered(saved, offer({ digest: 'b'.repeat(64), models: 1 })), null);
});

test('"join without it" never holds once part of the content is required', () => {
  const saved = C.record(offer(), 'none');
  assert.equal(C.remembered(saved, offer({ required_bytes: 10 })), null);
});

test('"only what is needed" requires approval when the required size changes', () => {
  const saved = C.record(offer({ required_bytes: 10 }), 'required');
  assert.equal(C.remembered(saved, offer({ required_bytes: 0 })), null);
  assert.equal(C.remembered(saved, offer({ required_bytes: 10 })), 'required');
});

test('kinds and sizes for people', () => {
  assert.deepEqual(C.kinds(offer()), ['sounds', 'textures']);
  assert.equal(C.size(512), '1 KB');
  assert.equal(C.size(5 * 1048576), '5.0 MB');
  assert.equal(C.size(200 * 1048576), '200 MB');
});
