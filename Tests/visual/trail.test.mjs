// SPDX-License-Identifier: Apache-2.0
// Dust, spray and foam follow from movement, ground and weather, and stand still with the city.
import test from 'node:test';
import assert from 'node:assert/strict';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { Trail, thrown } from '../../Tools/command_centre/static/trail.js';

const camera = { position: new T.Vector3(0, 5, 0) }, about = { wet: 0, bright: 1, tall: 600, ground: () => 'M_Grass' };
const car = more => ({ long: 4.6, wide: 1.8, x: 20, z: 0, floor: 3, yaw: 0, v: 15, object: { visible: true }, p: { vehicle: 'patrol_car' }, ...more });
const pieces = t => t.born.array.filter((v, i) => i % 4 === 0 && v > -1e5).length;

test('what is thrown up depends on speed, ground and weather', () => {
  assert.equal(thrown('patrol_car', 1, 'M_Grass', 0), null); assert.equal(thrown('patrol_car', 15, 'M_Grass', 0).kind, 0); assert.equal(thrown('patrol_car', 15, 'M_Road_Asphalt', 1).kind, 1);
  assert.ok(thrown('patrol_car', 15, 'M_Grass', 0).rate > 5 * thrown('patrol_car', 15, 'M_Road_Asphalt', 0).rate); assert.equal(thrown('patrol_car', 6, 'M_Road_Asphalt', 0), null);
  assert.ok(thrown('patrol_car', 15, '', 1).rate > thrown('patrol_car', 5, '', 1).rate); assert.equal(thrown('patrol_boat', 8, '', 0).kind, 2);
  for (const wet of [0, 0.1, 0.25, 0.26, 1]) for (const v of [3, 9, 30]) { const t = thrown('sedan', v, 'M_Grass', wet); assert.ok(t.rate > 0 && t.size > 0); }
});
test('only moving vehicles near the camera leave a trail, behind themselves and never more than there is room for', () => {
  const t = new Trail(new T.Scene(), 'medium'), run = (a, n = 30, more = {}) => { for (let i = 0; i < n; i++) t.frame(new Map([['a', a]]), camera, 0.05, { ...about, ...more }); };
  run(car({ v: 0 })); run(car({ x: 400 })); run(car({ person: true })); run(car({ p: { vehicle: 'sedan', on: 4 } })); run(car({ object: { visible: false } })); assert.equal(pieces(t), 0);
  run(car({ v: 90 }), 30, { pace: 60 }); assert.equal(pieces(t), 0, 'nothing when the city runs far faster than life');
  run(car()); const n = pieces(t); assert.ok(n > 10 && n < 60, `${n}`); for (let i = 0; i < t.room; i++) if (t.born.getX(i) > -1e5) assert.ok(Math.abs(t.at.getX(i) - 20) < 2.3 && Math.abs(t.at.getZ(i)) < 1 && t.at.getY(i) > 3);
  run(car(), 2000); assert.ok(pieces(t) <= t.room);
});
test('it stands still with the city, and the lowest quality goes without', () => {
  const t = new Trail(new T.Scene(), 'high'); t.frame(new Map([['a', car()]]), camera, 0, about); assert.equal(t.now, 0); assert.equal(pieces(t), 0);
  const scene = new T.Scene(), u = new Trail(scene, 'high'); assert.equal(scene.children.length, 1); u.set('low'); assert.equal(scene.children.length, 0); u.frame(new Map([['a', car()]]), camera, 0.1, about);
});
