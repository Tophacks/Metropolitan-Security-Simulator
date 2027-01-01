// SPDX-License-Identifier: Apache-2.0
// The asset pack of an imported city against the map that the simulation uses. No graphics are needed.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { gunzipSync } from 'node:zlib';
import { Town } from '../../Tools/command_centre/static/town.js';
import { signalApproaches } from '../../Tools/command_centre/static/signals.js';
import { loadPhysics, Physics } from '../../Tools/command_centre/static/physical/physics.js';

const root = new URL('../../', import.meta.url), json = f => JSON.parse(readFileSync(new URL(f, root)));
const raw = f => { const b = gunzipSync(readFileSync(new URL('CityAssets/Town12/' + f, root))); return b.buffer.slice(b.byteOffset, b.byteOffset + b.length); };
const pack = json('CityAssets/Town12/pack.json'), map = json('Simulation/Data/maps/town12.json');

/** The parts of a town that work without a screen, with chosen cells loaded in full. */
function town(cells) {
  const t = Object.create(Town.prototype); Object.assign(t, { pack, far: raw('far.bin.gz'), models: raw('models.bin.gz') });
  t.cells = new Map(pack.cells.map(c => [c.x + '_' + c.z, { ...c, key: c.x + '_' + c.z, state: 'far' }]));
  for (const k of cells) { const c = t.cells.get(k); c.state = 'near'; c.buffer = raw(`cells/${k}.bin.gz`); }
  return t;
}

test('every file and texture that the pack names exists, and every building and prop of the map has its entry', () => {
  for (const c of pack.cells) assert.ok(existsSync(new URL(`CityAssets/Town12/cells/${c.x}_${c.z}.bin.gz`, root)));
  for (const m of pack.materials) for (const f of [m.map, m.normal, m.light]) if (f) assert.ok(existsSync(new URL('CityAssets/Town12/textures/' + f, root)), f);
  assert.equal(pack.buildings.length, map.buildings.length);
  assert.equal(pack.props.length, map.roads.reduce((n, r) => n + r.props.length, 0));
  pack.buildings.forEach((b, i) => { if (b) assert.ok(Math.hypot(b[1] - map.buildings[i].x, b[3] - map.buildings[i].y) < 60, `building ${i}`); else assert.ok(map.buildings[i].facility, `building ${i} has no model`); });
  assert.match(pack.attribution, /CARLA.*CC BY 4\.0/);
});

test('the road that is drawn is the road that is driven: heights agree within five centimetres', () => {
  const courses = map.roads.flatMap(r => Array.from({ length: r.course.length / 7 }, (_, i) => [...r.course.slice(i * 7, i * 7 + 3), r.name]));
  const by = Map.groupBy(courses, ([x, y]) => Math.floor(x / 250) + '_' + Math.floor(y / 250)), sample = [...by].sort((a, b) => b[1].length - a[1].length).slice(0, 40), keys = new Set();
  for (const [k] of sample) { const [i, j] = k.split('_').map(Number); for (const a of [-1, 0, 1]) for (const b of [-1, 0, 1]) if (pack.cells.some(c => c.x === i + a && c.z === j + b)) keys.add(`${i + a}_${j + b}`); }
  const t = town(keys); let n = 0, off = 0;
  for (const [, points] of sample) for (const [x, y, z] of points) { n++; if (Math.abs(t.height(x, y, z) - z) > 0.05) off++; }
  assert.ok(n > 300, `only ${n} points`);
  assert.ok(off / n < 0.03, `${off} of ${n} points`);
});

test('the middle of every road has a height and a kind of ground, also where its two halves do not quite touch', () => {
  const t = town([]); let n = 0, holes = 0;
  for (const r of map.roads) for (let i = 7; i < r.course.length; i += 7) { const [x, y, z] = [0, 1, 2].map(k => (r.course[i - 7 + k] + r.course[i + k]) / 2); n++; if (Math.abs(t.height(x, y) - z) > 12 || !t.surface(x, y)) holes++; }
  assert.ok(n > 1000); assert.ok(holes / n < 0.01, `${holes} of ${n} points`);
});

test('the coarse ground stays close to the full one', () => {
  // Thin things far above the ground, such as the edge of a bridge, are left out of the coarse one on purpose.
  const cells = pack.cells.filter(c => c.ground && c.far).filter((_, i) => i % 40 === 0), near = town(cells.map(c => c.x + '_' + c.z)), far = town([]); let n = 0, off = 0;
  for (const c of cells) {
    const k = c.x + '_' + c.z, a = near.relief(near.cells.get(k)), b = far.relief(far.cells.get(k));
    for (let i = 1; i < 25; i++) for (let j = 1; j < 25; j++) { const x = (c.x + i / 25) * 250, z = (c.z + j / 25) * 250, p = a.at(x, z, 1e9), q = b.at(x, z, 1e9); if (p === -Infinity && q === -Infinity) continue; n++; if (!(Math.abs(p - q) < 1)) off++; }
  }
  assert.ok(n > 10000); assert.ok(off / n < 0.01, `${off} of ${n} points`);
});

test('a body stands on the triangles that are drawn', async () => {
  const c = pack.cells.filter(c => c.ground).sort((a, b) => b.ground.n - a.ground.n)[0], k = c.x + '_' + c.z, t = town([k]), p = new Physics(await loadPhysics(), []), r = t.relief(t.cells.get(k));
  assert.ok(p.addGround(r.p, r.t)); p.system.OptimizeBroadPhase(); let n = 0;
  for (let i = 1; i < 20; i++) for (let j = 1; j < 20; j++) { const x = (c.x + i / 20) * 250, z = (c.z + j / 20) * 250, y = r.at(x, z, 1e9); if (y === -Infinity) continue; n++; assert.ok(p.ground(x, y + 0.5, z, 2, -1e9) - y > -0.01, `${x} ${z}`); }
  assert.ok(n > 300); p.free();
});

test('an imported road carries its signals where it meets the junction, on the phase that the core gives', () => {
  const road = { from: 0, to: 1, axis: [1, 0], lanes: [2, 0], kind: 'street', course: [0, 0, 10, 2, 2, 6, 6, 50, 0, 12, 2, 2, 6, 6] };
  const a = signalApproaches({ traffic_signals: [{ node: 0, x: -8, y: 0 }, { node: 1, x: 58, y: 0 }], edges: [road] });
  assert.equal(a.length, 1); // nobody drives toward the start
  assert.deepEqual([a[0].node, a[0].axis, a[0].x, a[0].y], [1, 1, 50, 12]);
  assert.ok(a[0].z > 6, 'right of the direction of travel');
});
