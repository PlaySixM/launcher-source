'use strict';
// Only service.json (and the private official/ folder) names a service of one distribution: a launcher built from this source
// never asks the official SixM's services by accident. Also: the page's texts name them through %auth%, %site% and %chat%.
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path'), vm = require('node:vm');
const root = path.resolve(__dirname, '..');
const words = /sixm\.win|pooop\.fun|discord\.gg\/|github\.com\/PlaySixM|gtahub\.st|larpcity\.xyz|vodka-rdna\/releases/i;
const bad = [];
(function walk(dir) {
  for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) walk(p);
    else if (p !== __filename && /\.(cpp|hpp|h|rc|js|css|html|json|cjs|ps1|cmake|inc)$/.test(e.name))
      fs.readFileSync(p, 'utf8').split('\n').forEach((line, i) => { if (words.test(line)) bad.push(path.relative(root, p) + ':' + (i + 1) + ': ' + line.trim().slice(0, 140)); });
  }
})(root);
assert.deepEqual(bad, []);
const src = fs.readFileSync(path.join(root, 'launcher_ui/app.js'), 'utf8').replace(/\r\n/g, '\n');
const block = src.slice(src.indexOf('// ---- texts ---'), src.indexOf('// ---- end of texts ---'));
const { TEXT, tr } = vm.runInNewContext(block + '\n({ TEXT, tr })');
const say = () => Object.keys(TEXT.en).map((id) => tr(id)).join('\n');
assert(!/%\w+%/.test(say()), 'neutral names');
tr.service({ auth: 'a.example', site: 'b.example', chat: 'https://c.example' });
assert(!/%\w+%/.test(say()) && say().includes('a.example') && say().includes('b.example') && say().includes('https://c.example'));
console.log('service places: only service.json names a service');
