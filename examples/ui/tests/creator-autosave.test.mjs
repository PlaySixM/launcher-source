// Character page auto-save (launcher/launcher_ui/creator-autosave.js), on a fake clock.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const A = require('../launcher/launcher_ui/creator-autosave.js');

// A fake clock: timers run only when the test advances time.
function clock() {
  let now = 0, id = 0;
  const timers = new Map();
  return {
    setTimer: (f, ms) => { timers.set(++id, { at: now + ms, f }); return id; },
    clearTimer: (t) => { timers.delete(t); },
    async advance(ms) {
      const end = now + ms;
      for (;;) {
        const next = [...timers.entries()].filter(([, t]) => t.at <= end).sort((a, b) => a[1].at - b[1].at)[0];
        if (!next) break;
        timers.delete(next[0]);
        now = next[1].at;
        next[1].f();
        await settle();
      }
      now = end;
      await settle();
    },
    get pending() { return timers.size; },
  };
}
const settle = () => new Promise((r) => setImmediate(r));

function rig(results = []) {
  const c = clock();
  const calls = [];
  const states = [];
  const s = A.create({
    delay: 1000, setTimer: c.setTimer, clearTimer: c.clearTimer, onState: (x) => states.push(x),
    save: async () => { calls.push(c); const r = results.length ? results.shift() : true; if (!r) throw new Error('offline'); },
  });
  return { c, s, calls, states };
}

test('one save ~1 s after the last change', async () => {
  const { c, s, calls, states } = rig();
  s.changed();
  await c.advance(999);
  assert.equal(calls.length, 0);
  assert.equal(s.state, 'pending');
  await c.advance(1);
  assert.equal(calls.length, 1);
  assert.equal(s.state, 'saved');
  assert.deepEqual(states, ['pending', 'saving', 'saved']);
});

test('holding a selector is one save, not one per step', async () => {
  const { c, s, calls } = rig();
  for (let i = 0; i < 40; i++) { s.changed(); await c.advance(120); } // 40 steps, 120 ms apart (key repeat)
  assert.equal(calls.length, 0);
  await c.advance(1000);
  assert.equal(calls.length, 1);
});

test('leaving the page saves at once', async () => {
  const { c, s, calls } = rig();
  s.changed();
  await c.advance(200);
  await s.flush();
  assert.equal(calls.length, 1);
  assert.equal(s.state, 'saved');
  await c.advance(5000);
  assert.equal(calls.length, 1, 'the debounce timer was cancelled');
  await s.flush();
  assert.equal(calls.length, 1, 'nothing waiting: nothing sent');
});

test('a change during a save is saved after it, never two at once', async () => {
  let release;
  const c = clock();
  let active = 0, most = 0, count = 0;
  const s = A.create({ delay: 1000, setTimer: c.setTimer, clearTimer: c.clearTimer,
    save: () => { count++; active++; most = Math.max(most, active); return new Promise((r) => { release = () => { active--; r(); }; }); } });
  s.changed();
  await c.advance(1000);
  assert.equal(count, 1);
  s.changed(); s.changed();
  await c.advance(3000);
  assert.equal(count, 1, 'waits for the save in flight');
  release(); await settle();
  assert.equal(s.state, 'pending');
  await c.advance(1000);
  assert.equal(count, 2);
  release(); await settle();
  assert.equal(most, 1);
  assert.equal(s.state, 'saved');
});

test('closing while a save is in flight sends the rest right after it', async () => {
  let release;
  const c = clock();
  let count = 0;
  const s = A.create({ delay: 1000, setTimer: c.setTimer, clearTimer: c.clearTimer,
    save: () => { count++; return new Promise((r) => { release = r; }); } });
  s.changed();
  await c.advance(1000);
  s.changed();
  await s.flush();
  release(); await settle();
  assert.equal(count, 2, 'no 1 s wait after a flush');
});

test('a failed save says so and retries with backoff until it goes through', async () => {
  const { c, s, calls, states } = rig([false, false, true]);
  s.changed();
  await c.advance(1000);
  assert.equal(calls.length, 1);
  assert.equal(s.state, 'retrying');
  await c.advance(A.RETRY[0] - 1);
  assert.equal(calls.length, 1);
  await c.advance(1);
  assert.equal(calls.length, 2);
  assert.equal(s.state, 'retrying');
  await c.advance(A.RETRY[1]);
  assert.equal(calls.length, 3);
  assert.equal(s.state, 'saved');
  assert.deepEqual(states, ['pending', 'saving', 'retrying', 'saving', 'retrying', 'saving', 'saved']);
});

test('a retry never turns into a storm', async () => {
  const { c, s, calls } = rig(new Array(50).fill(false));
  s.changed();
  await c.advance(10 * 60 * 1000); // ten minutes offline
  assert.ok(calls.length <= 4 + 600 / 30, 'at most one try per 30 s once backed off: ' + calls.length);
  assert.equal(c.pending, 1, 'one timer at a time');
});

test('reset forgets a waiting change (another account loaded)', async () => {
  const { c, s, calls } = rig();
  s.changed();
  s.reset();
  await c.advance(5000);
  assert.equal(calls.length, 0);
  assert.equal(s.state, 'idle');
});
