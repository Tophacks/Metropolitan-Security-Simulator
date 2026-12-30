// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { InteriorView } from '../../Tools/command_centre/static/interior.js';

const room = (kind, floor, p0, q0, p1, q1, door_q) => ({ kind, floor, p0, q0, p1, q1, door_p: (p0 + p1) / 2, door_q, items: [{ kind: 'desk', p: p0 + 1, q: q0 + 1, h: 0, w: 1.5, d: 0.75 }] });
const plan = (now, people) => ({ now, building: 5, kind: 'police_station', name: 'Station', floors: 2, length: 20, depth: 12, entry: 10, aisles: [6], aisle_width: 2.2, people,
  rooms: [room('office', 0, 0.25, 0.25, 8.5, 4.9, 4.9), room('briefing', 0, 11.5, 7.1, 19.75, 11.75, 7.1), room('office', 1, 0.25, 0.25, 8.5, 4.9, 4.9)] });
const officer = (more = {}) => ({ key: 42, id: 10, agency: 0, name: 'A. Person', floor: 0, p: 15, q: 9, h: 0, act: 'listen', pose: 'sit', uniform: 'patrol', build: 0, clothes: 0, ...more });
function view() {
  const made = [], clips = [];
  const v = new InteriorView({ modelOf: p => p.uniform || 'own', play: (a, clip) => clips.push(clip), figure: async id => { const a = { id, object: new T.Group(), mixer: { update() {} } }; made.push(a); return a; } });
  v.set(0, 'corridor'); // the names of the rooms in the overview need a canvas
  return { v, made, clips };
}
const settle = () => new Promise(r => setTimeout(r, 0));

test('people inside appear only on their own floor, sit where they sit, and change into uniform', async () => {
  const { v, made, clips } = view();
  v.receive(plan(100, [officer({ uniform: undefined }), officer({ key: 46, id: 11, floor: 1 })]));
  v.frame(0.1, 1); await settle(); v.frame(0.1, 1);
  assert.deepEqual([...v.people.keys()], [42]);
  assert.equal(made[0].id, 'own'); assert.equal(clips.at(-1), 'sit');
  v.receive(plan(101, [officer()])); v.frame(0.1, 1); await settle(); v.frame(0.1, 1);
  assert.equal(v.people.get(42).id, 'patrol'); assert.equal(v.live.children.length, 1);
  v.receive(plan(102, [])); v.frame(0.1, 1);
  assert.equal(v.people.size, 0); assert.equal(v.live.children.length, 0);
});

test('a door opens for somebody in it and closes behind them', async () => {
  const { v } = view(), at = { p: 15.6, q: 7.1, moving: 1, pose: 'stand' };
  v.receive(plan(100, [officer(at)])); v.frame(0.1, 1); await settle();
  for (let i = 0; i < 20; i++) v.frame(0.1, 1);
  const door = v.doors.find(d => Math.abs(d.q - 7.1) < 0.01), other = v.doors.find(d => Math.abs(d.q - 4.9) < 0.01);
  assert.ok(door.open > 0.9); assert.ok(other.open < 0.01);
  v.receive(plan(101, [officer()])); await new Promise(r => setTimeout(r, 450));
  for (let i = 0; i < 40; i++) v.frame(0.1, 1);
  assert.ok(door.open < 0.1);
});

test('the camera that follows somebody stays in their room, whatever the angle', async () => {
  const { v } = view(), camera = new T.PerspectiveCamera();
  v.view = 'follow'; v.receive(plan(100, [officer()])); v.frame(0.1, 1); await settle(); v.frame(0.1, 1);
  for (let yaw = 0; yaw < 6.3; yaw += 0.2) {
    v.steer(camera, yaw, -0.5); const { x, z } = camera.position;
    assert.ok(x > 11.5 && x < 19.75 && z > 7.1 && z < 11.75, `${x}, ${z}`);
    assert.ok(Math.hypot(x - 15, z - 9) > 1.2);
  }
});

test('the camera of an encounter has both sides in the picture', async () => {
  const { v } = view(), camera = new T.PerspectiveCamera(45, 16 / 9, 0.1, 200), who = [officer({ act: 'cover' }), { key: 41, floor: 0, p: 18, q: 10.5, h: 0, act: 'threaten', pose: 'stand', build: 0, clothes: 0 }];
  v.receive(plan(100, who)); v.frame(0.1, 1); await settle(); v.frame(0.1, 1);
  for (const high of [true, false]) for (let yaw = 0; yaw < 6.3; yaw += 0.4) {
    v.centre = null; v.frameAll(camera, [42, 41], yaw, 0, 0.1, high); camera.updateMatrixWorld();
    for (const p of who) { const at = new T.Vector3(p.p, 1, p.q).project(camera); assert.ok(Math.abs(at.x) < 0.95 && Math.abs(at.y) < 0.95 && at.z < 1, `${high} ${yaw} ${at.x} ${at.y}`); }
  }
});

test('a home does not tell who is in it', () => {
  const { v } = view();
  v.receive({ ...plan(100, []), private: 1 });
  assert.match(v.text(), /private/);
});
