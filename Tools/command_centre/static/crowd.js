// SPDX-License-Identifier: Apache-2.0
// People far away. One draw call shows everybody who wears the same model: the vertices of a coarse figure are read from a table with its poses, which is
// made once from the figure's own clips. Who is there, where, and what they do comes from the simulation as for everybody else.
import * as T from './vendor/three.min.js';

/** Which clips, and with how many poses. A clip with one pose is held still. */
export const POSES = { idle: 1, walk: 10, run: 8, ready: 1, aim: 1, talk: 1, radio: 1, guard: 1, crouch: 1, sit: 1, lie: 1, hurt: 1, treat: 1, work: 1 };
const FROM = {}, FRAMES = []; for (const [clip, n] of Object.entries(POSES)) { FROM[clip] = FRAMES.length; for (let i = 0; i < n; i++) FRAMES.push([clip, i / n]); }
const CELL = 0.04; // metres that are melted into one point; from where these figures are used that is less than a pixel
/** The two poses to blend and by how much, as rows of the table. */
export function frameOf(clip, phase) { const c = clip in POSES ? clip : 'idle', n = POSES[c], t = ((phase % 1) + 1) % 1 * n, i = Math.floor(t) % n; return n === 1 ? [FROM[c], FROM[c], 0] : [FROM[c] + i, FROM[c] + (i + 1) % n, t - Math.floor(t)]; }
/** Melts points that lie in one cell and move with the same bone, and drops the triangles that vanish. */
export function melt(points, bones, kinds, index, cell = CELL) {
  const at = new Map(), to = [], kept = []; for (let i = 0; i < bones.length; i++) { const k = `${Math.round(points[i * 3] / cell)},${Math.round(points[i * 3 + 1] / cell)},${Math.round(points[i * 3 + 2] / cell)},${bones[i]},${kinds[i]}`; if (!at.has(k)) { at.set(k, kept.length); kept.push(i); } to.push(at.get(k)); }
  const out = [], seen = new Set(); for (let i = 0; i < index.length; i += 3) { const [a, b, c] = [to[index[i]], to[index[i + 1]], to[index[i + 2]]]; if (a === b || b === c || a === c) continue; const k = [a, b, c].sort((x, y) => x - y).join(); if (seen.has(k)) continue; seen.add(k); out.push(a, b, c); }
  return { kept, index: out };
}
const mean = new Map();
/** The colour of a surface as a whole. */
function colourOf(m) {
  const c = m.color.clone(); if (!m.map?.image) return c; if (!mean.has(m.map.uuid)) { const n = 8, k = Object.assign(document.createElement('canvas'), { width: n, height: n }), g = k.getContext('2d', { willReadFrequently: true }); g.drawImage(m.map.image, 0, 0, n, n); const d = g.getImageData(0, 0, n, n).data, s = [0, 0, 0]; let w = 0; for (let i = 0; i < d.length; i += 4) { const a = d[i + 3] / 255; w += a; for (let j = 0; j < 3; j++) s[j] += a * (d[i + j] / 255) ** 2.2; } mean.set(m.map.uuid, s.map(v => v / Math.max(1e-6, w))); }
  const [r, g, b] = mean.get(m.map.uuid); return c.multiply(new T.Color(r, g, b));
}
function surface(table, rows) {
  const m = new T.MeshStandardMaterial({ vertexColors: true, roughness: 0.85, name: 'M_crowd' });
  m.onBeforeCompile = s => {
    s.uniforms.table = { value: table }; s.uniforms.rows = { value: rows };
    s.vertexShader = s.vertexShader.replace('#include <common>', `#include <common>
      uniform highp sampler2D table; uniform int rows; attribute float point, kind; attribute vec3 pose, top, legs;
      vec3 posed(int row) { int n = int(point + 0.5); return mix(texelFetch(table, ivec2(n, int(pose.x + 0.5) + row), 0).xyz, texelFetch(table, ivec2(n, int(pose.y + 0.5) + row), 0).xyz, pose.z); }`)
      .replace('#include <beginnormal_vertex>', 'vec3 objectNormal = normalize(posed(rows) + vec3(0.0, 1e-5, 0.0));').replace('#include <begin_vertex>', 'vec3 transformed = posed(0);')
      .replace('#include <color_vertex>', '#include <color_vertex>\nif (kind > 0.5 && kind < 1.5 && top.r >= 0.0) vColor.rgb = mix(vColor.rgb, top, 0.8); if (kind > 1.5 && legs.r >= 0.0) vColor.rgb = mix(vColor.rgb, legs, 0.75);');
  };
  m.customProgramCacheKey = () => 'crowd'; return m;
}

export class Crowd {
  /** @param model (id, lod) => Promise of a glTF @param colours p => { top, legs } or null for a uniform */
  constructor({ scene, model, colours = () => null, most = 512 }) { this.root = new T.Group(); scene.add(this.root); this.model = model; this.colours = colours; this.most = most; this.kinds = new Map(); this.queue = []; this.places = new Map(); this.shown = 0; this.M = new T.Matrix4(); this.C = new T.Color(); }
  at(key) { return this.places.get(key); }
  ready(id) { const k = this.kinds.get(id); if (!k) { this.kinds.set(id, { mesh: null }); this.model(id, 2).then(g => this.queue.push(this.bake(id, g))).catch(e => console.warn('A far figure could not be made:', id, e)); } return !!k?.mesh; }
  /** One pose at a time, so that a new kind of figure does not hold up the picture. */
  *bake(id, g) {
    const object = T.cloneSkinned(g.scene), mixer = new T.AnimationMixer(object), clips = new Map(g.animations.map(c => [c.name, c])), parts = []; object.updateMatrixWorld(true);
    object.traverse(o => { if (o.isSkinnedMesh && !o.material.transparent && !/strand|lash|tooth|tongue|mouth|glass/i.test(o.name + o.material.name)) parts.push(o); });
    const points = [], bones = [], kinds = [], index = [], source = [], colour = [], v = new T.Vector3(), n = new T.Vector3();
    for (const o of parts) { const a = o.geometry.attributes, from = bones.length, flat = colourOf(o.material); for (let i = 0; i < a.position.count; i++) { v.fromBufferAttribute(a.position, i); points.push(v.x, v.y, v.z); let b = 0, w = -1; for (let j = 0; j < 4; j++) if (a.skinWeight.getComponent(i, j) > w) w = a.skinWeight.getComponent(i, j), b = a.skinIndex.getComponent(i, j); bones.push(b); kinds.push(a.surf ? a.surf.getW(i) : 0); source.push([o, i]); const own = a.surf && a.color ? [a.color.getX(i), a.color.getY(i), a.color.getZ(i)] : [flat.r, flat.g, flat.b]; colour.push(own); } const x = o.geometry.index; for (let i = 0; i < x.count; i++) index.push(from + x.getX(i)); }
    yield; const { kept, index: faces } = melt(points, bones, kinds, index), N = kept.length, rows = FRAMES.length, data = new Float32Array(N * rows * 2 * 4); yield;
    let clip = null; for (let f = 0; f < rows; f++) {
      const [name, phase] = FRAMES[f], c = clips.get(name) || clips.get('idle') || g.animations[0]; if (c !== clip) { mixer.stopAllAction(); if (c) mixer.clipAction(c).reset().play(); clip = c; } mixer.setTime(c ? Math.min(c.duration * 0.999, c.duration * (POSES[name] > 1 ? phase : 0.35)) : 0); object.updateMatrixWorld(true); for (const o of parts) o.skeleton.update();
      for (let i = 0; i < N; i++) { const [o, j] = source[kept[i]], a = o.geometry.attributes; v.fromBufferAttribute(a.position, j); n.fromBufferAttribute(a.normal, j).multiplyScalar(0.01).add(v); o.applyBoneTransform(j, v); o.applyBoneTransform(j, n); v.applyMatrix4(o.matrixWorld); n.applyMatrix4(o.matrixWorld).sub(v).normalize(); data.set([v.x, v.y, v.z, 0], (f * N + i) * 4); data.set([n.x, n.y, n.z, 0], ((rows + f) * N + i) * 4); }
      yield;
    }
    const table = new T.DataTexture(data, N, rows * 2, T.RGBAFormat, T.FloatType); table.needsUpdate = true;
    const geo = new T.InstancedBufferGeometry(), put = (name, array, size) => geo.setAttribute(name, new T.BufferAttribute(new Float32Array(array), size)); put('position', kept.flatMap(i => [points[i * 3], points[i * 3 + 1], points[i * 3 + 2]]), 3); put('normal', kept.flatMap(() => [0, 1, 0]), 3); put('color', kept.flatMap(i => colour[i]), 3); put('point', kept.map((_, i) => i), 1); put('kind', kept.map(i => kinds[i]), 1); geo.setIndex(faces);
    const extra = name => { const a = new T.InstancedBufferAttribute(new Float32Array(this.most * 3), 3); a.setUsage(T.DynamicDrawUsage); geo.setAttribute(name, a); return a; }, k = this.kinds.get(id);
    k.pose = extra('pose'); k.top = extra('top'); k.legs = extra('legs'); k.mesh = new T.InstancedMesh(geo, surface(table, rows), this.most); k.mesh.instanceMatrix.setUsage(T.DynamicDrawUsage); k.mesh.count = 0; k.mesh.frustumCulled = false; k.mesh.receiveShadow = true; k.table = table; k.triangles = faces.length / 3; this.root.add(k.mesh);
  }
  /** @param list [{ key, id, p, x, y, z, yaw, clip, phase, scale }] everybody who is drawn this way in this picture */
  draw(list) {
    const t = performance.now(), room = Math.min(40, Math.max(3, (t - (this.last ?? t)) * 0.15)); this.last = t; // a seventh of a picture's time
    while (this.queue.length && performance.now() - t < room) if (this.queue[0].next().done) this.queue.shift();
    this.places.clear(); this.shown = 0; for (const k of this.kinds.values()) k.n = 0; const Y = new T.Vector3(0, 1, 0), q = new T.Quaternion(), at = new T.Vector3(), s = new T.Vector3();
    for (const o of list) { this.places.set(o.key, { x: o.x, y: o.y, z: o.z, floor: o.y }); if (!this.ready(o.id)) continue; const k = this.kinds.get(o.id); if (k.n >= this.most) continue; const i = k.n++; k.mesh.setMatrixAt(i, this.M.compose(at.set(o.x, o.y, o.z), q.setFromAxisAngle(Y, o.yaw), s.setScalar(o.scale || 1))); k.pose.setXYZ(i, ...frameOf(o.clip, o.phase)); const c = this.colours(o.p); if (c) { this.C.set(c.top); k.top.setXYZ(i, this.C.r, this.C.g, this.C.b); this.C.set(c.legs); k.legs.setXYZ(i, this.C.r, this.C.g, this.C.b); } else { k.top.setXYZ(i, -1, 0, 0); k.legs.setXYZ(i, -1, 0, 0); } this.shown++; }
    for (const k of this.kinds.values()) if (k.mesh) { k.mesh.count = k.n; if (k.n) for (const a of [k.mesh.instanceMatrix, k.pose, k.top, k.legs]) { a.clearUpdateRanges(); a.addUpdateRange(0, k.n * a.itemSize); a.needsUpdate = true; } }
  }
}
