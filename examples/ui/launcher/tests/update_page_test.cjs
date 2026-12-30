'use strict';
// The update banner and Settings > Automatic updates (app.js), run without a window: a newer SixM that does not arrive by
// itself is said in plain words with a button to the website.
const assert = require('node:assert/strict');
const vm = require('node:vm');
const src = require('node:fs').readFileSync(require.resolve('../launcher_ui/app.js'), 'utf8').replace(/\r\n/g, '\n');
const cut = (from, to) => { const i = src.indexOf(from), j = src.indexOf(to, i); assert(i >= 0 && j > i, from); return src.slice(i, j); };
const banner = { hidden: true, children: [], replaceChildren() { this.children = []; } }, main = { has: false, classList: { toggle: (_, on) => { main.has = on; } } };
const asked = [];
const ctx = vm.createContext({
  h: (tag, props, ...children) => ({ tag, props, children }), S: { service: { site: 'the website' } }, ICON: { close: 'x' }, sessionStorage: { getItem: () => '', setItem() {} },
  $: (id) => (id === '#update-banner' ? banner : main), fill: (el, ...children) => { el.children = children; }, quiet() {}, act: (method) => asked.push(method), msix: { on() {} },
});
vm.runInContext(cut('// ---- texts ---', '// ---- end of texts ---') + cut('function updateState()', 'const learnMore') + cut('function renderUpdateBanner()', "msix.on('launcher.update'") + ';this.tr = tr;', ctx);
const show = (u) => { ctx.S.update = u; ctx.renderUpdateBanner(); return banner.hidden ? null : banner.children; };
const text = (parts) => parts.find((p) => p.props.id === 'update-text').children[0];
assert.equal(show({ show: false, trouble: null }), null);
const disk = show({ show: false, trouble: { version: '0.2.47', problem: 'disk' } });
assert.equal(text(disk), 'SixM 0.2.47 is out, but this PC could not update itself: there is not enough free disk space. Free 2 GB on the drive SixM is on.');
assert(main.has);
disk.find((p) => p.props.id === 'update-get').props.onclick();
assert.deepEqual(asked, ['launcher.open_download']);
assert.match(text(show({ show: false, trouble: { version: '', problem: 'certificate' } })), /^SixM could not check for updates for several days: .*date and time/);
assert.match(text(show({ show: false, trouble: { version: '0.2.47', problem: 'new-word' } })), /the reason is not known/);
// Hiding it hides this one, not the next.
show({ show: false, trouble: { version: '0.2.47', problem: 'disk' } }).find((p) => p.props.id === 'update-hide').props.onclick();
assert(banner.hidden && !main.has);
assert(show({ show: false, trouble: { version: '0.2.48', problem: 'disk' } }));
// A downloaded update keeps its own banner and Restart button.
assert(show({ show: true, version: '0.2.48', message: 'SixM 0.2.48 is ready. Restart to update', trouble: { version: '0.2.48', problem: 'disk' } }).some((p) => p.props.id === 'update-restart'));
const row = (agent) => { ctx.S.update = { agent }; const v = ctx.updateState(); return typeof v === 'string' ? v : JSON.stringify(v); };
assert.equal(row(null), 'On');
assert.match(row({ state: 'current', ok_at: '2026-12-24T14:00:00Z' }), /^Up to date, checked /);
assert.match(row({ state: 'failed', ok_at: '' }), /Last check failed .*the website/);
assert.equal(row({ state: 'waiting', newest: '0.2.47' }), 'SixM 0.2.47 installs when you close SixM');
