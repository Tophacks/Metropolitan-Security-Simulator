// SPDX-License-Identifier: Apache-2.0
// Grass grows where the map has grass, always the same, and the work for it is spread over the pictures.
import test from 'node:test';
import assert from 'node:assert/strict';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { height, Meadow, sow } from '../../Tools/command_centre/static/meadow.js';

test('only kinds of ground that are green have grass', () => {
  for (const k of ['MI_Road_Asphalt_A', 'MI_Sidewalk_Apartment', 'MI_LargeLandscape_Mountain', '', undefined]) assert.equal(height(k), 0, k);
  assert.ok(height('MI_Grass_Cutted_Yard') < height('MI_Grass') && height('MI_Grass') < height('MI_LargeLandscape_Rural'));
});
test('a block is the same whenever it is looked at, and stays inside its square and off the road', () => {
  const ground = (x, z) => [x < 3 ? 'MI_Grass' : 'MI_Road_Asphalt_A', 5], a = sow(0, -2, 4, ground); assert.deepEqual(a, sow(0, -2, 4, ground)); assert.ok(a.length / 9 > 40 && a.length / 9 < 110 && a.length % 9 === 0);
  for (let i = 0; i < a.length; i += 9) assert.ok(a[i] >= 0 && a[i] < 3 && a[i + 2] >= -12 && a[i + 2] < -6 && a[i + 1] === 5 && a[i + 3] > 0.03 && a[i + 3] < 0.3);
});
test('the ground is looked up a little in each picture, then not again', () => {
  let asked = 0; const ground = () => (asked++, ['MI_Grass', 0]), m = new Meadow(new T.Scene(), 'high'), camera = { position: new T.Vector3(0, 2, 0) }, o = { ground, low: 2, ready: true, weather: 'clear' };
  m.frame(camera, 0.016, o); const once = asked; assert.ok(once < 1200); for (let i = 0; i < 100; i++) m.frame(camera, 0.016, o); const all = asked; assert.ok(m.count > 8000 && m.count * 9 <= m.data.array.length); m.frame(camera, 0.016, o); assert.equal(asked, all);
  m.frame(camera, 0.016, { ...o, low: 90 }); assert.equal(m.mesh.visible, false); m.frame(camera, 0.016, { ...o, weather: 'snow' }); assert.equal(m.mesh.visible, false);
  const scene = new T.Scene(), l = new Meadow(scene, 'low'); l.frame(camera, 0.016, o); assert.equal(scene.children.length, 0);
});
