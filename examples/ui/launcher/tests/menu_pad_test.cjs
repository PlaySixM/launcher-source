const assert = require('node:assert/strict');
const test = require('node:test');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const source = fs.readFileSync(path.join(process.env.SIXM_TEST_UI || path.join(__dirname, '../launcher_ui'), 'app.js'), 'utf8');
const body = source.slice(source.indexOf('function capturePad('), source.indexOf('const keyLabel =', source.indexOf('function capturePad(')));
const bits = source.match(/^const PAD_BITS = .*;$/m)[0];
function capture(id = 'menu') {
  const calls = [], errors = [];
  let tick, pads = [];
  vm.runInNewContext(bits + '\n' + body + '\ncapturePad({id, label: id});', {
    id, S: {}, navigator: {getGamepads: () => pads}, performance: {now: () => 0},
    requestAnimationFrame: f => { tick = f; }, quiet() {}, renderControls() {},
    padLabel: String, controlsCall: a => calls.push(a.pad), toast: text => errors.push(text)
  });
  return {calls, errors, step(...states) {
    pads = states.map((state, index) => state === null ? null : ({
      index, id: 'pad', connected: true, mapping: 'standard',
      buttons: Array.from({length: 16}, (_, i) => ({pressed: state.includes(i)}))
    }));
    const fn = tick;
    tick = null;
    fn();
  }};
}
test('menu waits for neutral and records the actual overlapping combo once', () => {
  const c = capture();
  for (const frame of [[0], [], [5], [5,14], [14], []]) c.step(frame);
  assert.deepEqual(c.calls, [0x204]);
  assert.deepEqual(c.errors, []);
});
test('a second controller cannot add buttons to the chosen pad', () => {
  const c = capture();
  c.step([], []); c.step([], [5]); c.step([0], [5,14]); c.step([1], []);
  assert.deepEqual(c.calls, [0x204]);
});
test('unplug does not save a binding', () => {
  const c = capture();
  c.step([]); c.step([5,14]); c.step(null, [0]);
  assert.deepEqual(c.calls, []);
  assert.match(c.errors[0], /disconnected/);
});
test('pressing two keys without overlap cannot create a shortcut', () => {
  const c = capture();
  c.step([]); c.step([5]); c.step([14]);
  assert.deepEqual(c.calls, []);
  assert.match(c.errors[0], /together/);
});
test('single button voice capture remains available', () => {
  const c = capture('push_to_talk');
  c.step([]); c.step([4]); c.step([]);
  assert.deepEqual(c.calls, [0x100]);
});
