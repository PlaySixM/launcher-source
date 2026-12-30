/* MSix UI kit: small DOM helpers and keyboard/controller navigation for MSix UI resources.
 *
 * Classic script that defines the global `mx` (load it before your own scripts, after
 * /_msix/msix-ui.js if you use the bridge). Works in a normal browser too.
 *
 *   mx.h(tag, attrs, ...children)   element builder; strings are text, never HTML
 *   mx.icon(name)                   SVG icon from kit/icons.js (or mx.addIcons)
 *   mx.money(n) / mx.describe(err)  formatting
 *   mx.status(text, kind)           writes the footer status line (#status)
 *   mx.segmented / stepper / meter / keyHints / toast   small components
 *   mx.onEscape(fn) / mx.onPage(fn) Esc (B on a pad; Backspace outside a text field, which closes the page when no
 *                                  handler takes it) and PageUp/PageDown (LT/RT) handlers
 *   mx.preserveFocus(fn)            re-render without losing keyboard focus
 *
 * Navigation: arrow keys (a pad's D-pad) move focus to the nearest control in that direction,
 * Enter/Space activate, Tab and Shift+Tab work as usual (LB/RB). Text fields keep their own
 * arrows until the caret reaches an edge; selects change value with Left/Right; range
 * sliders and steppers change value with Left/Right. Elements inside [data-mx-modal] trap
 * focus while it is shown. Add data-mx-arrows="native" to opt an element out.
 */
(function (global) {
  'use strict';
  if (global.mx && global.mx.version) return;

  const SVG_NS = 'http://www.w3.org/2000/svg';
  const icons = Object.create(null);

  // ---- elements ---------------------------------------------------------------------------
  function append(el, children) {
    for (const c of children.flat(Infinity)) {
      if (c === null || c === undefined || c === false || c === true) continue;
      el.append(c instanceof Node ? c : String(c));
    }
  }
  /** Creates an element. attrs: on<event> handlers, class, style (string or object),
   *  icon (prepends mx.icon(name)), anything else becomes an attribute (true = present). */
  function h(tag, attrs, ...children) {
    const el = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v === false || v === null || v === undefined) continue;
      if (k.startsWith('on') && typeof v === 'function') el.addEventListener(k.slice(2), v);
      else if (k === 'class') el.className = v;
      else if (k === 'style' && typeof v === 'object') Object.assign(el.style, v);
      else if (k === 'icon') el.prepend(icon(v));
      else el.setAttribute(k, v === true ? '' : v);
    }
    append(el, children);
    return el;
  }
  const $ = (sel, root) => (root || document).querySelector(sel);
  const $$ = (sel, root) => Array.from((root || document).querySelectorAll(sel));

  function icon(name, extraClass) {
    const svg = document.createElementNS(SVG_NS, 'svg');
    svg.setAttribute('viewBox', '0 0 24 24');
    svg.setAttribute('class', 'mx-icon' + (extraClass ? ' ' + extraClass : ''));
    svg.setAttribute('aria-hidden', 'true');
    svg.setAttribute('focusable', 'false');
    for (const d of icons[name] || icons.dot || []) {
      const p = document.createElementNS(SVG_NS, 'path');
      p.setAttribute('d', d);
      svg.append(p);
    }
    return svg;
  }
  /** Registers icons: { name: 'path data' | ['path', 'path'] } on a 24x24 grid, stroked. */
  function addIcons(map) {
    for (const [name, d] of Object.entries(map)) icons[name] = Array.isArray(d) ? d : [d];
  }
  /** Adds an icon to every element with data-icon="name" under root (once). */
  function hydrate(root) {
    for (const el of $$('[data-icon]', root)) {
      if (el.querySelector(':scope > svg.mx-icon')) continue;
      el.prepend(icon(el.getAttribute('data-icon')));
    }
    for (const r of $$('input.mx-range', root)) syncRange(r);
  }

  // ---- formatting -------------------------------------------------------------------------
  const money = (n, currency) => {
    const v = Number(n) || 0;
    const s = Math.abs(v).toLocaleString('en-US', { maximumFractionDigits: 2 });
    return (v < 0 ? '−' : '') + (!currency || currency === 'USD' ? '$' : currency + ' ') + s;
  };
  const describe = (e) => (e && e.code ? e.message + ' (' + e.code + ')' : String(e && e.message ? e.message : e));
  const titleCase = (s) => String(s || '').replace(/[_-]+/g, ' ').replace(/^./, (c) => c.toUpperCase());

  /** Footer status line. kind: '' | 'good' | 'bad' | 'warn'. */
  function status(text, kind, target) {
    const el = typeof target === 'string' ? $(target) : target || $('#status');
    if (!el) return;
    const ico = { good: 'check-circle', bad: 'alert', warn: 'alert' }[kind];
    el.className = 'mx-status ' + (kind || '');
    el.replaceChildren(...(text ? [ico ? icon(ico) : null, h('span', { class: 'mx-ellipsis' }, text)].filter(Boolean) : []));
    el.title = text || '';
  }

  // ---- components -------------------------------------------------------------------------
  /** One-of-a-few control. options: [{ value, label, icon }]. Returns the element. */
  function segmented(options, value, onChange, attrs) {
    return h('div', Object.assign({ class: 'mx-seg', role: 'group' }, attrs || {}),
      ...options.map((o) => h('button', {
        type: 'button', 'data-key': (attrs && attrs['data-key'] ? attrs['data-key'] + ':' : 'seg:') + o.value,
        'aria-pressed': String(o.value === value), icon: o.icon, onclick: () => { if (o.value !== value) onChange(o.value); },
      }, o.label)));
  }

  /** Numeric stepper. Returns the element; its input has the given id. Left/Right step. */
  function stepper({ id, value = 1, min = 1, max = 999, label, onChange }) {
    const input = h('input', { id, type: 'number', inputmode: 'numeric', min, max, value, 'aria-label': label || 'Quantity' });
    const clamp = (n) => Math.max(min, Math.min(max, Math.round(Number(n) || min)));
    const set = (n) => { input.value = clamp(n); sync(); if (onChange) onChange(Number(input.value)); };
    const dec = h('button', { type: 'button', tabindex: '-1', 'aria-label': 'Less', icon: 'minus', onclick: () => set(Number(input.value) - 1) });
    const inc = h('button', { type: 'button', tabindex: '-1', 'aria-label': 'More', icon: 'plus', onclick: () => set(Number(input.value) + 1) });
    const sync = () => { dec.disabled = Number(input.value) <= min; inc.disabled = Number(input.value) >= max; };
    input.addEventListener('change', () => set(input.value));
    input.addEventListener('input', sync);
    // Returns false at the end of the range, so Left/Right can move focus on from there.
    input.mxStep = (d) => { const before = Number(input.value); set(before + d); return Number(input.value) !== before; };
    sync();
    return h('div', { class: 'mx-stepper' }, dec, input, inc);
  }

  function meter(value, max, kind) {
    const fill = h('span');
    const el = h('div', { class: 'mx-meter' + (kind ? ' ' + kind : ''), role: 'meter', 'aria-valuemin': 0 }, fill);
    setMeter(el, value, max);
    return el;
  }
  function setMeter(el, value, max) {
    const pct = max > 0 ? Math.max(0, Math.min(100, (value / max) * 100)) : 0;
    el.firstElementChild.style.width = pct + '%';
    el.setAttribute('aria-valuenow', String(value));
    el.setAttribute('aria-valuemax', String(max));
  }

  /** Range input fill (the track left of the thumb uses --mx-fill). */
  function syncRange(r) {
    const min = Number(r.min || 0), max = Number(r.max || 100);
    r.style.setProperty('--mx-fill', (max > min ? ((Number(r.value) - min) / (max - min)) * 100 : 0) + '%');
  }

  /** Footer key hints: [['Esc', 'Close'], ['PgUp/PgDn', 'Category']]. */
  function keyHints(list) {
    return h('div', { class: 'mx-hints', 'aria-hidden': 'true' }, ...list.map(([keys, label]) =>
      h('span', { class: 'mx-hint' }, ...String(keys).split(' ').map((k) => h('span', { class: 'mx-kbd' }, k)),
        h('span', { class: 'mx-hint-label' }, label))));
  }

  /** Toast into a container. n: { kind: info|success|warning|error, title, text }. */
  const TOAST_ICON = { info: 'info', success: 'check-circle', warning: 'alert', error: 'x-circle' };
  function toast(container, n, opts) {
    const o = Object.assign({ timeout: 6000, max: 5 }, opts || {});
    const kind = Object.prototype.hasOwnProperty.call(TOAST_ICON, n.kind) ? n.kind : 'info';
    const timer = h('div', { class: 'mx-toast-timer' });
    timer.style.animationDuration = o.timeout + 'ms';
    const el = h('div', { class: 'mx-toast ' + kind, role: 'status' },
      h('div', { class: 'mx-toast-icon' }, icon(n.icon && icons[n.icon] ? n.icon : TOAST_ICON[kind])),
      h('div', {}, h('div', { class: 'mx-toast-title' }, n.title || ''), n.text ? h('div', { class: 'mx-toast-text' }, n.text) : null),
      timer);
    container.prepend(el);
    while (container.children.length > o.max) container.lastElementChild.remove();
    setTimeout(() => { el.classList.add('leaving'); setTimeout(() => el.remove(), 260); }, o.timeout);
    return el;
  }

  // ---- focus ------------------------------------------------------------------------------
  // A control that had focus but could not take it back yet (e.g. disabled while busy).
  let pendingFocus = null;
  function selectorFor(el) {
    if (el.dataset && el.dataset.key) return '[data-key="' + CSS.escape(el.dataset.key) + '"]';
    if (el.id) return '#' + CSS.escape(el.id);
    return null;
  }
  /** Runs fn (a re-render) and puts focus back on the element with the same data-key or id.
   *  If that element is disabled or hidden for now (a busy state), focus returns to it on a
   *  later re-render, unless the user has focused something else meanwhile. */
  function preserveFocus(fn) {
    const a = document.activeElement;
    const had = a && a !== document.body ? selectorFor(a) : null;
    const r = fn();
    const now = document.activeElement;
    const lost = !now || now === document.body || !now.isConnected || !isFocusable(now) || now.closest('[hidden]');
    const want = had || pendingFocus;
    if (want && lost) {
      const n = document.querySelector(want);
      if (n && isFocusable(n) && !n.closest('[hidden]')) { n.focus({ preventScroll: true }); pendingFocus = null; }
      else pendingFocus = want;
    } else if (!lost) {
      pendingFocus = null;
    }
    return r;
  }
  document.addEventListener('focusin', (e) => { if (e.target !== document.body) pendingFocus = null; });

  const FOCUSABLE = 'button, a[href], input:not([type=hidden]), select, textarea, [tabindex]';
  function isFocusable(el) {
    if (el.disabled || el.tabIndex < 0 || el.closest('[inert]')) return false;
    const r = el.getBoundingClientRect();
    if (r.width === 0 && r.height === 0) return false;
    return getComputedStyle(el).visibility !== 'hidden';
  }
  function navScope() {
    const modals = $$('[data-mx-modal]').filter((m) => !m.hidden && m.getClientRects().length > 0);
    return modals[modals.length - 1] || document.body;
  }
  function candidates(scope) { return $$(FOCUSABLE, scope).filter(isFocusable); }

  function focusEl(el) {
    el.focus({ preventScroll: true });
    el.scrollIntoView({ block: 'nearest', inline: 'nearest' });
  }
  function firstIn(scope) {
    const list = candidates(scope);
    return list.find((e) => e.matches('[data-mx-autofocus]')) || list.find((e) => e.matches('[aria-selected=true], [aria-pressed=true]')) || list[0];
  }

  /** Moves focus to the nearest focusable element in a direction. Returns true if it moved. */
  function move(dir) {
    const scope = navScope();
    const from = document.activeElement;
    if (!from || from === document.body || !scope.contains(from)) {
      const f = firstIn(scope);
      if (f) { focusEl(f); return true; }
      return false;
    }
    const a = from.getBoundingClientRect();
    const horizontal = dir === 'left' || dir === 'right';
    let best = null, bestScore = Infinity;
    for (const el of candidates(scope)) {
      if (el === from || el.contains(from) || from.contains(el)) continue;
      const b = el.getBoundingClientRect();
      let gap; // distance along the direction of travel; negative = not ahead
      if (dir === 'down') gap = b.top - a.bottom;
      else if (dir === 'up') gap = a.top - b.bottom;
      else if (dir === 'right') gap = b.left - a.right;
      else gap = a.left - b.right;
      // Allow a little overlap (neighbours of different heights), but the centre must be ahead.
      const ahead = dir === 'down' ? b.top + b.height / 2 > a.bottom - 2 && b.top > a.top + 1
        : dir === 'up' ? b.top + b.height / 2 < a.top + 2 && b.bottom < a.bottom - 1
        : dir === 'right' ? b.left + b.width / 2 > a.right - 2 && b.left > a.left + 1
        : b.left + b.width / 2 < a.left + 2 && b.right < a.right - 1;
      if (!ahead) continue;
      const [a0, a1, b0, b1] = horizontal ? [a.top, a.bottom, b.top, b.bottom] : [a.left, a.right, b.left, b.right];
      const overlap = Math.min(a1, b1) - Math.max(a0, b0);
      const offAxis = overlap > 0 ? 0 : -overlap; // distance between the two spans across the travel
      const centre = Math.abs((a0 + a1) / 2 - (b0 + b1) / 2);
      const score = Math.max(0, gap) + offAxis * 3 + centre * 0.15 + (offAxis > 0 ? 40 : 0);
      if (score < bestScore) { bestScore = score; best = el; }
    }
    if (best) { focusEl(best); return true; }
    return false;
  }

  function isTextField(el) {
    if (!el) return false;
    if (el.tagName === 'TEXTAREA' || el.isContentEditable) return true;
    return el.tagName === 'INPUT' && /^(text|search|email|password|url|tel|number|)$/.test(el.type);
  }
  // True when the focused element should keep this arrow key for itself.
  function keepsArrow(el, key) {
    if (el.closest('[data-mx-arrows=native]')) return true;
    if (el.tagName === 'TEXTAREA' || el.isContentEditable) return true;
    if (el.tagName !== 'INPUT') return false;
    if (el.type === 'range') return key === 'ArrowLeft' || key === 'ArrowRight';
    if (!isTextField(el) || key === 'ArrowUp' || key === 'ArrowDown') return false;
    let start = null, end = null;
    try { start = el.selectionStart; end = el.selectionEnd; } catch { /* number inputs */ }
    if (start === null) return false; // number: Left/Right navigate (or step, in a stepper)
    if (key === 'ArrowLeft') return !(start === 0 && end === 0);
    return !(start === el.value.length && end === el.value.length);
  }

  const escapeHandlers = [];
  const pageHandlers = [];
  /** Esc / pad B. The most recently added handler runs first; return false to pass it on.
   *  Returns a function that removes the handler. */
  function onEscape(fn) { escapeHandlers.push(fn); return () => { const i = escapeHandlers.indexOf(fn); if (i >= 0) escapeHandlers.splice(i, 1); }; }
  /** PageUp/PageDown (pad LT/RT): fn(-1 | +1). Not called while typing in a text field. */
  function onPage(fn) { pageHandlers.push(fn); return () => { const i = pageHandlers.indexOf(fn); if (i >= 0) pageHandlers.splice(i, 1); }; }

  const DIRS = { ArrowUp: 'up', ArrowDown: 'down', ArrowLeft: 'left', ArrowRight: 'right' };
  global.addEventListener('keydown', (e) => {
    if (e.defaultPrevented || e.altKey || e.ctrlKey || e.metaKey) return;
    const el = document.activeElement && document.activeElement !== document.body ? document.activeElement : null;
    const dir = DIRS[e.key];
    if (dir && !e.shiftKey) {
      if (el && el.tagName === 'SELECT' && (dir === 'left' || dir === 'right')) {
        const i = el.selectedIndex + (dir === 'right' ? 1 : -1);
        if (i >= 0 && i < el.options.length) {
          el.selectedIndex = i;
          el.dispatchEvent(new Event('input', { bubbles: true }));
          el.dispatchEvent(new Event('change', { bubbles: true }));
        }
        e.preventDefault();
        return;
      }
      if (el && el.tagName === 'INPUT' && el.mxStep && (dir === 'left' || dir === 'right') && el.mxStep(dir === 'right' ? 1 : -1)) {
        e.preventDefault();
        return;
      }
      if (el && keepsArrow(el, e.key)) return;
      if (move(dir)) e.preventDefault();
      return;
    }
    // Number fields have no use for PageUp/PageDown, so they do not block LT/RT.
    if ((e.key === 'PageUp' || e.key === 'PageDown') && pageHandlers.length && !(isTextField(el) && el.type !== 'number')) {
      pageHandlers[pageHandlers.length - 1](e.key === 'PageUp' ? -1 : 1);
      e.preventDefault();
      return;
    }
    if (e.key === 'Escape') {
      for (let i = escapeHandlers.length - 1; i >= 0; i--) {
        if (escapeHandlers[i](e) !== false) { e.preventDefault(); return; }
      }
      return;
    }
    // Backspace outside a text field is Back, as in GTA Online's menus: the Esc handlers first (a page's own step
    // back), else the page closes. In game the key never reaches the game (Larp's map), see SixM overlay_input.hpp.
    if (e.key === 'Backspace' && !e.shiftKey && !isTextField(el)) {
      e.preventDefault();
      for (let i = escapeHandlers.length - 1; i >= 0; i--) {
        if (escapeHandlers[i](e) !== false) return;
      }
      close();
      return;
    }
    if (e.key === 'Tab') {
      const scope = navScope();
      if (scope === document.body) return;
      const list = candidates(scope);
      if (!list.length) return;
      const i = list.indexOf(el);
      const next = e.shiftKey ? (i <= 0 ? list[list.length - 1] : list[i - 1]) : (i < 0 || i === list.length - 1 ? list[0] : list[i + 1]);
      focusEl(next);
      e.preventDefault();
    }
  });

  document.addEventListener('input', (e) => {
    if (e.target && e.target.classList && e.target.classList.contains('mx-range')) syncRange(e.target);
  });
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', () => hydrate(document));
  else hydrate(document);

  /** Closes the page through the bridge (when hosted). */
  function close() { if (global.msix && global.msix.ui) global.msix.ui.close().catch(() => {}); }

  global.mx = Object.freeze({
    version: '1.0.0',
    h, $, $$, icon, addIcons, hydrate, money, describe, titleCase, status,
    segmented, stepper, meter, setMeter, syncRange, keyHints, toast,
    preserveFocus, move, focusFirst: (scope) => { const f = firstIn(scope || navScope()); if (f) focusEl(f); return f; },
    onEscape, onPage, isTextField, close,
  });
})(typeof window !== 'undefined' ? window : globalThis);
