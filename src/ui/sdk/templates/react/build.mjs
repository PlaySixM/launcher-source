// Builds the resource into dist/: manifest.json, index.html, style.css and one ES module.
// The SDK is not bundled: the host serves it at /_msix/msix-ui.mjs on every resource origin.
import * as esbuild from 'esbuild';
import { cpSync, mkdirSync, rmSync } from 'node:fs';

const out = 'dist';
rmSync(out, { recursive: true, force: true });
mkdirSync(out, { recursive: true });
for (const f of ['manifest.json', 'index.html', 'style.css']) cpSync(f, `${out}/${f}`);

const options = {
  entryPoints: ['src/main.jsx'],
  bundle: true,
  format: 'esm',
  outfile: `${out}/app.js`,
  external: ['/_msix/*'],            // provided by the host
  jsx: 'automatic',
  minify: true,
  sourcemap: false,
  target: 'chrome120',               // WebView2 and CEF are current Chromium
  define: { 'process.env.NODE_ENV': '"production"' }, // production React: no eval, smaller
  legalComments: 'external',
};
if (process.argv.includes('--watch')) {
  const ctx = await esbuild.context(options);
  await ctx.watch();
  console.log('watching src/ ...');
} else {
  await esbuild.build(options);
  console.log('built', out);
}
