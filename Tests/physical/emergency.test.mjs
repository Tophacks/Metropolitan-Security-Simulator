// SPDX-License-Identifier: Apache-2.0
import { test } from 'node:test';
import assert from 'node:assert/strict';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { EmergencyView, hosePath, lean } from '../../Tools/command_centre/static/emergency.js';

const pen = new Proxy({}, { get: () => () => {}, set: () => true });
globalThis.document = { createElement: () => ({ width: 0, height: 0, getContext: () => pen }) };
const make = (hot = []) => { const scene = new T.Scene(); return { scene, view: new EmergencyView({ scene, camera: new T.PerspectiveCamera(), ground: () => 3, flat: async () => [[new T.BoxGeometry(2.4, 1, 0.5), new T.MeshBasicMaterial()]], hot: () => hot }) }; };
const count = view => view.root.children.reduce((n, o) => n + (o.isInstancedMesh ? o.count : 1), 0);

test('a hose begins and ends where the simulation says and is laid the same way every time', () => {
  const p = hosePath(0, 0, 20, 5);
  assert.deepEqual(p[0], [0, 0]);
  assert.ok(Math.hypot(p.at(-1)[0] - 20, p.at(-1)[1] - 5) < 1e-9);
  assert.deepEqual(p, hosePath(0, 0, 20, 5));
});

test('a body dives when it brakes, leans out of a bend, and never far', () => {
  assert.ok(lean(-6, 0)[0] > 0 && lean(3, 0)[0] < 0);
  assert.ok(lean(0, 4)[1] > 0 && lean(0, -4)[1] < 0);
  assert.ok(Math.abs(lean(-99, 99, true)[0]) < 0.07 && Math.abs(lean(-99, 99, true)[1]) < 0.09);
});

test('the view shows exactly the items of the snapshot and nothing once they are taken away', async () => {
  const { view } = make(), scene = { incident: 1, x: 0, y: 0, z: 3, items: [[0, 1, 1, 1, 1, 0, 0], [0, 2, 1, 2, 1, 0, 0], [3, 0, 4, 0, 4, 0, 0], [2, -6, 0, 6, 0, 0, 0], [1, 9, 0, 9, 0, 0, 0]] };
  view.receive([scene]); await new Promise(r => setTimeout(r));
  // two cones of three parts, one marker, three posts of two parts, one tape, one barrier
  assert.equal(count(view), 2 * 3 + 1 + 3 * 2 + 1 + 1);
  const before = view.root.children[0]; view.receive([scene]);
  assert.equal(view.root.children[0], before, 'an unchanged scene is not built again');
  view.receive([]);
  assert.equal(count(view), 0);
});

test('water flows only from a hose that somebody holds, toward what burns', () => {
  const { view } = make([{ x: 10, y: 6, z: 10, fire: 1 }]), scene = used => [{ incident: 1, x: 10, y: 10, items: [[5, -10, 0, 5, 5, 0, used]] }];
  view.receive(scene(0)); view.frame(0.1, 1); assert.equal(view.water.geometry.drawRange.count, 0);
  view.receive(scene(1)); for (let i = 0; i < 50; i++) view.frame(0.1, 1);
  assert.ok(view.water.geometry.drawRange.count > 0);
  assert.ok(view.jets[0].to.distanceTo(new T.Vector3(10, 6, 10)) < 0.3);
});

test('doors open while the simulation has somebody in them, then shut and go', () => {
  const { view } = make(), a = { object: new T.Group(), shape: new T.Vector3(4.8, 1.5, 1.9) };
  view.doors(a, [[0, 0.4, -1.35], [1, 0.4, 1.35]], 1);
  assert.equal(a.object.children.length, 2);
  const [left, right] = a.object.children;
  assert.ok(left.rotation.y < -0.9 && right.rotation.y > 0.9, 'each swings away from the vehicle');
  view.doors(a, undefined, 1);
  assert.equal(a.object.children.length, 0);
});

test('a child who is looked for is shown while the search lasts', () => {
  const { view } = make(); view.receive([], [{ incident: 4, x: 5, y: 6, h: 0 }]);
  assert.equal(view.kids.children.length, 1); assert.equal(view.kids.children[0].position.y, 3);
  view.receive([], []); assert.equal(view.kids.children.length, 0);
});
