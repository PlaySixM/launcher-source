'use strict';
// Exercise the real first-run logic with a deterministic launcher.install bridge.
const assert = require('node:assert/strict');
const vm = require('node:vm');
const src = require('node:fs').readFileSync(require.resolve('../launcher_ui/app.js'), 'utf8');
const begin = src.indexOf('const inspectedProfiles =');
const end = src.indexOf('async function assignPreset', begin);
const folders = src.slice(src.indexOf('const checking = '), src.indexOf('const presets = '));
assert(folders.includes('folderAnswer'));
assert(begin > 0 && end > begin);
async function setup({ choices, pick, gamePick, games = [{path:"G"}], hardware, profiles = [], larp = [], vodka = [], rdna = false, missingExe = false, stale = false, busy = false, slow = null }) {
  const state = { hardware, account_setup: true, active: 'one', profiles, setting_up: busy };
  const calls = [];
  const S = { runtimePackage: true, account: { state: 'signed_in', verified: true }, page: 'installations', setupArchives: new Map() };
  const request = async (method, args) => {
    assert.equal(method, 'launcher.install');
    calls.push(args);
    if (args.action === 'create') state.profiles.push({ id: 'one', host: args.host });
    if (args.action === 'detect') {
      if (stale) S.install.active = 'other';
      const hosts = choices || [
        ...larp.map(path=>({host:'larp',path,version:'1.4-rc.1',reviewed:true})),
        ...vodka.map(path=>({host:rdna?'vodka-rdna':'vodka',path,version:rdna?'rdna-1.4.0':'0.8.1',reviewed:true}))
      ];
      return { candidates: hosts.map(c=>c.path), choices:hosts, games, archive:'old.zip' };
    }
    if (args.action === 'update') Object.assign(state.profiles[0], args, {
      host_report: { state: 'found' }, game_report: { state: 'found', executable_present: !missingExe }
    });
    if (args.action === 'update' && slow) { // the answer comes later, as an event with a new list
      const seen = structuredClone(state);
      seen.profiles[0].host_report = { state: 'checking' };
      setImmediate(() => { assert.equal(calls.filter(x => x.action === 'prepare').length, 0, 'nothing is prepared before the answer');
        state.profiles[0].host_report = { state: slow }; S.install = structuredClone(state); });
      return seen;
    }
    return structuredClone(state);
  };
  const context = vm.createContext({ S, msix: { request }, act: request, SELFTEST: false, params: new URLSearchParams(),
    activeInstall: () => S.install.profiles.find(p => p.id === S.install.active),
    toast: msg => assert.fail(msg), render() {},
    until: async (ready) => { while (!ready()) await new Promise(setImmediate); } });
  await vm.runInContext(folders + src.slice(begin, end) + '\nfirstRun()', context);
  if (pick !== undefined) await vm.runInContext('selectDetected(activeInstall(), S.installCandidates, S.installCandidates.choices['+pick+'])',context);
  if (gamePick !== undefined) await vm.runInContext('selectDetected(activeInstall(), S.installCandidates, S.installCandidates.games['+gamePick+'],true)',context);
  return { profile: state.profiles[0], calls, prepared: calls.filter(x => x.action === 'prepare') };
}
(async () => {
  const newer = vm.runInNewContext(src.slice(src.indexOf('function newerVodka('), src.indexOf('async function checkHostSource(')) + '\nnewerVodka');
  assert(newer('0.7.6','0.8.1',false));
  assert(newer('0.8.2','0.8.10',false));
  assert(!newer('0.8.1','0.8.1',false));
  assert(!newer('0.8.1','0.7.6',false));
  assert(!newer('0.7.6','rdna-1.4.0',false));
  assert(!newer('build 8899','0.8.1',false));
  assert(newer('rdna-1.3.0','rdna-1.4.0',true));
  const v = await setup({ vodka: ['V'] });
  assert.equal(v.profile.host, 'vodka');
  const rdnaOnly = await setup({ vodka: ['R'], rdna: true });
  assert.equal(rdnaOnly.calls.find(x => x.action === 'update').host, 'vodka-rdna');
  assert.equal(v.profile.host_dir, 'V');
  assert.equal(v.prepared.length, 1);
  assert.equal(v.prepared[0].archive, '');
  assert.equal((await setup({ vodka: ['V'], slow: 'found' })).prepared.length, 1, 'a slow folder: prepared after the answer');
  assert.equal((await setup({ vodka: ['V'], slow: 'unreachable' })).prepared.length, 0, 'a folder that does not answer: never');
  const both = await setup({ larp:['L'],vodka:['V'] });
  assert.equal(both.prepared.length,0);
  assert.equal(both.calls.find(x=>x.action==='detect').all_hosts,true);
  const l = await setup({ larp: ['L'] });
  assert.equal(l.profile.host, 'larp');
  assert.equal(l.prepared[0].archive, 'old.zip');
  const fork = await setup({ profiles: [{ id: 'one', host: 'vodka', host_choice: 'vodka-rdna', rdna: true }], vodka: ['R'], rdna:true });
  assert.equal(fork.calls.find(x => x.action === 'detect').host, 'vodka-rdna');
  assert.equal(fork.prepared[0].archive, '');
  for (const opts of [{}, { vodka: ['V', 'W'] }, { larp: ['L', 'M'] }, { vodka: ['V'], missingExe: true },
    { vodka: ['V'], stale: true }, { vodka: ['V'], busy: true }, { profiles: [{id:'one', prepared:true}] }])
    assert.equal((await setup(opts)).prepared.length, 0);
  const old = await setup({ profiles: [{ id: 'one', host: 'vodka', host_dir: 'Mine' }], vodka: ['V'] });
  assert.equal(old.profile.host_dir, 'Mine');
  const v1 = {host:'vodka',version:'0.8.2',path:'V1',reviewed:true};
  const v2 = {...v1,version:'0.8.10',path:'V2'};
  const v3 = {...v1,version:'0.9.0',path:'V3',reviewed:false};
  const amd = {host:'vodka-rdna',version:'rdna-1.4.0',path:'A',reviewed:true};
  for (const choices of [[v1,v2,v3],[v3,v2,v1]]) {
    const newest=await setup({choices});
    assert.equal(newest.profile.host_dir,'V2');
    assert.equal(newest.prepared.length,1);
  }
  assert.equal((await setup({choices:[v2,{...v2,path:'Other'}]})).prepared.length,0);
  assert.equal((await setup({choices:[v3]})).prepared.length,0);
  assert.equal((await setup({choices:[amd,v2]})).prepared.length,0);
  assert.equal((await setup({choices:[amd,v2],hardware:{known:true,gpu_vendor:'amd'}})).profile.host_dir,'A');
  assert.equal((await setup({choices:[amd,v2],hardware:{known:true,gpu_vendor:'nvidia',rtx:true}})).profile.host_dir,'V2');
  assert.equal((await setup({choices:[v2],hardware:{known:true,gpu_vendor:'nvidia',rtx:false}})).prepared.length,0);
  assert.equal((await setup({choices:[{host:'larp',path:'L',reviewed:true,has_save:false}]})).prepared.length,0);
  assert.equal((await setup({profiles:[{id:'one',host:'larp'}],vodka:['V']})).calls.find(x=>x.action==='detect').all_hosts,true);
  assert.equal((await setup({profiles:[{id:'one',host:'vodka',host_dir:'Mine'}],choices:[]})).prepared.length,0);
  const games=[{path:'G1'},{path:'G2'}];
  assert.equal((await setup({games,choices:[v1]})).prepared.length,0);
  assert.equal((await setup({games,choices:[{...v1,game:'G2'}]})).profile.game_dir,'G2');
  const picked=await setup({games,choices:[v1,{...v1,path:'Other'}],pick:1,gamePick:0});
  assert.equal(picked.profile.host_dir,'Other');
  assert.equal(picked.profile.game_dir,'G1');
  assert.equal(picked.prepared.length,1);
  assert.equal((await setup({choices:[v3],pick:0})).prepared.length,0);
  assert.equal((await setup({choices:[v1],hardware:{known:true,gpu_vendor:'amd'},pick:0})).prepared.length,0);
  const saved=await setup({profiles:[{id:'one',host:'vodka',host_dir:'V1',game_dir:'G1'}], choices:[v1,v2],games});
  assert.equal(saved.profile.host_dir,'V1');
  assert.equal(saved.profile.game_dir,'G1');
  assert.equal(saved.prepared.length,0);
  console.log('First-run discovery and preparation passed');
})().catch(e => { console.error(e); process.exitCode = 1; });
