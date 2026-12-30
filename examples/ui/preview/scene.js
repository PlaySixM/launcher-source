// Composes HUD, one panel and notifications the way the game's overlay does (C010):
// panels are centred, 980x620 CSS px (character 1000x660), never larger than the window
// less a 10 px margin. Query: show=<resource>, w=<panel width>, h=<panel height>,
// hud=0 (hide), toasts=<n>, dialog=1, vehicle=1, extras=1, chars=0 (no characters yet),
// profile=online (SixM Online HUD profile), online=<scene>, combat=1, menu=<section>,
// native=<element,...> (elements the game draws itself).
'use strict';
const q = new URLSearchParams(location.search);
const show = q.get('show');
const pass = (keys) => keys.filter((k) => q.has(k)).map((k) => k + '=' + encodeURIComponent(q.get(k))).join('&');
const hud = document.getElementById('hud');
const note = document.getElementById('notifications');
const panel = document.getElementById('panel');
if (q.get('hud') !== '0') hud.src = '/r/hud/?' + pass(['vehicle', 'extras', 'profile', 'online', 'combat', 'menu', 'native']);
note.src = '/r/notifications/?' + pass(['toasts', 'dialog']);
if (q.has('dialog')) note.classList.add('input');
if (show && show !== 'hud' && show !== 'notifications') {
  const size = show === 'character' ? [1000, 660] : [980, 620];
  const W = Number(q.get('w')) || size[0], H = Number(q.get('h')) || size[1];
  const layout = () => {
    const w = Math.min(W, innerWidth - 20), h = Math.min(H, innerHeight - 20);
    Object.assign(panel.style, { width: w + 'px', height: h + 'px', left: Math.round((innerWidth - w) / 2) + 'px', top: Math.round((innerHeight - h) / 2) + 'px' });
  };
  layout();
  addEventListener('resize', layout);
  panel.src = '/r/' + encodeURIComponent(show) + '/?' + pass(['chars']);
  panel.hidden = false;
  panel.addEventListener('load', () => panel.focus());
}
