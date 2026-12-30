// My panel: shows a server-owned counter and asks the server to change it.
// The server is authoritative: render what it answers, never assume a request succeeded.
'use strict';

const $ = (id) => document.getElementById(id);
const status = (text, bad) => { $('status').textContent = text || ''; $('status').className = 'status' + (bad ? ' bad' : ''); };
const render = (state) => { $('count').textContent = String(state.count); };

// 1. Listen for changes first, then ask for the current state (events are not replayed).
msix.on('example.changed', render);
msix.request('example.get').then(render, (e) => status(e.message, true));

// 2. Ask the server to act; show its answer or its refusal.
$('increment').addEventListener('click', async () => {
  try {
    render(await msix.request('example.increment', { by: 1 }));
    status('');
  } catch (e) {
    status(e.code === 'permission_denied' ? 'This server does not allow that.' : e.message, true);
  }
});

// 3. Keyboard: Escape closes the view; take focus so the keyboard works at once.
$('close').addEventListener('click', () => msix.ui.close());
document.addEventListener('keydown', (e) => { if (e.key === 'Escape') msix.ui.close(); });
takeFocus().then((ok) => ok && $('increment').focus());

// Report bridge problems (rate limits, refused subscriptions) while developing.
msix.onError((e) => console.warn('msix:', e.code, e.message));

// The host grants focus only once the view is loaded, visible and accepts input, so a
// request made while the page is still starting can be refused (code "unavailable").
async function takeFocus(tries = 30) {
  for (let i = 0; i < tries; i++) {
    try { await msix.ui.focus(); return true; } catch (e) {
      if (e.code !== 'unavailable') return false;    // e.g. permission_denied
      await new Promise((r) => setTimeout(r, 100));
    }
  }
  return false;
}
