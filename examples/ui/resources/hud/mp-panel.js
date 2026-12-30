// SixM Online: the multiplayer panel by the minimap (bottom left): voice, time, date, ping and the Online balance.
// While it is shown the top-right session card is hidden, so the game's own cash pop-up there is never covered.
// When the game draws the panel itself (the SixM module, session native.panel) this one stays hidden.
(() => {
  const el = document.createElement('div');
  el.className = 'mp-panel';
  el.hidden = true;
  el.innerHTML = '<div class="mp-voice" id="mp-voice" hidden></div><div class="mp-time" id="mp-time"></div>' +
                 '<div class="mp-sub"><span id="mp-date"></span><span class="mp-ping" id="mp-ping"></span></div>' +
                 '<div class="mp-cash"><span id="mp-cash"></span><span class="mp-pop" id="mp-pop" hidden></span></div>';
  document.body.append(el);
  const $ = (id) => document.getElementById(id);
  const money = (n) => '$' + Math.round(n).toLocaleString('en-US');
  let online = false;
  function clock() {
    const d = new Date();
    $('mp-time').textContent = d.toLocaleTimeString('en-GB', { hour: '2-digit', minute: '2-digit' });
    $('mp-date').textContent = d.toLocaleDateString('en-US', { weekday: 'short', month: 'short', day: 'numeric' });
  }
  // The game's own cash first (it never redraws its counter after a pickup); the Online profile's cash otherwise.
  let shown = null, nativeKnown = false, popTimer = 0;
  function showCash(v) {
    if (shown !== null && v > shown) {
      const pop = $('mp-pop');
      pop.textContent = '+' + money(v - shown);
      pop.hidden = false;
      pop.classList.remove('go'); void pop.offsetWidth; pop.classList.add('go');
      clearTimeout(popTimer);
      popTimer = setTimeout(() => { pop.hidden = true; }, 3500);
    }
    shown = v;
    $('mp-cash').textContent = money(v);
  }
  async function wallet() {
    if (!online) return;
    try {
      const w = await msix.request('online.wallet');
      if (w && typeof w.cash === 'number') { nativeKnown = true; showCash(w.cash); return; }
    } catch { /* an older client: fall back */ }
    nativeKnown = false;
  }
  async function cash() {
    if (!online || nativeKnown) return;
    try {
      const p = await msix.request('online.profile');
      if (p && typeof p.cash === 'number') showCash(p.cash);
    } catch { /* keeps the last value */ }
  }
  msix.on('sixm.session.changed', (s) => {
    if (!s || typeof s !== 'object') return;
    const native = !!s.native && s.native.panel === true;
    const connected = s.state === 'connected' && !native;
    online = connected;
    el.hidden = !connected;
    const card = document.getElementById('session');
    if (card) card.classList.toggle('mp-hidden', connected);
    const rtt = s.rtt || {};
    const ms = typeof rtt.ms === 'number' ? rtt.ms : null;
    $('mp-ping').textContent = ms === null ? '' : ms + ' ms';
    $('mp-ping').className = 'mp-ping' + (ms === null ? '' : ms < 80 ? ' good' : ms < 150 ? ' ok' : ' bad');
    if (connected) { wallet(); cash(); }
    voice(connected, s.voice);
  });
  // Proximity voice (SixM docs/VOICE.md): the microphone shows while the server offers voice. Dim when
  // idle, green while this player is talking, red when muted (voice off, no microphone or an
  // operator's mute); brighter while someone nearby is speaking.
  function voice(connected, v) {
    const mic = $('mp-voice');
    const shown = connected && !!v && typeof v === 'object' && v.available === true;
    mic.hidden = !shown;
    if (!shown) return;
    const muted = v.muted === true || v.mode === 'off' || v.microphone !== true;
    mic.classList.toggle('muted', muted);
    mic.classList.toggle('talking', !muted && v.talking === true);
    mic.classList.toggle('hearing', Array.isArray(v.speaking) && v.speaking.length > 0);
    mic.title = muted ? (v.muted === true ? 'Muted by the server' : 'Voice off') :
      v.mode === 'open' ? 'Open microphone' : 'Push to talk';
  }
  msix.on('online.rank.changed', () => cash());
  clock();
  setInterval(clock, 1000);
  setInterval(cash, 15000);
  setInterval(wallet, 1000);
})();
