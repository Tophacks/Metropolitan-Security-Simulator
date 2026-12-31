// SPDX-License-Identifier: Apache-2.0
// Movement of the people of the observer on the real clips and bones, without a renderer: feet that stay on the ground, courses without jumps,
// lights that follow what a vehicle does, and faces that belong to a person.
import test from 'node:test';
import assert from 'node:assert/strict';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { SPEED, carry, course, plant } from '../../Tools/command_centre/static/gait.js';
import { headOf, stature } from '../../Tools/command_centre/static/people.js';
import { signals } from '../../Tools/command_centre/static/carlights.js';
import { library as lib } from '../physical/common.mjs';

/** The rig of the characters as scene bones, posed by the same clips that the models carry. */
function figure() {
  const object = new T.Group(), bones = {}, pose = lib.pose();
  lib.names.forEach((n, i) => { const b = new T.Bone(), h = lib.head[i], p = lib.parent[i]; b.name = n; b.position.set(...(p < 0 ? h : h.map((x, k) => x - lib.head[p][k]))); bones[n] = b; (p < 0 ? object : bones[lib.names[p]]).add(b); });
  const root = bones[lib.names[0]].position.clone();
  return { object, bones, floor: 0, yaw: 0, v: 0, show(clip, t) { pose.fill(0); lib.add(pose, clip, ((t % 1) + 1) % 1, 1); lib.normalise(pose); lib.names.forEach((n, i) => bones[n].quaternion.fromArray(pose, i * 4)); const o = lib.count * 4; bones[lib.names[0]].position.set(root.x + (pose[o] || 0), root.y + (pose[o + 1] || 0), root.z + (pose[o + 2] || 0)); object.updateMatrixWorld(true); } };
}
const joint = (a, n) => new T.Vector3().setFromMatrixPosition(a.bones[n].matrixWorld), ankle = (a, s) => joint(a, 'foot_' + s), DT = 1 / 60;
/** Metres that the ball of the foot moves over the ground while it carries the body, per metre walked. `rate` is how badly the clip fits the way. */
function slide(clip, v, planted, rate = 1) {
  const a = figure(); let t = 0, sum = 0, before = {}; a.v = v;
  for (let k = 0; k < 300; k++) { a.object.position.x += v * DT; t += DT * rate * (v / SPEED[clip]) / lib.clips[clip].seconds; a.show(clip, t); if (planted) plant(a, DT, () => 0); a.object.updateMatrixWorld(true);
    for (const s of ['l', 'r']) { const p = joint(a, 'ball_' + s), low = p.y < 0.036; if (low && before[s] && k > 30) sum += Math.hypot(p.x - before[s].x, p.z - before[s].z); before[s] = low ? p : null; } }
  return sum / (v * 270 * DT);
}
test('the feet of the clips stand still at their own pace', () => { for (const [clip, v] of [['walk', 1.29], ['walk', 0.8], ['walk', 1.7], ['run', 3]]) { const x = slide(clip, v, false); assert.ok(x < 0.06, `${clip} at ${v}: ${x.toFixed(3)}`); } });
test('planted feet hold when step and way do not fit', () => { for (const [v, rate] of [[0.8, 1.2], [1.3, 0.85], [1.7, 1.2]]) { const free = slide('walk', v, false, rate), held = slide('walk', v, true, rate); assert.ok(held < free * 0.45 && held < 0.05, `${v} m/s: ${free.toFixed(3)} without, ${held.toFixed(3)} with`); } });
test('a foot on a kerb stands on it, and legs keep their length', () => {
  const a = figure(); a.show('idle', 0); const y = ankle(a, 'l').y, long = s => new T.Vector3().setFromMatrixPosition(a.bones['calf_' + s].matrixWorld).distanceTo(ankle(a, s)), was = long('l');
  for (let k = 0; k < 90; k++) { a.show('idle', 0); plant(a, DT, (x, z) => z < 0 ? 0.14 : 0); a.object.updateMatrixWorld(true); }
  const up = ['l', 'r'].map(s => ankle(a, s)); for (const p of up) assert.ok(Math.abs(p.y - y - (p.z < 0 ? 0.14 : 0)) < 0.012, `${p.y} at z ${p.z}`); assert.ok(Math.abs(long('l') - was) < 1e-4);
});
test('who stands with a weapon or a tool has both feet on the ground', () => { for (const clip of ['ready', 'aim', 'work']) { const a = figure(); for (let k = 0; k < 90; k++) { a.show(clip, 0); plant(a, DT, () => 0); a.object.updateMatrixWorld(true); } for (const s of ['l', 'r']) assert.ok(Math.abs(joint(a, 'ball_' + s).y - 0.0245) < 0.006, `${clip} ${s}: ${joint(a, 'ball_' + s).y}`); } });
test('the body leans into a start and back from a stop, and never far', () => {
  const lean = (from, to) => { const a = figure(); let most = 0; a.v = from; for (let k = 0; k < 40; k++) { a.show('idle', 0); a.v += (to - from) / 40; carry(a, DT); most = Math.abs(a.sway.pitch) > Math.abs(most) ? a.sway.pitch : most; } return most; };
  assert.ok(lean(0, 2) > 0.03 && lean(2, 0) < -0.03); assert.ok(lean(0, 6) < 0.35);
});
test('a course goes through every known place, never beyond, and changes speed without a jump', () => {
  const at = [0, 1, 5, 9, 9.2], s = (i, t) => { const p = k => at[k] === undefined ? null : { v: at[k], t: k }; return course(p(i - 1), p(i), p(i + 1), p(i + 2), t); };
  for (let i = 0; i < 4; i++) { assert.equal(s(i, 0), at[i]); assert.ok(Math.abs(s(i, 1) - at[i + 1]) < 1e-9); for (let t = 0; t <= 1; t += 0.05) assert.ok(s(i, t) >= at[i] - 1e-9 && s(i, t) <= at[i + 1] + 1e-9); }
  for (const i of [1, 2, 3]) { const l = (s(i - 1, 1) - s(i - 1, 0.999)) / 0.001, r = (s(i, 0.001) - s(i, 0)) / 0.001; assert.ok(Math.abs(l - r) < 0.05, `${l} ${r}`); }
  assert.equal(course(null, { v: 0, t: 0 }, { v: 500, t: 1 }, null, 0.5), 250); // a jump stays a straight line
});
test('lights follow the vehicle', () => {
  const a = { v: 12, yaw: 0 }, step = (p, dark = 1) => signals(a, p, DT, dark); assert.deepEqual([step({ moving: true }).head, step({ moving: true }, 0).head, step({ moving: true }).brake], [true, false, false]);
  let L; for (let k = 0; k < 30; k++) { a.v -= 0.12; L = step({ moving: true }); } assert.ok(L.brake);
  a.v = 6; for (let k = 0; k < 60; k++) { a.yaw += 0.5 * DT; L = step({ moving: true }); } assert.ok(L.left && !L.right && L.wheel > 0.05 && L.wheel <= 0.55);
  L = step({ moving: false, status: 'on_scene' }); assert.ok(L.left && L.right && L.beacon); L = signals({ v: 0, yaw: 0 }, { moving: false }, DT, 1); assert.ok(!L.head && !L.beacon && !L.left);
});
test('a uniform has many faces, and every person always the same one', () => {
  const heads = new Set(); for (let id = 0; id < 200; id++) { const h = headOf('municipal_officer', id); assert.equal(h, headOf('municipal_officer', id)); heads.add(h); const s = stature(id); assert.ok(s >= 0.965 && s <= 1.035); } assert.ok(heads.size >= 5); assert.equal(headOf('robot', 3), 'robot'); assert.equal(headOf('municipal_officer', 3, k => k === 'municipal_officer'), 'municipal_officer');
});
