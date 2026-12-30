// Characters: select, create and edit appearance, saved outfits/profiles, starting job.
// Everything goes through the character service's script functions (msix.script.call), as
// a real resource would; the demo answers them with a synthetic mock server. Ranges come
// from characters.capabilities and are never hard-coded. Colours shown for skin, eyes and
// hair are a synthetic display palette: the service only stores indices.
'use strict';
const { h, $ } = mx;
const fmt = mx.money, setStatus = mx.status, describe = mx.describe;

const store = msix.createStore({
  caps: null, account: null, characters: [], max: 3,
  mode: 'select',              // select | create | edit | jobs
  editing: null,               // character id when editing
  draft: null,                 // appearance being edited
  tab: 'heritage', outfits: [], profiles: [], jobs: [], job: null, confirmRetire: null,
});

// ---- synthetic display palettes (index -> colour) -----------------------------------------
const lerp = (a, b, t) => Math.round(a + (b - a) * t);
const skinColor = (i, n) => { const t = n > 1 ? i / (n - 1) : 0; return `rgb(${lerp(246, 74, t)},${lerp(214, 46, t)},${lerp(190, 32, t)})`; };
const EYES = ['#5b3a1e', '#7a5230', '#3c6e47', '#5f8a4e', '#3d6fa8', '#7fa7d1', '#7c7f86', '#a07a3f', '#4a4a4a', '#8a5aa8'];
const HAIR = ['#14100d', '#2b1b12', '#4a3020', '#6a4e3a', '#8b6a4a', '#b98b57', '#e3c48f', '#f1e2b8', '#9c2f2f', '#c4572b', '#9a9a9a', '#2f3e9c'];
const CLOTH = ['#3b4a63', '#5b3b63', '#3b6352', '#7a3b3b', '#2d2d33', '#c9c9cf', '#a3863b', '#3b5e7a', '#6b4a2e', '#355e3b', '#7a6b8f', '#1f3a5f'];
const pick = (list, i) => list[((i % list.length) + list.length) % list.length];

// ---- appearance helpers ---------------------------------------------------------------------
function defaultAppearance(caps) {
  return {
    schema: 1, archetype: caps.archetypes[0], skin_tone: Math.floor(caps.skin_tones / 3), eye_color: 0,
    hair: { style: 3, color: 1, highlight: 1 },
    facial_hair: { style: 0, color: 1, opacity: 0 },
    face: { shape: { mother: 0, father: 1, mix: 0.5 }, morphs: Object.fromEntries(caps.face_morphs.map((m) => [m, 0])) },
    body: Object.fromEntries(caps.body_parameters.map((b) => [b, 0])),
    clothing: [{ slot: 'top', drawable: 0, texture: 0 }, { slot: 'legs', drawable: 0, texture: 0 }, { slot: 'shoes', drawable: 0, texture: 0 }],
    accessories: [],
  };
}
const clone = (v) => JSON.parse(JSON.stringify(v));
function component(list, slot) { return (list || []).find((c) => c.slot === slot); }
function setComponent(group, slot, drawable, texture) {
  const d = clone(store.get().draft);
  d[group] = (d[group] || []).filter((c) => c.slot !== slot);
  if (drawable !== null) d[group].push({ slot, drawable, texture });
  store.set({ draft: d });
}
function patch(path, value) {
  const d = clone(store.get().draft);
  let o = d;
  for (const k of path.slice(0, -1)) o = o[k] = o[k] || {};
  o[path[path.length - 1]] = value;
  store.set({ draft: d });
}

// ---- preview (SVG built from the appearance; no assets) -------------------------------------
const NS = 'http://www.w3.org/2000/svg';
function s(tag, attrs) { const el = document.createElementNS(NS, tag); for (const [k, v] of Object.entries(attrs)) el.setAttribute(k, v); return el; }
function drawAvatar(a, caps) {
  const svg = $('#avatar');
  if (!a || !caps) return svg.replaceChildren();
  const m = (k) => (a.face && a.face.morphs && a.face.morphs[k]) || 0;
  const b = (k) => (a.body && a.body[k]) || 0;
  const skin = skinColor(a.skin_tone || 0, caps.skin_tones);
  const hairC = pick(HAIR, a.hair ? a.hair.color : 0), highC = pick(HAIR, a.hair ? a.hair.highlight : 0);
  const shape = (a.face && a.face.shape) || { mother: 0, father: 0, mix: 0.5 };
  const scale = 1 + b('height') * 0.08, build = b('build'), shoulders = b('shoulders');
  const headW = 30 + m('cheek_width') * 4 + m('jaw_width') * 3 + ((shape.father - shape.mother) % 5) * shape.mix * 0.6;
  const headH = 38 + m('chin_length') * 4;
  const g = s('g', { transform: `translate(100 ${360 - 340 * scale}) scale(${scale})` });
  const top = component(a.clothing, 'top'), legs = component(a.clothing, 'legs'), shoes = component(a.clothing, 'shoes'), jacket = component(a.clothing, 'jacket');
  const torsoW = 44 + build * 8 + shoulders * 6;
  // legs, shoes
  g.append(s('rect', { x: -22 - build * 3, y: 200, width: 20 + build * 3, height: 110, rx: 8, fill: legs ? pick(CLOTH, legs.drawable + 4 + (legs.texture || 0)) : skin }));
  g.append(s('rect', { x: 2, y: 200, width: 20 + build * 3, height: 110, rx: 8, fill: legs ? pick(CLOTH, legs.drawable + 4 + (legs.texture || 0)) : skin }));
  if (shoes) for (const x of [-26 - build * 3, 0]) g.append(s('rect', { x, y: 302, width: 28 + build * 3, height: 14, rx: 6, fill: pick(CLOTH, shoes.drawable + 7) }));
  // arms and torso
  g.append(s('rect', { x: -torsoW / 2 - 16, y: 96, width: 16, height: 100, rx: 8, fill: skin }));
  g.append(s('rect', { x: torsoW / 2, y: 96, width: 16, height: 100, rx: 8, fill: skin }));
  g.append(s('rect', { x: -torsoW / 2, y: 90, width: torsoW, height: 118, rx: 18, fill: top ? pick(CLOTH, top.drawable + (top.texture || 0)) : skin }));
  if (jacket) {
    const jc = pick(CLOTH, jacket.drawable * 3 + (jacket.texture || 0) + 1);
    g.append(s('path', { d: `M${-torsoW / 2 - 4} 92 h${torsoW / 2 - 6} v118 h${-(torsoW / 2 - 6)} z`, fill: jc }));
    g.append(s('path', { d: `M${torsoW / 2 + 4} 92 h${-(torsoW / 2 - 6)} v118 h${torsoW / 2 - 6} z`, fill: jc }));
  }
  const watch = component(a.accessories, 'watch');
  if (watch) g.append(s('rect', { x: torsoW / 2, y: 178, width: 16, height: 7, fill: pick(['#c0c0c0', '#d4af37', '#222', '#8b5a2b'], watch.drawable) }));
  // neck, head
  g.append(s('rect', { x: -8, y: 76, width: 16, height: 18, fill: skin }));
  g.append(s('ellipse', { cx: 0, cy: 50, rx: headW / 2 + 6, ry: headH / 2 + 6, fill: skin }));
  // facial hair (opacity from the appearance)
  const fh = a.facial_hair || {};
  if (fh.style > 0 && fh.opacity > 0) g.append(s('path', { d: `M${-headW / 2} 52 Q0 ${86 + fh.style * 2} ${headW / 2} 52 Q0 74 ${-headW / 2} 52`, fill: pick(HAIR, fh.color), opacity: fh.opacity }));
  // eyes, brows, nose, mouth
  const eyeR = 3 + m('eye_size') * 1.2, eyeY = 46, eyeX = 9 + m('nose_width') * 1;
  for (const x of [-eyeX, eyeX]) {
    g.append(s('ellipse', { cx: x, cy: eyeY, rx: eyeR + 2, ry: eyeR + 1, fill: '#f4f4f4' }));
    g.append(s('circle', { cx: x, cy: eyeY, r: eyeR, fill: pick(EYES, a.eye_color || 0) }));
    g.append(s('rect', { x: x - 6, y: eyeY - 9 - m('brow_height') * 3, width: 12, height: 2.5, rx: 1, fill: hairC }));
  }
  g.append(s('path', { d: `M0 ${eyeY + 4} l${-2 - m('nose_width') * 2} ${8 + m('nose_length') * 3} h${4 + m('nose_width') * 4}`, stroke: 'rgba(0,0,0,0.25)', fill: 'none', 'stroke-width': 1.5 }));
  g.append(s('path', { d: `M-7 ${66} Q0 ${69 + m('lip_fullness') * 2} 7 66`, stroke: '#8a3b3b', fill: 'none', 'stroke-width': 2 + m('lip_fullness') }));
  // hair: four silhouettes x four lengths, with a highlight streak
  const style = a.hair ? a.hair.style : 0;
  if (style > 0) {
    const len = 18 + Math.floor(style / 4) * 14, w = headW / 2 + 9;
    const shapes = [
      `M${-w} 50 Q${-w} 8 0 8 Q${w} 8 ${w} 50 L${w} ${30 + len} L${w - 6} 40 Q0 22 ${-w + 6} 40 L${-w} ${30 + len} Z`,
      `M${-w} 46 Q${-w + 4} 4 0 10 Q${w - 4} 4 ${w} 46 Q0 18 ${-w} 46 Z`,
      `M${-w} 52 Q${-w - 4} 2 0 6 Q${w + 6} 2 ${w} ${40 + len} Q${w - 8} 30 0 22 Q-16 30 ${-w} 52 Z`,
      `M${-w + 4} 40 Q0 -6 ${w - 4} 40 L${w - 4} 28 Q0 4 ${-w + 4} 28 Z`,
    ];
    const d = shapes[style % 4];
    g.append(s('path', { d, fill: hairC }));
    g.append(s('path', { d: `M${-w / 3} 14 q4 ${len / 2} 2 ${len}`, stroke: highC, 'stroke-width': 4, fill: 'none', opacity: 0.8 }));
  }
  const hat = component(a.accessories, 'hat');
  if (hat) g.append(s('path', { d: `M${-headW / 2 - 12} 26 h${headW + 24} v-6 h-8 q-2 -22 ${-(headW / 2 + 4)} -22 q${-(headW / 2 + 2)} 0 ${-(headW / 2 + 4)} 22 h-8 z`, fill: pick(CLOTH, hat.drawable * 2 + (hat.texture || 0)) }));
  const glasses = component(a.accessories, 'glasses');
  if (glasses) for (const x of [-eyeX, eyeX]) g.append(s('circle', { cx: x, cy: eyeY, r: eyeR + 4, fill: glasses.drawable % 2 ? 'rgba(20,20,20,0.55)' : 'none', stroke: '#222', 'stroke-width': 1.5 }));
  const ear = component(a.accessories, 'earrings');
  if (ear) for (const x of [-headW / 2 - 6, headW / 2 + 6]) g.append(s('circle', { cx: x, cy: 58, r: 2.5, fill: '#d4af37' }));
  svg.replaceChildren(g);
}

// ---- editor tabs ------------------------------------------------------------------------------
const TABS = [['heritage', 'Heritage', 'dna'], ['features', 'Features', 'face'], ['skin', 'Skin & eyes', 'palette'], ['hair', 'Hair', 'scissors'],
              ['body', 'Body', 'body'], ['clothing', 'Clothing', 'shirt'], ['accessories', 'Accessories', 'glasses'], ['profiles', 'Outfits', 'save']];
const pretty = (name) => name.replace(/_/g, ' ').replace(/^./, (c) => c.toUpperCase());

function slider(label, value, min, max, step, onInput) {
  const id = 'sl-' + label.replace(/\W+/g, '-').toLowerCase();
  const out = h('output', { for: id }, Number(value).toFixed(step < 1 ? 2 : 0));
  const input = h('input', { id, class: 'mx-range', type: 'range', min, max, step, value, 'data-key': id });
  input.addEventListener('input', () => { out.textContent = Number(input.value).toFixed(step < 1 ? 2 : 0); onInput(Number(input.value)); });
  mx.syncRange(input);
  return h('div', { class: 'slider' }, h('label', { for: id }, label), input, out);
}
function swatches(label, count, current, color, onPick) {
  const key = label.replace(/\W+/g, '-').toLowerCase();
  return h('div', { class: 'group' }, h('span', { class: 'mx-label' }, label + ' · ' + (current + 1) + '/' + count),
    h('div', { class: 'swatches' }, ...Array.from({ length: count }, (_, i) =>
      h('button', { type: 'button', style: 'background:' + color(i, count), title: label + ' ' + (i + 1), 'data-key': key + ':' + i,
        'aria-label': label + ' ' + (i + 1), 'aria-pressed': i === current ? 'true' : 'false', onclick: () => onPick(i) }))));
}
function components(group) {
  const caps = store.get().caps, d = store.get().draft;
  return h('div', {}, ...Object.entries(caps[group]).map(([slot, lim]) => {
    const cur = component(d[group], slot);
    const draw = h('select', { class: 'mx-select sm', 'aria-label': pretty(slot) + ' item', 'data-key': group + ':' + slot + ':d' },
      h('option', { value: '-1' }, 'None'), ...Array.from({ length: lim.max_drawable + 1 }, (_, i) => h('option', { value: i }, 'Item ' + (i + 1))));
    draw.value = cur ? cur.drawable : -1;
    const tex = h('select', { class: 'mx-select sm', 'aria-label': pretty(slot) + ' variant', disabled: !cur, 'data-key': group + ':' + slot + ':t' },
      ...Array.from({ length: lim.max_texture + 1 }, (_, i) => h('option', { value: i }, 'Variant ' + (i + 1))));
    tex.value = cur ? cur.texture || 0 : 0;
    draw.addEventListener('change', () => setComponent(group, slot, Number(draw.value) < 0 ? null : Number(draw.value), Number(tex.value)));
    tex.addEventListener('change', () => setComponent(group, slot, Number(draw.value), Number(tex.value)));
    return h('div', { class: 'component' }, h('strong', {}, pretty(slot)), draw, tex,
      h('span', { class: 'mx-faint mx-small' }, (lim.max_drawable + 1) + ' items'));
  }));
}
function renderTab() {
  const { caps, draft: d, tab, outfits, mode } = store.get();
  const body = $('#tab-body');
  if (!caps || !d) return body.replaceChildren();
  let content;
  if (tab === 'heritage') {
    const sel = h('select', { id: 'archetype', class: 'mx-select' }, ...caps.archetypes.map((x) => h('option', { value: x }, pretty(x))));
    sel.value = d.archetype;
    sel.addEventListener('change', () => patch(['archetype'], sel.value));
    content = h('div', {},
      h('div', { class: 'mx-field group' }, h('label', { class: 'mx-label', for: 'archetype' }, 'Base body'), sel),
      slider('Mother', d.face.shape.mother, 0, caps.face_shapes - 1, 1, (v) => patch(['face', 'shape', 'mother'], v)),
      slider('Father', d.face.shape.father, 0, caps.face_shapes - 1, 1, (v) => patch(['face', 'shape', 'father'], v)),
      slider('Resemblance', d.face.shape.mix, 0, 1, 0.01, (v) => patch(['face', 'shape', 'mix'], v)));
  } else if (tab === 'features') {
    content = h('div', {}, ...caps.face_morphs.map((name) => slider(pretty(name), d.face.morphs[name] || 0, -1, 1, 0.01, (v) => patch(['face', 'morphs', name], v))));
  } else if (tab === 'skin') {
    content = h('div', {},
      swatches('Skin tone', caps.skin_tones, d.skin_tone, skinColor, (i) => patch(['skin_tone'], i)),
      swatches('Eye colour', caps.eye_colors, d.eye_color, (i) => pick(EYES, i), (i) => patch(['eye_color'], i)));
  } else if (tab === 'hair') {
    content = h('div', {},
      slider('Hair style', d.hair.style, 0, caps.hair_styles - 1, 1, (v) => patch(['hair', 'style'], v)),
      swatches('Hair colour', caps.hair_colors, d.hair.color, (i) => pick(HAIR, i), (i) => patch(['hair', 'color'], i)),
      swatches('Highlight', caps.hair_colors, d.hair.highlight, (i) => pick(HAIR, i), (i) => patch(['hair', 'highlight'], i)),
      slider('Facial hair', d.facial_hair.style, 0, caps.facial_hair_styles - 1, 1, (v) => patch(['facial_hair', 'style'], v)),
      slider('Facial hair density', d.facial_hair.opacity, 0, 1, 0.01, (v) => patch(['facial_hair', 'opacity'], v)),
      swatches('Facial hair colour', caps.hair_colors, d.facial_hair.color, (i) => pick(HAIR, i), (i) => patch(['facial_hair', 'color'], i)));
  } else if (tab === 'body') {
    content = h('div', {}, ...caps.body_parameters.map((name) => slider(pretty(name), d.body[name] || 0, -1, 1, 0.01, (v) => patch(['body', name], v))));
  } else if (tab === 'clothing' || tab === 'accessories') {
    content = components(tab);
  } else {
    const section = (kind, title, help, items, button) => {
      const name = h('input', { id: kind + '-name', class: 'mx-input', maxlength: 32, placeholder: 'Name, e.g. Work', 'aria-label': title + ' name' });
      return h('div', { class: 'set' }, h('span', { class: 'mx-overline' }, title), h('p', { class: 'mx-small mx-faint' }, help),
        h('div', { class: 'mx-list' }, ...items.map((o) => h('div', { class: 'mx-row' },
          h('span', { class: 'mx-row-icon' }, mx.icon(kind === 'outfits' ? 'shirt' : 'user')),
          h('span', { class: 'mx-row-main' }, h('span', { class: 'mx-row-title' }, o.name)),
          h('span', { class: 'mx-row-end' }, h('button', { class: 'mx-btn sm', 'data-key': kind + ':apply:' + o.name, onclick: () => applySet(kind, o.name).catch(() => {}) }, 'Apply'),
            h('button', { class: 'mx-btn sm ghost', 'data-key': kind + ':del:' + o.name, 'aria-label': 'Delete ' + o.name, icon: 'trash', onclick: () => deleteSet(kind, o.name).catch(() => {}) }))))),
        h('div', { class: 'profile-save' }, name, h('button', { class: 'mx-btn', icon: 'save', onclick: () => saveSet(kind, name.value.trim()).catch(() => {}) }, button)));
    };
    content = mode !== 'edit'
      ? h('div', { class: 'mx-empty' }, mx.icon('save'), 'Create the character first; outfits and profiles belong to a character.')
      : h('div', {},
        section('outfits', 'Outfits', 'Clothing and accessories (up to 8). Applying one keeps face, hair and body.', outfits, 'Save outfit'),
        section('profiles', 'Appearance profiles (demo only)', 'The whole look: face, hair, body and clothes. Not part of the character service yet; the demo server keeps these.', store.get().profiles, 'Save profile'));
  }
  body.replaceChildren(content);
}

let shownMode = null;
function render() {
  mx.preserveFocus(renderNow);
  // A new view hides the control that had focus: start keyboard and pad users on the new view.
  const mode = store.get().mode;
  if (mode !== shownMode) {
    const prev = shownMode;
    shownMode = mode;
    const a = document.activeElement;
    if (prev !== null && (!a || a === document.body || a.closest('[hidden]'))) {
      const view = mode === 'jobs' ? '#jobs-view' : mode === 'select' ? '#select-view' : '#edit-view';
      mx.focusFirst($(view));
    }
  }
}
function renderNow() {
  const st = store.get();
  const edit = st.mode === 'create' || st.mode === 'edit';
  $('#select-view').hidden = st.mode !== 'select';
  $('#edit-view').hidden = !edit;
  $('#jobs-view').hidden = st.mode !== 'jobs';
  $('#identity').hidden = st.mode !== 'create';
  $('#save').lastChild.textContent = st.mode === 'create' ? 'Create character' : 'Save appearance';
  $('#step').textContent = { select: 'Choose a character', create: 'New character', edit: 'Edit appearance', jobs: 'Starting job' }[st.mode];
  $('#slots').textContent = st.characters.length + ' / ' + st.max;
  $('#new-character').disabled = st.characters.length >= st.max;
  const initials = (n) => n.split(' ').map((p) => p[0] || '').join('').slice(0, 2).toUpperCase();
  const cards = st.characters.map((c, i) => h('div', { class: 'mx-row card' + (c.selected ? ' selected' : '') },
    h('span', { class: 'avatar-mark' }, initials(c.name)),
    h('span', { class: 'mx-row-main' }, h('span', { class: 'mx-row-title' }, c.name),
      h('span', { class: 'mx-row-sub' }, (c.selected ? 'Playing now' : 'Slot ' + (i + 1)))),
    h('span', { class: 'mx-row-end buttons' },
      c.selected ? h('span', { class: 'mx-chip accent' }, 'Active') : h('button', { class: 'mx-btn primary sm', 'data-key': 'play:' + c.character_id, icon: 'chevron-right', onclick: () => select(c.character_id).catch(() => {}) }, 'Play'),
      h('button', { class: 'mx-btn sm', 'data-key': 'edit:' + c.character_id, icon: 'palette', onclick: () => edit_(c) }, 'Edit look'),
      st.confirmRetire === c.character_id
        ? h('button', { class: 'mx-btn sm danger', 'data-key': 'retire:' + c.character_id, onclick: () => retire(c).catch(() => {}) }, 'Confirm retire')
        : h('button', { class: 'mx-btn sm ghost', 'data-key': 'retire:' + c.character_id, icon: 'trash', onclick: () => store.set({ confirmRetire: c.character_id }) }, 'Retire'))));
  for (let i = st.characters.length; i < st.max; i++)
    cards.push(h('div', { class: 'mx-row card empty' }, h('span', { class: 'avatar-mark' }, mx.icon('plus')),
      h('span', { class: 'mx-row-main' }, h('span', { class: 'mx-row-title' }, 'Empty slot'), h('span', { class: 'mx-row-sub' }, 'Slot ' + (i + 1)))));
  $('#character-list').replaceChildren(...cards);
  $('#tabs').replaceChildren(...TABS.map(([id, label, ico]) => h('button', {
    type: 'button', role: 'tab', 'data-key': 'tab:' + id, 'aria-selected': st.tab === id ? 'true' : 'false', title: label, onclick: () => store.set({ tab: id }),
  }, mx.icon(ico), h('span', { class: 'label' }, label))));
  const shown = edit ? st.draft : (st.characters.find((c) => c.selected) || st.characters[0] || {}).appearance;
  drawAvatar(shown, st.caps);
  const name = st.mode === 'create' ? [$('#first').value, $('#last').value].filter(Boolean).join(' ')
    : edit ? (st.characters.find((c) => c.character_id === st.editing) || {}).name
    : (st.characters.find((c) => c.selected) || {}).name;
  $('#preview-name').textContent = name || (st.mode === 'create' ? 'New character' : '—');
  $('#preview-tag').textContent = st.mode === 'create' ? 'New character' : edit ? 'Editing' : 'Selected';
  $('#job-list').replaceChildren(...st.jobs.map((j) => h('div', { class: 'mx-row card' + (st.job === j.id ? ' selected' : '') },
    h('span', { class: 'avatar-mark' }, mx.icon('briefcase')),
    h('span', { class: 'mx-row-main' }, h('span', { class: 'mx-row-title' }, j.name), h('span', { class: 'mx-row-sub' }, fmt(j.pay) + ' per shift')),
    h('span', { class: 'mx-row-end' }, st.job === j.id ? h('span', { class: 'mx-chip accent' }, 'Current job')
      : h('button', { class: 'mx-btn sm primary', 'data-key': 'job:' + j.id, onclick: () => join(j.id).catch(() => {}) }, 'Choose')))));
  renderTab();
}

// ---- service calls -------------------------------------------------------------------------
const call = (fn, args) => msix.script.call(fn, args);
async function refresh() {
  // Long lists come in pages (next_cursor); a list that changed mid-way starts again.
  let r, characters = [], cursor = null, pages = 0;
  for (let tries = 0; ; ) {
    try {
      r = await call('characters.list', cursor ? { account_id: store.get().account, cursor } : { account_id: store.get().account });
    } catch (e) {
      if (e.code === 'cursor_expired' && tries++ < 3) { characters = []; cursor = null; pages = 0; continue; }
      throw e;
    }
    characters = characters.concat(r.characters);
    // Stop at the last page, a repeated cursor, or 100 pages, whatever the server sends.
    if (!r.next_cursor || r.next_cursor === cursor || ++pages >= 100) break;
    cursor = r.next_cursor;
  }
  store.set({ characters, max: r.max_characters });
  return { ...r, characters };
}
function report(e) { setStatus(describe(e), 'bad'); throw e; }
function newCharacter() {
  $('#first').value = ''; $('#last').value = '';
  store.set({ mode: 'create', editing: null, draft: defaultAppearance(store.get().caps), tab: 'heritage', outfits: [], profiles: [] });
}
async function edit_(c) {
  // Changing a look acts as that character, so it must be active in the session first.
  if (!c.selected) {
    try { await call('characters.select', { account_id: store.get().account, character_id: c.character_id }); await refresh(); }
    catch (e) { return report(e); }
  }
  store.set({ mode: 'edit', editing: c.character_id, draft: clone(c.appearance), tab: 'heritage' });
  await reloadSets(c.character_id).catch(() => store.set({ outfits: [], profiles: [] }));
}
async function save() {
  const st = store.get();
  try {
    if (st.mode === 'create') {
      const name = [$('#first').value.trim(), $('#last').value.trim()].join(' ');
      const c = await call('characters.create', { account_id: st.account, name, appearance: st.draft });
      await call('characters.select', { account_id: st.account, character_id: c.character_id });
      await refresh();
      setStatus('Welcome to the city, ' + c.name + '.', 'good');
      store.set({ mode: 'jobs', jobs: await call('jobs.list') });
      return c;
    }
    const c = await call('characters.set_appearance', { character_id: st.editing, appearance: st.draft });
    await refresh();
    setStatus('Appearance saved.', 'good');
    store.set({ mode: 'select' });
    return c;
  } catch (e) { return report(e); }
}
async function select(id) {
  try { const c = await call('characters.select', { account_id: store.get().account, character_id: id }); await refresh(); setStatus('Playing as ' + c.name + '.', 'good'); return c; }
  catch (e) { return report(e); }
}
async function retire(c) {
  store.set({ confirmRetire: null });
  try { const r = await call('characters.retire', { account_id: store.get().account, character_id: c.character_id }); await refresh(); setStatus(c.name + ' retired.', 'good'); return r; }
  catch (e) { return report(e); }
}
// Saved sets. `outfits` is the character service's (A006): clothing and accessories only.
// `profiles` (whole appearance) is a demo mock-only extension; see GAMEPLAY_API_MOCKS.md.
const SETS = { outfits: { field: 'outfit', noun: 'outfit' }, profiles: { field: 'profile', noun: 'profile' } };
async function reloadSets(id) {
  const [outfits, profiles] = await Promise.all([call('outfits.list', { character_id: id }), call('profiles.list', { character_id: id })]);
  store.set({ outfits, profiles });
}
async function saveSet(kind, name) {
  const st = store.get();
  const value = kind === 'outfits' ? { clothing: st.draft.clothing || [], accessories: st.draft.accessories || [] } : st.draft;
  try {
    await call(kind + '.save', { character_id: st.editing, name, [SETS[kind].field]: value });
    await reloadSets(st.editing);
    setStatus('Saved ' + SETS[kind].noun + ' “' + name + '”.', 'good');
  } catch (e) { return report(e); }
}
async function applySet(kind, name) {
  const st = store.get();
  try {
    const c = await call(kind + '.apply', { character_id: st.editing, name });
    store.set({ draft: clone(c.appearance) });
    await refresh();
    setStatus('Applied ' + SETS[kind].noun + ' “' + name + '”.', 'good');
    return c;
  } catch (e) { return report(e); }
}
async function deleteSet(kind, name) {
  const st = store.get();
  try {
    await call(kind + '.delete', { character_id: st.editing, name });
    await reloadSets(st.editing);
  } catch (e) { return report(e); }
}
async function join(id) {
  try { const r = await call('jobs.join', id); store.set({ job: r.job }); setStatus('You are now a ' + id + '.', 'good'); return r; }
  catch (e) { return report(e); }
}

$('#new-character').addEventListener('click', newCharacter);
mx.onEscape(() => { const m = store.get().mode; if (m === 'create' || m === 'edit' || m === 'jobs') { store.set({ mode: 'select' }); return true; } return false; });
mx.onPage((d) => {
  const st = store.get();
  if (st.mode !== 'create' && st.mode !== 'edit') return;
  const i = TABS.findIndex(([id]) => id === st.tab);
  store.set({ tab: TABS[(i + d + TABS.length) % TABS.length][0] });
});
$('#hints').append(mx.keyHints([['↑↓←→', 'Navigate'], ['PgUp PgDn', 'Section'], ['Enter', 'Select'], ['Esc', 'Back']]));
$('#save').addEventListener('click', () => save().catch(() => {}));
$('#cancel').addEventListener('click', () => store.set({ mode: 'select' }));
$('#jobs-done').addEventListener('click', () => store.set({ mode: 'select' }));
for (const id of ['#first', '#last']) $(id).addEventListener('input', render);
msix.script.on('jobs.changed', (d) => store.set({ job: d.job }));
const events = [];
for (const name of ['created', 'selected', 'retired', 'appearance_changed'])
  msix.script.on('gameplay.character.' + name, (d) => { events.push(name); if (d.v === 1) refresh().catch(() => {}); });
store.subscribe(render);

(async () => {
  try {
    const [caps, acct] = await Promise.all([call('characters.capabilities'), call('characters.account')]);
    store.set({ caps, account: acct.account_id });
    await refresh();
    // First visit: no characters yet, so go straight to creating one.
    if (!SELFTEST && store.get().characters.length === 0) newCharacter();
    if (!SELFTEST) msix.ui.focus().catch(() => {});
  } catch (e) { setStatus(describe(e), 'bad'); }
})();

selftestReport('character', async () => {
  await until(() => store.get().caps && store.get().account);
  const { account, caps } = store.get();
  const good = defaultAppearance(caps);
  // The service validates names, appearance ranges and names from the capabilities.
  await expectReject(call('characters.create', { account_id: account, name: 'x1 Lee', appearance: good }), 'invalid-argument');
  await expectReject(call('characters.create', { account_id: account, name: 'Ana Lee', appearance: { ...good, skin_tone: caps.skin_tones } }), 'invalid-argument');
  await expectReject(call('characters.create', { account_id: account, name: 'Ana Lee', appearance: { ...good, face: { morphs: { third_eye: 1 } } } }), 'invalid-argument');
  await expectReject(call('characters.create', { account_id: 'someone-else', name: 'Ana Lee', appearance: good }), 'permission-denied');
  await expectReject(call('jobs.join', 'taxi'), 'no_character');
  // Create through the UI: name, then appearance edits, then save.
  newCharacter();
  $('#first').value = 'Ana'; $('#last').value = "O'Neill";
  patch(['skin_tone'], 7); patch(['hair', 'style'], 9); patch(['hair', 'color'], 8); patch(['face', 'morphs', 'jaw_width'], 0.4);
  setComponent('accessories', 'glasses', 1, 0);
  await save();
  await until(() => store.get().mode === 'jobs' && store.get().jobs.length === 3);
  await until(() => events.includes('created') && events.includes('selected'));
  const ana = store.get().characters.find((c) => c.name === "Ana O'Neill");
  expect(ana && ana.selected && ana.appearance.skin_tone === 7, 'created, selected and stored');
  await join('mechanic');
  await until(() => store.get().job === 'mechanic');
  // Outfits (A006): clothing and accessories only; applying keeps the rest of the look.
  await edit_(ana);
  await saveSet('outfits', 'Work');
  setComponent('clothing', 'top', 5, 1);
  patch(['hair', 'style'], 12);
  await saveSet('outfits', 'Evening');
  await applySet('outfits', 'Work');
  expect(component(store.get().draft.clothing, 'top').drawable === 0, 'outfit re-applied');
  expect(store.get().draft.hair.style === 9, 'outfit kept the saved hair, not the unsaved edit');
  await until(() => events.includes('appearance_changed'));
  await expectReject(call('outfits.save', { character_id: ana.character_id, name: 'Bad', outfit: { appearance: good } }), 'invalid-argument');
  await expectReject(call('outfits.save', { character_id: ana.character_id, name: 'Bad', outfit: { clothing: [{ slot: 'top', drawable: 13 }] } }), 'invalid-argument');
  await call('outfits.save', { character_id: ana.character_id, name: 'Max', outfit: { clothing: [{ slot: 'top', drawable: 12, texture: 4 }] } }); // limits are inclusive
  await deleteSet('outfits', 'Evening');
  await deleteSet('outfits', 'Max');
  expect(store.get().outfits.length === 1, 'outfit deleted');
  await expectReject(call('outfits.apply', { character_id: ana.character_id, name: 'Evening' }), 'not-found');
  // Appearance profiles (demo-only): the whole look.
  patch(['hair', 'style'], 4);
  await saveSet('profiles', 'Short hair');
  patch(['hair', 'style'], 14);
  await applySet('profiles', 'Short hair');
  expect(store.get().draft.hair.style === 4, 'profile restored the whole look');
  patch(['hair', 'style'], 2);
  await save();
  expect(store.get().characters[0].appearance.hair.style === 2, 'appearance saved');
  // Limits: duplicate names, three slots.
  await expectReject(call('characters.create', { account_id: account, name: "Ana O'Neill", appearance: good }), 'already-exists');
  const ben = await call('characters.create', { account_id: account, name: 'Ben Ito', appearance: good });
  // Looks change only for the session's active character (A007).
  const gated = await expectReject(call('characters.set_appearance', { character_id: ben.character_id, appearance: good }), 'permission-denied');
  expect(gated.message.startsWith('no-session'), 'session gate reason');
  await expectReject(call('outfits.save', { character_id: ben.character_id, name: 'X', outfit: { clothing: [] } }), 'permission-denied');
  await call('characters.create', { account_id: account, name: 'Cy Moss', appearance: good });
  await expectReject(call('characters.create', { account_id: account, name: 'Dee Park', appearance: good }), 'limit-exceeded');
  await refresh();
  await retire(store.get().characters.find((c) => c.name === 'Cy Moss'));
  await until(() => events.includes('retired') && store.get().characters.length === 2);
  // Paged list (SixM bounded replies): pages of one follow next_cursor.
  let pg = await call('characters.list', { account_id: account, limit: 1 }), n = pg.characters.length;
  while (pg.next_cursor) { pg = await call('characters.list', { account_id: account, cursor: pg.next_cursor, limit: 1 }); n += pg.characters.length; }
  expect(n === 2 && pg.total === 2, 'characters paged');
  return 'character created with appearance, job chosen, outfits and profiles saved and re-applied, twelve refusals verified';
});
