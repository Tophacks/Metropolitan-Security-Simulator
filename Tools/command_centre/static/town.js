// SPDX-License-Identifier: Apache-2.0
// Draws an imported city from its asset pack (Tools/town12/build_pack.mjs). The pack holds only what stands still: ground, trees, fences,
// buildings. It decides nothing: which building burns or which lamp is broken comes from the simulation.
//
// Detail follows the camera. The ground of the whole map is always there, coarse; the cells around the camera replace theirs with the full
// surface. Everything that stands on it is drawn as instances, with the level of detail chosen by size and distance; distant trees are pictures.
import * as T from './vendor/three.min.js';
import { NOISE } from './atmosphere.js';
import { Horizon, cores } from './horizon.js';

const RANGE = { low: 350, medium: 600, high: 900, ultra: 1200 }, DETAIL = { low: 0.55, medium: 1, high: 1.6, ultra: 2.2 }, TREES = 140, TILE = 10, MASK = 64, STEP = 4, COVER = 500, ABOVE = 30; // metres after which the copies are chosen again; how far away a building still covers others; from higher up none does
const unpack = async url => { const r = await fetch(url); if (!r.ok) throw new Error(url); return new Response(r.body.pipeThrough(new DecompressionStream('gzip'))).arrayBuffer(); };
const padded = n => n + 3 & ~3;
const SEAM = [[0.15, 0], [-0.15, 0], [0, 0.15], [0, -0.15], [0.5, 0.5], [-0.5, -0.5]];
const cellKey = (i, j) => i + '_' + j;

/** Half floats to floats: browsers and three.js disagree about the type to hand over. */
const HALF = (() => { const t = new Float32Array(65536); for (let i = 0; i < 65536; i++) { const e = i >> 10 & 31, m = i & 1023, v = e ? 2 ** (e - 15) * (1 + m / 1024) : 2 ** -14 * (m / 1024); t[i] = i >> 15 ? -v : v; } return t; })();
/** Views on the arrays of one mesh. */
function arrays(buffer, m, uv) {
  let at = m.at; const take = (Type, n) => { const a = new Type(buffer, at, n); at += padded(a.byteLength); return a; };
  return { position: take(Uint16Array, m.n * 4), normal: take(Int8Array, m.n * 4), uv: uv ? Float32Array.from(take(Uint16Array, m.n * 2), v => HALF[v]) : null, index: take(m.wide ? Uint32Array : Uint16Array, m.i) };
}

/** The upward triangles of a piece of ground in squares of ten metres, to find the height of a point. */
class Relief {
  constructor(positions, index, usable) {
    this.p = positions; this.t = index; this.squares = new Map();
    for (let i = 0; i < index.length; i += 3) {
      if (!usable(i)) continue;
      const [a, b, c] = [index[i] * 3, index[i + 1] * 3, index[i + 2] * 3], p = positions;
      if ((p[b + 2] - p[a + 2]) * (p[c] - p[a]) - (p[b] - p[a]) * (p[c + 2] - p[a + 2]) <= 1e-6) continue;
      for (let x = Math.floor(Math.min(p[a], p[b], p[c]) / TILE); x <= Math.floor(Math.max(p[a], p[b], p[c]) / TILE); x++) for (let z = Math.floor(Math.min(p[a + 2], p[b + 2], p[c + 2]) / TILE); z <= Math.floor(Math.max(p[a + 2], p[b + 2], p[c + 2]) / TILE); z++) {
        const k = x * 65536 + z; let l = this.squares.get(k); if (!l) this.squares.set(k, l = []); l.push(i);
      }
    }
  }
  /** Highest surface at (x, z) that is not above `under`, or -Infinity. `found` then names its first index. */
  at(x, z, under) {
    let best = -Infinity; this.found = -1; const p = this.p, t = this.t;
    for (const i of this.squares.get(Math.floor(x / TILE) * 65536 + Math.floor(z / TILE)) || []) {
      const a = t[i] * 3, b = t[i + 1] * 3, c = t[i + 2] * 3, d = (p[b + 2] - p[c + 2]) * (p[a] - p[c]) + (p[c] - p[b]) * (p[a + 2] - p[c + 2]);
      const u = ((p[b + 2] - p[c + 2]) * (x - p[c]) + (p[c] - p[b]) * (z - p[c + 2])) / d, v = ((p[c + 2] - p[a + 2]) * (x - p[c]) + (p[a] - p[c]) * (z - p[c + 2])) / d;
      if (u < -1e-4 || v < -1e-4 || u + v > 1.0001) continue;
      const y = u * p[a + 1] + v * p[b + 1] + (1 - u - v) * p[c + 1];
      if (y <= under && y > best) best = y, this.found = i;
    }
    return best;
  }
}

/** Copies of one model at one level of detail. */
class Pool {
  constructor(parent, geometry, materials, coloured, cast) { Object.assign(this, { parent, geometry, materials, coloured, cast, n: 0, room: 0, mesh: null }); }
  add(matrices, at, colour) {
    if (this.n === this.room) this.grow();
    const to = this.n++ * 16, m = this.mesh.instanceMatrix.array;
    for (let i = 0; i < 16; i++) m[to + i] = matrices[at + i];
    if (this.coloured) (colour || WHITE).toArray(this.mesh.instanceColor.array, (this.n - 1) * 3);
  }
  grow() {
    const old = this.mesh; this.room = Math.max(64, this.room * 2);
    const mesh = this.mesh = new T.InstancedMesh(this.geometry, this.materials, this.room);
    mesh.instanceMatrix.setUsage(T.DynamicDrawUsage); mesh.frustumCulled = false; mesh.castShadow = this.cast; mesh.receiveShadow = true;
    if (this.coloured) mesh.instanceColor = new T.InstancedBufferAttribute(new Float32Array(this.room * 3), 3);
    if (old) { mesh.instanceMatrix.array.set(old.instanceMatrix.array); if (this.coloured) mesh.instanceColor.array.set(old.instanceColor.array); this.parent.remove(old); old.dispose(); }
    this.parent.add(mesh);
  }
  done() { if (!this.mesh) return; this.mesh.count = this.n; this.mesh.visible = this.n > 0; this.mesh.instanceMatrix.needsUpdate = true; if (this.coloured) this.mesh.instanceColor.needsUpdate = true; }
}
/** Pavements whose picture is so strong that its repetition is all one sees: how far they go to plain stone. */
const SOFTEN = { MI_Sidewalk_Skyscrapper: 0.72, MI_Sidewalk_Apartment: 0.3, MI_Sidewalk_Community: 0.3 };
const WHITE = new T.Color(1, 1, 1), SHADE = { least: 30, sizes: 25, most: 200 }; // metres; how far off things still have a shadow

export class Town {
  /** @param o {renderer, map, quality: 'low' | 'medium' | 'high' | 'ultra', shade(building): Color} */
  static async load(name, o) {
    const base = `/packs/${name}/`, reply = await fetch(base + 'pack.json');
    if (!reply.ok) throw new Error('the asset pack of this city is missing');
    const pack = await reply.json(), [models, far, trees] = await Promise.all(['models', 'far', 'trees'].map(f => unpack(`${base}${f}.bin.gz`)));
    return new Town(base, pack, models, far, trees, o);
  }
  constructor(base, pack, models, far, trees, o) {
    Object.assign(this, { base, pack, o, models, far });
    this.root = new T.Group(); this.ground = new T.Group(); this.things = new T.Group(); this.root.add(this.ground, this.things);
    this.light = { night: { value: 0 }, wet: { value: 0 } }; this.eye = { value: new T.Vector3(1e9, 0, 1e9) };
    this.textures = new Map(); this.materials = pack.materials.map(m => this.material(m));
    this.cells = new Map(pack.cells.map(c => [cellKey(c.x, c.z), { ...c, key: cellKey(c.x, c.z), state: 'far' }])); this.loading = 0; this.epoch = 0; this.pools = new Map(); this.last = null; this.hidden = new Set(); this.colours = new Map();
    this.distant(); this.forest(trees); this.own(); this.crossings();
  }

  // --- materials ------------------------------------------------------------------------------------------------------------------------
  texture(file, colour) {
    const k = file + colour;
    if (!this.textures.has(k)) { const t = new T.TextureLoader().load(this.base + 'textures/' + file); t.wrapS = t.wrapT = T.RepeatWrapping; t.flipY = false; t.anisotropy = 8; if (colour) t.colorSpace = T.SRGBColorSpace; this.textures.set(k, t); }
    return this.textures.get(k);
  }
  material(m) {
    const out = new T.MeshStandardMaterial({ name: m.name, roughness: m.rough, metalness: m.metal, side: m.double ? T.DoubleSide : T.FrontSide, flatShading: !!m.flat });
    out.color.setRGB(...m.colour);
    if (m.map) out.map = this.texture(m.map, true);
    if (m.normal && this.o.quality !== 'low') { out.normalMap = this.texture(m.normal, false); out.normalScale.set(1, -1); }
    if (m.alpha) out.alphaTest = m.alpha;
    if (/_Glass$/.test(m.name)) { out.color.setRGB(0.145, 0.18, 0.20); out.metalness = 0.8; out.roughness = 0.06; } // panes mirror the sky and the houses opposite
    if (m.opacity) { out.transparent = true; out.opacity = m.opacity; }
    if (m.line) { out.polygonOffset = true; out.polygonOffsetFactor = -1; out.polygonOffsetUnits = -2; }
    if (m.light) { out.emissiveMap = this.texture(m.light, true); out.emissive.set(0xffffff); }
    if (m.window) out.emissive.set(0xffd9a0);
    if (m.lamp) out.emissive.set(0xffe2b0);
    const { night, wet } = this.light, ground = m.world || m.line, soft = SOFTEN[m.name] || 0, wall = /^MI?_(Apt|Skysc|House|[Ff]arm|City_Wall|ParkWall|Highway_Wall|SafetyWall)/.test(m.name) && !/Glass|Interior|Intrior/.test(m.name) && !ground;
    if (ground || wall || m.light || m.window || m.lamp) out.onBeforeCompile = s => {
      s.uniforms.night = night; s.uniforms.wet = wet;
      s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vPlace; varying float vFoot;')
        .replace('#include <uv_vertex>', `#include <uv_vertex>
          vec4 place = vec4(position, 1.0);
          #ifdef USE_INSTANCING
            place = instanceMatrix * place;
          #endif
          vPlace = (modelMatrix * place).xyz; vFoot = vPlace.y - modelMatrix[3].y;
          #ifdef USE_INSTANCING
            vFoot -= instanceMatrix[3].y;
          #endif
          ${m.world ? `#ifdef USE_MAP\n vMapUv = vPlace.xz / ${m.world.toFixed(1)};\n #endif\n #ifdef USE_NORMALMAP\n vNormalMapUv = vPlace.xz / ${m.world.toFixed(1)};\n #endif` : ''}`);
      s.fragmentShader = s.fragmentShader.replace('#include <common>', '#include <common>\nuniform float night; varying vec3 vPlace; varying float vFoot;');
      // A second, very wide sample of the same texture hides that it repeats.
      if (m.world) s.fragmentShader = s.fragmentShader.replace('#include <map_fragment>', '#include <map_fragment>\n#ifdef USE_MAP\n diffuseColor.rgb *= 0.7 + 0.3 * texture2D(map, vMapUv * 0.073).g / max(0.03, textureLod(map, vMapUv, 12.0).g);\n#endif');
      // Streets are never one even colour: tar and repairs, stains, dust at the edges; and in rain they darken, and water stands where they are low.
      if (ground) s.fragmentShader = s.fragmentShader.replace('uniform float night;', `uniform float night, wet; ${NOISE} float worn, pool;`)
        .replace('#include <color_fragment>', `#include <color_fragment>
          worn = fbm2(vPlace.xz * 0.11); float stain = smoothstep(0.58, 0.80, fbm2(vPlace.xz * 0.47 + 9.0)), fine = value2(vPlace.xz * 7.0);
          ${soft ? `diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.27, 0.262, 0.245) * (0.75 + 0.5 * dot(diffuseColor.rgb, vec3(0.6))), ${soft.toFixed(2)});` : ''}
          diffuseColor.rgb *= (0.82 + 0.36 * worn) * (1.0 - 0.20 * stain) * (0.94 + 0.12 * fine);
          pool = smoothstep(0.50, 0.66, fbm2(vPlace.xz * 0.23 + 31.0)) * smoothstep(0.90, 0.985, normalize(cross(dFdx(vPlace), dFdy(vPlace))).y * (gl_FrontFacing ? 1.0 : 1.0) * sign(normalize(cross(dFdx(vPlace), dFdy(vPlace))).y)) * ${m.world && /Grass|Landscape/.test(m.name) ? '0.0' : '1.0'};
          diffuseColor.rgb *= mix(1.0, mix(0.58, 0.40, pool), wet);`)
        .replace('#include <roughnessmap_fragment>', '#include <roughnessmap_fragment>\n roughnessFactor = mix(roughnessFactor * (0.90 + 0.12 * worn), mix(0.42, 0.13, pool), wet);')
        .replace('#include <normal_fragment_maps>', '#include <normal_fragment_maps>\n normal = normalize(mix(normal, nonPerturbedNormal, wet * mix(0.35, 0.985, pool)));');
      // Walls: splashed and dusty at the foot, streaked by rain below every ledge, and no two parts of quite the same tone.
      if (wall) s.fragmentShader = s.fragmentShader.replace('uniform float night;', `uniform float night, wet; ${NOISE} float worn;`)
        .replace('#include <color_fragment>', `#include <color_fragment>
          vec3 face = abs(normalize(cross(dFdx(vPlace), dFdy(vPlace)))); vec2 along = vec2(face.x > face.z ? vPlace.z : vPlace.x, vPlace.y); worn = fbm2(along * vec2(0.13, 0.06));
          float streak = smoothstep(0.52, 0.82, fbm2(along * vec2(2.3, 0.10) + 5.0)) * (1.0 - face.y), foot = smoothstep(1.9, 0.0, vFoot + 1.3 * (fbm2(along * vec2(1.1, 0.7)) - 0.5)) * (1.0 - face.y);
          diffuseColor.rgb *= (0.84 + 0.32 * worn) * (1.0 - 0.24 * streak) * mix(vec3(1.0), vec3(0.60, 0.565, 0.51), foot * 0.75) * (1.0 - 0.22 * wet);`)
        .replace('#include <roughnessmap_fragment>', '#include <roughnessmap_fragment>\n roughnessFactor = clamp(roughnessFactor * (0.92 + 0.16 * worn) - 0.28 * wet, 0.1, 1.0);');
      // Behind some windows somebody is at home; which ones depends on the place alone.
      s.fragmentShader = s.fragmentShader.replace('#include <emissivemap_fragment>', `#include <emissivemap_fragment>
        ${m.window ? 'vec3 room = floor(vPlace / vec3(3.6, 3.3, 3.6)); totalEmissiveRadiance *= step(0.62, fract(sin(dot(room, vec3(12.9898, 78.233, 37.719))) * 43758.5453)) * 0.8;' : ''} totalEmissiveRadiance *= night;`);
    };
    out.customProgramCacheKey = () => [m.world, !!m.window, !!m.light, !!m.lamp, !!ground, wall, soft, /Grass|Landscape/.test(m.name)].join();
    return out;
  }
  geometry(buffer, m, uv) {
    const a = arrays(buffer, m, uv), g = new T.BufferGeometry();
    g.setAttribute('position', new T.BufferAttribute(a.position, 4)); g.setAttribute('normal', new T.BufferAttribute(a.normal, 4, true));
    if (uv) g.setAttribute('uv', new T.BufferAttribute(a.uv, 2));
    g.setIndex(new T.BufferAttribute(a.index, 1));
    m.groups.forEach(([, from, n], i) => g.addGroup(from, n, i));
    return g;
  }
  /** Positions are stored as 0..65535 of the largest side; this matrix gives them back in metres. */
  static frame(m) { return new T.Matrix4().makeTranslation(...m.min).scale(new T.Vector3().setScalar(m.size / 65535)); }

  // --- ground ---------------------------------------------------------------------------------------------------------------------------
  /** Coarse ground of the whole map, one mesh per material. Cells that are loaded in full disappear from it. */
  distant() {
    const parts = new Map(), cells = [...this.cells.values()].filter(c => c.far);
    this.mask = new T.DataTexture(new Uint8Array(MASK * MASK), MASK, MASK, T.RedFormat); this.mask.needsUpdate = true;
    cells.forEach((c, number) => {
      c.number = number; const a = arrays(this.far, c.far, false), s = c.far.size / 65535;
      for (const [material, from, n] of c.far.groups) {
        if (!parts.has(material)) parts.set(material, { p: [], q: [], c: [], t: [] });
        const o = parts.get(material), own = new Map();
        for (let i = from; i < from + n; i++) { const v = a.index[i]; let k = own.get(v); if (k === undefined) { own.set(v, k = o.c.length); for (let d = 0; d < 3; d++) o.p.push(c.far.min[d] + a.position[v * 4 + d] * s), o.q.push(a.normal[v * 4 + d]); o.c.push(number); } o.t.push(k); }
      }
    });
    for (const [material, o] of parts) {
      const g = new T.BufferGeometry(), m = this.materials[material].clone(), before = this.materials[material].onBeforeCompile;
      g.setAttribute('position', new T.Float32BufferAttribute(o.p, 3)); g.setAttribute('normal', new T.Int8BufferAttribute(o.q, 3, true)); g.setAttribute('cell', new T.Float32BufferAttribute(o.c, 1)); g.setIndex(new T.Uint32BufferAttribute(o.t, 1));
      m.normalMap = null; m.polygonOffset = true; m.polygonOffsetFactor = 1; m.polygonOffsetUnits = 4;
      m.onBeforeCompile = s => { before(s); s.uniforms.mask = { value: this.mask }; s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nattribute float cell; uniform sampler2D mask;').replace('#include <project_vertex>', `#include <project_vertex>\n if (texelFetch(mask, ivec2(int(cell) % ${MASK}, int(cell) / ${MASK}), 0).r > 0.5) gl_Position = vec4(2.0, 2.0, 2.0, 1.0);`); };
      const key = this.materials[material].customProgramCacheKey; m.customProgramCacheKey = () => 'far' + key();
      const mesh = new T.Mesh(g, m); mesh.receiveShadow = true; mesh.frustumCulled = false; this.ground.add(mesh);
    }
  }
  show(c, near) { if (c.number === undefined) return; this.mask.image.data[c.number] = near ? 255 : 0; this.mask.needsUpdate = true; }
  /** Metric triangles of a cell and their relief, made when first asked for. */
  relief(c) {
    const from = c.state === 'near' && c.ground ? 'ground' : 'far';
    if (c.reliefOf === from) return c.relief;
    c.reliefOf = from; const m = c[from]; if (!m) return c.relief = null;
    const a = arrays(from === 'far' ? this.far : c.buffer, m, false), p = new Float32Array(m.n * 3), s = m.size / 65535;
    for (let i = 0; i < m.n; i++) for (let d = 0; d < 3; d++) p[i * 3 + d] = m.min[d] + a.position[i * 4 + d] * s;
    const skip = m.groups.filter(([k]) => /Rail|Wall/.test(this.pack.materials[k].name) || this.pack.materials[k].line).map(([, f, n]) => [f, f + n]);
    return c.relief = new Relief(p, a.index, i => !skip.some(([f, t]) => i >= f && i < t));
  }
  /** Height of the ground at (x, z). `about` is the height somebody there is known to have, which tells a bridge from the road below it. */
  height(x, z, about = 1e9) {
    let y = this.probe(x, z, about); if (y !== -Infinity) return y;
    for (const [a, b] of SEAM) if ((y = this.probe(x + a, z + b, about)) !== -Infinity) return y; // the halves of a road do not quite touch in its middle
    return about < 1e8 ? about : 0;
  }
  probe(x, z, about) {
    const i = Math.floor(x / this.pack.cell), j = Math.floor(z / this.pack.cell); let best = -Infinity;
    // A triangle belongs to the cell of its middle, so near an edge the neighbours count too.
    const near = (v, k) => { const r = v / this.pack.cell - k; return r < 0.1 ? [0, -1] : r > 0.9 ? [0, 1] : [0]; };
    for (const di of near(x, i)) for (const dj of near(z, j)) { const c = this.cells.get(cellKey(i + di, j + dj)), r = c && this.relief(c); if (r) best = Math.max(best, r.at(x, z, about + 1.2)); }
    return best;
  }

  /** Name of the material of the ground at (x, z), for what wheels throw up. */
  surface(x, z, about = 1e9) { let name = this.named(x, z, about); for (let i = 0; !name && i < SEAM.length; i++) name = this.named(x + SEAM[i][0], z + SEAM[i][1], about); return name; }
  named(x, z, about) {
    const s = this.pack.cell, i = Math.floor(x / s), j = Math.floor(z / s); let best = -Infinity, name = '';
    for (let di = -1; di <= 1; di++) for (let dj = -1; dj <= 1; dj++) {
      const c = this.cells.get(cellKey(i + di, j + dj)), r = c && this.relief(c), y = r ? r.at(x, z, about + 1.2) : -Infinity; if (y <= best) continue;
      const k = r.found, g = c[c.reliefOf].groups.find(([, f, n]) => k >= f && k < f + n); best = y; name = g ? this.pack.materials[g[0]].name : '';
    }
    return name;
  }

  /** Mean colour of a material of the ground. */
  tint(name) { this.tints ||= new Map(this.pack.materials.map(m => [m.name, m.mean])); return this.tints.get(name) || undefined; }

  // --- what stands on it ------------------------------------------------------------------------------------------------------------------
  pool(model, level, near = true) {
    const k = (model * 5 + level) * 2 + (near ? 1 : 0);
    if (!this.pools.has(k)) { const m = this.pack.models[model], l = m.lods[Math.min(level, m.lods.length - 1)]; this.pools.set(k, new Pool(this.things, level === 4 ? this.block(model) : this.geometry(this.models, l, true), level === 4 ? this.facade() : l.groups.map(([i]) => this.materials[i]), this.building(model), near && (level < 2 || (this.building(model) && level < 4)))); }
    return this.pools.get(k);
  }
  building(model) { return /SM_(Apt|Skysc|House|farm0|Farm0)/.test(this.pack.models[model].name); }
  /** Far away a building is a box of its size with rows of windows. */
  block(model) { const { min } = this.pack.models[model].lods[0], [lo, hi] = this.box(model), g = new T.BoxGeometry(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]).translate((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2); return min && g.clearGroups(), g.addGroup(0, 36, 0), g; }
  facade() {
    if (this.facadeMaterial) return this.facadeMaterial;
    const m = new T.MeshStandardMaterial({ color: 0xffffff, roughness: 0.8, emissive: 0xffd9a0 });
    m.onBeforeCompile = s => { s.uniforms.night = this.light.night;
      s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vAt; varying vec3 vOut; varying float vWhich;').replace('#include <begin_vertex>', '#include <begin_vertex>\nvAt = position; vOut = normal; vWhich = instanceMatrix[3].x * 0.37 + instanceMatrix[3].z * 0.11;');
      s.fragmentShader = s.fragmentShader.replace('#include <common>', '#include <common>\nuniform float night; varying vec3 vAt; varying vec3 vOut; varying float vWhich;')
        .replace('#include <color_fragment>', '#include <color_fragment>\nvec2 wall = vec2(abs(vOut.x) > 0.5 ? vAt.z : vAt.x, vAt.y) / vec2(3.2, 3.4), pane = step(vec2(0.22, 0.28), fract(wall)) * step(fract(wall), vec2(0.78, 0.8)); float glass = abs(vOut.y) > 0.5 ? 0.0 : pane.x * pane.y; glass = mix(glass, abs(vOut.y) > 0.5 ? 0.0 : 0.29, smoothstep(0.3, 1.0, max(fwidth(wall.x), fwidth(wall.y)))); diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.09, 0.11, 0.13), glass);')
        .replace('#include <emissivemap_fragment>', '#include <emissivemap_fragment>\ntotalEmissiveRadiance *= night * glass * 0.6 * step(0.62, fract(sin(dot(floor(wall), vec2(12.9898, 78.233)) + vWhich) * 43758.5453));'); };
    return this.facadeMaterial = [m];
  }
  /** Bounding box of a model in metres. */
  box(model) {
    const m = this.pack.models[model]; if (m.box) return m.box;
    const l = m.lods[0], { position } = arrays(this.models, l, true), hi = [0, 0, 0]; for (let i = 0; i < l.n; i++) for (let d = 0; d < 3; d++) hi[d] = Math.max(hi[d], position[i * 4 + d]);
    return m.box = [l.min, l.min.map((v, d) => v + hi[d] * l.size / 65535)];
  }
  /** Keeps matrices of (model, place) rows with the decoding of the vertices already in them. */
  static rows(n) { return { n, model: new Uint16Array(n), owner: new Array(n).fill(null), place: new Float32Array(n * 16), matrix: new Float32Array(n * 16), size: new Float32Array(n) }; }
  row(rows, i, model, matrix, scale, owner = null) {
    rows.model[i] = model; rows.owner[i] = owner; matrix.toArray(rows.place, i * 16); rows.size[i] = this.pack.models[model].radius * scale;
  }
  /** The buildings and the furniture of the simulation stay in memory: they are few, and visible from far away. */
  own() {
    const by = new Map(), put = (model, x, y, z, heading, scale, owner) => { const c = cellKey(Math.floor(x / this.pack.cell), Math.floor(z / this.pack.cell)); if (!by.has(c)) by.set(c, []); by.get(c).push([model, new T.Matrix4().compose(new T.Vector3(x, y, z), new T.Quaternion().setFromAxisAngle(UP, -heading), new T.Vector3().setScalar(scale)), scale, owner]); };
    this.standing = new Map();
    this.pack.buildings.forEach((b, id) => { if (b) put(...b, 'b' + id); });
    for (const [e, s, , model, x, y, z, h, scale] of this.pack.props) put(model, x, y, z, h, scale, `p${e}:${s}`);
    this.always = [...by].map(([key, list]) => { const rows = Town.rows(list.length), [i, j] = key.split('_').map(Number); list.forEach(([m, x, s, o], k) => { this.row(rows, k, m, x, s, o); if (o[0] === 'b') this.standing.set(+o.slice(1), { matrix: x, model: m }); }); return { x: i, z: j, rows }; });
  }
  crossings() {
    const p = [], t = [];
    for (const ring of this.pack.crossings) {
      if (ring.length < 4) continue;
      // Stripes along the road across the walking direction, which is the longer side of the rectangle.
      const [a, b, , d] = ring, side = q => [q[0] - a[0], q[1] - a[1]], lb = Math.hypot(...side(b)), ld = Math.hypot(...side(d)), long = lb > ld ? side(b) : side(d), wide = lb > ld ? side(d) : side(b), l = Math.max(lb, ld), n = Math.floor(l / 1.1);
      for (let k = 0; k < n; k++) for (let c = 0; c < 2; c++) { // two pieces, so that they follow the road's camber
        const from = (k + 0.25) / n, to = (k + 0.75) / n, first = p.length / 3;
        for (const [u, v] of [[from, c / 2], [to, c / 2], [to, (c + 1) / 2], [from, (c + 1) / 2]]) p.push(a[0] + long[0] * u + wide[0] * v, NaN, a[1] + long[1] * u + wide[1] * v);
        t.push([first, k]);
      }
    }
    this.stripes = { p: new Float32Array(p), first: t.map(x => x[0]) };
  }
  /** Crossings are painted on the full surface of a cell when it arrives. */
  paint(c) {
    const { p, first } = this.stripes, s = this.pack.cell, out = [], idx = [];
    for (const f of first) {
      const x = p[f * 3], z = p[f * 3 + 2]; if (Math.floor(x / s) !== c.x || Math.floor(z / s) !== c.z) continue;
      const at = out.length / 3, quad = [0, 1, 2, 3].map(k => [p[(f + k) * 3], p[(f + k) * 3 + 2]]);
      for (const [qx, qz] of quad) out.push(qx, this.height(qx, qz) + 0.012, qz);
      const [a, b, d] = [quad[0], quad[1], quad[2]], up = (b[1] - a[1]) * (d[0] - a[0]) - (b[0] - a[0]) * (d[1] - a[1]) > 0; idx.push(...(up ? [0, 1, 2, 0, 2, 3] : [0, 2, 1, 0, 3, 2]).map(k => at + k));
    }
    if (!idx.length) return null;
    const g = new T.BufferGeometry(); g.setAttribute('position', new T.Float32BufferAttribute(out, 3)); g.setAttribute('normal', new T.Float32BufferAttribute(out.map((_, i) => +(i % 3 === 1)), 3)); g.setIndex(idx);
    this.stripe ||= new T.MeshStandardMaterial({ color: 0xc9c9c4, roughness: 0.85, polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -4 });
    const m = new T.Mesh(g, this.stripe); m.receiveShadow = true; return m;
  }

  // --- distant trees ---------------------------------------------------------------------------------------------------------------------
  /** One picture of every kind of tree, taken from its own model when the city opens, side by side in one texture. */
  portraits() {
    const { renderer } = this.o, kinds = this.pack.models.map((m, i) => m.tree ? i : -1).filter(i => i >= 0), w = 256, h = 256, columns = 4, rows = Math.ceil(kinds.length / columns);
    const target = new T.WebGLRenderTarget(w * columns, h * rows, { type: T.HalfFloatType, generateMipmaps: true, minFilter: T.LinearMipmapLinearFilter }), stage = new T.Scene(), before = [renderer.getRenderTarget(), renderer.getClearColor(new T.Color()), renderer.getClearAlpha(), renderer.autoClear, renderer.shadowMap.enabled], ready = [];
    this.kinds = new Map(kinds.map((m, i) => [m, i])); this.atlas = target.texture; this.grid = [columns, rows];
    const shoot = () => {
      renderer.setRenderTarget(target); renderer.setClearColor(0x2c3a18, 0); renderer.autoClear = false; renderer.shadowMap.enabled = false; renderer.clear();
      kinds.forEach((model, i) => {
        const l = this.pack.models[model].lods[0], [lo, hi] = this.box(model), half = Math.max(hi[0], -lo[0], hi[2], -lo[2]), camera = new T.OrthographicCamera(-half, half, hi[1], 0, 0.1, 200);
        camera.position.set(0, 0, 100); stage.clear();
        const mesh = new T.Mesh(this.geometry(this.models, l, true), l.groups.map(([k]) => { const m = this.materials[k]; return new T.MeshBasicMaterial({ map: m.map, color: m.color, alphaTest: 0.35, side: T.DoubleSide }); }));
        mesh.applyMatrix4(Town.frame(l)); mesh.frustumCulled = false; stage.add(mesh);
        target.viewport.set(i % columns * w, Math.floor(i / columns) * h, w, h); target.scissor.copy(target.viewport); target.scissorTest = true;
        renderer.setRenderTarget(target); renderer.render(stage, camera);
      });
      renderer.setRenderTarget(before[0]); renderer.setClearColor(before[1], before[2]); renderer.autoClear = before[3]; renderer.shadowMap.enabled = before[4];
    };
    for (const model of kinds) for (const [k] of this.pack.models[model].lods[0].groups) { const t = this.materials[k].map; if (t) ready.push(new Promise(done => { const wait = () => t.image?.complete || t.image?.width ? done() : setTimeout(wait, 50); wait(); })); }
    return this.ready = Promise.all(ready).then(shoot);
  }
  forest(buffer) {
    this.portraits();
    const quad = new T.PlaneGeometry(1, 1).translate(0, 0.5, 0), kindOf = this.kinds, [columns, rows] = this.grid;
    const material = this.leaves = new T.MeshLambertMaterial({ map: this.atlas, alphaTest: 0.35, side: T.DoubleSide });
    material.onBeforeCompile = s => {
      s.uniforms.eye = this.eye;
      s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nattribute vec3 at; attribute vec3 look; uniform vec3 eye; varying float vTone;')
        .replace('#include <uv_vertex>', `vMapUv = (uv * 0.98 + 0.01 + vec2(mod(look.z, ${columns}.0), floor(look.z / ${columns}.0))) / vec2(${columns}.0, ${rows}.0); vTone = 0.85 + 0.3 * fract(at.x * 0.317 + at.z * 0.173);`)
        .replace('#include <beginnormal_vertex>', 'vec3 toward = normalize(vec3(cameraPosition.x - at.x, 0.0, cameraPosition.z - at.z)); vec3 objectNormal = normalize(toward * 0.5 + vec3(0.0, 1.0, 0.0));')
        .replace('#include <begin_vertex>', `vec3 transformed = at + vec3(toward.z, 0.0, -toward.x) * position.x * look.x + vec3(0.0, position.y * look.y, 0.0); if (distance(at.xz, eye.xz) < ${TREES}.0) transformed = at;`);
      s.fragmentShader = s.fragmentShader.replace('#include <common>', '#include <common>\nvarying float vTone;').replace('#include <map_fragment>', '#include <map_fragment>\n diffuseColor.rgb *= 0.62 * vTone / max(diffuseColor.a, 0.05);').replace('#include <normal_fragment_begin>', 'vec3 normal = normalize(vNormal); vec3 nonPerturbedNormal = normal;');
    };
    for (const [places, kinds, n] of this.pack.trees) {
      const g = new T.InstancedBufferGeometry(), at = new Float32Array(buffer, places, n * 3), kind = new Uint16Array(buffer, kinds, n * 2), look = new Float32Array(n * 3), box = new T.Box3();
      g.index = quad.index; g.attributes.position = quad.attributes.position; g.attributes.uv = quad.attributes.uv; g.attributes.normal = quad.attributes.normal;
      for (let i = 0; i < n; i++) { const m = kind[i * 2 + 1], s = kind[i * 2] / 4096, [lo, hi] = this.box(m); look.set([2 * s * Math.max(hi[0], -lo[0], hi[2], -lo[2]), s * hi[1], kindOf.get(m)], i * 3); box.expandByPoint(V.fromArray(at, i * 3)); }
      g.setAttribute('at', new T.InstancedBufferAttribute(at, 3)); g.setAttribute('look', new T.InstancedBufferAttribute(look, 3)); g.instanceCount = n;
      g.boundingSphere = box.expandByScalar(20).getBoundingSphere(new T.Sphere());
      this.root.add(new T.Mesh(g, material));
    }
  }

  /** The high garden and road walls around a place, as [inverse of its place, lower corner, upper corner]: nor does a camera see through them. */
  wallsNear(x, z, r) {
    const out = [], visit = rows => {
      for (let i = 0; i < rows.n; i++) {
        const m = this.pack.models[rows.model[i]], o = i * 16;
        if (!/ParkWall|CityWall|Highway_Wall/.test(m.name) || Math.hypot(rows.place[o + 12] - x, rows.place[o + 14] - z) > r + 12 || this.absent(rows, i)) continue;
        out.push([new T.Matrix4().fromArray(rows.place, o).invert(), ...this.box(rows.model[i])]);
      }
    };
    for (const c of this.always) visit(c.rows);
    for (const c of this.cells.values()) if (c.rows) visit(c.rows);
    return out;
  }
  /** The trees around a place, as [x, foot, z, radius of the crown, height]: what a camera has to look past. */
  treesNear(x, z, r) {
    const out = [], visit = rows => {
      for (let i = 0; i < rows.n; i++) {
        const model = rows.model[i], o = i * 16, tx = rows.place[o + 12], tz = rows.place[o + 14];
        if (!this.pack.models[model].tree || Math.hypot(tx - x, tz - z) > r + 12 || this.absent(rows, i)) continue;
        const [lo, hi] = this.box(model), wide = Math.hypot(rows.place[o], rows.place[o + 1], rows.place[o + 2]), high = Math.hypot(rows.place[o + 4], rows.place[o + 5], rows.place[o + 6]);
        out.push([tx, rows.place[o + 13], tz, wide * Math.max(hi[0], -lo[0], hi[2], -lo[2]), high * hi[1]]);
      }
    };
    for (const c of this.always) visit(c.rows);
    for (const c of this.cells.values()) if (c.rows) visit(c.rows);
    return out;
  }

  // --- streaming -------------------------------------------------------------------------------------------------------------------------
  async fetch(c) {
    c.state = 'loading'; this.loading++; const epoch = this.epoch;
    try {
      const buffer = await unpack(`${this.base}cells/${c.key}.bin.gz`);
      if (c.state !== 'loading' || epoch !== this.epoch) return;
      c.buffer = buffer; c.state = 'near'; c.group = new T.Group();
      if (c.ground) { const m = new T.Mesh(this.geometry(buffer, c.ground, false), c.ground.groups.map(([i]) => this.materials[i])); m.applyMatrix4(Town.frame(c.ground)); m.geometry.boundingSphere = new T.Sphere(new T.Vector3(32767, 32767, 32767), 56755); m.receiveShadow = true; c.group.add(m); const stripes = this.paint(c); if (stripes) c.group.add(stripes); this.show(c, true); }
      if (c.things) {
        const { at, n, runs } = c.things, place = new Float32Array(buffer, at, n * 3), turn = new Int16Array(buffer, at + n * 12, n * 4), scale = new Uint16Array(buffer, at + n * 20, n * 4), rows = c.rows = Town.rows(n), m = new T.Matrix4(), p = new T.Vector3(), q = new T.Quaternion(), s = new T.Vector3();
        for (const [model, from, count] of runs) for (let i = from; i < from + count; i++) { p.fromArray(place, i * 3); q.fromArray(turn, i * 4).normalize(); s.fromArray(scale, i * 4).divideScalar(4096); this.row(rows, i, model, m.compose(p, q, s), Math.max(s.x, s.y, s.z)); }
      }
      this.ground.add(c.group); this.last = null;
    } catch { if (c.state === 'loading') { c.state = 'far'; c.retry = performance.now() + 3000; } } finally { this.loading--; }
  }
  drop(c) { if (c.group) { this.ground.remove(c.group); c.group.traverse(o => o.geometry?.dispose()); } this.show(c, false); c.state = 'far'; c.group = c.rows = c.buffer = c.relief = c.reliefOf = null; this.last = null; }
  stream(x, z) {
    const s = this.pack.cell, range = RANGE[this.o.quality], away = c => Math.hypot(Math.max(0, Math.abs(x - (c.x + 0.5) * s) - s / 2), Math.max(0, Math.abs(z - (c.z + 0.5) * s) - s / 2)), wanted = [];
    for (const c of this.cells.values()) { const d = away(c); if (c.state === 'far') { if (d < range && !(c.retry > performance.now())) wanted.push([d, c]); } else if (d > range + 200) this.drop(c); }
    wanted.sort((a, b) => a[0] - b[0]);
    for (const [, c] of wanted.slice(0, Math.max(0, 4 - this.loading))) this.fetch(c);
  }
  /** True when everything around (x, z) that belongs there has arrived. */
  settled() { return this.loading === 0 && this.last !== null; }

  /** What the horizon needs of every copy, once: the middle, the half width and the top of its box, and whether it stands upright. */
  bounds(rows) {
    if (rows.bounds) return rows.bounds; const b = rows.bounds = new Float32Array(rows.n * 5);
    for (let i = 0; i < rows.n; i++) {
      const [lo, hi] = this.box(rows.model[i]), m = rows.place, o = i * 16; let x0 = Infinity, x1 = -Infinity, z0 = Infinity, z1 = -Infinity, top = -Infinity;
      for (let k = 0; k < 8; k++) { V.set(k & 1 ? hi[0] : lo[0], k & 2 ? hi[1] : lo[1], k & 4 ? hi[2] : lo[2]).applyMatrix4(M.fromArray(m, o)); x0 = Math.min(x0, V.x); x1 = Math.max(x1, V.x); z0 = Math.min(z0, V.z); z1 = Math.max(z1, V.z); top = Math.max(top, V.y); }
      const k = Math.hypot(m[o], m[o + 2]), up = Math.max(Math.abs(m[o + 1]), Math.abs(m[o + 4]), Math.abs(m[o + 6]), Math.abs(m[o + 9]), Math.abs(m[o + 8] + m[o + 2]), Math.abs(m[o + 10] - m[o]), Math.abs(m[o + 5] - k)) < 1e-3 * k;
      b.set([(x0 + x1) / 2, (z0 + z1) / 2, Math.hypot(x1 - x0, z1 - z0) / 2, top, up ? k : 0], i * 5);
    }
    return b;
  }
  /** The solid parts of one more kind of building in every picture after the city opens: all at once would be a visible pause. */
  prepare() { this.uncut ||= this.pack.models.map((m, i) => i).filter(i => this.building(i)); if (!this.uncut.length) return; this.cores(this.uncut.pop()); if (!this.uncut.length) this.last = null; }
  cores(model) { const m = this.pack.models[model]; if (!m.cores) { const l = m.lods[0], a = arrays(this.models, l, false), p = new Float32Array(l.n * 3), s = l.size / 65535; for (let i = 0; i < l.n; i++) for (let d = 0; d < 3; d++) p[i * 3 + d] = l.min[d] + a.position[i * 4 + d] * s; m.cores = cores(p, a.index, ...this.box(model)); } return m.cores; }
  /** Draws the buildings of a view from the nearest to the farthest, without those behind others. What still throws a shadow into the picture stays, coarse. */
  behind(list, p) {
    const h = this.horizon ||= new Horizon(); h.from(p.x, p.y, p.z, STEP + 0.5);
    for (const e of list) { const b = this.bounds(e.rows), o = e.i * 5, d = Math.hypot(b[o] - p.x, b[o + 1] - p.z); e.from = d - b[o + 2]; e.to = d + b[o + 2]; }
    const front = list.filter(e => e.to < COVER).sort((a, b) => a.to - b.to); list.sort((a, b) => a.from - b.from); let n = 0;
    for (const e of list) {
      for (; n < front.length && front[n].to <= e.from; n++) {
        if (front[n].hidden) continue; const { rows, i } = front[n], k = this.bounds(rows)[i * 5 + 4], m = rows.place, o = i * 16; if (!k) continue;
        for (const [x0, z0, x1, z1, top] of this.pack.models[rows.model[i]].cores || []) h.cover(m[o + 12], m[o + 14], m[o] / k, m[o + 2] / k, x0 * k, z0 * k, x1 * k, z1 * k, m[o + 13] + top * k);
      }
      const b = this.bounds(e.rows), o = e.i * 5, hidden = e.hidden = h.hides(b[o], b[o + 1], b[o + 2], b[o + 3]); if (hidden) { this.covered++; if (!e.near) continue; }
      this.place(e.rows, e.i, e.model, hidden ? Math.max(3, e.level) : e.level, e.near);
    }
  }
  /** Called once per frame. Copies are chosen again only when the camera has moved or turned enough to matter. @param flat the picture is without perspective */
  update(camera, flat = false) {
    this.prepare(); const p = camera.position, d = camera.getWorldDirection(new T.Vector3()), l = this.last;
    if (!this.streamed || performance.now() - this.streamed > 250) { this.streamed = performance.now(); const low = Math.max(0, p.y - this.height(p.x, p.z)), t = d.y < -0.1 ? Math.min(400, low / -d.y) : 0; this.stream(p.x + d.x * t, p.z + d.z * t); }
    if (l && l.p.distanceTo(p) < STEP && l.flat === flat && l.occlude === this.occlude && l.d.dot(d) > 0.985 && l.aspect === camera.aspect && Math.abs(l.fov - camera.fov) < 2 && l.hidden === this.hidden) return;
    this.last = { p: p.clone(), d, aspect: camera.aspect, fov: camera.fov, hidden: this.hidden, flat, occlude: this.occlude };
    this.eye.value.copy(p);
    const wide = camera.clone(false); wide.fov = Math.min(120, camera.fov + 24); wide.far = 5000; wide.updateProjectionMatrix(); wide.updateMatrixWorld();
    const view = new T.Frustum().setFromProjectionMatrix(new T.Matrix4().multiplyMatrices(wide.projectionMatrix, wide.matrixWorldInverse)), ball = new T.Sphere(), s = this.pack.cell, k = DETAIL[this.o.quality], models = this.pack.models, later = flat || this.occlude === false || p.y - this.height(p.x, p.z) > ABOVE ? null : []; this.covered = 0;
    for (const o of this.pools.values()) o.n = 0;
    const visit = (c, rows) => {
      ball.center.set((c.x + 0.5) * s, rows.place[13], (c.z + 0.5) * s); ball.radius = s * 0.75 + 160;
      if (Math.hypot(ball.center.x - p.x, ball.center.z - p.z) > 260 && !view.intersectsSphere(ball)) return;
      for (let i = 0; i < rows.n; i++) {
        if (this.absent(rows, i)) continue;
        const o = i * 16, x = rows.place[o + 12], y = rows.place[o + 13], z = rows.place[o + 14], size = Math.max(0.6, rows.size[i]), model = rows.model[i], m = models[model], far = Math.hypot(x - p.x, y - p.y, z - p.z);
        let level;
        if (m.tree) { if (Math.hypot(x - p.x, z - p.z) >= TREES) continue; level = far < 45 * k ? 0 : 1; }
        else if (this.building(model)) { level = far < Math.max(35, 1.6 * size) * k ? 0 : far < Math.max(90, 5 * size) * k ? 1 : far < Math.max(200, 9 * size) * k ? 2 : far < Math.max(450, 16 * size) * k ? 3 : 4; }
        else { if (far > 150 * size * k) continue; level = far < Math.max(18, 12 * size) * k ? 0 : far < 40 * size * k ? 1 : 2; }
        if (far > size + 40) { ball.center.set(x, y + size * 0.3, z); ball.radius = size * 1.1; if (!view.intersectsSphere(ball)) continue; }
        const near = far < Math.max(SHADE.least, SHADE.sizes * size) && far < SHADE.most + size;
        if (later && this.building(model)) later.push({ rows, i, model, level, near }); else this.place(rows, i, model, level, near);
      }
    };
    for (const c of this.always) visit(c, c.rows);
    for (const c of this.cells.values()) if (c.rows) visit(c, c.rows);
    if (later) this.behind(later, p);
    for (const o of this.pools.values()) o.done();
  }
  /** The glass of a lamp is a model of its own in the same place, and goes with it. */
  absent(rows, i) {
    if (!this.hidden.size) return false;
    if (rows.owner[i] !== null) return this.hidden.has(rows.owner[i]);
    return this.pack.models[rows.model[i]].name.includes('Glass') && this.gone.has(rows.place[i * 16 + 12].toFixed(1) + ',' + rows.place[i * 16 + 14].toFixed(1));
  }
  /** `near`: whether its shadow is worth drawing; the shadow map does not reach further, and small things lose theirs earlier. */
  place(rows, i, model, level, near) {
    const m = this.pack.models[model], l = Math.min(level, m.lods.length - 1);
    if (level === 4) M.fromArray(rows.place, i * 16); else M.fromArray(rows.place, i * 16).multiply(this.frames(model, l));
    this.pool(model, level === 4 ? 4 : l, near).add(M.elements, 0, rows.owner[i]?.[0] === 'b' ? level === 4 ? TINT.copy(this.colour(+rows.owner[i].slice(1))).multiply(this.average(model)) : this.colour(+rows.owner[i].slice(1)) : null);
  }
  /** Mean colour of the walls, for the box that stands in for a distant building. */
  average(model) { const m = this.pack.models[model]; return m.average ||= new T.Color(...(m.lods[0].groups.map(([k]) => this.pack.materials[k].mean).find(Boolean) || [0.4, 0.38, 0.35])); }
  frames(model, level) { const m = this.pack.models[model]; return (m.frames ||= [])[level] ||= Town.frame(m.lods[level]); }
  colour(id) { if (!this.colours.has(id)) this.colours.set(id, this.o.shade(id)); return this.colours.get(id); }
  /** New colours for buildings (soot), and the furniture whose own model must not show because it is broken. */
  change({ colours, hidden }) {
    if (colours) this.colours = colours;
    if (hidden) { this.hidden = hidden; this.gone = new Set(this.pack.props.filter(p => hidden.has(`p${p[0]}:${p[1]}`)).map(p => p[4].toFixed(1) + ',' + p[6].toFixed(1))); }
    this.last = null;
  }
  night(v) { this.light.night.value = v; }
  wet(v) { this.light.wet.value = v; }
  /** The n street lamps nearest to a place as [x, y, z] of their glass. */
  lamps(x, z, n) {
    const s = this.pack.cell, found = [];
    const add = rows => { for (let i = 0; i < rows.n; i++) { const m = this.pack.models[rows.model[i]]; if (!/GlassInt$/.test(m.name) || this.absent(rows, i)) continue; const o = i * 16, d = (rows.place[o + 12] - x) ** 2 + (rows.place[o + 14] - z) ** 2; if (d > 14400) continue; const [lo, hi] = this.box(rows.model[i]); M.fromArray(rows.place, o); const p = new T.Vector3((lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2).applyMatrix4(M); found.push([d, [p.x, p.y, p.z]]); } };
    for (const c of [...this.always, ...this.cells.values()]) if (c.rows && Math.abs(x - (c.x + 0.5) * s) < s / 2 + 120 && Math.abs(z - (c.z + 0.5) * s) < s / 2 + 120) add(c.rows);
    return found.sort((a, b) => a[0] - b[0]).slice(0, n).map(f => f[1]);
  }

  // --- for the other parts of the view ---------------------------------------------------------------------------------------------------
  /** A model as (geometry in metres, material, name) pairs, for the damage view. */
  flat(model, level = 0) {
    const m = this.pack.models[model], l = m.lods[Math.min(level, m.lods.length - 1)], a = arrays(this.models, l, true), s = l.size / 65535;
    return l.groups.map(([k, from, n]) => {
      const own = new Map(), p = [], q = [], t = [], index = [];
      for (let i = from; i < from + n; i++) { const v = a.index[i]; if (!own.has(v)) { own.set(v, own.size); for (let d = 0; d < 3; d++) p.push(l.min[d] + a.position[v * 4 + d] * s), q.push(a.normal[v * 4 + d] / 127); t.push(a.uv[v * 2], a.uv[v * 2 + 1]); } index.push(own.get(v)); }
      const g = new T.BufferGeometry(); g.setAttribute('position', new T.Float32BufferAttribute(p, 3)); g.setAttribute('normal', new T.Float32BufferAttribute(q, 3)); g.setAttribute('uv', new T.Float32BufferAttribute(t, 2)); g.setIndex(index);
      return [g, this.materials[k], this.pack.materials[k].name];
    });
  }
  /** What stops a body around a point: triangles of the ground, and boxes of what stands there. */
  async solids(x, z, reach) {
    const s = this.pack.cell, ground = [], boxes = [], m = new T.Matrix4(), p = new T.Vector3(), q = new T.Quaternion(), k = new T.Vector3(), e = new T.Euler();
    const cells = [...this.cells.values()].filter(c => Math.abs(x - (c.x + 0.5) * s) < reach + s / 2 && Math.abs(z - (c.z + 0.5) * s) < reach + s / 2);
    await Promise.all(cells.map(async c => { while (c.state !== 'near' && c.state !== 'gone') { if (c.state === 'far') await this.fetch(c); if (c.state !== 'near') await new Promise(r => setTimeout(r, 100)); } }));
    const add = rows => { for (let i = 0; i < rows.n; i++) {
      if (this.absent(rows, i)) continue;
      m.fromArray(rows.place, i * 16).decompose(p, q, k); if (Math.abs(p.x - x) > reach || Math.abs(p.z - z) > reach) continue;
      const model = this.pack.models[rows.model[i]], [lo, hi] = this.box(rows.model[i]), slim = model.tree || /Light|Pole|windmill/.test(model.name); if (/Glass|banner/i.test(model.name)) continue;
      const half = slim ? [0.18, Math.min(2.5, hi[1] / 2), 0.18] : [0, 1, 2].map(d => (hi[d] - lo[d]) / 2), c = slim ? new T.Vector3(0, half[1], 0) : new T.Vector3(...[0, 1, 2].map(d => (hi[d] + lo[d]) / 2));
      c.applyMatrix4(m); boxes.push({ key: `${rows.model[i]}:${p.x.toFixed(2)}:${p.z.toFixed(2)}`, look: 'metal', x: c.x, y: c.y, z: c.z, hx: Math.max(0.03, half[0] * k.x), hy: Math.max(0.03, half[1] * k.y), hz: Math.max(0.03, half[2] * k.z), yaw: e.setFromQuaternion(q, 'YXZ').y, building: rows.owner[i]?.[0] === 'b' ? +rows.owner[i].slice(1) : undefined });
    } };
    for (const c of cells) { if (c.ground) { this.relief(c); const r = c.relief; ground.push({ key: 'g' + c.key, positions: r.p, index: r.t }); } if (c.rows) add(c.rows); }
    for (const c of this.always) if (Math.abs(x - (c.x + 0.5) * s) < reach + s && Math.abs(z - (c.z + 0.5) * s) < reach + s) add(c.rows);
    // The game's own public buildings are not in the pack.
    for (const b of this.o.map.buildings) if (!this.pack.buildings[b.id] && Math.abs(b.x - x) < reach + 40 && Math.abs(b.y - z) < reach + 40) boxes.push({ key: 'own' + b.id, look: 'building', building: b.id, x: b.x, y: b.z + b.floors * 1.8, z: b.y, hx: b.w / 2, hy: b.floors * 1.8, hz: b.d / 2, yaw: -b.h });
    return { ground, boxes };
  }
  dispose() {
    this.epoch++; for (const c of this.cells.values()) if (c.state !== 'far') this.drop(c);
    this.root.traverse(o => { o.geometry?.dispose(); if (o.isInstancedMesh) o.dispose(); }); for (const t of this.textures.values()) t.dispose(); for (const m of [...this.materials, this.leaves]) m.dispose(); this.atlas.dispose(); this.mask.dispose(); this.root.removeFromParent();
  }
}
const UP = new T.Vector3(0, 1, 0), V = new T.Vector3(), M = new T.Matrix4(), TINT = new T.Color();
