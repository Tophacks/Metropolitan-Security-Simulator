// SPDX-License-Identifier: Apache-2.0
// What the yard's bodies add to one frame of the observer, without a browser: falls with limbs of their own, keeping a crowd out of walls and
// vehicles, and a street full of vehicles on their springs.   node Benchmarks/bodies.mjs
import { readFileSync } from 'node:fs';
import { cpus } from 'node:os';
import * as T from '../Tools/command_centre/static/vendor/three.min.js';
import { Bodies, loadYard } from '../Tools/command_centre/static/bodies.js';
import { chassis, ride } from '../Tools/command_centre/static/chassis.js';

const yard = await loadYard(async () => JSON.parse(readFileSync(new URL('../Tools/command_centre/static/physical/clips.json', import.meta.url)))), lib = yard.library, DT = 1 / 60, at = { x: 0, z: 0 };
function model() { const scene = new T.Group(), bones = lib.names.map(n => Object.assign(new T.Bone(), { name: n })); bones.forEach((b, i) => { const a = lib.parent[i], h = lib.head[i], o = a < 0 ? [0, 0, 0] : lib.head[a]; b.position.set(h[0] - o[0], h[1] - o[1], h[2] - o[2]); (a < 0 ? scene : bones[a]).add(b); }); return scene; }
const stats = l => { const s = l.toSorted((a, b) => a - b); return { median_ms: +s[s.length >> 1].toFixed(3), p95_ms: +s[Math.floor(s.length * 0.95)].toFixed(3) }; };
async function place(limit, cars = []) {
  const boxes = [{ x: 0, y: -0.5, z: 0, hx: 80, hy: 0.5, hz: 80, tilt: 1e-9 }]; for (let i = 0; i < 500; i++) boxes.push({ x: (i % 25 - 12) * 4, y: 1, z: (Math.floor(i / 25) - 10) * 5 + 2, hx: 0.5, hy: 1, hz: 0.5, yaw: i });
  const b = new Bodies({ model: async () => ({ scene: model() }), solids: () => ({ boxes }), cars: () => cars, limit: () => limit }); b.tools = yard; for (let i = 0; i < 3; i++) { b.frame(0, at); await new Promise(r => setTimeout(r)); } return b;
}
const rows = [];
for (const n of [1, 6, 12, 20]) {
  const b = await place(n), all = []; b.rig('m'); await new Promise(r => setTimeout(r)); b.frame(0, at);
  for (let i = 0; i < n; i++) { const a = { id: 'm', object: model(), yaw: 0, once: { why: 'fall' }, lastHit: { x: 1, z: 0 } }; a.object.position.set((i % 5) * 4 - 8, 0, Math.floor(i / 5) * 5 - 10); b.take(a); all.push(a); }
  const t = []; for (let i = 0; i < 90; i++) { const s = performance.now(); b.frame(DT, at); for (const a of all) b.drive(a, true, DT); t.push(performance.now() - s); } rows.push({ what: 'falling at once', n: b.stats.falls, ...stats(t) });
}
for (const n of [50, 160]) {
  const cars = Array.from({ length: 60 }, (_, i) => ({ key: i, x: (i % 10) * 9 - 45, y: 0, z: Math.floor(i / 10) * 9 - 25, yaw: i, length: 4.7, width: 1.9, height: 1.5 })), b = await place(6, cars), all = Array.from({ length: n }, (_, i) => ({ x: (i * 7.3) % 80 - 40, z: (i * 3.1) % 80 - 40 })), t = [];
  for (let i = 0; i < 300; i++) { const s = performance.now(); b.frame(DT, at); for (const a of all) b.clear(a, a.x, 0, a.z, DT); t.push(performance.now() - s); } rows.push({ what: 'kept out of 500 walls and 60 vehicles', n, ...stats(t) });
}
for (const n of [50, 200]) { const all = Array.from({ length: n }, () => chassis('patrol_car', [[1.5, -0.8], [1.5, 0.8], [-1.4, -0.8], [-1.4, 0.8]])), t = []; for (let i = 0; i < 300; i++) { const s = performance.now(); all.forEach((c, k) => ride(c, DT, 10 + Math.sin(i / 20 + k) * 4, Math.sin(i / 50) * 0.5, [0, 0.02, 0, 0.01])); t.push(performance.now() - s); } rows.push({ what: 'vehicles on springs', n, ...stats(t) }); }
console.log(JSON.stringify({ cpu: cpus()[0].model, node: process.version, rows }, null, 1));
