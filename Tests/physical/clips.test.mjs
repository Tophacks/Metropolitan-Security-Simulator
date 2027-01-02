// SPDX-License-Identifier: Apache-2.0
import assert from 'node:assert/strict';
import test from 'node:test';
import { checked, dress } from '../../Tools/command_centre/static/clips.js';

class Track { constructor(name, times, values) { Object.assign(this, { name, times, values }); } }
class Clip { constructor(name, duration, tracks) { Object.assign(this, { name, duration, tracks }); } }
const own = () => ({ seconds: 2, loop: true, speed: 1.3, lift: [0, -0.1, 0], bones: { thigh_l: [0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 1] } });
const walk = () => new Clip('walk', 1, [new Track('thigh_l.quaternion', [0, 1], [1, 0, 0, 0, 1, 0, 0, 0]), new Track('hand_l.quaternion', [0, 1], [0, 1, 0, 0, 0, 1, 0, 0]), new Track('pelvis.position', [0, 1], [0, 0, 0.5, 0, 0, 0.5])]);

test('recorded bones are replaced, the others keep theirs over the new length, and the hips start from where they rest', () => {
  const c = dress(walk(), own(), [0, 0, 0.96]), [leg, hand, hips] = c.tracks, near = (a, b) => a.forEach((v, i) => assert.ok(Math.abs(v - b[i]) < 1e-6));
  assert.equal(c.name, 'walk'); assert.equal(c.duration, 2);
  assert.deepEqual([...leg.values], own().bones.thigh_l); assert.deepEqual([...leg.times], [0, 1, 2]);
  assert.deepEqual([...hand.times], [0, 2]);
  near([...hips.values], [0, 0, 0.96, 0, 0, 0.86, 0, 0, 0.96]);
});
test('a file that makes no sense changes nothing', () => {
  for (const bad of [null, {}, { version: 2, clips: { walk: own() } }, { version: 1, clips: {} }, { version: 1, clips: { walk: { ...own(), seconds: 0 } } }, { version: 1, clips: { walk: { ...own(), bones: { thigh_l: [0, 0, 0] } } } }]) assert.equal(checked(bad), null);
  assert.deepEqual([...checked({ version: 1, clips: { walk: own(), run: { ...own(), lift: [NaN, 0, 0] } } }).keys()], ['walk']);
});
