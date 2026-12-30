'use strict';
// From sign-in to Join, with the page's own functions: what a player sees when something is in the way.
const assert = require('node:assert/strict');
const vm = require('node:vm');
const src = require('node:fs').readFileSync(require.resolve('../launcher_ui/app.js'), 'utf8').replace(/\r\n/g, '\n');
// One top-level function (or arrow constant) of app.js, by name.
function take(name) {
  const at = src.search(new RegExp('^(?:async )?function ' + name + '\\(|^const ' + name + ' = ', 'm'));
  assert(at >= 0, name + ' is in app.js');
  const line = src.slice(at, src.indexOf('\n', at));
  if (line.startsWith('const') && line.endsWith(';')) return line + '\n';
  return src.slice(at, src.indexOf('\n}', at) + 2) + '\n';
}
// h() without a page: a tree with its text, and find() by id.
const h = (tag, attrs, ...children) => ({ tag, attrs: attrs || {}, children: children.flat(Infinity).filter((c) => c !== null && c !== undefined && c !== false) });
const text = (n) => typeof n === 'object' ? n.children.map(text).join(' ') : String(n);
const find = (n, id) => typeof n !== 'object' ? null : n.attrs.id === id ? n : n.children.reduce((r, c) => r || find(c, id), null);
const texts = src.slice(src.indexOf('// ---- texts ---'), src.indexOf('// ---- end of texts ---')); // English, as nothing is stored here
const page = (names, extra) => {
  const context = vm.createContext({ h, console, quiet: (p) => p, render() {}, toast() {}, ...extra });
  vm.runInContext('let joining = false, openDialog = null;\n' + texts + ['dialogOpens', ...names].map(take).join(''), context);
  return context;
};

let finished = false; // a promise that never settles ends node quietly, with exit code 0
process.on('exit', () => { if (!finished) { console.error('the test did not finish'); process.exitCode = 1; } });
(async () => {
  // The account service cannot be reached: the cause and the steps, the numbers only under Copy details.
  {
    const calls = [];
    const S = { account: { state: 'signed_out' } };
    const p = page(['accountProblem'], { S, msix: { request: async (m, a) => { calls.push([m, a.action]); } }, act: async (m, a) => { calls.push([m, a.text]); } });
    assert.equal(p.accountProblem(), null, 'nothing without a problem');
    S.account.problem = { id: 'other_site', title: 'A web filter is blocking SixM sign-in', text: 'Another site answered.', steps: ['First', 'Second'], detail: 'accounts.example.com · WinHTTP 12175' };
    const el = p.accountProblem();
    assert.match(text(el), /web filter is blocking/);
    assert.match(text(el), /First Second/);
    assert.doesNotMatch(text(el), /12175|WinHTTP/);
    await find(el, 'problem-copy').attrs.onclick();
    await find(el, 'problem-retry').attrs.onclick();
    assert.deepEqual(calls, [['launcher.copy_text', 'accounts.example.com · WinHTTP 12175'], ['launcher.account', 'check_browser']]);
  }
  // No story save, only when the launcher is certain: a choice before Join, and Join stays possible.
  {
    let story = 'no', root = null, asked = 0, late = new Promise(() => {});
    const S = { runtimePackage: true };
    const p = page(['storyChoice'], { S, activeInstall: () => ({ id: 'one', prepared: true }), closeDetails() {}, go: (to) => { S.went = to; }, setTimeout() {}, wait: () => late, until: () => new Promise(() => {}),
      document: { addEventListener() {}, removeEventListener() {} }, $: () => 'root', fill: (_, el) => { root = el || null; },
      act: async (m) => { S.ran = m; }, msix: { request: async (m, a) => { asked++; if (story === 'fail') throw new Error(); assert.deepEqual([m, a.action, a.id], ['launcher.starting_save', 'story', 'one']); return story === 'never' ? new Promise(() => {}) : { story }; } } });
    const choose = async (id) => { const answer = p.storyChoice(); await new Promise(setImmediate); assert(root, 'the choice is shown'); find(root, id).attrs.onclick(); assert.equal(root, null, 'and closed'); return answer; };
    assert.equal(await choose('story-join'), true);
    assert.equal(await choose('story-back'), false);
    assert.equal(await choose('story-offline'), false);
    assert.equal(S.ran, 'launcher.play_offline');
    assert.equal(await choose('story-chapter'), false);
    assert.equal(S.went, 'installations');
    for (story of ['yes', 'unknown', 'fail', undefined]) assert.equal(await p.storyChoice(), true, String(story) + ' never stops a join');
    // Two presses on Join while the check runs: one question, one Escape listener, one connect.
    {
      story = 'no';
      let drawn = 0, connects = 0, answer;
      const keys = new Set();
      const slow = new Promise((r) => { answer = r; });
      const q = page(['checking', 'joinNow', 'join', 'storyChoice', 'modal'], { S: { runtimePackage: true, clientAvailable: true, servers: new Map([['a', { id: 'a', connectable: true }]]) },
        activeInstall: () => ({ id: 'one', prepared: true }), closeDetails() {}, setTimeout() {}, wait: () => new Promise(() => {}),
        document: { addEventListener: (_, f) => keys.add(f), removeEventListener: (_, f) => keys.delete(f) }, $: () => 'root',
        fill: (_, el) => { root = el || null; if (el) drawn++; }, act: async (m) => { assert.equal(m, 'launcher.connect'); connects++; }, msix: { request: () => slow } });
      const first = q.join('a'), second = q.join('a');
      answer({ story: 'no' });
      await new Promise(setImmediate);
      assert.equal(drawn, 1, 'the question is drawn once');
      assert.equal(keys.size, 1);
      find(root, 'story-join').attrs.onclick();
      await first; await second;
      assert.deepEqual([connects, keys.size], [1, 0]);
      const third = q.join('a');
      await new Promise(setImmediate);
      assert.equal(drawn, 2, 'and Join asks again afterwards');
      // Another question over it (Tab and Enter reach the page behind): the save question counts as "back" and Join works again.
      const other = q.modal({ title: 'Remove?' });
      await third;
      assert.deepEqual([connects, keys.size], [1, 1]);
      find(root, 'modal-ok').attrs.onclick();
      assert.equal(await other, true);
      assert.deepEqual([root, keys.size], [null, 0]);
      const fourth = q.join('a');
      await new Promise(setImmediate);
      find(root, 'story-join').attrs.onclick();
      await fourth;
      assert.equal(connects, 2);
    }
    story = 'never'; late = Promise.resolve();
    assert.equal(await p.storyChoice(), true, 'a slow disk does not hold up Join');
    S.runtimePackage = false; asked = 0;
    assert.equal(await p.storyChoice(), true);
    assert.equal(asked, 0);
  }
  // A folder beside the right one: the hint, and one click takes the right one.
  {
    let used = '';
    const p = page(['detectLine'], {});
    const el = p.detectLine({ state: 'found', program: 'C:\\L\\bin\\larp.exe' }, 'host', { text: 'One folder too deep.', path: 'C:\\L' }, (path) => { used = path; });
    assert.match(text(el), /too deep/);
    find(el, 'install-host-use').attrs.onclick();
    assert.equal(used, 'C:\\L');
    assert.equal(find(p.detectLine({ state: 'found' }, 'game', { text: 'Extract it.', path: '' }), 'install-game-use'), null);
    assert.match(text(p.detectLine({ state: 'found', program: 'C:\\V\\vodka.exe', version: '1' }, 'host')), /vodka\.exe/);
  }
  // Until the launcher has looked at the folders: "Checking…", no Prepare, no Join, no question and nothing sent.
  {
    const folder = (state, more) => ({ state, message: state === 'unreachable' ? 'This folder does not answer.' : '', executable_present: state === 'found', ...more });
    const install = (host, game, mp = 'setup_required') => ({ id: 'one', host: 'larp', host_dir: 'H', game_dir: 'G', prepared: false, host_report: folder(host), game_report: folder(game), multiplayer: { state: mp, reason: 'why', join: mp === 'supported' } });
    let p1 = install('checking', 'found', 'checking');
    const asked = [], said = [];
    const S = { runtimePackage: true, clientAvailable: true, page: 'installations', servers: new Map([['a', { id: 'a', connectable: true }]]), setupArchives: new Map(),
      install: { account_setup: true, active: 'one', profiles: [], setting_up: false } };
    const p = page(['checking', 'canPrepare', 'detectLine', 'setupWizard', 'joinNow'], { S, h: (...a) => ({ ...h(...a), addEventListener() {} }), activeInstall: () => p1, closeDetails() {}, go: (to) => { S.went = to; }, loadInstall: async () => {}, storyChoice: async () => true,
      toast: (m) => said.push(m), act: async (m) => { asked.push(m); if (S.refuse) throw Object.assign(new Error('x'), { code: S.refuse }); }, msix: { request: async (m) => { asked.push(m); return {}; } } });
    { const el = p.detectLine(p1.host_report, 'host'); assert.equal(text(el), 'Checking…'); }
    const wizard = (host, game, mp) => { p1 = install(host, game, mp); const el = p.setupWizard(p1); return { said: text(el), off: find(el, 'prepare-host').attrs.disabled }; };
    assert.deepEqual([wizard('checking', 'found', 'checking').off, wizard('found', 'checking', 'checking').off, wizard('found', 'unreachable', 'unreachable').off, wizard('found', 'found').off], [true, true, true, false]);
    assert.match(wizard('checking', 'found', 'checking').said, /Checking your folders/);
    assert.doesNotMatch(wizard('checking', 'found', 'checking').said, /Choose your/);
    assert.match(wizard('found', 'unreachable', 'unreachable').said, /does not answer/);
    assert.match(text(p.detectLine(folder('unreachable'), 'game')), /does not answer/);
    p1 = install('found', 'checking', 'checking');
    await p.joinNow('a');
    assert.deepEqual(asked, [], 'Join sends nothing');
    assert.match(said[0], /still checking/);
    p1 = install('found', 'found', 'supported');
    await p.joinNow('a');
    assert.deepEqual(asked, ['launcher.connect']);
    for (S.refuse of ['folder_unreachable', 'folder_checking']) { S.went = ''; await p.joinNow('a'); assert.equal(S.went, 'installations', S.refuse + ' shows the folder'); }
    // Both Join buttons and Play go by the same question.
    for (const id of ['play', 'detail-join']) assert.match(src, new RegExp("id: '" + id + "', disabled: [^\\n]*S\\.runtimePackage && checking\\(activeInstall\\(\\)\\)"), id);
  }
  // Listed servers have no address on the page; the player's own do.
  {
    const p = page(['subline'], {});
    const sub = vm.runInContext('subline', p);
    assert.equal(sub({ source: 'directory', address: '' }), 'Community server');
    assert.equal(sub({ source: 'custom', address: '192.0.2.7:30122' }), '192.0.2.7:30122');
    assert.equal(sub({ source: 'directory', mode: 'Freeroam', region: 'EU', address: '' }), 'Freeroam · EU');
  }
  // Server content: "never" and the remembered answer come from the launcher, which keeps them over a restart. The page's own
  // localStorage is deleted when SixM closes, so nothing may be kept there.
  {
    assert(!src.includes('localStorage'), 'the page keeps nothing itself');
    const offer = { digest: 'a'.repeat(64), files: 3, bytes: 1000, required_bytes: 0, sounds: 1, textures: 2, models: 0 };
    const StreamConsent = require('../launcher_ui/stream-consent.js');
    let root = null;
    const sent = [], S = { settings: { stream_never: false } };
    const p = page(['streamChoice'], { S, StreamConsent, setTimeout() {}, document: { addEventListener() {}, removeEventListener() {} }, $: () => 'root', fill: (_, el) => { root = el || null; },
      msix: { request: async (m, a) => { sent.push([m, a.id, a.approval, a.answer]); } } });
    const answer = async (server, id) => { root = null; const a = p.streamChoice(server); if (!id) { assert.equal(root, null, 'nothing is asked'); return a; } find(root, id).attrs.onclick(); return a; };
    const server = { id: 'dir-a', name: 'A', stream: offer, stream_answer: null };
    // The checkbox of the fake page is an attribute; the real one is a property.
    const remembering = () => { find(root, 'stream-remember').checked = true; };
    { const a = p.streamChoice(server); remembering(); find(root, 'stream-none').attrs.onclick(); assert.equal(await a, 'none'); }
    assert.deepEqual(sent, [['launcher.stream_answer', 'dir-a', StreamConsent.approval(offer), 'none']]);
    assert.equal(await answer({ ...server, stream_answer: { approval: StreamConsent.approval(offer), answer: 'all' } }), 'all', 'the answer the launcher kept');
    for (const damaged of [undefined, null, 'all', { answer: 'all' }, { approval: StreamConsent.approval(offer), answer: true }])
      assert.equal(await answer({ ...server, stream_answer: damaged }, 'stream-back'), null, 'a missing or damaged answer asks');
    S.settings.stream_never = true;
    assert.equal(await answer({ ...server, stream_answer: { approval: StreamConsent.approval(offer), answer: 'all' } }), 'none', '"never" wins over an older "all", without a question');
    assert.equal(await answer({ ...server, stream: { ...offer, required_bytes: 10 } }, 'stream-back'), null, 'content that is needed still asks');
    S.settings = {};
    assert.equal(await answer({ ...server, stream_answer: null }, 'stream-back'), null, 'not known yet: asks');
  }
  // Every question goes by the same rule (dialogOpens), also the ones other tests draw.
  {
    const character = require('node:fs').readFileSync(require.resolve('../launcher_ui/character.js'), 'utf8');
    const count = (code, what) => code.split(what).length - 1;
    for (const [name, code] of [['app.js', src], ['character.js', character]]) {
      const roots = count(code, "const root = $('#modal-root')");
      assert(roots && roots === count(code, '  dialogOpens(() => done('), name + ': each question answers the open one');
      assert.equal(count(code, 'openDialog = null; fill(root)') + (code.match(/openDialog = null;\r?\n\s+fill\(root\)/g) || []).length, roots, name + ': and gives up its place');
    }
  }
  // The server's address stays out of everything that is shown, saved or shared: every place that sends the connection's texts.
  {
    const backend = require('node:fs').readFileSync(require.resolve('../backend.cpp'), 'utf8');
    const sent = [...backend.matchAll(/\{"(?:detail|last_error)", ([^{}]*?conn_\.[^{}]*?)\}/g)].map((m) => m[1]);
    assert(sent.length >= 4, 'the page and the diagnostic report');
    for (const value of sent) assert.match(value, /^without_address\(conn_\.\w+\)$/, value);
  }
  finished = true;
  console.log('join path passed');
})().catch((e) => { console.error(e); process.exit(1); });
