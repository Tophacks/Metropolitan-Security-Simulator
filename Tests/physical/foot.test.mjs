// SPDX-License-Identifier: Apache-2.0
// What goes back to the city from "on foot", and what of the city's own state a resident's body shows there.
import test from 'node:test';
import assert from 'node:assert/strict';
import { person, run, world } from './common.mjs';
import { Harm, condition } from '../../Tools/command_centre/static/physical/city.js';
import { runOver } from '../../Tools/command_centre/static/physical/vehicles.js';
import { down, effects } from '../../Tools/command_centre/static/physical/health.js';

test('a resident walks as well as the city says they are', () => {
  const w = world(), c = person(w); condition(w, c, { health: 1 }, false); assert.equal(effects(c.health).limp, 0);
  condition(w, c, { health: 0.5 }, false); assert.ok(effects(c.health).limp > 0.3 && effects(c.health).speed < 0.9); assert.ok(c.health.hp <= 50);
});
test('whoever lies hurt in the city lies here too, without a second wind, and gets up when the city says so', () => {
  const w = world(), c = person(w); run(w, 60, {}, () => { condition(w, c, { health: 0.4 }, true); }); assert.equal(c.mode, 'down'); assert.ok(down(c.health));
  run(w, 5, {}, () => { condition(w, c, { health: 0.4 }, false); }); assert.equal(c.mode, 'move');
});
test('one scuffle is one report, and a slight one is none', () => {
  const h = new Harm(); h.add(5, 20, 0); h.add(5, 20, 30); h.add(9, 5, 30); assert.deepEqual(h.due(60), []); assert.deepEqual(h.due(110), [[5, 0.36]]); assert.deepEqual(h.due(999), []);
  const slow = new Harm(); slow.add(5, 9, 0); assert.deepEqual(slow.due(200), [], 'one light blow'); slow.add(5, 9, 200); assert.deepEqual(slow.due(280), [[5, 0.172]], 'a second one a little later counts together with it');
  const late = new Harm(); late.add(5, 9, 0); assert.deepEqual(late.due(1300), []); late.add(5, 9, 1400); assert.deepEqual(late.due(1500), [], 'by then they have recovered');
});
test('harm by a vehicle names who drove it, and does not make them an opponent', () => {
  const w = world(), me = person(w, 20, 0), c = person(w, 0, 0); w.index?.(); w.tick(); w.events.length = 0;
  runOver(w, { x: -2.6, y: 0, z: 0, vx: 9, vz: 0, length: 5, width: 1.9, height: 1.5, hits: new Map(), driver: me.id }, 1, 0);
  const e = w.events.find(o => o.type === 'hurt'); assert.equal(e.by, me.id); assert.equal(e.cause, 'vehicle'); assert.equal(c.threat, null);
  w.events.length = 0; runOver(w, { x: 17.4, y: 0, z: 0, vx: 9, vz: 0, length: 5, width: 1.9, height: 1.5, hits: new Map() }, 1, 0); assert.equal(w.events.find(o => o.type === 'hurt').by, null);
});
