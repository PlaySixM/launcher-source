// Execute the shipped UI functions without a window, game or account.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const vm = require('node:vm');
const path = require('node:path');
const read = file => fs.readFileSync(path.join(__dirname, '../launcher_ui', file), 'utf8');
const source = read('app.js');
const creator = read('character.js');
const root = { childElementCount: 0 };
const writes = [];
const ctx = vm.createContext({
  h: (tag, props, ...children) => ({tag, props, children}),
  params: new URLSearchParams(), CC: {}, S: {settings:{}},
  document: { addEventListener() {}, removeEventListener() {} },
  $: () => root, fill: (_, content) => { root.content = content; },
  setTimeout() {}, quiet() {}, apply() {},
  msix: { request: async (method, data) => writes.push([method,data.creator_tip]) }
});
vm.runInContext(source.slice(source.indexOf('let openDialog = '), source.indexOf('// A second press while')) + source.slice(source.indexOf('function officialOnline('), source.indexOf('const subline')) +
  source.slice(source.indexOf('function playersEl('),source.indexOf('// B011: what the server')) +
  creator.slice(creator.indexOf('function ccTip()'), creator.indexOf('// Everything the panel shows')),ctx);
const official = { id:'sixm-official-online', source:'official', pinned:true, name:'SixM Online', recent:0, players:0, max_players:64 };
const others = [1,45,30,10,25,50,23].map(players => ({players,source:'directory',name:'Example'}));
const {recent,popular} = ctx.homeLists([...others,official]);
assert.equal(recent.length,0);
assert.equal(popular[0],official);
assert.deepEqual(Array.from(popular, s=>s.players), [0,50,45,30,25,23]);
assert.equal(ctx.sourceTag({...official,source:'directory'}),null);
assert.equal(ctx.officialOnline({...official,pinned:false}),false);
assert.equal(ctx.playersEl(official).children[0],'0');
assert.equal(ctx.playersEl(official).children[1].children[0],' / 64');
assert.equal(ctx.playersEl({players:null}).children[0],'\u2014');
function tip() {
  ctx.CC.tipShown = false;
  ctx.ccTip();
  return root.content.children[0].children.at(-1).children;
}
const buttons = tip();
assert.equal(buttons.length,2);
buttons.find(b=>b.props.id==='cc-tip-ok').props.onclick({});
assert.equal(root.content,undefined);
assert.equal(writes.length,0);
tip().find(b=>b.props.id==='cc-tip-never').props.onclick({});
assert.deepEqual(writes,[['launcher.settings',false]]);
ctx.S.settings.creator_tip=false;
ctx.CC.tipShown=false;
ctx.ccTip();
assert.equal(root.content,undefined);
