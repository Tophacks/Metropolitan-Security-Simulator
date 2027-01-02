// SPDX-License-Identifier: Apache-2.0
// Finds where a helicopter can come down in Town12 and writes the places into the map the simulation reads. What stands in the way is
// taken from the asset pack that is drawn: buildings, trees, fences and street furniture, and the slope of the ground. Places near a
// police station, a fire station or a hospital are kept first, because that is where helicopters are at home.
//   node Tools/town12/landing_sites.mjs [--check]
import { readFileSync, writeFileSync } from 'node:fs';
import { gunzipSync } from 'node:zlib';
import { Town } from '../command_centre/static/town.js';

const root = new URL('../../', import.meta.url), file = new URL('Simulation/Data/maps/town12.json', root);
const raw = f => { const b = gunzipSync(readFileSync(new URL('CityAssets/Town12/' + f, root))); return b.buffer.slice(b.byteOffset, b.byteOffset + b.length); };
const pack = JSON.parse(readFileSync(new URL('CityAssets/Town12/pack.json', root))), text = readFileSync(file, 'utf8'), map = JSON.parse(text);
const CLEAR = 10.5, STEP = 6, APART = 70, REACH = 260, SLOPE = 0.7; // metres: free radius, grid, between two places, from a junction, height over the disc

const SQ = 25, key = (x, z) => Math.floor(x / SQ) + '_' + Math.floor(z / SQ), near = new Map();
/** A box around (x, z), turned by h; u along, v across. */
function block(x, z, h, u, v) {
  const r = Math.hypot(u, v) + CLEAR, one = { x, z, c: Math.cos(h), s: Math.sin(h), u, v };
  for (let i = Math.floor((x - r) / SQ); i <= Math.floor((x + r) / SQ); i++) for (let j = Math.floor((z - r) / SQ); j <= Math.floor((z + r) / SQ); j++) { const k = i + '_' + j; if (!near.has(k)) near.set(k, []); near.get(k).push(one); }
}
const away = (x, z) => Math.min(99, ...(near.get(key(x, z)) || []).map(b => { const dx = x - b.x, dz = z - b.z; return Math.hypot(Math.max(0, Math.abs(dx * b.c + dz * b.s) - b.u), Math.max(0, Math.abs(dz * b.c - dx * b.s) - b.v)); }));

for (const b of map.buildings) block(b.x, b.y, b.h, b.w / 2, b.d / 2);
for (const r of map.roads) for (const p of r.props) block(p.x, p.y, 0, 0.3, 0.3);
const radius = pack.models.map(m => { const l = m.lods[0]; return m.tree ? 3.5 : Math.min(m.radius, 6); });
for (const [places, kinds, n] of pack.trees) { const t = trees(places, kinds, n); for (let i = 0; i < n; i++) block(t.at[i * 3], t.at[i * 3 + 2], 0, 3.5, 3.5); }
function trees(places, kinds, n) { trees.raw ||= raw('trees.bin.gz'); return { at: new Float32Array(trees.raw, places, n * 3) }; }

const town = Object.create(Town.prototype); Object.assign(town, { pack, far: raw('far.bin.gz'), models: raw('models.bin.gz') });
town.cells = new Map(pack.cells.map(c => [c.x + '_' + c.z, { ...c, key: c.x + '_' + c.z, state: 'far' }]));
const wanted = new Set(), nodes = new Map();
for (const j of map.junctions) { const k = Math.floor(j.x / REACH) + '_' + Math.floor(j.y / REACH); if (!nodes.has(k)) nodes.set(k, []); nodes.get(k).push(j); for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) wanted.add((Math.floor(j.x / pack.cell) + a) + '_' + (Math.floor(j.y / pack.cell) + b)); }
for (const k of wanted) { const c = town.cells.get(k); if (!c) continue; const buffer = raw(`cells/${k}.bin.gz`); c.state = 'near'; c.buffer = buffer;
  if (c.things) { const { at, n, runs } = c.things, place = new Float32Array(buffer, at, n * 3); for (const [model, first, count] of runs) for (let i = first; i < first + count; i++) { const r = radius[model]; block(place[i * 3], place[i * 3 + 2], 0, r * 0.7, r * 0.7); } } }

const closest = (x, z) => { let best = 1e9; const i = Math.floor(x / REACH), j = Math.floor(z / REACH); for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) for (const n of nodes.get((i + a) + '_' + (j + b)) || []) best = Math.min(best, Math.hypot(n.x - x, n.y - z)); return best; };
const homes = map.buildings.filter(b => b.facility && /police|fire_station|hospital/.test(b.kind));
const found = [], lo = [1e9, 1e9], hi = [-1e9, -1e9]; for (const j of map.junctions) { lo[0] = Math.min(lo[0], j.x); hi[0] = Math.max(hi[0], j.x); lo[1] = Math.min(lo[1], j.y); hi[1] = Math.max(hi[1], j.y); }
for (let x = Math.ceil(lo[0] / STEP) * STEP; x < hi[0]; x += STEP) for (let z = Math.ceil(lo[1] / STEP) * STEP; z < hi[1]; z += STEP) {
  const node = closest(x, z); if (node > REACH) continue;
  const free = away(x, z); if (free < CLEAR) continue;
  const names = [[0, 0], [7, 0], [-7, 0], [0, 7], [0, -7]].map(([a, b]) => town.surface(x + a, z + b)); if (names.some(n => !n || /Water|Road|Asphalt|Crosswalk|Line|Gutter|Curb/i.test(n))) continue;
  const ys = [[0, 0], [6, 0], [-6, 0], [0, 6], [0, -6], [4, 4], [-4, -4], [4, -4], [-4, 4]].map(([a, b]) => town.height(x + a, z + b)); if (Math.max(...ys) - Math.min(...ys) > SLOPE) continue;
  const home = Math.min(...homes.map(b => Math.hypot(b.x - x, b.y - z)));
  found.push({ x, z, y: Math.max(...ys), free, home, score: (home < 160 ? 40 : 0) + Math.min(free, 25) - node / 20 });
}
found.sort((a, b) => b.score - a.score || a.x - b.x || a.z - b.z);
const kept = []; for (const f of found) if (kept.every(k => Math.hypot(k.x - f.x, k.z - f.z) >= APART)) kept.push(f);
kept.sort((a, b) => a.x - b.x || a.z - b.z);
const landing = kept.map(k => [k.x, k.z, +k.y.toFixed(2), +Math.min(k.free, 40).toFixed(1)]);
const reach = map.junctions.map(j => Math.min(...kept.map(k => Math.hypot(k.x - j.x, k.z - j.y)))).sort((a, b) => a - b), q = p => Math.round(reach[Math.floor(p * (reach.length - 1))]);
console.log(`${found.length} points, ${landing.length} places; from a junction to the nearest: median ${q(0.5)} m, 90 % ${q(0.9)} m, farthest ${q(1)} m`);
for (const b of homes) console.log(b.name, Math.round(Math.min(...kept.map(k => Math.hypot(k.x - b.x, k.z - b.y)))) + ' m');
if (process.argv.includes('--check')) { if (JSON.stringify(map.landing) !== JSON.stringify(landing)) { console.error('the map does not have these places'); process.exitCode = 1; } }
else writeFileSync(file, text.replace(/,\n"landing": \[[^]*$|\}\s*$/, '') + ',\n"landing": [\n' + landing.map(l => JSON.stringify(l)).join(',\n') + '\n]}\n');
