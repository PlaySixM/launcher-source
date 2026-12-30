// SixM player list (Z). online.players.list gives the server's name, capacity and every player with the
// round trip their own client reports, their voice state and, for server operators, their role. Everything shown is untrusted (textContent).
(() => {
  const S = window.SixMPlayers;
  const rowsEl = document.getElementById('rows'), empty = document.getElementById('empty');
  const server = document.getElementById('server'), count = document.getElementById('count');
  const NS = 'http://www.w3.org/2000/svg';
  const MIC = 'M12 3a3 3 0 0 0-3 3v6a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3zM6 11a6 6 0 0 0 12 0M12 17v4M9 21h6';
  const icon = (kind) => {
    const svg = document.createElementNS(NS, 'svg');
    svg.setAttribute('viewBox', '0 0 24 24');
    svg.setAttribute('class', 'pl-mic ' + kind);
    svg.setAttribute('aria-hidden', 'true');
    const path = document.createElementNS(NS, 'path');
    path.setAttribute('d', MIC);
    svg.append(path);
    if (kind === 'mic-off') {
      const slash = document.createElementNS(NS, 'path');
      slash.setAttribute('d', 'M4 4l16 16');
      slash.setAttribute('class', 'slash');
      svg.append(slash);
    }
    return svg;
  };
  const signal = (n) => {
    const s = document.createElement('span');
    s.className = 'pl-bars b' + n;
    for (let i = 1; i <= 4; i++) { const b = document.createElement('i'); if (i <= n) b.className = 'on'; s.append(b); }
    return s;
  };
  function render(list) {
    if (!list || typeof list !== 'object' || !Array.isArray(list.players)) return;
    const rows = list.players.slice(0, 64).map(S.row).filter(Boolean);
    server.textContent = String(list.server || 'SixM Online').slice(0, 48).toUpperCase();
    const cap = Number.isInteger(list.capacity) && list.capacity > 0 ? '/' + list.capacity : '';
    count.textContent = rows.length + cap;
    empty.hidden = rows.length > 0;
    rowsEl.replaceChildren(...rows.map((r) => {
      const li = document.createElement('li');
      if (r.me) li.className = 'me';
      const name = document.createElement('span');
      name.className = 'pl-name';
      name.textContent = r.name;
      if (r.role) { const tag = document.createElement('b'); tag.className = 'pl-role ' + r.role.key; tag.textContent = r.role.tag; tag.title = r.role.label; name.append(' ', tag); }
      if (r.me) { const you = document.createElement('em'); you.textContent = 'YOU'; name.append(' ', you); }
      const ping = document.createElement('span');
      ping.className = 'pl-ping';
      ping.textContent = r.pingText;
      const mic = icon(r.voice.icon);
      const voiceCell = document.createElement('span');
      voiceCell.className = 'pl-voice';
      voiceCell.title = r.voice.label;
      voiceCell.append(mic);
      li.title = r.name + (r.role ? ' · ' + r.role.label : '') + ' · ' + r.pingText + ' · ' + r.voice.label;
      li.append(name, ping, signal(r.bars), voiceCell);
      return li;
    }));
  }
  async function refresh() {
    try { render(await msix.request('online.players.list')); }
    catch { empty.hidden = rowsEl.children.length > 0; empty.textContent = 'Player list unavailable on this server'; }
  }
  refresh();
  setInterval(refresh, 1000); // the view lives 4 s: talking icons and pings stay current while it shows
})();
