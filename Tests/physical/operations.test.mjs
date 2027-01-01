// SPDX-License-Identifier: Apache-2.0
import assert from 'node:assert/strict';
import test from 'node:test';
import { Operations, condition, results } from '../../Tools/command_centre/static/operations.js';

const op = (id, stage, more = {}) => ({ id, stage, kind: 'groups', name: 'Paper Anchor', x: 100, y: 50, building: -1, crews: 0, specialists: 0, services: 0, shots: 0, hits: 0, danger: 0, detained: 0, surrendered: 0, officers_hurt: 0, others_hurt: 0, treated: 0, deaths: 0, ...more });

test('each operation begins once and is reported once', () => {
  const o = new Operations(), at = (...all) => o.receive({ operations: all });
  assert.deepEqual(at(), { began: null, ended: null });
  assert.equal(at(op(0, 'approach')).began.id, 0);
  assert.equal(at(op(0, 'danger')).began, null);
  assert.equal(at(op(0, 'over')).ended.id, 0);
  assert.equal(at(op(0, 'over')).ended, null);
  assert.equal(at(op(0, 'over'), op(1, 'approach')).began.id, 1);
});
test('the camera keeps to encounters of the present operation', () => {
  const o = new Operations();
  assert.deepEqual(o.own([{ id: 1, x: 100, y: 50 }]), []);
  o.receive({ operations: [op(0, 'approach', { building: 7 })] });
  assert.deepEqual(o.own([{ id: 1, x: 120, y: 60 }, { id: 2, x: 900, y: 50 }, { id: 3, x: 900, y: 0, building: 7 }]).map(e => e.id), [1, 3]);
  assert.deepEqual(o.own(undefined), []);
});
test('the report names what occurred and leaves out what did not', () => {
  assert.deepEqual(results(op(0, 'over', { crews: 1 })), ['1 crew and 0 specialist teams of 0 services were there', 'No dangerous encounter', 'No shot was fired', 'Nobody was detained']);
  const hard = results(op(0, 'over', { crews: 3, specialists: 1, services: 2, danger: 180, shots: 2, hits: 1, detained: 1, surrendered: 1, officers_hurt: 1, deaths: 1 }));
  assert.ok(hard.includes('3 minutes of danger') && hard.includes('2 shots, 1 hit') && hard.includes('1 person detained, 1 of them without force') && hard.includes('1 officer hurt') && hard.includes('1 death'));
});
test('the report tells how people looked after each other and what became of the vehicles', () => {
  const r = results(op(0, 'over', { crews: 3, sheltered: 2, dressed: 1, regrouped: 1, vehicles_dented: 2, vehicles_lost: 1 }));
  for (const line of ['2 people pulled out of the line of fire', '1 light wound seen to on the spot', '1 team joined another after losses', 'Vehicles: 2 dented and still in service, 1 written off']) assert.ok(r.includes(line), line);
});
test('the state of the services says who is worn', () => {
  const c = condition({ services: [{ name: 'A', fit: 9, hurt: 1, lost: 0, vehicles: 4, in_repair: 1, teams: 0 }, { name: 'B', fit: 0, hurt: 0, lost: 0, vehicles: 0, in_repair: 0, teams: 0 }], groups: [{ members: 5, at_large: 4, arms: 1, clashes: 0, hurt: 0, dead: 0 }] });
  assert.equal(c.services.length, 1); assert.equal(c.services[0].worn, 2);
  assert.equal(c.services[0].text, '9 people fit, 1 recovering, 4 vehicles ready, 1 in repair');
  assert.equal(c.groups[0].text, '4 of 5 at large, 1 weapon, no fight yet');
});
