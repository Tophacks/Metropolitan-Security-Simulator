// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { doing, formed, vehiclesOf } from '../../Tools/command_centre/static/groups.js';
import { ease, heard } from '../../Tools/command_centre/static/aircraft.js';

const units = [{ id: 4, vehicle_id: 40, status: 'patrolling' }, { id: 5, vehicle_id: 50, status: 'on_scene' }, { id: 6, vehicle_id: 60, status: 'patrolling', task: 'watch' }];
test('whoever is chosen brings the vehicle of their unit, once', () => {
  assert.deepEqual(vehiclesOf([{ unit: 4, person: true }, { unit: 4 }, { unit: 5 }, { unit: -1 }, { unit: 99 }], units), [40, 50]);
});
test('a member says what it does, and why it does not come', () => {
  assert.equal(doing({ unit: 4, cannot: '' }, units), 'on patrol'); assert.equal(doing({ unit: 6, cannot: '' }, units), 'watching from above'); assert.equal(doing({ unit: 4, cannot: '' }, units, 'stage'), 'standing by, or on the way there');
  assert.equal(doing({ unit: 5, cannot: 'the crew works at a scene', later: true }, units), 'working at a scene; comes when that is done');
  assert.equal(doing({ unit: 4, cannot: 'the vehicle is damaged' }, units), 'the vehicle is damaged'); assert.equal(doing({ unit: -1, cannot: '' }, units), 'nobody is on duty with it');
});
test('only groups with somebody in them are shown, under their own numbers', () => {
  assert.deepEqual(formed({ groups: [{ vehicles: [] }, { vehicles: [{ id: 1 }], order: 'none' }] }).map(g => g.n), [1]); assert.deepEqual(formed(undefined), []);
});
test('a rotor is loud near by, dull and quiet far away, and silent when it stands', () => {
  assert.ok(heard(20, 1).level > heard(200, 1).level && heard(20, 1).top > heard(200, 1).top); assert.equal(heard(20, 0).level, 0); assert.equal(heard(1000, 1).level, 0);
  assert.equal(ease(2, 6, 0), 2); assert.equal(ease(2, 6, 1), 6); assert.equal(ease(2, 6, 0.5), 4);
});
