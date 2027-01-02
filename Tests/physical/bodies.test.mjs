// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { J, clips, library as lib } from './common.mjs';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { Bodies, loadYard, read, spin, wayOut } from '../../Tools/command_centre/static/bodies.js';
import { Occupants, seatAt, visibleSeat } from '../../Tools/command_centre/static/occupants.js';

const yard = await loadYard(async () => clips);
/** A model with the skeleton of the yard at rest, which is what the exported characters have. */
function model() {
  const scene = new T.Group(), bones = lib.names.map(n => Object.assign(new T.Bone(), { name: n }));
  bones.forEach((b, i) => { const a = lib.parent[i], h = lib.head[i], o = a < 0 ? [0, 0, 0] : lib.head[a]; b.position.set(h[0] - o[0], h[1] - o[1], h[2] - o[2]); (a < 0 ? scene : bones[a]).add(b); });
  return scene;
}
const wall = { x: 5, y: 1.5, z: 0, hx: 0.5, hy: 1.5, hz: 4 };
async function make({ boxes = [wall], limit = 4, cars = [] } = {}) {
  const ground = { x: 0, y: -0.5, z: 0, hx: 80, hy: 0.5, hz: 80, tilt: 1e-9 };
  const b = new Bodies({ model: async () => ({ scene: model() }), solids: () => ({ boxes: [ground, ...boxes.map(o => ({ ...o }))] }), cars: () => cars, limit: () => limit });
  b.tools = yard; b.frame(0, { x: 0, z: 0 }); await new Promise(r => setTimeout(r)); b.frame(0, { x: 0, z: 0 });
  const figure = (x = 0, z = 0, yaw = 0) => { const a = { id: 'm', object: model(), yaw }; a.object.position.set(x, 0, z); a.object.rotation.y = yaw; b.expect(a); return a; };
  figure(); await new Promise(r => setTimeout(r)); return { b, figure };
}
const fall = (a, hit) => { a.once = { clip: 'collapse', why: 'fall' }; a.lastHit = hit; };
const go = (b, a, seconds, low) => { for (let t = 0; t < seconds; t += 1 / 60) { b.frame(1 / 60, { x: 0, z: 0 }); b.drive(a, low, 1 / 60); } };
const head = a => { a.object.updateMatrixWorld(true); return a.object.getObjectByName('head').getWorldPosition(new T.Vector3()); };

test('reading a pose from the bones is the opposite of writing it', () => {
  const scene = model(), rig = yard.prepare(scene, lib), named = {}; scene.traverse(o => { named[o.name] = o; });
  const f = { rig, bones: lib.names.map(n => named[n]), pelvis: lib.at.pelvis }, a = f.anim = new yard.Animator(lib, 1); a.update({ mode: 'move', modeT: 9, vx: 1.2, vz: 0, yaw: 0, stance: 'stand', grounded: true, limp: 0, landed: 99, impact: 0, vehicle: null }, 0.3, {});
  const want = a.out.slice(); yard.apply(f, want); const got = read(f, lib.pose());
  for (let i = 0; i < lib.count; i++) { let d = 0; for (let k = 0; k < 4; k++) d += want[i * 4 + k] * got[i * 4 + k]; assert.ok(Math.abs(Math.abs(d) - 1) < 1e-4, lib.names[i]); }
  for (let k = 0; k < 3; k++) assert.ok(Math.abs(want[lib.count * 4 + k] - got[lib.count * 4 + k]) < 1e-4);
});

test('a pose turned about the vertical with the figure turned back shows the same body', () => {
  const body = lib.body(1), p = lib.pose(); new yard.Animator(lib, 1).out.forEach((v, i) => { p[i] = v; }); p[lib.count * 4] = 0.2; p[lib.count * 4 + 1] = -0.6; p[lib.count * 4 + 2] = -0.1;
  body.solve(p); const was = [...body.point(lib.at.head)], angle = 1.1; spin(p, angle, lib); body.solve(p); const now = body.point(lib.at.head), c = Math.cos(angle), s = Math.sin(angle);
  assert.ok(Math.hypot(now[0] - (was[0] * c + was[2] * s), now[1] - was[1], now[2] - (was[2] * c - was[0] * s)) < 1e-4);
});

test('somebody who is hit falls with limbs of their own, away from the blow, and the core\'s position stays', async () => {
  const { b, figure } = await make(), a = figure(); const from = head(a); fall(a, { x: 0, z: 1, hard: true }); b.take(a); assert.ok(a.fell, 'no fall');
  b.drive(a, true, 1 / 60); assert.ok(head(a).distanceTo(from) < 0.12, 'the fall begins where the figure stood');
  go(b, a, 4, true); const at = head(a); assert.ok(at.y < 0.45, `head at ${at.y}`); assert.ok(at.y > 0, 'not in the ground'); assert.equal(a.object.position.x, 0); assert.equal(a.object.position.z, 0);
  go(b, a, 4, true); assert.equal(a.fell.doll, null, 'once it lies it costs nothing'); for (const n of ['hand_l', 'hand_r', 'foot_l', 'foot_r']) { const y = a.object.getObjectByName(n).getWorldPosition(new T.Vector3()).y; assert.ok(y < 0.35, `${n} is held up at ${y}`); } assert.equal(b.stats.falls, 1);
});

test('somebody who is pulled away goes along, lying, with the head first', async () => {
  const { b, figure } = await make({ boxes: [] }), a = figure(); fall(a, { x: 0, z: 1, hard: true }); b.take(a); go(b, a, 0.3, true); const was = head(a); // not yet on the ground
  a.v = 1.2; a.gx = -1.2; a.gz = 0;
  for (let t = 0; t < 5; t += 1 / 60) { a.object.position.x -= 1.2 / 60; b.frame(1 / 60, { x: 0, z: 0 }); b.drive(a, true, 1 / 60); }
  const at = head(a), hips = a.object.getObjectByName('pelvis').getWorldPosition(new T.Vector3()); assert.ok(at.y < 0.45, `head at ${at.y}`); assert.ok(at.x < was.x - 5);
  assert.ok(Math.hypot(hips.x - a.object.position.x, hips.z - a.object.position.z) < 1, 'left behind'); assert.ok(hips.x - at.x > 0.35, `the head is ${hips.x - at.x} m ahead`);
  a.v = 0; for (let t = 0; t < 4 && a.fell; t += 1 / 60) { b.frame(1 / 60, { x: 0, z: 0 }); b.drive(a, false, 1 / 60); } assert.equal(a.fell, null);
});

test('they get up from the way they lie, without a jump, and the clips get their bones back', async () => {
  const { b, figure } = await make(), a = figure(1, 1, 0.4); a.object.traverse(() => {}); fall(a, { x: 1, z: 0 }); b.take(a); go(b, a, 7, true);
  let was = head(a), most = 0, ends = 0; const first = a.object.getObjectByName('spine_01') || a.object.getObjectByName('pelvis');
  for (let t = 0; t < 4 && a.fell; t += 1 / 60) { b.frame(1 / 60, { x: 0, z: 0 }); b.drive(a, false, 1 / 60); if (!a.fell) break; const h = head(a); most = Math.max(most, h.distanceTo(was)); was = h; ends = h.y; }
  assert.equal(a.fell, null); assert.ok(ends > 1.35, `head ends at ${ends}`); assert.ok(most < 0.12, `a jump of ${most} m in a frame`); assert.equal(a.once, null); assert.ok(first);
});

test('a wall stops a falling body', async () => {
  const { b, figure } = await make(), a = figure(4.1, 0, 0); fall(a, { x: 1, z: 0, hard: true }); b.take(a); assert.ok(a.fell); go(b, a, 5, true);
  a.object.updateMatrixWorld(true); const v = new T.Vector3(); for (const n of ['head', 'pelvis']) { a.object.getObjectByName(n).getWorldPosition(v); assert.ok(v.x < 4.62, `${n} at ${v.x}`); }
});

test('without room for another one the clip plays, and leaving frees the body', async () => {
  const { b, figure } = await make({ limit: 1 }), a = figure(), c = figure(2, 2); for (const f of [a, c]) { fall(f); b.take(f); }
  assert.ok(a.fell && !c.fell); assert.equal(b.stats.clips, 1); assert.equal(b.drive(c, true, 0.1), false); b.drop(a); b.frame(0.1, { x: 0, z: 0 }); assert.equal(b.stats.active, 0);
  const none = await make({ limit: 0 }); const d = none.figure(); fall(d); none.b.take(d); assert.ok(!d.fell);
});

test('figures are moved out of walls and vehicles, never far, and never written back', async () => {
  const car = { key: 1, x: -5, y: 0, z: 0, yaw: 0.5, length: 4.7, width: 1.9, height: 1.5 }, { b } = await make({ cars: [car] }); b.frame(0, { x: 0, z: 0 });
  const a = { x: 4.4, z: 0 }; let s; for (let i = 0; i < 200; i++) s = b.clear(a, 4.4, 0, 0, 1 / 60); assert.ok(Math.abs(4.4 + s.x - 4.26) < 0.01, String(s.x)); assert.equal(a.x, 4.4);
  const c = {}, x = -5 + Math.sin(0.5) * 0.8, z = 0 + Math.cos(0.5) * 0.8; for (let i = 0; i < 200; i++) s = b.clear(c, x, 0, z, 1 / 60); assert.ok(Math.hypot(s.x, s.z) > 0.3 && Math.hypot(s.x, s.z) <= 0.5001);
  for (let i = 0; i < 300; i++) s = b.clear(c, x, 0, z, 1 / 60, false); assert.equal(s.x, 0); assert.equal(s.z, 0);
  assert.equal(wayOut({ ...wall, c: 1, s: 0, hx: 5, hz: 5 }, 5, 0), null, 'deep inside is where they belong');
});

test('seats: driver in front on the left, others behind and beside, and only what a window shows', async () => {
  const d = [0.2, 0.52, -0.36], s = [0, 1, 2, 3].map(i => seatAt(i, d, 4.7, false));
  assert.ok(s[0][2] < 0 && s[1][2] > 0 && s[2][0] < s[0][0] && s[3][2] > 0); assert.ok(visibleSeat(3, false) && !visibleSeat(4, false) && !visibleSeat(2, true));
  const { b } = await make(), dropped = [], o = new Occupants({ bodies: b, modelOf: () => 'm', drop: a => dropped.push(a), limit: () => 3, figure: async id => ({ id, object: model() }) });
  const glass = new T.Mesh(new T.BufferGeometry(), new T.MeshBasicMaterial({ name: 'M_car_glass' })), painted = { object: new T.Group(), p: { aboard: [{ seat: 0, key: 1 }] } }; o.frame([[5, 1, painted]], 0.1); assert.equal(o.count, 0);
  const car = { object: new T.Group().add(glass), heavy: false, long: 4.7, chassis: { steer: 0.3 }, p: { vehicle: 'patrol_car', aboard: [0, 1].map(i => ({ seat: i, key: 4 * i + 2, id: i, agency: 0 })) } };
  for (let i = 0; i < 4; i++) { o.frame([[5, 9, car]], 0.1); await new Promise(r => setTimeout(r)); }
  assert.equal(car.object.children.length, 3); const h = car.object.children[1]; car.object.updateMatrixWorld(true); const y = h.getObjectByName('head').getWorldPosition(new T.Vector3()).y; assert.ok(y > 0.9 && y < 1.4, `head at ${y}`);
  car.p.aboard.pop(); o.frame([[5, 9, car]], 0.1); assert.equal(car.object.children.length, 2); o.frame([], 0.1); assert.equal(car.object.children.length, 1); assert.equal(dropped.length, 2);
  car.p.aboard = [0, 1, 2, 3].map(i => ({ seat: i, key: i })); o.frame([[5, 9, car]], 0.1); assert.equal(o.count, 0, 'a vehicle is shown with everybody in it or with nobody');
});
