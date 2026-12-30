// Browser preview of the example resources, outside the game (development aid only).
//   node examples/ui/preview/serve.mjs [--port 8790]
// Opens nothing by itself. Visit http://127.0.0.1:8790/ for the gallery, or
// /scene.html?show=bank for a resource over a synthetic game backdrop at the window's size.
// /_msix/msix-ui.js is the real SDK followed by preview/mock.js (synthetic answers).
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { dirname, join, normalize, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const resources = join(here, '..', 'resources');
const sdk = join(here, '..', '..', '..', 'src', 'ui', 'sdk', 'msix-ui.js');
const argPort = process.argv.indexOf('--port');
const port = argPort > 0 ? Number(process.argv[argPort + 1]) : 8790;
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.svg': 'image/svg+xml', '.png': 'image/png' };

function inside(root, rel) {
  const p = normalize(join(root, rel));
  return p === root || p.startsWith(root + sep) ? p : null;
}

// The game's content policy for a resource without content.* grants (msix_ui policy.cpp),
// so a page that needs an inline script fails here as it would in the game.
const CSP = "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; font-src 'self' data:; " +
  "connect-src 'none'; frame-ancestors 'self'";

createServer(async (req, res) => {
  // Only this machine's own name for the server (DNS-rebinding guard).
  if (req.headers.host !== '127.0.0.1:' + port && req.headers.host !== 'localhost:' + port) {
    res.writeHead(421, { 'content-type': 'text/plain' });
    return res.end('wrong host');
  }
  const url = new URL(req.url, 'http://localhost');
  let file = null, body = null;
  try {
    if (url.pathname === '/_msix/msix-ui.js') {
      body = Buffer.concat([await readFile(sdk), Buffer.from('\n'), await readFile(join(here, 'mock.js'))]);
      file = 'x.js';
    } else if (url.pathname.startsWith('/r/')) {
      file = inside(resources, decodeURIComponent(url.pathname.slice(3)));
      if (file && file.endsWith(sep)) file += 'index.html';
    } else {
      file = inside(here, url.pathname === '/' ? 'index.html' : decodeURIComponent(url.pathname.slice(1)));
    }
    if (!file) throw Object.assign(new Error('forbidden'), { code: 'EACCES' });
    if (!body) body = await readFile(file);
    const headers = { 'content-type': (TYPES[extname(file)] || 'application/octet-stream') + '; charset=utf-8', 'cache-control': 'no-store' };
    if (url.pathname.startsWith('/r/')) headers['content-security-policy'] = CSP;
    res.writeHead(200, headers);
    res.end(body);
  } catch {
    res.writeHead(404, { 'content-type': 'text/plain' });
    res.end('not found');
  }
}).listen(port, '127.0.0.1', () => console.log(`preview: http://127.0.0.1:${port}/`));
