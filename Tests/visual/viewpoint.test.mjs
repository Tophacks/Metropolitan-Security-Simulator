// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { DEFAULTS, EYE, REACH, Viewpoint, ease, passage, settings } from '../../Tools/command_centre/static/viewpoint.js';

const near = (a, b, e = 1e-6, m = '') => assert.ok(Math.abs(a - b) <= e, `${m} ${a} is not ${b}`);
const run = (v, seconds, keys, target, fps = 60) => { for (let i = 0; i < Math.round(seconds * fps); i++) v.step(1 / fps, keys, target); return v; };
const down = { x: 0.6, y: -0.6, z: 0.5 };

test('it starts and stops softly, and gets equally far at every frame rate', () => {
  const far = fps => { const v = new Viewpoint(); v.take('free', { x: 0, y: 10, z: 0 }, { x: 1, y: 0, z: 0 }); v.ground = () => 10; run(v, 0.05, { ahead: 1 }, null, fps); const early = v.v.x; run(v, 1.95, { ahead: 1 }, null, fps); const full = v.v.x; run(v, 1, {}, null, fps); return [early, full, v.v.x, v.eye.x]; };
  const [early, full, end, x] = far(60); assert.ok(early > 0 && early < 0.6 * full, 'no jerk at the start'); assert.equal(end, 0); near(far(20)[3], x, 0.03 * x); near(far(144)[3], x, 0.03 * x);
});
test('the free camera goes where it looks along the ground, up and down, and not below the ground', () => {
  const v = new Viewpoint({ ground: () => 3 }).take('free', { x: 0, y: 20, z: 0 }, { x: 0, y: 0, z: 1 }); run(v, 1, { ahead: 1 }); assert.ok(v.eye.z > 5); near(v.eye.x, 0, 1e-6);
  const y = v.eye.y; run(v, 1, { up: 1 }); assert.ok(v.eye.y > y + 5); run(v, 30, { up: -1 }); near(v.eye.y, 3.4, 1e-6);
});
test('speed, fast and slow', () => {
  const go = (keys, speed) => { const v = new Viewpoint({ ground: () => 10, set: { speed } }).take('free', { x: 0, y: 10, z: 0 }, { x: 1, y: 0, z: 0 }); return run(v, 2, { ahead: 1, ...keys }).v.x; };
  near(go({}, 2), 2 * go({}, 1), 0.01); near(go({ fast: true }, 1), 4 * go({}, 1), 0.01); assert.ok(go({ slow: true }, 1) < go({}, 1) / 3);
});
test('taking over from another camera does not move the free one, and the others look at the same place', () => {
  const eye = { x: 5, y: 30, z: -8 }, v = new Viewpoint(); v.take('free', eye, down); assert.deepEqual(v.eye, eye); const w = v.way, n = Math.hypot(0.6, 0.6, 0.5); near(w.x, 0.6 / n); near(w.y, -0.6 / n);
  v.take('tactical', eye, down); near(v.at.x, 5 + 0.6 * 50, 1e-6); near(v.at.y, 0); near(v.eye.x, eye.x, 1e-6, 'a distance that fits is kept'); near(v.eye.y, eye.y, 1e-6);
  v.take('strategic', eye, down); near(v.at.x, 35, 1e-6); assert.equal(v.dist, REACH.strategic.start); v.take('street', eye, down); near(v.eye.y, EYE); assert.ok(v.pitch >= -0.35);
});
test('zoom is continuous and stays within its reach', () => {
  const v = new Viewpoint().take('tactical', { x: 0, y: 30, z: 0 }, down), from = v.dist; v.zoom(100); v.step(1 / 60); assert.ok(v.dist > from && v.dist < v.want.dist); for (let i = 0; i < 99; i++) v.zoom(400); run(v, 3); near(v.dist, REACH.tactical.far, 0.5);
  for (let i = 0; i < 99; i++) v.zoom(-400); run(v, 3); near(v.dist, REACH.tactical.near, 0.1); assert.ok(v.half() > 0);
});
test('tactical follows an incident until the player moves, and does so again when asked', () => {
  const v = new Viewpoint().take('tactical', { x: 0, y: 30, z: 0 }, down), t = { x: 100, y: 0, z: 40 }; run(v, 1, {}, t); assert.ok(v.at.x < 60, 'not asked for'); v.tracking = true; run(v, 5, {}, t); near(v.at.x, 100, 0.1); near(v.at.z, 40, 0.1);
  run(v, 0.5, { right: 1 }, t); assert.equal(v.tracking, false); const { x, z } = v.at; run(v, 5, {}, t); assert.ok(Math.hypot(v.at.x - x, v.at.z - z) < 12 && Math.hypot(v.at.x - 100, v.at.z - 40) > 5, 'left alone');
  v.tracking = true; v.pan(30, 0); assert.equal(v.tracking, false); v.tracking = true; v.turn(50, 10); v.zoom(100); assert.equal(v.tracking, true, 'looking around does not end it');
});
test('follow stays with somebody who moves, from the side that the player chose', () => {
  const v = new Viewpoint().take('follow', { x: 0, y: 5, z: 0 }, down, { at: { x: 0, y: 1, z: 0 }, dist: 8 }); let x = 0; for (let i = 0; i < 300; i++) { x += 0.2; v.step(1 / 60, {}, { x, y: 1, z: 0 }); }
  assert.ok(x - v.at.x < 1.2); near(Math.hypot(v.eye.x - v.at.x, v.eye.y - v.at.y, v.eye.z - v.at.z), 8, 1e-6); const yaw = v.yaw; v.turn(100, 0); run(v, 1, {}, { x, y: 1, z: 0 }); near(v.yaw, yaw + 0.5, 0.01);
});
test('collision is a choice: slides along a house, and leaves one it is in', () => {
  const house = (x, y, z) => x > 10 && x < 20 && z > -5 && z < 5 && y < 12, make = collide => new Viewpoint({ solid: house, set: { collide } }).take('free', { x: 0, y: 2, z: 0 }, { x: 1, y: 0, z: 0.4 });
  assert.ok(run(make(false), 3, { ahead: 1 }).eye.x > 12); const v = make(true); let into = false; for (let i = 0; i < 90; i++) { v.step(1 / 60, { ahead: 1 }); into ||= house(v.eye.x, v.eye.y, v.eye.z); } assert.ok(!into && v.eye.x > 9 && v.eye.z > 1.5);
  const w = make(true); w.eye = { x: 15, y: 2, z: 0 }; run(w, 3, { ahead: 1 }); assert.ok(w.eye.x > 20 || w.eye.z > 5);
});
test('a view around a place does not stay in a house', () => {
  const house = (x, y, z) => Math.abs(x - 20) < 12 && Math.abs(z) < 30 && y < 40, at = { x: 0, y: 0, z: 0 }, look = (at, collide) => { const v = new Viewpoint({ solid: house, set: { collide } }); v.take('tactical', { x: 20, y: 15, z: 0 }, { x: -0.8, y: -0.6, z: 0 }); v.at = { ...at }; v.yaw = v.want.yaw = Math.PI; v.pitch = v.want.pitch = -0.6435; v.dist = v.want.dist = 25; return run(v, 1); };
  assert.ok(house(...Object.values(look(at, false).eye))); const v = look(at, true); assert.ok(!house(v.eye.x, v.eye.y, v.eye.z) && v.near < 1); assert.ok(Math.hypot(v.eye.x, v.eye.y, v.eye.z) > 5);
  const w = look({ x: 10, y: 0, z: 0 }, true); assert.ok(!house(w.eye.x, w.eye.y, w.eye.z) && w.near > 1, 'farther away when the place itself is in the house');
  let last = null, leap = 0; const m = look({ x: 0, y: 0, z: 45 }, true); for (let i = 0; i < 300; i++) { m.at.z -= 0.15; m.step(1 / 60); if (last) leap = Math.max(leap, Math.hypot(m.eye.x - last.x, m.eye.y - last.y, m.eye.z - last.z)); last = { ...m.eye }; } assert.ok(leap < 3, `no jump on the way in: ${leap}`);
});
test('moving the view goes over low houses and along high ones', () => {
  const go = (top, collide = true, steps = 240) => { const v = new Viewpoint({ solid: (x, y, z) => x > 20 && x < 60 && Math.abs(z) < 50 && y < top, set: { collide } }); v.take('tactical', { x: -20, y: 25, z: 0 }, { x: 0.6, y: -0.75, z: 0 }); v.at = { x: 0, y: 0, z: 0 }; v.yaw = v.want.yaw = 0.4; let into = false; for (let i = 0; i < steps; i++) { v.step(1 / 60, { ahead: 1 }); into ||= v.at.x > 21; } return [v, into]; };
  assert.ok(go(8)[1], 'over a low one'); const [v, into] = go(90); assert.ok(!into && v.at.z > 20, 'along a high one'); assert.ok(go(90, false)[1], 'through it when that is switched off');
  const [w] = go(90, true, 0); w.yaw = w.want.yaw = 0; for (let i = 0; i < 40; i++) w.pan(0, 30, 720); assert.ok(w.at.x < 21, 'by hand as well');
});
test('bookmarks bring back the same picture, and damaged ones are refused', () => {
  const v = new Viewpoint().take('tactical', { x: 7, y: 30, z: 9 }, down); v.set.flat = true; run(v, 0.3, { right: 1 }); const b = JSON.parse(JSON.stringify(v.save())), w = new Viewpoint(); assert.ok(w.load(b)); near(w.eye.x, v.eye.x, 0.01); near(w.eye.y, v.eye.y, 0.01); assert.equal(w.set.flat, true);
  for (const bad of [null, {}, { ...b, mode: 'x' }, { ...b, eye: [1, 2] }, { ...b, yaw: 'north' }, { ...b, at: [1, null, 2] }]) assert.equal(w.load(bad), false);
});
test('over a gap in the ground the camera stays, and from below the ground it comes up', () => {
  const gap = (x, z, about = 1e9) => about < 1e8 ? about : 0, under = (x, z, about = 1e9) => about > 50 ? 50 : about; // what the town answers where it has nothing, or nothing below
  for (const mode of ['free', 'street']) { const v = new Viewpoint({ ground: gap }).take(mode, { x: 0, y: 80, z: 0 }, { x: 1, y: 0, z: 0 }), y = v.eye.y; run(v, 5); near(v.eye.y, y, 1e-9); }
  near(run(new Viewpoint({ ground: under }).take('free', { x: 0, y: 45, z: 0 }, { x: 1, y: 0, z: 0 }), 5).eye.y, 50.4, 0.5);
});
test('settings from an older or damaged store fall back', () => {
  assert.deepEqual(settings({ speed: 99, fov: NaN, collide: 'yes', other: 1, flat: true }), { ...DEFAULTS, speed: 12, flat: true }); assert.deepEqual(settings(null), DEFAULTS);
});
test('the way between two pictures begins and ends at rest', () => {
  assert.equal(ease(0), 0); assert.equal(ease(1), 1); assert.ok(ease(0.02) < 0.001 && ease(0.98) > 0.999); assert.equal(passage({ x: 0, y: 0, z: 0 }, { x: 10, y: 0, z: 0 }).rise, 0); const far = passage({ x: 0, y: 0, z: 0 }, { x: 5000, y: 0, z: 0 }); assert.equal(far.time, 1.6); assert.ok(far.rise > 100);
});
