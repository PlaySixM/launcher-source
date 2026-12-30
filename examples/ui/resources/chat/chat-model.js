// SixM lobby chat: the parts of the page that are rules, not drawing (0.2.41). Plain functions and small state
// objects, no DOM (also run by the headless test examples/ui/tests/chat-model.test.mjs under Node).
//   * keys: which key scrolls the history and how far; Up / Down recall your sent messages.
//   * follow: whether new lines keep the view at the bottom (not while you read older ones), and how many arrived since.
//   * recall: the input's history of sent messages, like a shell's.
//   * lines: what a chat line shows (sender, operator tag, kind).
(function (root) {
  const MAX_LINES = 100; // the client keeps the same number (shared/chat_history.hpp)
  const MAX_SENT = 30;
  const has = (o, k) => Object.prototype.hasOwnProperty.call(o, k);

  // ---- scrolling ----
  // Page Up / Page Down (a pad's triggers send them too) move most of a box; Shift+Up / Shift+Down one line;
  // Ctrl+Home / Ctrl+End to the oldest / newest. Plain Up / Down belong to the input (recall), Home / End to its caret.
  function scrollAction(key, mods) {
    const m = mods || {};
    if (m.alt) return null;
    if (key === 'PageUp') return { by: 'page', n: -1 };
    if (key === 'PageDown') return { by: 'page', n: 1 };
    if (m.shift && key === 'ArrowUp') return { by: 'line', n: -1 };
    if (m.shift && key === 'ArrowDown') return { by: 'line', n: 1 };
    if (m.ctrl && key === 'Home') return { by: 'top' };
    if (m.ctrl && key === 'End') return { by: 'bottom' };
    return null;
  }
  // The new scrollTop for an action on a box: top (scrollTop), height (scrollHeight), view (clientHeight), line (px).
  function scrollTarget(action, box) {
    const max = Math.max(0, box.height - box.view);
    let t = box.top;
    if (action.by === 'top') t = 0;
    else if (action.by === 'bottom') t = max;
    else if (action.by === 'line') t += action.n * box.line;
    else if (action.by === 'page') t += action.n * Math.max(box.line, box.view - box.line); // one line stays in view
    return Math.min(max, Math.max(0, Math.round(t)));
  }
  // At the bottom, give or take a few pixels (fractional scroll positions on scaled displays).
  function atBottom(box, slack) {
    return box.height - box.view - box.top <= (slack === undefined ? 4 : slack);
  }

  // ---- following new lines ----
  function createFollow() { return { pinned: true, unread: 0, top: 0 }; }
  // Following on (true) or off (false): at the bottom it follows new lines again and the count is cleared.
  function scrolled(f, bottom) {
    f.pinned = !!bottom;
    if (f.pinned) f.unread = 0;
  }
  // The box's scroll event. Back at the bottom: following again. Moved up (the wheel, a key, the scroll bar): the
  // player reads older lines. A box that is not at the bottom only because its lines grew (the page's own scroll
  // went down, or the layout changed) keeps following.
  function moved(f, box) {
    if (atBottom(box)) scrolled(f, true);
    else if (box.top < f.top) scrolled(f, false);
    f.top = box.top;
  }
  // A new line arrived: true when the view should move to it (it was at the bottom). Otherwise it stays where the
  // player is reading and the line is counted.
  function arrived(f) {
    if (f.pinned) return true;
    f.unread += 1;
    return false;
  }
  // The small note over the bottom of the box while scrolled up: '' at the bottom.
  function indicator(f) {
    if (f.pinned) return '';
    if (f.unread === 1) return '1 new message';
    if (f.unread > 1) return (f.unread > 99 ? '99+' : String(f.unread)) + ' new messages';
    return 'Scrolled up';
  }

  // ---- recalling sent messages (Up / Down in the input) ----
  function createRecall(sent) {
    const list = Array.isArray(sent) ? sent.filter((s) => typeof s === 'string' && s.trim()).slice(-MAX_SENT) : [];
    return { list, at: list.length, draft: '' };
  }
  function remember(r, text) {
    const t = String(text || '').trim();
    if (t && r.list[r.list.length - 1] !== t) r.list.push(t);
    while (r.list.length > MAX_SENT) r.list.shift();
    r.at = r.list.length;
    r.draft = '';
  }
  // Up: the message before (what was typed is kept as the draft); null when there is none.
  function older(r, current) {
    if (!r.list.length || r.at === 0) return null;
    if (r.at === r.list.length) r.draft = String(current || '');
    r.at -= 1;
    return r.list[r.at];
  }
  // Down: the message after, then back to the draft; null when already there.
  function newer(r) {
    if (r.at >= r.list.length) return null;
    r.at += 1;
    return r.at === r.list.length ? r.draft : r.list[r.at];
  }

  // ---- lines ----
  const ROLE = { owner: 'HOST', admin: 'ADMIN', developer: 'DEV', moderator: 'MOD', viewer: 'STAFF' };
  const KIND = { notice: 'notice', reply: 'reply' };
  // What a line shows: {from, text, tag, role, kind, earlier}. Untrusted text: the page sets it as textContent only.
  function line(d) {
    const o = d && typeof d === 'object' ? d : {};
    const role = typeof o.role === 'string' && has(ROLE, o.role) ? o.role : '';
    const kind = typeof o.kind === 'string' && has(KIND, o.kind) ? KIND[o.kind] : '';
    return {
      from: typeof o.from === 'string' && o.from ? o.from : 'A player',
      text: o.text === undefined || o.text === null ? '' : String(o.text),
      tag: role ? ROLE[role] : '',
      role,
      kind,
      earlier: o.earlier === true,
    };
  }
  // The answer to sixm.chat.history, checked: at most MAX_LINES lines (the newest) and the sent messages.
  function history(r) {
    const lines = r && Array.isArray(r.lines) ? r.lines.filter((l) => l && typeof l === 'object' && l.text !== undefined) : null;
    if (!lines) return null;
    return { lines: lines.slice(-MAX_LINES), sent: r && Array.isArray(r.sent) ? r.sent : [] };
  }

  const api = {
    MAX_LINES, MAX_SENT, scrollAction, scrollTarget, atBottom,
    createFollow, scrolled, moved, arrived, indicator,
    createRecall, remember, older, newer, line, history,
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.SixMChat = api;
})(typeof globalThis !== 'undefined' ? globalThis : this);
