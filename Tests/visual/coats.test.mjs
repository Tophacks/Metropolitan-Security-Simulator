// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { weld } from '../../Tools/command_centre/static/coats.js';

const part = (name, color, more = {}) => { const m = new T.Mesh(new T.BoxGeometry(1, 1, 1), new T.MeshStandardMaterial({ name, color, ...more })); m.name = 'part_' + name; return m; };
test('a vehicle keeps its shape, its wheels, its lamps and its glass when its painted parts become one', () => {
  const scene = new T.Group(), body = new T.Group(), wheel = new T.Group(); body.name = 'body'; wheel.name = 'wheel_fl'; wheel.position.set(1.4, 0.3, 0.8); scene.add(body, wheel); body.position.y = 0.5;
  body.add(part('M_white', 0xffffff), part('M_trim', 0x101010), part('M_silver', 0xaaaaaa), part('M_car_glass', 0x050505, { transparent: true, opacity: 0.5 }), part('M_taillamp', 0xff0000, { emissive: 0xff0000 }), part('M_beacon_red', 0xff0000));
  wheel.add(part('M_rubber', 0x050505, { roughness: 0.9 }), part('M_alloy', 0x999999, { metalness: 0.9, roughness: 0.3 }));
  const count = () => { let n = 0; scene.traverse(o => { if (o.isMesh) n += o.geometry.index.count; }); return n; }, before = count(), size = new T.Box3().setFromObject(scene);
  weld(scene); const meshes = []; scene.traverse(o => { if (o.isMesh) meshes.push(o); });
  assert.equal(count(), before); assert.ok(size.equals(new T.Box3().setFromObject(scene)));
  assert.deepEqual(meshes.map(m => m.material.name).sort(), ['M_beacon_red', 'M_car_glass', 'M_coat', 'M_coat', 'M_silver', 'M_taillamp']);
  const rim = wheel.children[0]; assert.equal(rim.name, 'coat'); // it still turns with its wheel
  const f = rim.geometry.attributes.finish; assert.deepEqual([f.getX(0), f.getX(24), f.getY(24)].map(x => +x.toFixed(2)), [0.9, 0.3, 0.9]);
});
