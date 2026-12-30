// SixM lobby chat (Y opens it; Enter sends). Messages come from the server as online.chat; the list of players is refreshed
// while the page is open. Everything shown is untrusted text (textContent only).
// Lines starting with / are commands (/help): the server answers only you, as an online.chat "reply";
// "notice" is a server announcement. Server operators carry a role, shown as a tag before the name.
//
// The game makes a new page each time the chat opens, so the page starts by asking the game client for this
// session's chat (sixm.chat.history, 0.2.41): the last 100 lines and your last sent messages. Page Up / Page Down,
// the mouse wheel, Shift+Up / Shift+Down and Ctrl+Home / Ctrl+End scroll it; Up / Down recall what you sent.
// Rules (scrolling, following new lines, recall) are in chat-model.js.
(() => {
  const M = window.SixMChat;
  const log = document.getElementById('log'), input = document.getElementById('input');
  const count = document.getElementById('count'), more = document.getElementById('more');
  const follow = M.createFollow();
  let recall = M.createRecall([]);

  const render = (d, bad) => {
    const l = M.line(d);
    const li = document.createElement('li');
    if (bad) li.className = 'bad';
    else if (l.kind) li.className = l.kind;
    if (l.earlier) li.classList.add('earlier');
    if (l.tag) { const t = document.createElement('span'); t.className = 'tag ' + l.role; t.textContent = l.tag; li.append(t, ' '); }
    if (!bad) { const b = document.createElement('b'); b.textContent = l.from + ': '; li.append(b); }
    li.append(l.text);
    return li;
  };
  const box = () => ({
    top: log.scrollTop, height: log.scrollHeight, view: log.clientHeight,
    line: parseFloat(getComputedStyle(log).fontSize) * 1.5 || 20,
  });
  const showMore = () => {
    const text = M.indicator(follow);
    more.hidden = !text;
    more.textContent = text ? '▼ ' + text : '';
  };
  const toBottom = () => {
    log.scrollTop = log.scrollHeight;
    M.scrolled(follow, true);
    showMore();
    // Again once the new line is laid out and painted (wrapping can make it taller than measured now).
    requestAnimationFrame(() => { if (follow.pinned) log.scrollTop = log.scrollHeight; });
  };
  const trim = () => {
    // The oldest lines go; while the player reads older ones the view must not jump by the height that went.
    let removed = 0;
    while (log.children.length > M.MAX_LINES) { removed += log.firstChild.offsetHeight; log.firstChild.remove(); }
    if (removed && !follow.pinned) log.scrollTop = Math.max(0, log.scrollTop - removed);
  };
  const add = (d, bad) => {
    log.append(render(d, bad));
    trim();
    if (M.arrived(follow) || bad) toBottom(); // your own error always shows
    else showMore();
  };

  msix.on('online.chat', (d) => { if (d && typeof d === 'object') add(d, false); });
  // The client answers in order with the events it sends this page: every line shown so far is in the answer, and
  // every later one arrives after it. So the answer replaces the box.
  (async () => {
    try {
      const h = M.history(await msix.request('sixm.chat.history'));
      if (!h) return;
      log.replaceChildren(...h.lines.map((d) => render(d, false)));
      recall = M.createRecall(h.sent);
      toBottom();
    } catch { /* an older game client: new lines only */ }
  })();

  log.addEventListener('scroll', () => { M.moved(follow, box()); showMore(); }, { passive: true });
  // The view covers the screen: the wheel scrolls the chat wherever the pointer is.
  window.addEventListener('wheel', (e) => {
    if (log.contains(e.target)) return; // the box scrolls itself
    const b = box();
    log.scrollTop += e.deltaMode === 1 ? e.deltaY * b.line : e.deltaMode === 2 ? e.deltaY * b.view : e.deltaY;
  }, { passive: true });
  more.addEventListener('click', () => { toBottom(); input.focus(); });

  // The server's player list arrives as text ("a\nb"), an array, or an object carrying either: count the names.
  const namesOf = (r) => {
    if (typeof r === 'string') return r.split('\n').filter(Boolean);
    if (Array.isArray(r)) return r.map((p) => (p && typeof p === 'object' ? p.name : p)).filter(Boolean);
    if (r && typeof r === 'object') return namesOf(r.players ?? r.text ?? r.result ?? '');
    return [];
  };
  async function refresh() {
    try {
      const n = namesOf(await msix.request('online.players')).length;
      count.textContent = n + ' ONLINE';
    } catch { /* keeps the last count */ }
  }
  // GTA-style: Enter sends and closes the box (an empty box just closes); Escape closes.
  input.addEventListener('keydown', async (e) => {
    if (e.key === 'Escape') { e.preventDefault(); msix.ui.close(); return; }
    const action = M.scrollAction(e.key, { shift: e.shiftKey, ctrl: e.ctrlKey, alt: e.altKey });
    if (action) {
      e.preventDefault();
      log.scrollTop = M.scrollTarget(action, box());
      return;
    }
    if ((e.key === 'ArrowUp' || e.key === 'ArrowDown') && !e.ctrlKey && !e.altKey) {
      e.preventDefault();
      const text = e.key === 'ArrowUp' ? M.older(recall, input.value) : M.newer(recall);
      if (text !== null) { input.value = text; input.setSelectionRange(text.length, text.length); }
      return;
    }
    if (e.key !== 'Enter') return;
    e.preventDefault();
    const text = input.value.trim();
    input.value = '';
    if (!text) { msix.ui.close(); return; }
    M.remember(recall, text);
    try { await msix.request('online.chat.send', { text }); msix.ui.close(); }
    catch (err) { add({ text: String((err && (err.message || err.code)) || 'Not sent').replace(/^[a-z-]+: /, '') }, true); }
  });
  refresh();
  setInterval(refresh, 5000);
  input.focus();
  window.addEventListener('focus', () => { input.focus(); refresh(); });
})();
