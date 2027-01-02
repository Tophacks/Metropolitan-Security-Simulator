// SPDX-License-Identifier: Apache-2.0
// Second half of the Town12 asset pack: geometry and placements. Run build_textures.py first.
//
//   node Tools/town12/build_pack.mjs export/ Simulation/Data/maps/town12.json CityAssets/Town12/ [folder with node_modules/meshoptimizer]
//
// The result is a function of its input files. Units are metres. Unreal's axes (x forward, y right, z up) become the view's (x, y up, z right).
// The .bin files are compressed with gzip.
// pack.json        materials, models, cells and the attribution
// models.bin.gz    every model in up to four levels of detail
// far.bin.gz       the ground of the whole map, coarse, drawn at any distance
// trees.bin.gz     every tree of the map in a few bytes, for the pictures that stand in for distant ones
// cells/X_Y.bin.gz the ground of one cell in full detail, and everything that stands on it
import { readFileSync, writeFileSync, mkdirSync, rmSync, openSync, readSync } from 'node:fs';
import { gzipSync } from 'node:zlib';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const [source, mapFile, target, modules = '.'] = process.argv.slice(2);
const { MeshoptSimplifier: simplifier } = await import(pathToFileURL(resolve(modules, 'node_modules/meshoptimizer/meshopt_simplifier.js')));
await simplifier.ready;
const read = f => JSON.parse(readFileSync(f, 'utf8'));
const scan = read(join(source, 'scan.json')), index = read(join(source, 'raw/meshes.json')).meshes, materials = read(join(source, 'materials_pack.json')), map = read(mapFile);
const raw = openSync(join(source, 'raw/meshes.bin'), 'r'), CELL = 250;
const materialOf = new Map(materials.map((m, i) => [m.source, i]));

const slice = (at, bytes) => { const b = new ArrayBuffer(bytes); readSync(raw, new Uint8Array(b), 0, bytes, at); return b; };
/** One mesh in the view's axes, its triangles facing outward. */
function mesh(name) {
  const l = index[name].lods[0], n = l.vertices, swap = a => { for (let i = 0; i < a.length; i += 3) { const y = a[i + 1]; a[i + 1] = a[i + 2]; a[i + 2] = y; } return a; };
  const p = swap(new Float32Array(slice(l.position, n * 12))), q = swap(new Float32Array(slice(l.normal, n * 12))), uv = new Float32Array(slice(l.uv, n * 8)), t = new Uint32Array(slice(l.index, l.indices * 4));
  let agree = 0;
  for (let i = 0; i < t.length; i += 3) {
    const [a, b, c] = [t[i] * 3, t[i + 1] * 3, t[i + 2] * 3], ux = p[b] - p[a], uy = p[b + 1] - p[a + 1], uz = p[b + 2] - p[a + 2], vx = p[c] - p[a], vy = p[c + 1] - p[a + 1], vz = p[c + 2] - p[a + 2];
    agree += Math.sign((uy * vz - uz * vy) * q[a] + (uz * vx - ux * vz) * q[a + 1] + (ux * vy - uy * vx) * q[a + 2]);
  }
  if (agree < 0) for (let i = 0; i < t.length; i += 3) { const k = t[i + 1]; t[i + 1] = t[i + 2]; t[i + 2] = k; }
  return { p, q, uv, t, sections: l.sections, materials: index[name].materials };
}
const nameOf = (over, own, k) => over?.[k] && !over[k].includes('PersistentLevel') ? over[k] : own[k];

// --- geometry ----------------------------------------------------------------------------------------------------------------------------
/** Collects triangles by material and welds equal vertices. */
class Builder {
  constructor(uv) { this.uv = uv; this.at = new Map(); this.p = []; this.q = []; this.t = []; this.parts = new Map(); }
  /** `bent`: a part with so many folds that its normals are left to the shader (flat shading), so that its vertices can be shared. */
  vertex(x, y, z, nx, ny, nz, u, v, bent) {
    if (bent) nx = nz = 0, ny = 1;
    const l = Math.hypot(nx, ny, nz) || 1; nx = Math.round(nx / l * 127); ny = Math.round(ny / l * 127); nz = Math.round(nz / l * 127);
    const k = `${Math.round(x * 1000)},${Math.round(y * 1000)},${Math.round(z * 1000)},${nx >> 3},${ny >> 3},${nz >> 3}${bent ? 'b' : ''}` + (this.uv ? `,${Math.round(u * 2048)},${Math.round(v * 2048)}` : '');
    let i = this.at.get(k);
    if (i === undefined) { i = this.p.length / 3; this.at.set(k, i); this.p.push(x, y, z); this.q.push(nx, ny, nz); if (this.uv) this.t.push(u, v); }
    return i;
  }
  triangle(material, a, b, c) { if (a === b || b === c || a === c) return; let l = this.parts.get(material); if (!l) this.parts.set(material, l = []); l.push(a, b, c); }
}
/** Fewer triangles for every material, within `error` metres. */
function reduce(b, share, error, flags = [], normal = .4, skin = .8) {
  const p = new Float32Array(b.p), q = new Float32Array(b.q.length), out = new Map();
  for (let i = 0; i < q.length; i++) q[i] = b.q[i] / 127;
  let attributes = q, stride = 3, weights = [normal, normal, normal];
  if (b.uv) { stride = 5; weights = [normal, normal, normal, skin, skin]; attributes = new Float32Array(p.length / 3 * 5); for (let i = 0; i < p.length / 3; i++) attributes.set([q[i * 3], q[i * 3 + 1], q[i * 3 + 2], b.t[i * 2], b.t[i * 2 + 1]], i * 5); }
  for (const [m, list] of b.parts) {
    const t = new Uint32Array(list), [r] = simplifier.simplifyWithAttributes(t, p, 3, attributes, stride, weights, null, Math.floor(t.length * share / 3) * 3, typeof error === 'function' ? error(m) : error, ['ErrorAbsolute', ...flags]);
    if (r.length) out.set(m, r);
  }
  return out;
}
const half = (() => { const f = new Float32Array(1), u = new Uint32Array(f.buffer); return v => { f[0] = v; const x = u[0], s = x >>> 16 & 0x8000, e = (x >>> 23 & 255) - 112, m = x & 0x7fffff; return e <= 0 ? s : e >= 31 ? s | 0x7bff : s | e << 10 | m >>> 13; }; })();
/** Vertices as four u16 (position in units of `size` / 65535 from `min`), four i8 (normal) and, for models, two half floats. */
function pack(b, parts) {
  const used = new Map(), order = [], groups = []; let total = 0;
  for (const [m, t] of [...parts].sort((x, y) => x[0] - y[0])) { for (const i of t) if (!used.has(i)) used.set(i, order.length), order.push(i); groups.push([m, total, t.length]); total += t.length; }
  const min = [1e9, 1e9, 1e9], max = [-1e9, -1e9, -1e9];
  for (const i of order) for (let k = 0; k < 3; k++) { min[k] = Math.min(min[k], b.p[i * 3 + k]); max[k] = Math.max(max[k], b.p[i * 3 + k]); }
  const size = Math.max(1e-3, ...max.map((v, k) => v - min[k])), n = order.length, wide = n > 65535;
  const pos = new Uint16Array(n * 4), nor = new Int8Array(n * 4), uv = new Uint16Array(b.uv ? n * 2 : 0), idx = new (wide ? Uint32Array : Uint16Array)(total);
  order.forEach((i, j) => { for (let k = 0; k < 3; k++) { pos[j * 4 + k] = Math.round((b.p[i * 3 + k] - min[k]) / size * 65535); nor[j * 4 + k] = b.q[i * 3 + k]; } if (b.uv) { uv[j * 2] = half(b.t[i * 2]); uv[j * 2 + 1] = half(b.t[i * 2 + 1]); } });
  let k = 0; for (const [, t] of [...parts].sort((x, y) => x[0] - y[0])) for (const i of t) idx[k++] = used.get(i);
  return { head: { n, i: total, wide: wide || undefined, min: min.map(v => +v.toFixed(3)), size: +size.toFixed(4), groups }, blocks: [pos, nor, uv, idx], triangles: total / 3 };
}
/** Appends typed arrays, each on a multiple of four bytes, and says where they went. */
class Bin {
  constructor() { this.list = []; this.at = 0; }
  put(a) { const b = Buffer.from(a.buffer, a.byteOffset, a.byteLength), at = this.at, pad = (4 - b.length % 4) % 4; this.list.push(b); if (pad) this.list.push(Buffer.alloc(pad)); this.at += b.length + pad; return at; }
  mesh(m) { const at = this.at; for (const b of m.blocks) if (b.length) this.put(b); return { at, ...m.head }; }
  save(file) { const z = gzipSync(Buffer.concat(this.list), { level: 9 }); writeFileSync(file + '.gz', z); return z.length; }
}

rmSync(join(target, 'cells'), { recursive: true, force: true });
mkdirSync(join(target, 'cells'), { recursive: true });

// --- models ------------------------------------------------------------------------------------------------------------------------------
const BUILDING = /SM_(Apt|Skysc|House|farm0|Farm0)/, TREE = /SM_(WhiteAsh|Aporosa|PalmTree|Cypress)/, LEAF = /Leaves|Branch|Corn/;
const order = [...map.models]; // the map refers to these by number, so they come first
for (const c of scan.cells) for (const p of c.placed) if (!p.mesh.includes('Town12_') && !order.includes(p.mesh)) order.push(p.mesh);
order.splice(map.models.length, order.length, ...order.slice(map.models.length).sort());
const bin = new Bin(), models = [];
/** Thinner foliage: some of the leaf cards, each a little larger, so that the crown keeps its volume. */
function thin(b, material, keep) {
  const t = b.parts.get(material), parent = new Map(), find = i => { while (parent.get(i) !== i) i = parent.get(i); return i; }, spot = new Map(), root = i => { const k = `${b.p[i * 3].toFixed(3)},${b.p[i * 3 + 1].toFixed(3)},${b.p[i * 3 + 2].toFixed(3)}`; if (!spot.has(k)) spot.set(k, i), parent.set(i, i); return spot.get(k); };
  for (let i = 0; i < t.length; i += 3) { const a = find(root(t[i])); for (const j of [t[i + 1], t[i + 2]]) { const c = find(root(j)); if (c !== a) parent.set(c, a); } }
  const cards = new Map();
  for (let i = 0; i < t.length; i += 3) { const r = find(root(t[i])); if (!cards.has(r)) cards.set(r, []); cards.get(r).push(t[i], t[i + 1], t[i + 2]); }
  const out = [], grow = Math.min(1.9, Math.sqrt(1 / keep)); let n = 0;
  for (const card of cards.values()) {
    if (Math.floor((n + 1) * keep) === Math.floor(n++ * keep)) continue;
    const c = [0, 0, 0], own = new Map(); for (const i of card) for (let k = 0; k < 3; k++) c[k] += b.p[i * 3 + k] / card.length;
    for (const i of card) {
      if (!own.has(i)) { own.set(i, b.p.length / 3); for (let k = 0; k < 3; k++) { b.p.push(c[k] + (b.p[i * 3 + k] - c[k]) * grow); b.q.push(b.q[i * 3 + k]); } b.t.push(b.t[i * 2], b.t[i * 2 + 1]); }
      out.push(own.get(i));
    }
  }
  return new Uint32Array(out);
}
for (const name of order) {
  const m = mesh(name), b = new Builder(true), short = name.split('.').at(-1), tree = TREE.test(short);
  for (const [k, first, count] of m.sections) {
    const material = materialOf.get(m.materials[k]); if (material === undefined) throw new Error(`no material ${m.materials[k]} of ${name}`);
    const { repeat = [1, 1] } = materials[material], v = i => b.vertex(m.p[i * 3], m.p[i * 3 + 1], m.p[i * 3 + 2], m.q[i * 3], m.q[i * 3 + 1], m.q[i * 3 + 2], m.uv[i * 2] * repeat[0], m.uv[i * 2 + 1] * repeat[1]);
    for (let i = first; i < first + count * 3; i += 3) b.triangle(material, v(m.t[i]), v(m.t[i + 1]), v(m.t[i + 2]));
  }
  const full = [...b.parts.values()].reduce((s, l) => s + l.length / 3, 0), levels = [];
  if (tree) {
    for (const [share, keep] of [[.6, .5], [.15, .1]]) {
      const parts = reduce(b, share, share > .5 ? .02 : .15, ['Prune']);
      for (const k of b.parts.keys()) if (LEAF.test(materials[k].name)) parts.set(k, thin(b, k, keep));
      levels.push(pack(b, parts));
    }
  } else for (const [share, error] of BUILDING.test(short) ? [[1, .008], [0, .12], [0, .45], [0, 1.6]] : [[1, .008], [.25, .08], [.05, .5]]) {
    // Buildings may lose the seams between parts of their texture, or they would keep most triangles at any distance.
    const l = pack(b, share ? reduce(b, share, error, share < 1 ? ['Prune'] : []) : reduce(b, 0, error, error > .4 ? ['Permissive', 'Prune'] : ['Permissive'], .05, 12));
    if (l.triangles > 0 && (!levels.length || l.triangles < levels.at(-1).triangles * .8)) levels.push(l);
  }
  const lo = levels[0].head;
  let radius = 0; for (let i = 0; i < m.p.length; i += 3) radius = Math.max(radius, Math.hypot(m.p[i], m.p[i + 1], m.p[i + 2]));
  models.push({ name: short, tree: tree || undefined, radius: +radius.toFixed(2), height: +m.p.reduce((h, v, i) => i % 3 === 1 ? Math.max(h, v) : h, 0).toFixed(2), lods: levels.map(l => bin.mesh(l)) });
  console.log(`${short}: ${full} -> ${levels.map(l => l.triangles).join(', ')} triangles, ${lo.n} vertices`);
}
const modelBytes = bin.save(join(target, 'models.bin'));

// --- ground ------------------------------------------------------------------------------------------------------------------------------
const cells = new Map(), cell = (x, z) => { const i = Math.floor(x / CELL), j = Math.floor(z / CELL), k = i + '_' + j; if (!cells.has(k)) cells.set(k, { i, j, ground: new Builder(false), things: [] }); return cells.get(k); };
const buildingAt = new Set([...map.buildings.filter(b => b.at).map(b => b.at.slice(0, 2)), ...map.replaced].map(([x, y]) => x.toFixed(1) + ',' + y.toFixed(1)));
const propAt = new Set(map.roads.flatMap(r => r.props.map(p => p.x.toFixed(2) + ',' + p.y.toFixed(2)))), number = new Map(order.map((n, i) => [n, i])), done = new Set();
let skipped = 0, count = 0; const lampAt = new Map(); // how the furniture stands in the original
for (const c of scan.cells) for (const p of c.placed) {
  if (p.mesh.includes('Town12_')) {
    const m = mesh(p.mesh), [r] = p.at; if (p.at.length !== 1 || r[6] !== 1 || r[7] !== 1) throw new Error('a ground tile is turned or scaled');
    for (const [k, first, n] of m.sections) {
      const material = materialOf.get(nameOf(p.overrides, m.materials, k)); if (material === undefined) throw new Error('no material for ' + p.mesh);
      const bent = /Rail/.test(materials[material].name);
      for (let i = first; i < first + n * 3; i += 3) {
        const [a, b, d] = [m.t[i] * 3, m.t[i + 1] * 3, m.t[i + 2] * 3], { ground: g } = cell((m.p[a] + m.p[b] + m.p[d]) / 3 + r[0], (m.p[a + 2] + m.p[b + 2] + m.p[d + 2]) / 3 + r[1]);
        const v = j => g.vertex(m.p[j] + r[0], m.p[j + 1] + r[2], m.p[j + 2] + r[1], m.q[j], m.q[j + 1], m.q[j + 2], 0, 0, bent);
        g.triangle(material, v(a), v(b), v(d));
      }
    }
    continue;
  }
  const n = number.get(p.mesh);
  for (const r of p.at) {
    // The simulation decides about its own buildings and the furniture that can be broken; the pack only lends them a shape.
    const key = `${n},${r.slice(0, 3).map(v => v.toFixed(2))}`;
    if (done.has(key) || (n < map.models.length && (buildingAt.has(r[0].toFixed(1) + ',' + r[1].toFixed(1)) || propAt.has(r[0].toFixed(2) + ',' + r[1].toFixed(2))))) { if (n < map.models.length) lampAt.set(r[0].toFixed(2) + ',' + r[1].toFixed(2), r); skipped++; continue; }
    done.add(key); cell(r[0], r[1]).things.push([n, r]); count++;
  }
}
const far = new Bin(), list = [], tally = { near: 0, far: 0, bytes: 0 };
for (const c of [...cells.values()].sort((a, b) => a.i - b.i || a.j - b.j)) {
  const file = new Bin(), row = { x: c.i, z: c.j };
  if (c.ground.parts.size) {
    const near = pack(c.ground, reduce(c.ground, 0, m => /Rail/.test(materials[m].name) ? .035 : .02, [], .03)), coarse = reduce(c.ground, 0, .6, ['Prune'], .1);
    // From far away only surfaces matter: no paint, kerbs or rails.
    for (const k of [...coarse.keys()]) if (materials[k].line || /Rail|curb|gutter|SafetyWall/.test(materials[k].name)) coarse.delete(k);
    row.ground = file.mesh(near); tally.near += near.triangles;
    if (coarse.size) { const f = pack(c.ground, coarse); row.far = far.mesh(f); tally.far += f.triangles; }
  }
  if (c.things.length) {
    // Sorted by model; for each: place as three floats, turn as four i16, scale as three u16 of 1/4096, padding.
    c.things.sort((a, b) => a[0] - b[0] || a[1][0] - b[1][0] || a[1][1] - b[1][1]);
    const n = c.things.length, place = new Float32Array(n * 3), turn = new Int16Array(n * 4), scale = new Uint16Array(n * 4), runs = [];
    c.things.forEach(([m, r], i) => {
      place.set([r[0], r[2], r[1]], i * 3); turn.set([-r[3], -r[5], -r[4], r[6]].map(v => Math.round(v * 32767)), i * 4); scale.set([r[7], r[9], r[8], 0].map(v => Math.min(65535, Math.round(Math.abs(v) * 4096))), i * 4);
      if (runs.at(-1)?.[0] === m) runs.at(-1)[2]++; else runs.push([m, i, 1]);
    });
    row.things = { at: file.at, n, runs }; file.put(place); file.put(turn); file.put(scale);
  }
  tally.bytes += file.save(join(target, 'cells', `${c.i}_${c.j}.bin`)); list.push(row);
}
// Trees by square kilometre: x, y, z as float32, then height scale of 1/4096 and model as u16.
const forest = new Map(), trees = new Bin(), blocks = [];
for (const c of cells.values()) for (const t of c.things) if (models[t[0]].tree) { const k = Math.floor(t[1][0] / 1000) + '_' + Math.floor(t[1][1] / 1000); if (!forest.has(k)) forest.set(k, []); forest.get(k).push(t); }
for (const [, list] of [...forest].sort((a, b) => a[0] < b[0] ? -1 : 1)) {
  list.sort((a, b) => a[1][0] - b[1][0] || a[1][1] - b[1][1]);
  const place = new Float32Array(list.length * 3), kind = new Uint16Array(list.length * 2);
  list.forEach(([m, r], i) => { place.set([r[0], r[2], r[1]], i * 3); kind.set([Math.round(Math.abs(r[9]) * 4096), m], i * 2); });
  blocks.push([trees.put(place), trees.put(kind), list.length]);
}
trees.save(join(target, 'trees.bin'));
// What the simulation decides about: its buildings, by number, as [model, x, up, z, heading, scale] or null where the game's own model stands,
// and its furniture as [road, slot, asset, model, x, up, z, heading, scale].
const buildings = map.buildings.map(b => b.at ? [b.model, b.at[0], b.at[2], b.at[1], b.at[3], b.at[4]] : null);
const props = map.roads.flatMap((r, e) => r.props.map((p, s) => [e, s, p.asset, p.model, p.x, p.z, p.y, p.h, +(lampAt.get(p.x.toFixed(2) + ',' + p.y.toFixed(2))?.[9] ?? 1).toFixed(3)]));
const farBytes = far.save(join(target, 'far.bin'));
writeFileSync(join(target, 'pack.json'), JSON.stringify({ version: 1, key: map.pack, attribution: map.attribution, cell: CELL, materials: materials.map(({ source: _, ...m }) => (/Rail/.test(m.name) ? { ...m, flat: true } : m)), models, cells: list, trees: blocks, buildings, props, crossings: map.crossings }) + '\n');
console.log(`${models.length} models ${(modelBytes / 1e6).toFixed(1)} MB; ${list.length} cells ${(tally.bytes / 1e6).toFixed(1)} MB; far ${(farBytes / 1e6).toFixed(1)} MB; ground ${tally.near} near, ${tally.far} far triangles; ${count} things placed, ${skipped} left to the simulation`);
