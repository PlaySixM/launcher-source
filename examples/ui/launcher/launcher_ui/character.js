// Character: the launcher's creator (0.2.41.7). The flow of SixM Online's creator: a panel of parts on the left (You,
// Face, Tops, Legs, Shoes, Extras, Ink, Finish), the person on the right, and a camera that glides to the body part
// you are changing (head for Face and hats, chest for necklaces, waist up for tops, legs, feet, the back for capes).
//
// The person is one of the game's own people (creator/catalogue.json). The pictures are the game's renders of each
// person (creator/<id>/full_<angle>.webp, six angles, and face_000.webp, a closer camera from the front), captured with
// SixM's creator camera. The camera here moves over the full-body render and, for the head, dissolves into the
// close-up, which creator/framing.json places over the same head (tools/creator/creator_framing.py).
//
// What you choose is saved by the launcher (launcher.look) and applied when you join a SixM Online server:
// - the person, and one of their own outfits (creator/outfits.json);
// - Body Fat and Muscle, the body type and Body Parts, and Face Shape (SixM shared/body_look.hpp keys and presets).
//   The renders show each person's own body and face, so these show in game only (F8 > Edit Appearance shows them).
// - Pieces of the game's clothing catalogue worn over the person (Tops, Legs, Shoes, Extras, and hair, beard, makeup,
//   nails and piercings on You) and tattoos (Ink): creator/pieces.json, SCHEMA.md's "pieces" and "ink". Only what the
//   game can put on (see tools/creator); like the body, they show in game, not in the pictures.
'use strict';

// ---- data -------------------------------------------------------------------------------------------------------
const CC_TABS = [['you', 'You'], ['face', 'Face'], ['tops', 'Tops'], ['legs', 'Legs'], ['shoes', 'Shoes'], ['extras', 'Extras'],
  ['ink', 'Ink'], ['finish', 'Finish']];
// Body Fat -100 (lean) .. 100 (heavy) and Muscle -40 .. 100, steps of 5: the SixM server's and the game creator's ranges.
const CC_BODY = { fat: ['Body fat', -100, 100], muscle: ['Muscle', -40, 100] };
// Body type, parts and face (SixM shared/body_look.hpp: the same keys, order and presets). Values -100..100, steps of 5.
// The third field is where the camera looks while the row is chosen.
const CC_PARTS = [['chest_fat', 'Chest fat', 'chest'], ['chest_muscle', 'Chest muscle', 'chest'], ['belly_fat', 'Belly and waist fat', 'waist'],
  ['belly_muscle', 'Abs', 'waist'], ['hips_fat', 'Hips and butt fat', 'hips'], ['hips_muscle', 'Glutes', 'hipsback'], ['legs_fat', 'Leg fat', 'legs'],
  ['legs_muscle', 'Leg muscle', 'legs'], ['arms_fat', 'Arm and shoulder fat', 'waist'], ['arms_muscle', 'Arm and shoulder muscle', 'waist'],
  ['back_fat', 'Back fat', 'back'], ['back_muscle', 'Back muscle', 'back'], ['neck_fat', 'Neck fat', 'chest'], ['neck_muscle', 'Neck muscle', 'chest'],
  ['breasts', 'Breast size', 'chest'], ['belly_round', 'Belly roundness', 'waist'], ['hip_width', 'Hip width', 'hips'], ['butt_size', 'Butt size', 'hipsback']];
const CC_FACE = [['head_width', 'Head width'], ['head_height', 'Head height'], ['head_depth', 'Head depth'], ['head_back', 'Back of the head'],
  ['jaw_size', 'Jaw size'], ['jaw_width', 'Jaw width'], ['jaw_forward', 'Jaw forward'], ['jaw_height', 'Jaw height'],
  ['chin_size', 'Chin size'], ['chin_width', 'Chin width'], ['chin_forward', 'Chin forward'], ['chin_height', 'Chin height'],
  ['cheek_fullness', 'Cheek fullness'], ['cheeks_out', 'Cheekbones out'], ['cheek_height', 'Cheekbone height'],
  ['eye_size', 'Eye size'], ['eye_spacing', 'Eye spacing'], ['eye_height', 'Eye height'], ['eye_depth', 'Eye depth'],
  ['ear_size', 'Ear size'], ['ears_out', 'Ears out'], ['ear_height', 'Ear height'], ['throat', 'Throat'], ['neck_sides', 'Neck width']];
// Parts in CC_PARTS order: what choosing a body type sets them to.
const CC_TYPES = [
  ['own', 'Their own', []],
  ['slim', 'Slim', [-50, -10, -60, -10, -50, -10, -45, -10, -50, -10, -50, -10, -40, -5, 0, -20, -15, -10]],
  ['athletic', 'Athletic', [-35, 45, -50, 50, -35, 30, -35, 45, -35, 50, -35, 40, -30, 25, 0, -20, 0, 10]],
  ['muscular', 'Muscular', [-20, 90, -35, 70, -20, 50, -20, 80, -20, 100, -20, 90, -10, 70, 0, -10, 0, 15]],
  ['heavy', 'Heavy', [70, 0, 100, 0, 70, 0, 60, 0, 60, 0, 70, 0, 70, 0, 20, 70, 20, 30]],
  ['curvy', 'Curvy', [30, 0, -20, 0, 70, 10, 40, 10, 10, 0, 0, 0, 0, 0, 50, -20, 60, 70]],
  ['stocky', 'Stocky', [35, 45, 60, 30, 35, 30, 35, 40, 35, 50, 35, 45, 50, 50, 0, 30, 10, 10]],
  ['custom', 'Custom', []],
];
// Where the camera can look (Finish > Camera), in the order the setting steps through them.
const CC_VIEWS = [['auto', 'Auto'], ['head', 'Head'], ['chest', 'Chest'], ['waist', 'Waist up'], ['hands', 'Hands'], ['full', 'Full body'],
  ['legs', 'Legs'], ['feet', 'Feet'], ['back', 'Back']];
const CC_ANGLES = [0, 60, 120, 180, 240, 300];
const CC_SHOWS_IN_GAME = 'Shows in game, not in these pictures.';

const CC = {
  built: false, ready: false, epoch: 0, cat: null, framing: null, pc: null, outfits: null,
  sex: 'male', group: 'all', index: 0, outfit: 0,
  fat: 0, muscle: 0, type: 'own', parts: {}, face: {}, pieces: {}, ink: [], inkBrowse: 0, inkColour: 0,
  saved: null, snap: null, saving: false, elsewhere: '',
  tab: 'you', sub: '', rowOf: {}, mode: 'auto',
  angle: 0, autoAngle: false, zoom: 1, pan: 0, drag: null, pad: false, view: 'full', loadSeq: 0,
  lookFp: null, // the look ccUpdate last saw (ccWatchLook)
  opened: null, // the look as it was when the page loaded it: Undo changes goes back to it (saves keep moving `snap`)
};
// 0.2.43 auto-save: each change is saved by itself ~1 s after the last one, and at once when the player leaves the page
// or the launcher (creator-autosave.js). The status in the corner says Saving / Saved / Couldn't save, retrying.
const ccAuto = typeof CreatorAutoSave === 'undefined' ? null
  : CreatorAutoSave.create({ save: () => ccAutoSave(), onState: () => ccStatus() });

const ccClean = (o) => Object.fromEntries(Object.entries(o || {}).filter(([, v]) => Number.isInteger(v) && v !== 0));
const ccSame = (a, b) => JSON.stringify(Object.entries(ccClean(a)).sort()) === JSON.stringify(Object.entries(ccClean(b)).sort());
const ccTypeLabel = (t) => (CC_TYPES.find((x) => x[0] === t) || CC_TYPES[7])[1];
function ccTypeOfParts() {
  for (const [key, , vals] of CC_TYPES) {
    if (key === 'custom') continue;
    if (CC_PARTS.every(([k], i) => (CC.parts[k] || 0) === (vals[i] || 0))) return key;
  }
  return 'custom';
}
const ccPeople = () => (CC.cat ? CC.cat.people.filter((p) => p.body === CC.sex && (CC.group === 'all' || p.group === CC.group)) : []);
const ccGroups = () => (CC.cat && CC.cat.groups) || [['all', 'All']];
const ccPerson = () => ccPeople()[CC.index] || null;
const ccOutfits = () => { const p = ccPerson(); return (p && CC.outfits && CC.outfits[p.id]) || []; };
const ccOutfit = () => ccOutfits()[CC.outfit] || '';
const ccImg = (id, view, angle) => 'creator/' + id + '/' + view + '_' + String(((angle % 360) + 360) % 360).padStart(3, '0') + '.webp';
const ccWrap = (i, n) => ((i % n) + n) % n;
const ccSigned = (v) => (v ? (v > 0 ? '+' : '') + v : 'Their own');

// A person starts on the saved outfit when it is the saved person, else on their first.
function ccOutfitReset() {
  const p = ccPerson();
  const i = p && p.id === CC.saved ? ccOutfits().indexOf(CC.snap.outfit) : -1;
  CC.outfit = i > 0 ? i : 0;
}

// ---- the look: what is chosen now, what is saved ------------------------------------------------------------------
function ccLookNow() {
  const p = ccPerson();
  return { model: p ? p.id : '', fat: CC.fat, muscle: CC.muscle, type: CC.type, parts: ccClean(CC.parts), face: ccClean(CC.face), outfit: ccOutfit(),
    pieces: ccPiecesClean(CC.pieces), ink: ccInkClean(CC.ink) };
}
function ccTake(r) {
  const has = !!(r && r.serial);
  CC.saved = has ? (r.model || '') : null;
  CC.fat = has && Number.isInteger(r.fat) ? r.fat : 0;
  CC.muscle = has && Number.isInteger(r.muscle) ? r.muscle : 0;
  CC.type = has && typeof r.type === 'string' && r.type ? r.type : 'own';
  CC.parts = has ? ccClean(r.parts) : {};
  CC.face = has ? ccClean(r.face) : {};
  CC.pieces = has ? ccPiecesClean(r.pieces) : {};
  CC.ink = has ? ccInkClean(r.ink) : [];
  CC.snap = { model: CC.saved, fat: CC.fat, muscle: CC.muscle, type: CC.type, parts: { ...CC.parts }, face: { ...CC.face },
    outfit: has && typeof r.outfit === 'string' ? r.outfit : '', pieces: { ...CC.pieces }, ink: [...CC.ink] };
}
const ccCopy = (l) => ({ ...l, parts: { ...l.parts }, face: { ...l.face }, pieces: { ...l.pieces }, ink: [...l.ink] });
function ccDirty() {
  const s = CC.snap, n = ccLookNow();
  if (!s || s.model === null) return true;
  return s.model !== n.model || s.fat !== n.fat || s.muscle !== n.muscle || s.type !== n.type || !ccSame(s.parts, n.parts) ||
    !ccSame(s.face, n.face) || s.outfit !== n.outfit || JSON.stringify(ccPiecesClean(s.pieces)) !== JSON.stringify(n.pieces) ||
    JSON.stringify(s.ink) !== JSON.stringify(n.ink);
}

// ---- pieces from the game's clothing catalogue (creator/pieces.json) -----------------------------------------------
// SixM's piece catalogue (SixM tools/creator/gen_creator_pieces.py --launcher-json, schema sixm.creator-pieces.v1; the
// look schema: tools/creator). A slot (T-shirts, Hats...) lists pieces;
// a piece's colours are separate item ids sharing its `group`. The look keeps, per slot, the chosen colour's item id,
// or "off" (the person's own piece taken off); a slot left out is the person's own. Tattoos (slot "ink") are a list.
// A piece fits a body: m (men), f (women) or a (either); the server drops pieces that don't fit, and so does this page.
const CC_INK_MAX = 16;
// Where the camera looks for each slot.
const CC_SLOT_VIEW = {
  hair: 'head', hair_colour: 'head', beard: 'head', beard_colour: 'head', brows: 'head', makeup: 'head', piercings: 'head', grills: 'head',
  hats: 'head', helmets: 'head', glasses: 'head', masks: 'head', headphones: 'head', necklaces: 'chest',
  nails: 'hands', rings: 'hands', watches: 'hands', bracelets: 'hands', gloves: 'hands',
  tshirts: 'waist', shirts: 'waist', jumpers: 'waist', hoodies: 'waist', jackets: 'waist', vests: 'waist', bras: 'chest', armour: 'waist',
  bodysuits: 'full', dresses: 'full', coveralls: 'full', costumes: 'full', other: 'full', bags: 'back',
  trousers: 'legs', shorts: 'legs', skirts: 'legs', underwear: 'hips', leggings: 'legs', socks: 'feet', shoes: 'feet',
};
function ccPiecesIndex(doc) {
  const slots = Array.isArray(doc && doc.slots) ? doc.slots.filter((s) => s && typeof s.id === 'string') : [];
  const bySlot = {}, byId = {};
  for (const s of slots) bySlot[s.id] = [];
  const groups = {};
  for (const p of Array.isArray(doc && doc.pieces) ? doc.pieces : []) {
    if (!p || !bySlot[p.slot] || !/^[0-9A-F]{8}$/.test(p.id)) continue;
    let g = groups[p.slot + '/' + p.group];
    if (!g) { g = groups[p.slot + '/' + p.group] = { slot: p.slot, name: p.name || 'Piece', body: p.body || 'a', colours: [] }; bySlot[p.slot].push(g); }
    g.colours.push({ id: p.id, label: p.colour || '' });
    byId[p.id] = g;
  }
  return { slots, bySlot, byId };
}
const ccFits = (g) => g.body === 'a' || g.body === (CC.sex === 'female' ? 'f' : 'm');
const ccGroupsOf = (slot) => ((CC.pc && CC.pc.bySlot[slot]) || []).filter(ccFits);
function ccSlots(tab) {
  if (!CC.pc) return [];
  return CC.pc.slots.filter((s) => s.tab === tab && s.id !== 'ink' && ccGroupsOf(s.id).length);
}
function ccPiecesClean(m) {
  const out = {};
  for (const [slot, v] of Object.entries(m || {})) if (/^[a-z][a-z_]{0,23}$/.test(slot) && (v === 'off' || /^[0-9A-F]{8}$/.test(v))) out[slot] = v;
  return Object.fromEntries(Object.entries(out).sort(([a], [b]) => (a < b ? -1 : 1)));
}
const ccInkClean = (l) => (Array.isArray(l) ? [...new Set(l.filter((v) => /^[0-9A-F]{8}$/.test(v)))].slice(0, CC_INK_MAX) : []);
// After a change of person: pieces and tattoos that don't fit the new body come off (the server does the same).
function ccDropMisfits() {
  if (!CC.pc) return;
  for (const [slot, v] of Object.entries(CC.pieces)) if (v !== 'off' && CC.pc.byId[v] && !ccFits(CC.pc.byId[v])) delete CC.pieces[slot];
  CC.ink = CC.ink.filter((id) => !CC.pc.byId[id] || ccFits(CC.pc.byId[id]));
}
// A colour name as a swatch: the first colour word it has ("Faded Black" is black, "Black & Gold" black and gold).
const CC_COLOUR_WORDS = [['black', '#151515'], ['white', '#f2f2f2'], ['ivory', '#efe8d6'], ['cream', '#eee3c6'], ['off-white', '#ece9e0'],
  ['grey', '#8a8a8a'], ['gray', '#8a8a8a'], ['silver', '#c4c7cc'], ['gold', '#d4a73a'], ['red', '#c3262e'], ['burgundy', '#6e1a2a'],
  ['maroon', '#6a1b24'], ['pink', '#ef8fb3'], ['fuchsia', '#d6339a'], ['coral', '#f0735f'], ['orange', '#ee7a2a'], ['yellow', '#f1d23c'],
  ['beige', '#d9c49e'], ['tan', '#c19a6b'], ['sand', '#cdb489'], ['taupe', '#8b7b6b'], ['brown', '#6b4329'], ['walnut', '#5c3d26'],
  ['olive', '#6f6f2e'], ['khaki', '#a89c6a'], ['green', '#3c8a4a'], ['teal', '#1f8a8a'], ['aqua', '#3ec6c0'], ['turquoise', '#35c0b5'],
  ['navy', '#1d2a55'], ['indigo', '#2d3a6e'], ['denim', '#4a6286'], ['blue', '#2f62c4'], ['purple', '#6e3aa0'], ['lilac', '#b79ad6'],
  ['lavender', '#b8a6e0'], ['violet', '#7a4bc2'], ['camo', '#6b6b47'], ['leopard', '#c49a52'], ['blonde', '#e0c07a'], ['auburn', '#8c3b1e'],
  ['platinum', '#e6e1d3'], ['copper', '#b66a35'], ['chrome', '#cfd4da'], ['rose', '#e7a2a8']];
function ccSwatch(label) {
  const words = String(label || '').toLowerCase().split(/\s*&\s*|\s+and\s+|,\s*/);
  const pick = (w) => { const hit = CC_COLOUR_WORDS.find(([k]) => w.includes(k)); if (!hit) return null;
    return /dark|deep|midnight|raw/.test(w) ? 'color-mix(in srgb, ' + hit[1] + ' 65%, #000)' : /light|pale|baby|faded|pastel/.test(w) ? 'color-mix(in srgb, ' + hit[1] + ' 60%, #fff)' : hit[1]; };
  const cols = words.map(pick).filter(Boolean).slice(0, 2);
  if (!cols.length) return null;
  return cols.length === 1 ? cols[0] : 'linear-gradient(135deg, ' + cols[0] + ' 50%, ' + cols[1] + ' 50%)';
}
function ccSlotRow(slot) {
  const groups = ccGroupsOf(slot.id);
  const g = () => { const v = CC.pieces[slot.id]; return v && v !== 'off' ? (CC.pc.byId[v] || null) : null; };
  // The positions Left and Right step through: their own, taken off, then each piece.
  const at = () => { const v = CC.pieces[slot.id]; if (!v) return 0; if (v === 'off') return 1; const i = groups.indexOf(g()); return i < 0 ? 0 : i + 2; };
  const colourAt = () => { const x = g(); return x ? Math.max(0, x.colours.findIndex((c) => c.id === CC.pieces[slot.id])) : 0; };
  return {
    key: 'slot:' + slot.id, label: slot.label, frame: CC_SLOT_VIEW[slot.id] || 'full', kind: 'pick', inGame: true,
    value: () => { const i = at(); return i === 0 ? 'Their own' : i === 1 ? 'Taken off' : groups[i - 2].name; },
    count: () => { const i = at(); return i < 2 ? '' : (i - 1) + ' of ' + groups.length; },
    change: (d) => {
      const i = ccWrap(at() + d, groups.length + 2);
      if (i === 0) delete CC.pieces[slot.id];
      else if (i === 1) CC.pieces[slot.id] = 'off';
      else { const n = groups[i - 2]; CC.pieces[slot.id] = n.colours[Math.min(colourAt(), n.colours.length - 1)].id; }
    },
    reset: () => { if (CC.pieces[slot.id] && CC.pieces[slot.id] !== 'off') CC.pieces[slot.id] = 'off'; else if (CC.pieces[slot.id] === 'off') delete CC.pieces[slot.id]; else CC.pieces[slot.id] = 'off'; },
    resetLabel: () => (CC.pieces[slot.id] === 'off' ? 'Their own' : 'Take off'),
    colours: () => { const x = g(); return x ? x.colours : []; },
    colour: colourAt,
    setColour: (d) => { const x = g(); if (x && x.colours.length > 1) CC.pieces[slot.id] = x.colours[ccWrap(colourAt() + d, x.colours.length)].id; },
    desc: 'The game\u2019s ' + slot.label.toLowerCase() + ': ' + groups.length + ' for this body, worn over their outfit.',
  };
}
// Ink: a list, not a slot. A row to choose a tattoo and put it on, then a row for each one on (in the order they go on).
function ccInkView(name) {
  const n = name.toLowerCase();
  return /back|spine|shoulder blade/.test(n) ? 'back' : /neck|face|head|throat|cheek|eye|temple|ear/.test(n) ? 'head'
    : /chest|breast|stomach|belly|torso|rib/.test(n) ? 'chest' : /hand|finger|knuckle|wrist/.test(n) ? 'hands'
    : /arm|elbow|bicep|forearm|sleeve/.test(n) ? 'waist' : /leg|thigh|calf|knee|shin|ankle|foot/.test(n) ? 'legs' : 'full';
}
function ccInkRows() {
  const groups = ccGroupsOf('ink');
  if (!groups.length) return [];
  const browse = groups[Math.min(CC.inkBrowse, groups.length - 1)];
  const rows = [{
    key: 'ink:add', label: 'Tattoo', kind: 'pick', inGame: true, frame: ccInkView(browse.name),
    value: () => browse.name, count: () => (CC.inkBrowse + 1) + ' of ' + groups.length,
    change: (d) => { CC.inkBrowse = ccWrap(CC.inkBrowse + d, groups.length); CC.inkColour = 0; },
    colours: () => browse.colours, colour: () => Math.min(CC.inkColour, browse.colours.length - 1),
    setColour: (d) => { CC.inkColour = ccWrap(CC.inkColour + d, browse.colours.length); },
    act: () => {
      const id = browse.colours[Math.min(CC.inkColour, browse.colours.length - 1)].id;
      CC.ink = CC.ink.filter((x) => !browse.colours.some((c) => c.id === x));
      if (CC.ink.length < CC_INK_MAX) CC.ink.push(id);
    },
    actLabel: () => (CC.ink.some((x) => browse.colours.some((c) => c.id === x)) ? 'Replace' : CC.ink.length >= CC_INK_MAX ? 'Full' : 'Put on'),
    desc: 'Left and right: the game\u2019s tattoos (' + groups.length + '). Enter puts one on; up to ' + CC_INK_MAX + '. C: its style.',
  }];
  CC.ink.forEach((id, i) => {
    const gg = CC.pc.byId[id];
    if (!gg) return;
    const at = () => Math.max(0, gg.colours.findIndex((c) => c.id === CC.ink[i]));
    rows.push({ key: 'ink:' + i, label: gg.name, kind: 'pick', inGame: true, frame: ccInkView(gg.name), worn: true,
      value: () => gg.colours[at()].label || 'On', count: () => (i + 1) + ' of ' + CC.ink.length + ' on',
      change: (d) => { if (gg.colours.length > 1) CC.ink[i] = gg.colours[ccWrap(at() + d, gg.colours.length)].id; },
      reset: () => { CC.ink.splice(i, 1); }, resetLabel: () => 'Take off',
      desc: 'On you. Left and right: its style. Delete takes it off.' });
  });
  if (CC.ink.length) rows.push({ key: 'ink:clear', label: 'Take all tattoos off', kind: 'btn', frame: 'full', act: () => { CC.ink = []; },
    desc: 'Every tattoo you put on comes off (the person\u2019s own stay: they are part of them).' });
  return rows;
}

// ---- rows of each tab -----------------------------------------------------------------------------------------------
function ccSlider(key, label, frame, get, set, lo, hi, desc) {
  return { key, label, frame, kind: 'slider', lo, hi, get, inGame: true,
    value: () => ccSigned(get()), change: (d) => set(Math.max(lo, Math.min(hi, (get() || 0) + d * 5))), reset: () => set(0), desc };
}
function ccRows() {
  const p = ccPerson();
  if (CC.tab === 'you' && CC.sub === 'parts') {
    return [{ key: 'back', label: 'Back', kind: 'nav', frame: 'full', act: () => ccSub(''), desc: 'Back to You (Esc).' },
      ...CC_PARTS.filter(([k]) => k !== 'breasts' || CC.sex === 'female').map(([k, label, frame]) =>
        ccSlider('part:' + k, label, frame, () => CC.parts[k] || 0, (v) => { CC.parts[k] = v; CC.type = ccTypeOfParts(); }, -100, 100,
          'Left: less. Right: more. On top of this person’s own body. Delete: their own.')),
      { key: 'resetparts', label: 'Reset body parts', kind: 'btn', frame: 'full', act: () => { CC.parts = {}; CC.type = 'own'; },
        desc: 'Every part back to this person’s own (Body fat and Muscle stay).' }];
  }
  if (CC.tab === 'you') {
    const people = ccPeople(), outfits = ccOutfits();
    return [
      { key: 'sex', label: 'Body', kind: 'seg', frame: 'full', options: [['female', 'Woman'], ['male', 'Man']], get: () => CC.sex,
        change: () => { CC.sex = CC.sex === 'male' ? 'female' : 'male'; CC.index = 0; ccOutfitReset(); }, desc: 'Woman or man: the people you can be.' },
      { key: 'person', label: 'Person', kind: 'pick', frame: 'full', value: () => (p ? p.label : 'Nobody'),
        count: () => (people.length ? (CC.index + 1) + ' of ' + people.length : ''),
        change: (d) => { if (people.length) { CC.index = ccWrap(CC.index + d, people.length); ccOutfitReset(); } },
        desc: 'Everyone here is one of the game’s own people: their face, hair and body. ' + people.length + ' to choose from. R for anybody at all.' },
      { key: 'group', label: 'Show', kind: 'pick', frame: 'full', value: () => (ccGroups().find((g) => g[0] === CC.group) || ['', 'Everyone'])[1].replace(/^All$/, 'Everyone'),
        change: (d) => { const g = ccGroups().map((x) => x[0]); CC.group = g[ccWrap(g.indexOf(CC.group) + d, g.length)]; CC.index = 0; ccOutfitReset(); },
        desc: 'Which people Person goes through: everyone, the online player models, an age group, or gang members.' },
      { key: 'outfit', label: 'Another outfit of theirs', kind: 'btn', frame: 'full', inGame: true,
        count: () => (outfits.length ? (CC.outfit + 1) + ' of ' + outfits.length : 'Only one'),
        act: () => { if (outfits.length) CC.outfit = ccWrap(CC.outfit + 1, outfits.length); },
        change: (d) => { if (outfits.length) CC.outfit = ccWrap(CC.outfit + d, outfits.length); },
        desc: 'This person’s own outfits from the game (clothes, hair, sometimes the face). Everyone sees the one you save.' },
      { key: 'own', label: 'Their own clothes', kind: 'btn', frame: 'full',
        act: () => { CC.pieces = {}; CC.ink = []; CC.outfit = 0; },
        count: () => { const n = Object.keys(CC.pieces).length + CC.ink.length; return n ? n + ' added' : ''; },
        desc: 'Everything you added or took off goes back to how this person dresses, in their first outfit.' },
      { key: 'build', label: 'Build', kind: 'pick', frame: 'full', inGame: true, value: () => ccTypeLabel(CC.type),
        change: (d) => {
          const keys = CC_TYPES.map((t) => t[0]).filter((k) => k !== 'custom');
          const at = keys.indexOf(CC.type);
          CC.type = keys[Math.max(0, Math.min(keys.length - 1, (at < 0 ? 0 : at) + d))];
          const vals = CC_TYPES.find((t) => t[0] === CC.type)[2];
          CC.parts = ccClean(Object.fromEntries(CC_PARTS.map(([k], i) => [k, vals[i] || 0])));
        },
        reset: () => { CC.type = 'own'; CC.parts = {}; },
        desc: 'A build to start from: slim, athletic, muscular, heavy, curvy or stocky. Body parts fine-tunes each part.' },
      ccSlider('fat', 'Body fat', 'full', () => CC.fat, (v) => { CC.fat = v; }, CC_BODY.fat[1], CC_BODY.fat[2],
        'Left: leaner. Right: heavier. On top of this person’s own body. Delete: their own.'),
      ccSlider('muscle', 'Muscle', 'full', () => CC.muscle, (v) => { CC.muscle = v; }, CC_BODY.muscle[1], CC_BODY.muscle[2],
        'Left: softer. Right: more muscular. On top of this person’s own body. Delete: their own.'),
      { key: 'parts', label: 'Body parts', kind: 'nav', frame: 'full', inGame: true,
        count: () => { const n = Object.keys(ccClean(CC.parts)).length; return n ? n + ' changed' : 'Their own'; },
        act: () => ccSub('parts'), desc: 'Enter: the fat and muscle of each part, hips, butt, belly and chest.' },
      ...ccSlots('you').map(ccSlotRow),
    ];
  }
  if (CC.tab === 'face') {
    return [...ccSlots('face').map(ccSlotRow),
      ...CC_FACE.map(([k, label]) => ccSlider('face:' + k, label, k === 'throat' || k === 'neck_sides' ? 'chest' : 'head',
        () => CC.face[k] || 0, (v) => { CC.face[k] = v; }, -100, 100,
        'Left: less. Right: more. GTA VI has no face sliders: this moves the head’s bones, so it shows up close.')),
      { key: 'resetface', label: 'Reset face', kind: 'btn', frame: 'head', act: () => { CC.face = {}; }, desc: 'Every face row back to this person’s own face.' }];
  }
  if (CC.tab === 'finish') {
    return [
      { key: 'save', label: ccDirty() ? 'Save now' : 'Saved', kind: 'btn', frame: 'full', primary: true, act: () => ccSave(),
        desc: 'Every change saves by itself. You’ll look like this when you join a SixM Online server; changes you make in game come back here.' },
      { key: 'undo', label: 'Undo changes', kind: 'btn', frame: 'full', disabled: () => !ccChangedSinceOpen(),
        act: () => ccUndo(), desc: 'Back to the look you had when you opened this page (that look is saved again).' },
      { key: 'camera', label: 'Camera', kind: 'pick', frame: null, value: () => CC_VIEWS.find((v) => v[0] === CC.mode)[1],
        change: (d) => { const i = CC_VIEWS.findIndex((v) => v[0] === CC.mode); CC.mode = CC_VIEWS[ccWrap(i + d, CC_VIEWS.length)][0]; },
        desc: 'Auto: the camera goes to the part you are changing. Or hold one view everywhere.' },
      { key: 'turn', label: 'Turn around', kind: 'pick', frame: null, value: () => CC.angle + '°',
        change: (d) => ccTurn(-d), desc: 'Left and right (or drag the picture, or Q and E) to see yourself from every side.' },
      { key: 'story', label: 'Play as the story character', kind: 'btn', frame: 'full', act: () => ccSave(true),
        desc: 'No person of your own: you play as the game’s story character.' },
    ];
  }
  if (CC.tab === 'ink') return ccInkRows();
  return ccSlots(CC.tab).map(ccSlotRow);
}
const ccRowIndex = () => CC.rowOf[CC.tab + (CC.sub ? '/' + CC.sub : '')] || 0;
function ccSetRow(i) { CC.rowOf[CC.tab + (CC.sub ? '/' + CC.sub : '')] = i; }
const ccRow = () => { const rows = ccRows(); return rows[Math.min(ccRowIndex(), rows.length - 1)] || null; };

// ---- loading ------------------------------------------------------------------------------------------------------
async function ccRead(pending) {
  let timer;
  try {
    return await Promise.race([pending, new Promise((_, reject) => {
      timer = setTimeout(() => reject(new Error('Character read timed out')), 8000);
    })]);
  } finally { clearTimeout(timer); }
}
async function ccFetch(url, fallback) { try { return await ccRead(fetch(url).then(r => r.json())); } catch { return fallback; } }
async function ccLoad() {
  const epoch = ++CC.epoch;
  const status = $('#cc-load'), editor = $('#cc');
  CC.ready = false;
  editor.hidden = true;
  status.hidden = false;
  fill(status, h('b', {}, 'Loading your character…'));
  let reason = 'The character catalogue is missing or damaged. Try again or repair SixM.';
  try {
    const cat = CC.cat || await ccFetch('creator/catalogue.json', null);
    if (Array.isArray(cat?.people) && !cat.people.length) reason = 'This launcher was built without the character lists. Choose your character in the game.';
    if (!Array.isArray(cat?.people) || !cat.people.length || cat.people.some(p => !p?.id || !p.body)) throw new Error();
    if (!CC.outfits) CC.outfits = (await ccFetch('creator/outfits.json', {})).outfits || {};
    if (!CC.framing) {
      const f = await ccFetch('creator/framing.json', null);
      const vector = (v, n) => Array.isArray(v) && v.length === n && v.every(Number.isFinite);
      CC.framing = f && vector(f.full, 2) && vector(f.face, 2) && vector(f.default, 3) && Number.isFinite(f.ground)
        && f.people && Object.values(f.people).every(p => vector(p, 3)) ? f
        : { full: [691, 1037], face: [807, 1080], default: [0.21, 261, 112], ground: 0.86, people: {} };
    }
    if (!CC.pc) CC.pc = ccPiecesIndex(await ccFetch('creator/pieces.json', {}));
    reason = 'SixM could not read your saved character. Check your account and try again. Your look has not changed.';
    if (epoch !== CC.epoch) return;
    const r = await ccRead(msix.request('launcher.look', { action: 'get' }));
    if (epoch !== CC.epoch) return;
    if (!r || typeof r.model !== 'string') throw new Error();
    CC.cat = cat;
    ccTake(r);
    const p = CC.cat.people.find((x) => x.id === r.model);
    if (p) { CC.sex = p.body; CC.group = 'all'; CC.index = ccPeople().indexOf(p); }
    // A person chosen in game that this launcher has no pictures of (the game offers more people than were rendered).
    CC.elsewhere = r.serial && r.model && !p ? r.model : '';
    ccOutfitReset();
    CC.opened = CC.snap && CC.snap.model !== null ? ccCopy(CC.snap) : null;
    reason = 'SixM could not display this character. Try again or repair SixM.';
    CC.ready = true;
    editor.hidden = false;
    status.hidden = true;
    ccUpdate(true);
  } catch {
    if (epoch !== CC.epoch) return;
    CC.ready = false;
    editor.hidden = true;
    status.hidden = false;
    fill(status, h('b', {}, 'Character unavailable'), h('p', {}, reason),
      h('button', { class: 'btn', id: 'cc-retry', onclick: () => quiet(ccLoad()) }, 'Try again'),
      S.canRepair ? repairButton() : null);
  }
}

// 0.2.41 Switch account: each account has its own look (the backend swaps it). The page forgets what the previous
// account chose or was browsing and reads the new account's look.
function ccReload() {
  if (!ccAuto) return;
  ccAuto.reset(); // a change waiting to be saved belonged to the account that left
  CC.saving = false;
  ++CC.loadSeq; // an earlier account's image may still be decoding
  Object.assign(CC, { saved: null, snap: null, elsewhere: '', sex: 'male', group: 'all', index: 0, angle: 0, autoAngle: false, zoom: 1, pan: 0, sub: '', tab: 'you',
    rowOf: {}, fat: 0, muscle: 0, outfit: 0, type: 'own', parts: {}, face: {}, pieces: {}, ink: [], inkBrowse: 0, inkColour: 0, opened: null, lookFp: null });
  if (!CC.built) return; // the first visit loads it
  quiet(ccLoad());
}
// The backend swapped the look (another account signed in, or the account owning it was removed from this PC).
msix.on('launcher.look', () => ccReload());

// ---- page ---------------------------------------------------------------------------------------------------------
function renderCharacter() {
  const page = $('#page-character');
  if (!ccAuto) throw new Error('Missing creator-autosave.js');
  if (!CC.built || !$('#cc') || !$('#cc-load')) {
    CC.ready = CC.built = false;
    const buf = (cls) => h('img', { class: cls, alt: '', draggable: 'false', decoding: 'async' });
    fill(page, h('div', { class: 'group', id: 'cc-load', role: 'status' }),
      h('div', { class: 'cc', id: 'cc' },
        h('div', { class: 'cc-stage', id: 'cc-stage', tabindex: '-1', 'aria-label': 'Your character. Drag to turn, scroll to zoom.' },
          h('div', { class: 'cc-drift' },
            h('div', { class: 'cc-world', id: 'cc-world' },
              // The studio's sky and coast without the person (tools/creator/creator_backdrop.py), far wider than the
              // render: the render's feathered edges melt into it, and it moves with the camera.
              h('div', { class: 'cc-sky' }, h('img', { src: 'creator/backdrop.webp', alt: '', draggable: 'false' })),
              buf('cc-full a'), buf('cc-full b'), buf('cc-face a'), buf('cc-face b'))),
          h('div', { class: 'cc-shade' }),
          h('div', { class: 'cc-loading', id: 'cc-loading', hidden: true }),
          h('div', { class: 'cc-missing', id: 'cc-missing', hidden: true }, h('span', { html: ICON.user }),
            h('b', {}, 'Preview not installed'), h('small', {}, 'The game’s pictures of this person are missing from this launcher.')),
          h('div', { class: 'cc-view', id: 'cc-view' }),
          h('div', { class: 'cc-strip', id: 'cc-strip', role: 'listbox', 'aria-label': 'People' })),
        h('div', { class: 'cc-panel' },
          h('div', { class: 'cc-head' },
            h('div', { class: 'cc-eyebrow' }, h('span', {}, 'SixM Online'), h('i'), h('b', { id: 'cc-state' })),
            h('h1', { class: 'cc-title' }, 'Your character'),
            h('p', { class: 'cc-subtitle' }, 'Pick a person, dress them, and that is how everyone on the server sees you.')),
          h('div', { class: 'cc-tabs', id: 'cc-tabs', role: 'tablist' }),
          h('div', { class: 'cc-crumb', id: 'cc-crumb', hidden: true }),
          h('div', { class: 'cc-list', id: 'cc-list', role: 'listbox' }),
          h('div', { class: 'cc-info', id: 'cc-info' }),
          h('div', { class: 'cc-keys', id: 'cc-keys' }))));
    const stage = $('#cc-stage');
    stage.addEventListener('pointerdown', (e) => {
      if (e.target.closest('.cc-strip')) return;
      CC.drag = { x: e.clientX, y: e.clientY, angle: CC.angle, pan: CC.pan, turned: false };
      stage.setPointerCapture(e.pointerId);
    });
    stage.addEventListener('pointermove', (e) => {
      if (!CC.drag) return;
      CC.pad = false;
      const steps = Math.round((e.clientX - CC.drag.x) / 80);
      const angle = ccWrap(CC.drag.angle - steps * 60, 360);
      if (angle !== CC.angle) { CC.angle = angle; CC.autoAngle = false; ccUpdate(); }
      const pan = CC.drag.pan - (e.clientY - CC.drag.y) / ccCam.scale;
      if (Math.abs(pan - CC.pan) > 0.5) { CC.pan = pan; ccCamera(true); }
    });
    const end = () => { CC.drag = null; };
    stage.addEventListener('pointerup', end);
    stage.addEventListener('pointercancel', end);
    stage.addEventListener('wheel', (e) => {
      e.preventDefault();
      CC.zoom = Math.max(0.55, Math.min(2.6, CC.zoom * Math.exp(-e.deltaY * 0.0015)));
      ccCamera(true);
    }, { passive: false });
    for (const img of document.querySelectorAll('.cc-world img')) img.addEventListener('error', () => { img.dataset.bad = '1'; ccMissing(); });
    if (typeof ResizeObserver === 'function') new ResizeObserver(() => ccCamera(true)).observe(stage);
    CC.built = true;
    quiet(ccLoad());
  }
  ccUpdate();
  ccPadWatch();
  ccTip();
}

// Show once per launcher run unless the player opts out (creator_tip). Screenshots (--page)
// skip it unless their scenario is creator-tip.
function ccTip() {
  if (CC.tipShown || S.settings.creator_tip === false || $('#modal-root').childElementCount) return;
  if (params.has('page') && !SELFTEST && params.get('scenario') !== 'creator-tip') return;
  CC.tipShown = true;
  const root = $('#modal-root');
  const done = (never = false) => {
    openDialog = null;
    fill(root);
    document.removeEventListener('keydown', key, true);
    if (never === true) quiet(msix.request('launcher.settings', { creator_tip: false }).then((r) => apply(r)));
  };
  const key = (e) => {
    if (e.key === 'Escape' || e.key === 'Backspace') { e.preventDefault(); e.stopPropagation(); done(); }
  };
  dialogOpens(() => done());
  document.addEventListener('keydown', key, true);
  fill(root, h('div', { class: 'modal-back', onclick: (e) => { if (e.target === e.currentTarget) done(); } },
    h('div', { class: 'modal cc-tip', id: 'cc-tip', role: 'dialog', 'aria-modal': 'true', 'aria-labelledby': 'cc-tip-title' },
      h('div', { class: 'cc-tip-kicker' }, h('i'), 'Character'),
      h('h2', { id: 'cc-tip-title' }, 'Customise your character in game'),
      h('p', {}, 'In game, you see a live preview on your own character and every change straight away.'),
      h('div', { class: 'cc-tip-path', 'aria-label': 'Join a SixM Online server, then F8, Online, Character, Edit Appearance' },
        h('span', { class: 'cc-tip-step' }, 'In game press'),
        ...['F8', 'Online', 'Character', 'Edit Appearance'].map((x, i) => h('kbd', { class: i ? '' : 'key' }, x))),
      h('div', { class: 'modal-actions' },
        h('button', { class: 'btn quiet', id: 'cc-tip-never', onclick: () => done(true) }, 'Don\u2019t show again'),
        h('button', { class: 'btn primary', id: 'cc-tip-ok', onclick: done }, 'Got it')))));
  setTimeout(() => { const b = $('#cc-tip-ok'); if (b) b.focus(); }, 0);
}

// Everything the panel shows, from the state. `person` is true when the person (or their pictures) may have changed.
function ccUpdate(person) {
  if (!CC.ready || !$('#cc')) return;
  const rows = ccRows();
  if (ccRowIndex() >= rows.length) ccSetRow(Math.max(0, rows.length - 1));
  const sel = ccRowIndex();
  fill($('#cc-tabs'), CC_TABS.map(([k, label]) => {
    const empty = k === 'ink' ? !ccGroupsOf('ink').length : !['you', 'face', 'finish'].includes(k) && !ccSlots(k).length;
    return h('button', { class: 'cc-tab' + (k === CC.tab ? ' on' : '') + (empty ? ' empty' : ''), role: 'tab', 'aria-selected': k === CC.tab ? 'true' : 'false',
      onclick: () => ccTab(k) }, label);
  }));
  const crumb = $('#cc-crumb');
  crumb.hidden = !CC.sub;
  if (CC.sub) fill(crumb, h('button', { onclick: () => ccSub('') }, '‹ You'), h('span', {}, 'Body parts'));
  const list = $('#cc-list');
  list.classList.toggle('sub', !!CC.sub);
  fill(list, rows.length ? rows.map((r, i) => ccRowEl(r, i === sel, i)) : ccEmpty(), CC.tab === 'finish' ? ccSummary() : null);
  ccScrollTo(list, list.querySelector('.cc-row.sel'), false);
  const row = rows[sel];
  const info = $('#cc-info');
  fill(info, CC.elsewhere && !CC.sub && CC.tab === 'you' && ccRowIndex() < 3
    ? [h('span', {}, 'You saved a person in game that this launcher has no pictures of. Saving here replaces them.'), h('em', {}, CC.elsewhere)]
    : row ? [h('span', {}, row.desc || ''), row.inGame ? h('em', {}, CC_SHOWS_IN_GAME) : null] : h('span', {}, ''));
  ccStatus();
  ccWatchLook();
  ccKeys(row);
  ccStrip(row && row.key === 'person', person);
  ccShow(person);
}
// Finish: what the look is, in a few lines.
function ccSummary() {
  const p = ccPerson(), outfits = ccOutfits();
  const pieces = Object.values(CC.pieces), shaped = Object.keys(ccClean(CC.face)).length;
  const line = (k, v) => h('div', {}, h('span', {}, k), h('b', {}, v));
  return h('div', { class: 'cc-summary' },
    line('Person', p ? p.label : 'Nobody'),
    line('Outfit', outfits.length ? (CC.outfit + 1) + ' of ' + outfits.length : 'Their own'),
    line('Build', ccTypeLabel(CC.type) + (CC.fat || CC.muscle ? ', fat ' + ccSigned(CC.fat) + ', muscle ' + ccSigned(CC.muscle) : '')),
    line('Face', shaped ? shaped + ' changed' : 'Their own'),
    line('Clothes', pieces.length ? pieces.filter((v) => v !== 'off').length + ' on, ' + pieces.filter((v) => v === 'off').length + ' taken off' : 'Their own'),
    line('Tattoos', CC.ink.length ? CC.ink.length + ' on' : 'Their own'));
}
function ccEmpty() {
  const label = (CC_TABS.find((t) => t[0] === CC.tab) || ['', ''])[1];
  return h('div', { class: 'cc-empty' }, h('b', {}, label + ' come with the game’s item list'),
    h('span', {}, 'This launcher has no ' + label.toLowerCase() + ' it can put on people yet. Until then each person wears their own (You > Another outfit of theirs).'));
}
function ccRowEl(r, sel, i) {
  const pick = () => { if (ccRowIndex() !== i) { ccSetRow(i); ccUpdate(); } };
  const disabled = r.disabled && r.disabled();
  const cls = 'cc-row cc-k-' + r.kind + (sel ? ' sel' : '') + (disabled ? ' off' : '') + (r.primary ? ' primary' : '');
  if (r.kind === 'seg') {
    return h('div', { class: cls, role: 'option', 'aria-selected': sel ? 'true' : 'false', onclick: pick },
      r.options.map(([v, label]) => h('button', { class: 'cc-seg' + (r.get() === v ? ' on' : ''), tabindex: '-1',
        onclick: (e) => { e.stopPropagation(); pick(); if (r.get() !== v) { r.change(1); ccAfter(r); } } }, label)));
  }
  if (r.kind === 'btn' || r.kind === 'nav') {
    return h('div', { class: cls, role: 'option', 'aria-selected': sel ? 'true' : 'false', onclick: pick,
      ondblclick: () => ccActivate() },
      h('span', { class: 'cc-label' }, r.kind === 'nav' && r.key === 'back' ? '‹ ' + r.label : r.label),
      r.count || r.kind === 'nav' ? h('span', { class: 'cc-value' }, r.count ? r.count() : '', r.kind === 'nav' && r.key !== 'back' ? h('i', { class: 'cc-go' }, '›') : null) : null,
      sel && !disabled && (r.act) ? h('button', { class: 'cc-do', tabindex: '-1', onclick: (e) => { e.stopPropagation(); ccActivate(); } }, r.kind === 'nav' ? 'Open' : 'Enter') : null);
  }
  // 0.2.43: every selector (pick or slider) has one layout, chosen or not, so nothing moves when the row is chosen:
  //   LABEL ............................ [action] count       (top line: the count always in the same place)
  //   \u2039            value, centred              \u203a            (arrows fixed at both ends; a slider's track between them)
  // Being chosen only changes colours (the frame and the bar on the left), never the layout.
  const count = r.count ? r.count() : '';
  const arrow = (d, ch) => h('i', { class: 'cc-arrow' + (r.change ? '' : ' none'), 'aria-hidden': 'true',
    onclick: (e) => { e.stopPropagation(); if (!sel) pick(); ccChange(d); } }, ch);
  let middle;
  if (r.kind === 'slider') {
    const v = r.get() || 0, span = r.hi - r.lo, zero = (0 - r.lo) / span * 100, at = (v - r.lo) / span * 100;
    middle = h('span', { class: 'cc-track' }, h('span', { class: 'cc-fill', style: 'left:' + Math.min(zero, at) + '%;width:' + Math.abs(at - zero) + '%' }),
      h('span', { class: 'cc-zero', style: 'left:' + zero + '%' }), h('span', { class: 'cc-knob', style: 'left:' + at + '%' }));
  } else middle = h('span', { class: 'cc-v', title: String(r.value()) }, r.value());
  const top = h('span', { class: 'cc-top' }, h('span', { class: 'cc-label' }, r.label),
    r.act ? h('button', { class: 'cc-do inline', tabindex: '-1', onclick: (e) => { e.stopPropagation(); if (!sel) pick(); ccActivate(); } },
      r.actLabel ? r.actLabel() : 'Enter') : null,
    h('span', { class: 'cc-count' }, r.kind === 'slider' ? r.value() : count));
  const el = h('div', { class: cls + ' cc-sel2', role: 'option', 'aria-selected': sel ? 'true' : 'false', onclick: pick },
    top, h('span', { class: 'cc-value' }, arrow(-1, '\u2039'), middle, arrow(1, '\u203a')));
  if (r.colours && r.colours().length > 1) {
    // The colours of the chosen piece: a swatch for each (at most 9 shown, around the chosen one), its name, n of N.
    const cs = r.colours(), c = r.colour();
    const from = Math.max(0, Math.min(c - 4, cs.length - 9));
    el.classList.add('has-colours');
    el.append(h('span', { class: 'cc-colours' },
      cs.slice(from, from + 9).map((col, k) => {
        const ci = from + k, bg = ccSwatch(col.label);
        return h('i', { class: 'cc-swatch' + (ci === c ? ' on' : '') + (bg ? '' : ' plain'), style: bg ? 'background:' + bg : null, title: col.label || 'Colour ' + (ci + 1),
          onclick: (e) => { e.stopPropagation(); if (!sel) pick(); r.setColour(ci - c); ccAfter(r); } }, bg ? null : String(ci + 1));
      }),
      h('span', { class: 'cc-cname' }, cs[c].label && cs[c].label !== 'no name in the game' ? cs[c].label : 'Colour ' + (c + 1)),
      h('span', { class: 'cc-ccount' }, (c + 1) + ' of ' + cs.length)));
  }
  return el;
}

// The key hints along the bottom: what the keys (or the controller's buttons) do on this row.
function ccKeys(row) {
  const pad = CC.pad;
  const k = (key, padKey, label) => h('span', { class: 'cc-key' }, h('kbd', {}, pad ? padKey : key), label);
  const keys = [k('↑↓', 'D-pad', 'Choose')];
  if (row && row.change) keys.push(k('←→', 'D-pad', 'Change'));
  if (row && row.act) keys.push(k('Enter', 'A', row.actLabel ? row.actLabel() : row.kind === 'nav' ? 'Open' : 'Select'));
  if (row && row.colours && row.colours().length > 1) keys.push(k('C', 'Y', 'Colour'));
  if (row && row.key === 'person') keys.push(k('R', 'X', 'Random'));
  else if (row && row.reset) keys.push(k('Del', 'X', row.resetLabel ? row.resetLabel() : row.kind === 'slider' ? 'Reset' : 'Take off'));
  keys.push(k('Tab', 'LB RB', 'Part'), k('Q E', 'RS', 'Turn'));
  if (CC.sub) keys.push(k('Esc', 'B', 'Back'));
  fill($('#cc-keys'), keys);
}

// Keeps the chosen row (or face) in view by scrolling only its own list: scrollIntoView would also scroll the stage.
function ccScrollTo(box, el, across) {
  if (!el) return;
  if (across) {
    const want = el.offsetLeft + el.offsetWidth / 2 - box.clientWidth / 2;
    box.scrollTo({ left: Math.max(0, want), behavior: 'smooth' });
    return;
  }
  const top = el.offsetTop - box.offsetTop, pad = 14;
  if (top < box.scrollTop + pad) box.scrollTop = Math.max(0, top - pad);
  else if (top + el.offsetHeight > box.scrollTop + box.clientHeight - pad) box.scrollTop = top + el.offsetHeight - box.clientHeight + pad;
}

// The faces of the people Person goes through, along the bottom of the picture while Person is chosen.
function ccStrip(show, rebuild) {
  const strip = $('#cc-strip');
  if (!strip) return;
  strip.classList.toggle('on', !!show);
  if (!show) return;
  const people = ccPeople();
  if (rebuild || strip.dataset.list !== CC.sex + '/' + CC.group) {
    strip.dataset.list = CC.sex + '/' + CC.group;
    fill(strip, people.map((p, i) => h('button', { class: 'cc-thumb', title: p.label, role: 'option', tabindex: '-1', 'data-i': i,
      onclick: () => { CC.index = i; ccOutfitReset(); ccDropMisfits(); ccUpdate(true); } },
      h('img', { src: ccImg(p.id, 'face', 0), alt: '', loading: 'lazy', draggable: 'false', onerror: (e) => { e.target.style.visibility = 'hidden'; } }))));
  }
  for (const b of strip.children) b.classList.toggle('sel', Number(b.dataset.i) === CC.index);
  ccScrollTo(strip, strip.querySelector('.sel'), true);
}

// ---- the camera ---------------------------------------------------------------------------------------------------
// The view the camera wants now: the chosen row's (Auto), or the one Finish > Camera holds.
function ccWantedView() {
  if (CC.mode !== 'auto') return CC.mode;
  const row = ccRow();
  if (!row || !row.frame) return CC.view || 'full';
  return row.frame;
}
// Where the person is in their full-body render: the close-up's placement (framing.json) gives the head; the ground
// is at the same height in every render (the studio camera is fixed to the person).
function ccAnchors() {
  const p = ccPerson(), f = CC.framing;
  const [W, H] = f.full, [FW, FH] = f.face;
  const [k, x, y] = (p && f.people[p.id]) || f.default;
  const face = { x, y, w: FW * k, h: FH * k };
  const hx = x + face.w / 2, hy = y + face.h * 0.45;
  const top = hy - face.h * 0.27, ground = H * f.ground;
  return { W, H, face, hx, hy, top, ground, L: ground - top };
}
// A view is a point the camera centres (cx, cy, in render pixels) and how much of the render's height it shows.
function ccFrameRect(view) {
  const a = ccAnchors();
  const turn = Math.cos(CC.angle * Math.PI / 180);
  const cx = a.W / 2 + (a.hx - a.W / 2) * turn;
  switch (view) {
    case 'head': return { cx: a.W / 2 + (a.face.x + a.face.w / 2 - a.W / 2) * turn, cy: a.face.y + a.face.h * 0.5, span: a.face.h, face: true };
    case 'chest': return { cx, cy: a.hy + 0.15 * a.L, span: 0.46 * a.L };
    case 'waist': return { cx, cy: a.hy + 0.25 * a.L, span: 0.66 * a.L };
    case 'hands': return { cx, cy: a.hy + 0.44 * a.L, span: 0.5 * a.L };
    case 'hips': case 'hipsback': return { cx, cy: a.hy + 0.47 * a.L, span: 0.52 * a.L };
    case 'legs': return { cx, cy: a.hy + 0.64 * a.L, span: 0.7 * a.L };
    case 'feet': return { cx, cy: a.ground - 0.1 * a.L, span: 0.36 * a.L };
    default: return { cx, cy: (a.top + a.ground) / 2 + 0.02 * a.L, span: (a.ground - a.top) * 1.2 };
  }
}
// Views that look at the back turn the person round (unless you turned them yourself).
const ccViewAngle = (view) => (view === 'back' || view === 'hipsback' ? 180 : 0);

const ccCam = { scale: 1 };
// Moves the camera to the wanted view. `now` skips the glide (resizing, dragging, zooming).
function ccCamera(now) {
  const stage = $('#cc-stage'), world = $('#cc-world');
  if (!stage || !CC.framing || !ccPerson()) return;
  const view = ccWantedView();
  const r = ccFrameRect(view);
  const W = stage.clientWidth, H = stage.clientHeight;
  const panel = $('.cc-panel');
  const left = panel ? Math.min(panel.getBoundingClientRect().right - stage.getBoundingClientRect().left, W * 0.62) : 0;
  const bottom = 64; // the key hints
  const span = r.span / CC.zoom;
  let s = (H - bottom - 24) * (r.face ? 1.0 : 0.94) / span;
  // The head close-up fills the picture's height; the full-body render behind it fades out (.face-on), so only the sky
  // shows either side of it.
  if (r.face && CC.zoom === 1) s = Math.max(s, (H + 8) / ccAnchors().face.h);
  const cx = left + (W - left) * 0.5;
  // The close-up sits on the bottom edge (its shoulders run out of the picture); everything else is centred above the hints.
  const cy = r.face && CC.zoom === 1 ? H + 4 - (r.span / 2) * s : (H - bottom) * 0.5;
  const tx = cx - r.cx * s, ty = cy - (r.cy + CC.pan) * s;
  ccCam.scale = s;
  world.classList.toggle('now', !!now);
  world.style.transform = 'translate3d(' + tx.toFixed(1) + 'px,' + ty.toFixed(1) + 'px,0) scale(' + s.toFixed(4) + ')';
  // The close-up shows on the head view from the front, unless you zoomed well out of it.
  const faceOn = !!r.face && CC.angle === 0 && CC.zoom >= 0.9;
  world.classList.toggle('face-on', faceOn);
  const v = $('#cc-view');
  if (v) v.textContent = (CC_VIEWS.find((x) => x[0] === view) || [0, view === 'hips' || view === 'hipsback' ? 'Hips' : 'Full body'])[1].toUpperCase()
    + (CC.angle ? '  ·  ' + CC.angle + '°' : '');
}

// Double-buffered pictures: the next one is decoded before it replaces the shown one, so nothing flashes or jumps.
async function ccSwap(cls, src, place) {
  const imgs = [...document.querySelectorAll('.cc-world .' + cls)];
  const shown = imgs.find((i) => i.classList.contains('on')) || imgs[1];
  const next = imgs[0] === shown ? imgs[1] : imgs[0];
  if (shown.getAttribute('src') === src && shown.classList.contains('on')) { if (place) place(shown); return; }
  next.dataset.bad = '';
  next.setAttribute('src', src);
  if (place) place(next);
  // A newer choice may replace this picture while it decodes (holding an arrow key): only the latest one counts.
  let ok = true;
  try { await next.decode(); } catch { ok = false; }
  if (next.getAttribute('src') !== src) return null;
  next.dataset.bad = ok ? '' : '1';
  return () => { next.classList.add('on'); shown.classList.remove('on'); };
}
// Shows the chosen person at the chosen angle and moves the camera. A new person cross-fades in.
async function ccShow(person) {
  const p = ccPerson();
  if (!p || !CC.framing) { ccMissing(); return; }
  const view = ccWantedView();
  // Rows that look at the back turn the person round; leaving them turns the person back, unless you turned them.
  const want = ccViewAngle(view);
  if (want && (CC.angle === 0 || CC.autoAngle)) { CC.angle = want; CC.autoAngle = true; }
  else if (!want && CC.autoAngle) { CC.angle = 0; CC.autoAngle = false; }
  if (view !== CC.view) { CC.zoom = 1; CC.pan = 0; }
  CC.view = view;
  const seq = ++CC.loadSeq;
  const a = ccAnchors();
  const placeFace = (img) => { img.style.left = a.face.x + 'px'; img.style.top = a.face.y + 'px'; img.style.width = a.face.w + 'px'; img.style.height = a.face.h + 'px'; };
  const angle = CC_ANGLES.includes(CC.angle) ? CC.angle : 0;
  const slow = setTimeout(() => { if (seq === CC.loadSeq) $('#cc-loading').hidden = false; }, 140);
  const [a1, a2] = await Promise.all([ccSwap('cc-full', ccImg(p.id, 'full', angle)), ccSwap('cc-face', ccImg(p.id, 'face', 0), placeFace)]);
  clearTimeout(slow);
  if (seq !== CC.loadSeq) return; // something newer was chosen meanwhile
  $('#cc-loading').hidden = true;
  const world = $('#cc-world');
  world.classList.toggle('turning', !person && !!a1);
  if (a1) a1();
  if (a2) a2();
  ccMissing();
  ccCamera(false);
  if (person) ccWarm(p);
}
function ccWarm(p) {
  // The other angles of this person, and the people either side, so turning and browsing never wait on a load.
  for (const a of CC_ANGLES) { const i = new Image(); i.src = ccImg(p.id, 'full', a); }
  const people = ccPeople();
  for (const d of [1, -1]) {
    const q = people[ccWrap(CC.index + d, people.length)];
    if (q) { const i = new Image(); i.src = ccImg(q.id, 'full', 0); const j = new Image(); j.src = ccImg(q.id, 'face', 0); }
  }
}
function ccMissing() {
  const shown = document.querySelector('.cc-world .cc-full.on');
  const m = $('#cc-missing');
  if (!m || !CC.ready) return;
  const person = ccPerson();
  m.hidden = !!(person && shown && shown.dataset.bad !== '1');
  if (!m.hidden) {
    m.querySelector('b').textContent = person ? 'Preview unavailable' : 'No matching characters';
    m.querySelector('small').textContent = person ? 'Try another character or repair SixM to restore the pictures.'
      : 'Choose another body or change Show to Everyone.';
  }
}

// ---- actions ------------------------------------------------------------------------------------------------------
function ccAfter(row) {
  // Choosing a person or what Person goes through changes the pictures; anything else only the panel and camera.
  const person = row && ['sex', 'person', 'group'].includes(row.key);
  if (person) ccDropMisfits();
  ccUpdate(person);
}
function ccChange(dir) {
  const row = ccRow();
  if (!row || !row.change || (row.disabled && row.disabled())) return;
  row.change(dir);
  ccAfter(row);
}
function ccActivate() {
  const row = ccRow();
  if (!row || (row.disabled && row.disabled())) return;
  if (row.act) { row.act(); if (row.key !== 'save' && row.key !== 'story') ccAfter(row); return; }
  if (row.colours && row.colours().length > 1) { row.setColour(1); ccAfter(row); }
}
function ccReset() {
  const row = ccRow();
  if (row && row.reset) { row.reset(); ccAfter(row); }
}
function ccRandom() {
  const n = ccPeople().length;
  if (n < 2) return;
  let i = CC.index;
  while (i === CC.index) i = Math.floor(Math.random() * n);
  CC.index = i;
  ccOutfitReset();
  ccDropMisfits();
  ccUpdate(true);
}
function ccTurn(dir) {
  CC.angle = ccWrap(CC.angle + dir * 60, 360);
  CC.autoAngle = false;
  ccUpdate();
}
function ccTab(tab) {
  if (tab === CC.tab) return;
  CC.tab = tab;
  CC.sub = '';
  const list = $('#cc-list');
  if (list) { list.classList.remove('in'); void list.offsetWidth; list.classList.add('in'); }
  ccUpdate();
}
function ccSub(sub) {
  CC.sub = sub;
  const list = $('#cc-list');
  if (list) { list.classList.remove('in'); void list.offsetWidth; list.classList.add('in'); }
  ccUpdate();
}
function ccUndo() {
  const s = CC.opened;
  if (!s) return;
  CC.fat = s.fat; CC.muscle = s.muscle; CC.type = s.type; CC.parts = { ...s.parts }; CC.face = { ...s.face }; CC.pieces = { ...s.pieces }; CC.ink = [...s.ink];
  const p = CC.cat.people.find((x) => x.id === s.model);
  if (p) { CC.sex = p.body; CC.group = 'all'; CC.index = ccPeople().indexOf(p); }
  const i = ccOutfits().indexOf(s.outfit);
  CC.outfit = i > 0 ? i : 0;
  ccAfter({ key: 'person' }); // the pictures change; the look it goes back to is saved like any change
}
// Undo is offered while the look differs from the one the page opened with.
function ccChangedSinceOpen() {
  const s = CC.opened, n = ccLookNow();
  if (!s) return false;
  return s.model !== n.model || s.fat !== n.fat || s.muscle !== n.muscle || s.type !== n.type || !ccSame(s.parts, n.parts) ||
    !ccSame(s.face, n.face) || s.outfit !== n.outfit || JSON.stringify(ccPiecesClean(s.pieces)) !== JSON.stringify(n.pieces) ||
    JSON.stringify(s.ink) !== JSON.stringify(n.ink);
}
// Every path that changes the look (rows, the faces strip, Random, Undo) ends in ccUpdate: a look different from the
// last one seen there is a change to save. The camera and turning are not the look. The first look seen after loading
// is only remembered (opening the page saves nothing).
function ccWatchLook() {
  if (!CC.cat || !CC.snap) return;
  const fp = JSON.stringify(ccLookNow());
  if (CC.lookFp === null) { CC.lookFp = fp; return; }
  if (fp === CC.lookFp) return;
  CC.lookFp = fp;
  if (ccDirty()) ccAuto.changed();
}
// The status in the corner: what auto-save is doing.
function ccStatus() {
  const st = $('#cc-state');
  if (!st) return;
  const a = ccAuto.state, story = CC.snap && CC.snap.model === '' && !ccDirty();
  const none = !CC.snap || CC.snap.model === null;
  const [text, cls] = a === 'retrying' ? ['Couldn\u2019t save \u2014 retrying', 'dirty']
    : a === 'saving' || a === 'pending' || CC.saving ? ['Saving\u2026', 'busy']
    : none ? ['Saves automatically', ''] : story ? ['Saved: story character', 'ok'] : ['Saved', 'ok'];
  st.textContent = text;
  st.className = cls;
}
// One auto-save: the look on the page now, as the Save row sends it. The page keeps what the player is doing (a save
// that answers late never puts back an older look); `snap` becomes what was sent.
async function ccAutoSave() {
  if (!CC.ready || !CC.snap || !ccDirty() || !ccPerson()) return;
  const epoch = CC.epoch;
  const look = ccLookNow();
  const r = await msix.request('launcher.look', { action: 'set', model: look.model, fat: look.fat, muscle: look.muscle, type: look.type,
    parts: look.parts, face: look.face, outfit: look.outfit, pieces: look.pieces, ink: look.ink });
  if (epoch !== CC.epoch) return;
  if (!r || !r.serial) throw new Error('not saved');
  CC.saved = look.model;
  CC.snap = ccCopy(look);
  if (!CC.opened) CC.opened = ccCopy(look);
  CC.elsewhere = '';
}
async function ccSave(story) {
  if (!CC.ready) return;
  const epoch = CC.epoch;
  const p = ccPerson();
  if (!story && p) { if (!ccDirty()) return; ccAuto.changed(); await ccAuto.flush(); return ccUpdate(); }
  if (CC.saving || (!story && !p)) return;
  ccAuto.reset();
  CC.saving = true;
  ccUpdate();
  try {
    const look = ccLookNow();
    const body = story ? { model: '' } : { model: look.model, fat: look.fat, muscle: look.muscle, type: look.type, parts: look.parts,
      face: look.face, outfit: look.outfit, pieces: look.pieces, ink: look.ink };
    const r = await act('launcher.look', { action: 'set', ...body }, story ? 'Saved: you’ll play as the story character.'
      : 'Saved. You’ll be ' + p.label + ' when you join a SixM Online server.');
    if (epoch !== CC.epoch) return;
    ccTake(r);
    CC.elsewhere = '';
    if (story) { CC.fat = 0; CC.muscle = 0; }
    if (!CC.opened && CC.snap) CC.opened = ccCopy(CC.snap);
  } catch { /* act() showed why */ }
  if (epoch !== CC.epoch) return;
  CC.saving = false;
  ccUpdate();
}

// ---- keyboard and controller ----------------------------------------------------------------------------------------
function ccMove(d) {
  const rows = ccRows();
  if (!rows.length) return;
  ccSetRow(ccWrap(ccRowIndex() + d, rows.length));
  ccUpdate();
}
function ccTabStep(d) {
  const i = CC_TABS.findIndex((t) => t[0] === CC.tab);
  ccTab(CC_TABS[ccWrap(i + d, CC_TABS.length)][0]);
}
document.addEventListener('keydown', (e) => {
  if (!CC.ready || S.page !== 'character' || e.target.closest('input, textarea, select') || $('#modal-root').childElementCount) return;
  const k = e.key;
  if (CC.pad) { CC.pad = false; ccKeys(ccRow()); }
  if (k === 'ArrowUp' || k === 'ArrowDown') ccMove(k === 'ArrowUp' ? -1 : 1);
  else if (k === 'ArrowLeft' || k === 'ArrowRight') ccChange(k === 'ArrowLeft' ? -1 : 1);
  else if (k === 'Tab' || k === 'PageDown' || k === 'PageUp') ccTabStep(k === 'PageUp' || (k === 'Tab' && e.shiftKey) ? -1 : 1);
  else if (k === 'q' || k === 'Q' || k === 'e' || k === 'E') ccTurn(k === 'q' || k === 'Q' ? 1 : -1);
  else if ((k === 's' || k === 'S') && e.ctrlKey) quiet(ccSave());
  else if (k === 'Enter') ccActivate();
  else if (k === 'c' || k === 'C') { const r = ccRow(); if (r && r.setColour) { r.setColour(e.shiftKey ? -1 : 1); ccAfter(r); } else return; }
  else if ((k === 'r' || k === 'R') && CC.tab === 'you' && !CC.sub) ccRandom();
  else if (k === 'Delete' || (k === 'Backspace' && !CC.sub)) ccReset();
  else if ((k === 'Escape' || k === 'Backspace') && CC.sub) ccSub('');
  else if (k === '+' || k === '=' || k === '-') { CC.zoom = Math.max(0.55, Math.min(2.6, CC.zoom * (k === '-' ? 0.85 : 1.18))); ccCamera(false); }
  else return;
  e.preventDefault();
});
// A controller (Xbox layout, the browser's standard mapping): D-pad choose and change, A select, X random or take off,
// Y colour, LB and RB part, B back, right stick turn, triggers zoom. Read only while this page is shown.
const ccPadState = { held: {}, next: {}, running: false };
function ccPadWatch() {
  if (ccPadState.running || !navigator.getGamepads) return;
  ccPadState.running = true;
  const loop = (t) => {
    if (S.page !== 'character') { ccPadState.running = false; return; }
    if (!CC.ready || $('#modal-root').childElementCount) { requestAnimationFrame(loop); return; }
    const pad = [...navigator.getGamepads()].find((g) => g && g.connected && g.mapping === 'standard');
    if (pad) {
      const fire = (id, down, fn, repeat) => {
        if (!down) { ccPadState.held[id] = false; return; }
        if (!ccPadState.held[id]) { ccPadState.held[id] = true; ccPadState.next[id] = t + 380; ccPadUse(); fn(); }
        else if (repeat && t >= ccPadState.next[id]) { ccPadState.next[id] = t + 110; fn(); }
      };
      const b = (i) => !!(pad.buttons[i] && pad.buttons[i].pressed);
      const ax = (i) => pad.axes[i] || 0;
      if ($('#cc-tip')) { // the tip first: A or B closes it, X selects "Don't show this again"
        fire('a', b(0), () => $('#cc-tip-ok').click());
        fire('b', b(1), () => $('#cc-tip-ok').click());
        fire('x', b(2), () => $('#cc-tip-never').click());
        requestAnimationFrame(loop);
        return;
      }
      fire('up', b(12) || ax(1) < -0.6, () => ccMove(-1), true);
      fire('down', b(13) || ax(1) > 0.6, () => ccMove(1), true);
      fire('left', b(14) || ax(0) < -0.6, () => ccChange(-1), true);
      fire('right', b(15) || ax(0) > 0.6, () => ccChange(1), true);
      fire('a', b(0), () => ccActivate());
      fire('b', b(1), () => { if (CC.sub) ccSub(''); });
      fire('x', b(2), () => { const r = ccRow(); if (r && r.key === 'person') ccRandom(); else ccReset(); });
      fire('y', b(3), () => { const r = ccRow(); if (r && r.setColour) { r.setColour(1); ccAfter(r); } });
      fire('lb', b(4), () => ccTabStep(-1));
      fire('rb', b(5), () => ccTabStep(1));
      fire('rsl', ax(2) < -0.6, () => ccTurn(1), true);
      fire('rsr', ax(2) > 0.6, () => ccTurn(-1), true);
      const zoom = (pad.buttons[7] ? pad.buttons[7].value : 0) - (pad.buttons[6] ? pad.buttons[6].value : 0);
      if (Math.abs(zoom) > 0.1) { CC.zoom = Math.max(0.55, Math.min(2.6, CC.zoom * (1 + zoom * 0.03))); ccCamera(true); }
    }
    requestAnimationFrame(loop);
  };
  requestAnimationFrame(loop);
}
function ccPadUse() { if (!CC.pad) { CC.pad = true; ccKeys(ccRow()); } }

// Leaving the page or the launcher saves what is waiting at once (the debounce is only for changes in a row).
if (ccAuto) {
  document.addEventListener('click', (e) => { if (S.page === 'character' && e.target.closest('#nav button')) quiet(ccAuto.flush()); }, true);
  document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'hidden') quiet(ccAuto.flush()); });
  window.addEventListener('pagehide', () => quiet(ccAuto.flush()));
  window.addEventListener('beforeunload', () => quiet(ccAuto.flush()));
}
