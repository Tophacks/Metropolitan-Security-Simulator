// SPDX-License-Identifier: Apache-2.0
import assert from 'node:assert/strict';
import test from 'node:test';
import { focusOf, glide, kitOf, lowness } from '../../Tools/command_centre/static/battle.js';
import { commands, fitness, sent, supply } from '../../Tools/command_centre/static/command.js';
import { settings } from '../../Tools/command_centre/static/styles.js';

test('somebody sets off and stops without a jerk and never goes past a place', () => {
  const at = t => glide([0, 0], [1, 0], [2, 4], [3, 4], t);
  assert.equal(at(1), 0); assert.equal(at(2), 4);
  assert.ok(at(1.1) < 0.2 && at(1.9) > 3.8, 'slow at both ends');
  let last = 0; for (let t = 1; t <= 2; t += 0.05) { assert.ok(at(t) >= last - 1e-9 && at(t) <= 4 + 1e-9); last = at(t); }
  assert.ok(Math.abs(glide([0, 0], [1, 2], [2, 4], [3, 6], 1.5) - 3) < 1e-9, 'an even pace stays even');
  assert.equal(glide([1, 5], [1, 5], [1, 5], [1, 5], 1), 5);
});
test('a body is as low as the simulation says', () => {
  assert.equal(lowness({ posture: 'crouch', act: 'walk' }, 1.5), 'prowl'); assert.equal(lowness({ posture: 'crouch', act: 'run' }, 4), 'none');
  assert.equal(lowness({ posture: 'crouch', act: 'pinned' }, 0), 'duck'); assert.equal(lowness({ posture: 'kneel', act: 'aim' }, 0), 'kneel');
  assert.equal(lowness({ posture: 'stand', act: 'fire' }, 0), 'none');
});
test('only members of a group with a long weapon get one from the observer', () => {
  assert.equal(kitOf({ side: 1, arm: 'carbine' }).equipment[0].category, 'patrol_rifle');
  assert.equal(kitOf({ side: 1, arm: 'sidearm' }), null); assert.equal(kitOf({ side: 0, arm: 'carbine', officer: true }), null); assert.equal(kitOf({ arm: 'carbine' }), null);
});
test('the camera stays with somebody for a while and leaves those who are down', () => {
  const all = [{ id: 1, x: 0, z: 0, side: 0, act: 'fire' }, { id: 2, x: 30, z: 0, side: 1, act: 'shelter' }, { id: 3, x: 3, z: 0, side: 0, act: 'wait' }];
  const f = focusOf(all, null, 0); assert.equal(f.id, 1); assert.equal(f.foe.id, 2);
  assert.equal(focusOf(all.map(p => p.id === 1 ? { ...p, act: 'wait' } : { ...p, act: 'fire' }), f, 3000).id, 1);
  assert.notEqual(focusOf(all.map(p => p.id === 1 ? { ...p, act: 'down' } : p), f, 3000).id, 1);
  assert.equal(focusOf([], f, 0), null);
});
const team = (unit, kind, more = {}) => ({ unit, kind, service: 'Metro', callsign: 'M' + unit, people: 4, cost: 2600, away: 1000 * unit, kit: 0.9, fatigue: 0.1, condition: 0.9, status: 'station', sent: false, ...more });
test('orders are open only to a player in command of an operation that has been reported', () => {
  const e = { stage: 'planning', reported: true, delegated: false }, c = (control, more) => commands({ settings: { control }, engagement: more === null ? undefined : { ...e, ...more } });
  assert.deepEqual(c(1), { shown: true, mine: true, open: true }); assert.equal(c(0).shown, false); assert.equal(c(1, { delegated: true }).open, false);
  assert.equal(c(1, { reported: false }).open, false); assert.equal(c(1, { stage: 'secured' }).open, false); assert.equal(c(1, null).shown, false); assert.equal(commands(undefined).shown, false);
});
test('the nearest free teams come first, and what cannot be paid cannot be sent', () => {
  const k = { funds: 2000, ready: [team(3, 'response'), team(1, 'response'), team(2, 'patrol', { cost: 400 }), team(4, 'medical', { sent: true, status: 'on_scene', reserve: true })] }, s = supply(k), of = kind => s.find(x => x.kind === kind);
  assert.deepEqual(of('response').free.map(t => t.unit), [1, 3]); assert.equal(of('response').can, false); assert.equal(of('patrol').can, true); assert.equal(of('medical').can, false);
  assert.equal(of('patrol').number, 0); assert.equal(of('negotiation').number, 5);
  assert.equal(sent(k)[0].does, 'in reserve'); assert.equal(fitness(team(1, 'patrol')), 'ready'); assert.equal(fitness(team(1, 'patrol', { kit: 0.2, fatigue: 0.9 })), 'short of supplies, tired');
});
test('a sandbox passes on only what was chosen', () => {
  assert.deepEqual(settings('auto', { hour: '3' }), {}); assert.deepEqual(settings('command'), { control: 1 });
  assert.deepEqual(settings('sandbox', { control: '0', kind: '', ground: '4', hour: '23', seed: '7' }), { control: 0, ground: 4, hour: 23 });
});
