// SPDX-License-Identifier: Apache-2.0
// A stretcher appears between two people who carry a third, and only there.
import test from 'node:test';
import assert from 'node:assert/strict';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { bearers, HEIGHT, Litters } from '../../Tools/command_centre/static/litter.js';

const three = [[1, 'lie', 10, 5], [2, 'carry', 10.9, 5], [3, 'carry', 9.1, 5]];
test('somebody between two bearers is carried', () => { assert.deepEqual(bearers(three).get(1).ends.sort(), [2, 3]); });
test('nobody is carried by one alone, by two on the same side, from far away or by those who treat them', () => {
  for (const other of [[3, 'treat', 9.1, 5], [3, 'carry', 10.8, 5.3], [3, 'carry', 7, 5]]) assert.equal(bearers([three[0], three[1], other]).size, 0);
});
test('two stretchers side by side have their own bearers', () => {
  const c = bearers([...three, [4, 'lie', 10, 7], [5, 'carry', 10.9, 7], [6, 'carry', 9.1, 7]]); assert.deepEqual([c.get(1).ends.sort(), c.get(4).ends.sort()], [[2, 3], [5, 6]]);
});
test('it is lifted softly, lies below the person and goes away afterwards', () => {
  const l = new Litters(new T.Scene()), o = new T.Object3D(); l.begin(three, 0.1); const low = l.lift(1); assert.ok(low > 0 && low < 0.3); l.begin(three, 1); assert.equal(l.lift(1), HEIGHT); assert.equal(l.lift(2), 0);
  o.position.set(10, HEIGHT, 5); l.frame(new Map([[1, { object: o }]])); assert.equal(l.bed.count, 1); const m = new T.Matrix4(); l.bed.getMatrixAt(0, m); assert.ok(Math.abs(new T.Vector3().setFromMatrixPosition(m).y - HEIGHT) < 0.05);
  l.begin([], 0.1); l.frame(new Map()); assert.equal(l.bed.count, 0); assert.equal(l.lift(1), 0);
});
test('the one in front reaches behind, the other forward', () => { const l = new Litters(new T.Scene()); l.begin(three, 0.1); assert.deepEqual([l.side(2, 0), l.side(3, 0), l.side(2, Math.PI), l.side(1, 0)], [-1, 1, 1, 0]); });
