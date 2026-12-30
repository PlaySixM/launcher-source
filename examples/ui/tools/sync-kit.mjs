// Copies the UI kit (src/ui/sdk/kit) and the demo helpers (examples/ui/shared) into every
// example resource. Resources are isolated origins, so each one ships its own copy.
//   node examples/ui/tools/sync-kit.mjs           copy
//   node examples/ui/tools/sync-kit.mjs --check   exit 1 if any copy differs (CTest)
import { readFileSync, writeFileSync, mkdirSync, readdirSync, existsSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const examples = join(here, '..');
const kit = join(examples, '..', '..', 'src', 'ui', 'sdk', 'kit');
const resources = join(examples, 'resources');
const check = process.argv.includes('--check');

const files = [
  ...['kit.css', 'kit.js', 'icons.js'].map((f) => [join(kit, f), join('kit', f)]),
  [join(examples, 'shared', 'common.js'), 'common.js'],
];
let stale = 0;
for (const id of readdirSync(resources, { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => d.name)) {
  if (!existsSync(join(resources, id, 'manifest.json'))) continue;
  for (const [src, rel] of files) {
    const dst = join(resources, id, rel);
    const want = readFileSync(src);
    const have = existsSync(dst) ? readFileSync(dst) : null;
    if (have && have.equals(want)) continue;
    stale++;
    if (check) { console.error(`stale: ${id}/${rel.replace(/\\/g, '/')}`); continue; }
    mkdirSync(dirname(dst), { recursive: true });
    writeFileSync(dst, want);
    console.log(`updated ${id}/${rel.replace(/\\/g, '/')}`);
  }
}
if (check && stale) { console.error(`${stale} stale file(s); run node examples/ui/tools/sync-kit.mjs`); process.exit(1); }
if (!check) console.log(stale ? `${stale} file(s) updated` : 'all copies up to date');
