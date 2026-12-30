// Host a Server: the mod menu card's model (launcher/launcher_ui/menu-policy.js). The gameplay.toml side is
// launcher/tests/menu_policy_test.cpp.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const M = require('../launcher/launcher_ui/menu-policy.js');

test('defaults: everyone, every feature allowed', () => {
  const m = M.defaults();
  assert.equal(m.mode, 'everyone');
  assert.equal(M.FEATURES.length, 13);
  assert.ok(M.FEATURES.every((f) => m.features[f.id].rule === 'allow'));
  assert.ok(M.isDefault(m));
  assert.equal(M.validate(m), '');
  assert.equal(M.summary(m), 'Mod menu: everyone');
  assert.deepEqual(M.normalize(undefined), m);
});

test('the launcher\'s JSON and the TOML forms are both read', () => {
  const m = M.normalize({ mode: 'roles', roles: ['admin', 'moderator', 'admin', 'Bad Role'],
    features: { god_mode: { rule: 'roles', roles: ['admin'] }, never_wanted: { rule: 'deny' }, noclip: ['admin', 'moderator'],
      spectate: false, weapons: 'deny', teleport: true, unknown: false } });
  assert.equal(m.mode, 'roles');
  assert.deepEqual(m.roles, ['admin', 'moderator']);
  assert.deepEqual(m.features.god_mode, { rule: 'roles', roles: ['admin'] });
  assert.deepEqual(m.features.noclip, { rule: 'roles', roles: ['admin', 'moderator'] });
  assert.equal(m.features.never_wanted.rule, 'deny');
  assert.equal(m.features.spectate.rule, 'deny');
  assert.equal(m.features.weapons.rule, 'deny');
  assert.equal(m.features.teleport.rule, 'allow');
  assert.ok(!('unknown' in m.features));
  assert.ok(!M.isDefault(m));
  assert.equal(M.summary(m), 'Mod menu: admin, moderator · 3 off, 2 for roles');
});

test('round trip: toSettings then normalize gives the same model', () => {
  const m = M.defaults();
  m.mode = 'roles';
  m.roles = ['admin'];
  m.features.spectate = { rule: 'roles', roles: ['admin', 'event_staff'] };
  m.features.never_wanted.rule = 'deny';
  const sent = M.toSettings(m);
  assert.deepEqual(sent.features.spectate, { rule: 'roles', roles: ['admin', 'event_staff'] });
  assert.deepEqual(sent.features.never_wanted, { rule: 'deny' });
  assert.deepEqual(sent.features.teleport, { rule: 'allow' });
  assert.deepEqual(M.normalize(JSON.parse(JSON.stringify(sent))), m);
  // The model is copied, not shared.
  sent.roles.push('viewer');
  assert.deepEqual(m.roles, ['admin']);
});

test('validation: roles mode and Roles rules need at least one role', () => {
  const m = M.defaults();
  m.mode = 'roles';
  assert.match(M.validate(m), /at least one role that can open/);
  m.roles = ['moderator'];
  assert.equal(M.validate(m), '');
  m.features.teleport = { rule: 'roles', roles: [] };
  assert.match(M.validate(m), /role for Teleport/);
  m.features.teleport.roles = ['admin'];
  assert.equal(M.validate(m), '');
  m.mode = 'off';
  assert.equal(M.validate(m), '');
  assert.equal(M.summary(m), 'Mod menu off');
});

test('custom role names: lower-cased, validated', () => {
  assert.deepEqual(M.parseRole('  Event_Staff '), { name: 'event_staff' });
  assert.deepEqual(M.parseRole('vip-2'), { name: 'vip-2' });
  assert.ok(M.parseRole('').error);
  assert.ok(M.parseRole('two words').error);
  assert.ok(M.parseRole('x'.repeat(33)).error);
  assert.ok(M.parseRole('rôle').error);
  assert.ok(M.validRole('owner') && !M.validRole('Owner') && !M.validRole(''));
});

test('role chips: operator roles first, then custom roles in use', () => {
  const m = M.defaults();
  m.roles = ['admin', 'event_staff'];
  m.features.spectate = { rule: 'roles', roles: ['referee'] };
  assert.deepEqual(M.knownRoles(m), ['owner', 'admin', 'developer', 'moderator', 'viewer', 'event_staff', 'referee']);
  assert.deepEqual(M.knownRoles(m, ['vip']).slice(-1), ['vip']);
  const list = ['admin'];
  assert.ok(M.toggleRole(list, 'moderator'));
  assert.deepEqual(list, ['admin', 'moderator']);
  assert.ok(M.toggleRole(list, 'admin'));
  assert.deepEqual(list, ['moderator']);
  const full = Array.from({ length: M.MAX_ROLES }, (_, i) => 'r' + i);
  assert.equal(M.toggleRole(full, 'extra'), false);
});
