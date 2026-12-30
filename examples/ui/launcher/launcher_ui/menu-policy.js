// Host a Server: the F8 mod menu (SixM Menu) card's model. The launcher writes it to the world's
// gameplay.toml [menu] / [menu.features] (menu_policy.cpp). No DOM here: tests/menu-policy.test.mjs runs it
// under node.
'use strict';
(function (root) {
  const FEATURES = [
    ['teleport', 'Teleport', 'Teleport page, waypoint and undo hotkeys, Teleport to Player'],
    ['vehicle_spawn', 'Vehicle spawning', 'Vehicle Spawner, Spawn by Model, Saved Vehicles, delete or lock own spawned car'],
    ['vehicle_tools', 'Vehicle tools', 'Vehicle page: repair, protection, performance, mods, Vehicle Jump, Auto Drive'],
    ['god_mode', 'God mode', 'God Mode, Health & Abilities, Heal'],
    ['never_wanted', 'Never wanted', 'Wanted Level, Heat, Police Ignore You'],
    ['weapons', 'Weapons', 'Weapons page: give weapons, ammo, gun modes, loadouts'],
    ['noclip', 'Noclip and movement', 'Movement page (noclip, super jump, run speed) and the noclip hotkey'],
    ['freecam', 'Freecam', 'Creator & Freecam: Ghost Observer, freecam'],
    ['sandbox', 'Sandbox', 'Ped Spawner, Bodyguards, Spawn by Hash, Spooner, Sandbox toys'],
    ['visuals', 'Visuals', 'Visuals: ESP, radar, info panel'],
    ['player_list', 'Player list', 'Online > Players and its waypoints, and the Z player list'],
    ['spectate', 'Spectate', 'Spectate a player'],
    ['appearance', 'Appearance', 'Online > Character: SixM’s character creator'],
  ].map(([id, label, help]) => ({ id, label, help }));
  // Operator roles: owner implies admin implies moderator implies viewer; developer implies viewer.
  const OPERATOR_ROLES = ['owner', 'admin', 'developer', 'moderator', 'viewer'];
  const MODES = [['everyone', 'Everyone'], ['roles', 'Only roles'], ['off', 'Off']];
  const RULES = [['allow', 'Allowed'], ['roles', 'Roles'], ['deny', 'Off']];
  const MAX_ROLES = 32;
  const ROLE = /^[a-z0-9_-]{1,32}$/;

  const validRole = (name) => typeof name === 'string' && ROLE.test(name);
  const uniq = (list) => [...new Set(list)];
  const rolesOf = (list) => (Array.isArray(list) ? uniq(list.filter(validRole)).slice(0, MAX_ROLES) : []);

  function defaults() {
    const features = {};
    for (const f of FEATURES) features[f.id] = { rule: 'allow', roles: [] };
    return { mode: 'everyone', roles: [], features };
  }

  /// A full, independent model from a world's `menu` (as the launcher reports it), or the defaults.
  function normalize(menu) {
    const m = defaults();
    if (!menu || typeof menu !== 'object') return m;
    if (MODES.some(([v]) => v === menu.mode)) m.mode = menu.mode;
    m.roles = rolesOf(menu.roles);
    const given = menu.features && typeof menu.features === 'object' ? menu.features : {};
    for (const f of FEATURES) {
      const v = given[f.id];
      if (v === false || v === 'deny') m.features[f.id].rule = 'deny';
      else if (Array.isArray(v)) m.features[f.id] = { rule: 'roles', roles: rolesOf(v) };
      else if (v && typeof v === 'object' && RULES.some(([r]) => r === v.rule))
        m.features[f.id] = { rule: v.rule, roles: v.rule === 'roles' ? rolesOf(v.roles) : [] };
    }
    return m;
  }

  /// What the server would see is the default: everyone, every feature allowed.
  function isDefault(m) {
    return m.mode === 'everyone' && FEATURES.every((f) => m.features[f.id].rule === 'allow');
  }

  /// '' when the model can be saved, otherwise what to fix.
  function validate(m) {
    if (m.mode === 'roles' && !m.roles.length) return 'Choose at least one role that can open the mod menu, or turn the menu off.';
    for (const f of FEATURES) {
      const rule = m.features[f.id];
      if (rule.rule === 'roles' && !rule.roles.length) return 'Choose at least one role for ' + f.label + ', or set it to Off.';
    }
    const bad = [m.roles, ...FEATURES.map((f) => m.features[f.id].roles)].flat().find((r) => !validRole(r));
    return bad === undefined ? '' : '"' + bad + '" is not a role name.';
  }

  /// The `menu` member of the world settings sent to launcher.manage_world.
  function toSettings(m) {
    const features = {};
    for (const f of FEATURES) {
      const rule = m.features[f.id];
      features[f.id] = rule.rule === 'roles' ? { rule: 'roles', roles: rule.roles.slice() } : { rule: rule.rule };
    }
    return { mode: m.mode, roles: m.roles.slice(), features };
  }

  /// A custom role typed by the host: trimmed and lower-case, or an error.
  function parseRole(text) {
    const name = String(text || '').trim().toLowerCase();
    if (!name) return { error: 'Type a role name.' };
    if (!validRole(name)) return { error: 'Role names use 1-32 letters, digits, _ or - (lower case).' };
    return { name };
  }

  /// Adds or removes a role in a list (in place); false when the list is full.
  function toggleRole(list, name) {
    const i = list.indexOf(name);
    if (i >= 0) { list.splice(i, 1); return true; }
    if (list.length >= MAX_ROLES) return false;
    list.push(name);
    return true;
  }

  /// Role chips to offer: the operator roles, then every custom role the model already uses.
  function knownRoles(m, extra = []) {
    const custom = [m.roles, ...FEATURES.map((f) => m.features[f.id].roles), extra].flat()
      .filter((r) => validRole(r) && !OPERATOR_ROLES.includes(r));
    return [...OPERATOR_ROLES, ...uniq(custom)];
  }

  /// One line for the world card.
  function summary(m) {
    if (m.mode === 'off') return 'Mod menu off';
    const who = m.mode === 'roles' ? 'Mod menu: ' + m.roles.join(', ') : 'Mod menu: everyone';
    const off = FEATURES.filter((f) => m.features[f.id].rule === 'deny').length;
    const limited = FEATURES.filter((f) => m.features[f.id].rule === 'roles').length;
    const parts = [off ? off + ' off' : '', limited ? limited + ' for roles' : ''].filter(Boolean);
    return who + (parts.length ? ' · ' + parts.join(', ') : '');
  }

  const MenuPolicy = { FEATURES, OPERATOR_ROLES, MODES, RULES, MAX_ROLES, validRole, defaults, normalize, isDefault,
    validate, toSettings, parseRole, toggleRole, knownRoles, summary };
  if (typeof module !== 'undefined' && module.exports) module.exports = MenuPolicy;
  else root.MenuPolicy = MenuPolicy;
})(typeof window !== 'undefined' ? window : globalThis);
