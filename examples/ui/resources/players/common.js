// Demo-only helpers shared by the example resources (each resource ships its own copy, made by
// examples/ui/tools/sync-kit.mjs). The self-test hooks run only when the demo host opens a
// page with ?selftest=1; a real resource does not need this file.
'use strict';
const SELFTEST = new URLSearchParams(location.search).has('selftest');
async function selftestReport(name, fn) {
  if (!SELFTEST) return;
  let ok = false, detail = '';
  try { detail = (await fn()) || 'ok'; ok = true; } catch (e) { detail = mx.describe(e).slice(0, 380); }
  await msix.request('demo.selftest', { name, ok, detail }).catch(() => {});
}
function expect(cond, message) { if (!cond) throw new Error('expectation failed: ' + message); }
async function expectReject(promise, code) {
  try { await promise; } catch (e) { if (e.code === code) return e; throw new Error('expected ' + code + ', got ' + e.code); }
  throw new Error('expected rejection ' + code);
}
const until = (pred, ms = 8000) => new Promise((resolve, reject) => {
  const t0 = performance.now();
  (function poll() {
    if (pred()) return resolve();
    if (performance.now() - t0 > ms) return reject(new Error('condition not met in ' + ms + ' ms'));
    setTimeout(poll, 50);
  })();
});
