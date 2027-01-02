// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { Meadow } from '../../Tools/command_centre/static/meadow.js';
import { settle, CHANGE, carryOver, arrive } from '../../Tools/command_centre/static/pose.js';
import { chassis, ride } from '../../Tools/command_centre/static/chassis.js';
import { Encounters } from '../../Tools/command_centre/static/encounter.js';
import { Aftermath } from '../../Tools/command_centre/static/wounds.js';
import { Operations, results, condition } from '../../Tools/command_centre/static/operations.js';

test('grass follows the exact camera position even when revisiting the same cell, without stationary uploads', () => {
  const m = new Meadow(new T.Scene(), 'medium'), camera = { position: new T.Vector3(0.1, 2, 0.1) };
  const o = { ground: () => ['MI_Grass', 0], low: 2, ready: true, weather: 'clear' };
  const frame = () => m.frame(camera, 1 / 60, o), fill = () => { for (let i = 0; i < 60; i++) frame(); };
  fill(); const first = [...m.data.array.slice(0, m.count * 9)], start = m.shown;
  const version = m.data.version, nearby = m.nearby; fill();
  assert.equal(m.data.version, version); assert.equal(m.nearby, nearby);
  camera.position.set(5.9, 2, 5.9); fill(); assert.notEqual(m.shown, start);
  const blocks = m.blocks.size;
  camera.position.set(0.1, 2, 0.1); fill(); assert.equal(m.blocks.size, blocks);
  assert.deepEqual([...m.data.array.slice(0, m.count * 9)], first);
  m.forget(); assert.equal(m.geometry.instanceCount, 0); fill();
  assert.deepEqual([...m.data.array.slice(0, m.count * 9)], first);
});

test('a character initially kneeling rises with the slow transition, not the quick aim transition', () => {
  const object = new T.Group(), leg = new T.Bone(); leg.name = 'calf_l'; object.add(leg);
  const a = { object }; leg.rotation.x = 1.4; settle(a, 'kneel', 0, 'kneel');
  leg.rotation.x = 0; settle(a, 'aim', 0.01, 'aim');
  assert.equal(a.over.long, CHANGE.slow);
  for (let i = 0; i < 70; i++) { leg.rotation.x = 0; settle(a, 'aim', 0.01, 'aim'); }
  assert.equal(a.over, null); assert.ok(Math.abs(leg.rotation.x) < 1e-6);
});

test('equipment transitions ease in, reach the same point at different frame rates, and finish at the socket', () => {
  const run = steps => {
    const root = new T.Group(), item = new T.Object3D(), socket = new T.Group();
    root.add(item, socket); item.position.x = 1; root.updateMatrixWorld(true); carryOver(item, socket);
    const actor = { worn: new Map([['item', item]]) }; for (let i = 0; i < steps; i++) arrive(actor, 0.06 / steps);
    const x = item.position.x; arrive(actor, 0.2);
    assert.equal(item.position.length(), 0); assert.equal(item.userData.way, undefined); return x;
  };
  const a = run(1), b = run(6);
  assert.ok(Math.abs(a - 0.84375) < 1e-9); assert.ok(Math.abs(a - b) < 1e-9);
});

test('vehicle suspension clears accumulated steering and wheel movement on a time jump', () => {
  const c = chassis('patrol_car', [[1.5, -0.8], [1.5, 0.8], [-1.5, -0.8], [-1.5, 0.8]]);
  for (let i = 0; i < 90; i++) ride(c, 1 / 60, 10, i / 120, [0, 0.08, 0, 0.08]);
  assert.ok(Math.abs(c.steer) > 0.01); assert.ok(c.drop.some(x => Math.abs(x) > 0.001));
  ride(c, 20, 5, 0); assert.equal(c.steer, 0);
  assert.ok(c.drop.every(x => Math.abs(x) < 1e-9)); assert.ok(c.owed < 1 / 60);
});

test('timeline changes immediately retire encounter effects and delayed audio', () => {
  const scene = new T.Scene(), heard = [], e = new Encounters({ scene, ground: () => 0, actors: new Map(), sound: tool => heard.push(tool) });
  const m = { t: 100, contact: 1, kind: 'attack', who: 5, target: 10, x: 0, y: 0, tx: 8, ty: 0, effect: false, tool: 'distant' };
  e.receive([], 99); e.receive([m, { ...m, kind: 'fall', t: 101 }], 102); e.frame(102, 0.01);
  assert.ok(e.effects.length > 0); assert.ok(e.flashLight.intensity > 0); assert.equal(e.pendingSounds.length, 1);
  let disposed = 0; e.effects[0].o.material.addEventListener('dispose', () => disposed++);
  e.receive([], 2); assert.equal(e.effects.length, 0); assert.equal(e.pendingSounds.length, 0);
  assert.equal(e.flashLight.intensity, 0); assert.equal(disposed, 1);
  e.frame(3, 1); assert.ok(!heard.includes('body'));
});

test('the delayed fall sound uses the original location, not a moving actor', () => {
  const object = new T.Group(), heard = [], e = new Encounters({ scene: new T.Scene(), ground: () => 0, actors: new Map([['p:5', { object }]]), sound: (kind, at) => heard.push([kind, at.x]) });
  e.receive([], 99); e.receive([{ t: 100, contact: 1, kind: 'fall', who: 5, target: 10, x: 0, y: 0, tx: 0, ty: 0 }], 100); e.frame(100, 0.01);
  object.position.x = 100; e.frame(101, 1); assert.deepEqual(heard, [['body', 0]]);
});

test('clearing encounter marks disposes clothing geometry and removes stale references', () => {
  const scene = new T.Scene(), marks = new Aftermath({ scene, ground: () => 0 }), object = new T.Group(), arm = new T.Bone(); arm.name = 'upperarm_l'; object.add(arm); scene.add(object);
  const a = { object }; const stain = marks.stain(a, { x: 1, z: 0 }, { name: 'arm', side: 'l' }); let disposed = 0;
  stain.geometry.addEventListener('dispose', () => disposed++); assert.equal(a.stains.length, 1);
  marks.clear(); assert.equal(disposed, 1); assert.equal(a.stains.length, 0); assert.equal(stain.parent, null);
  marks.stain(a, { x: 1, z: 0 }, { name: 'arm', side: 'l' }); object.removeFromParent(); marks.frame(0.01);
  assert.equal(a.stains.length, 0); assert.equal(marks.worn.size, 0);
});

test('new campaigns can reuse operation IDs and incomplete reports distinguish unknown from zero', () => {
  const operations = new Operations(), op = { id: 0, stage: 'approach' };
  assert.equal(operations.receive({ operations: [op] }).began.id, 0);
  operations.receive({ operations: [{ ...op, stage: 'over' }] }); operations.receive(null);
  assert.equal(operations.receive({ operations: [op] }).began.id, 0);
  assert.ok(results({}).includes('Shot count not recorded'));
  assert.ok(results({ crews: 0, specialists: 0, services: 0, danger: 0, shots: 0, detained: 0 }).includes('No crews arrived'));
  assert.deepEqual(condition({}), { services: [], groups: [] });
  operations.receive({ operations: [{ ...op, stage: 'pending' }] }); assert.equal(operations.stage(), 'Operation in progress');
});

test('allocation-free occlusion agrees with the previous building intersection for varied views', async () => {
  const { Sight } = await import('../../Tools/command_centre/static/scale.js');
  let seed = 539; const rand = () => ((seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0) / 4294967296);
  const houses = Array.from({ length: 80 }, () => ({ x: rand() * 400 - 200, y: rand() * 400 - 200, h: rand() * 6.28, w: rand() * 35 + 6, d: rand() * 35 + 6, floors: 1 + Math.floor(rand() * 8), z: rand() * 10 - 5 }));
  const sight = new Sight(houses);
  function crosses(o, a, b) {
    if (o.w < 1.5 || o.d < 1.5) return false;
    const f = p => { const x = p.x - o.x, z = p.z - o.z; return [x * o.c + z * o.s, z * o.c - x * o.s]; };
    const [ax, az] = f(a), [bx, bz] = f(b); let lo = 0, hi = 1;
    for (const [p, q, h] of [[ax, bx, o.w], [az, bz, o.d]]) {
      const d = q - p; if (Math.abs(d) < 1e-9) { if (Math.abs(p) > h) return false; continue; }
      const t0 = (-h - p) / d, t1 = (h - p) / d; lo = Math.max(lo, Math.min(t0, t1)); hi = Math.min(hi, Math.max(t0, t1)); if (lo >= hi) return false;
    }
    return a.y + (b.y - a.y) * lo < o.top && a.y + (b.y - a.y) * hi < o.top;
  }
  function old(eye, x, y, z, half) {
    const dx = x - eye.x, dz = z - eye.z, n = Math.hypot(dx, dz); if (n < 30) return false;
    const sx = -dz / n * half, sz = dx / n * half, a = { x: x + sx, y, z: z + sz }, b = { x: x - sx, y, z: z - sz }, seen = new Set();
    for (let t = 0; t <= n; t += 20) {
      const l = sight.cells.get(Math.floor((eye.x + dx * t / n) / 40) + ',' + Math.floor((eye.z + dz * t / n) / 40));
      if (l) for (const o of l) { if (seen.has(o)) continue; seen.add(o); if (crosses(o, eye, a) && crosses(o, eye, b)) return true; }
    }
    return false;
  }
  for (let i = 0; i < 5000; i++) {
    const eye = { x: rand() * 500 - 250, y: rand() * 70, z: rand() * 500 - 250 }, x = rand() * 500 - 250, y = rand() * 70, z = rand() * 500 - 250, half = rand() * 5;
    assert.equal(sight.hidden(eye, x, y, z, half), old(eye, x, y, z, half), `query ${i}`);
  }
});
