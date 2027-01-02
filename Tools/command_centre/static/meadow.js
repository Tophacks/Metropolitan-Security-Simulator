// SPDX-License-Identifier: Apache-2.0
// Grass around the camera. It grows only where the ground of the map is grass or open land, as high as that kind of ground has it and in the colour of
// its texture, always in the same places. One draw call; the ground is looked up a few square metres at a time, so that walking never waits for it.
import * as T from './vendor/three.min.js';

const KINDS = { low: null, medium: { reach: 18, thick: 7 }, high: { reach: 28, thick: 10 }, ultra: { reach: 38, thick: 12 } }, BLOCK = 6, BUDGET = 2, ROW = 9; // metres, tufts for a square metre; blocks looked up for a picture
/** How high grass stands on a kind of ground, in metres; 0 where none grows. Apart from the drawing, so that it can be tested. */
export function height(ground) {
  if (!/Grass|Landscape_(Rural|Interurban|Highway|Grass)/.test(ground || '') || /Mountain/.test(ground)) return 0;
  return /Sidewalk|Cutted/.test(ground) ? 0.05 : /Park/.test(ground) ? 0.08 : /Landscape/.test(ground) ? 0.34 : 0.14;
}
const dice = (x, z, k) => { const v = Math.sin(x * 127.1 + z * 311.7 + k * 74.7) * 43758.5453; return v - Math.floor(v); };
/** The tufts of one block as [x, y, z, height, turn, tone, red, green, blue] each. `ground(x, z)` gives [kind, height above sea, mean colour]. */
export function sow(i, j, thick, ground) {
  const out = [], n = Math.round(Math.sqrt(thick) * BLOCK);
  for (let a = 0; a < n; a++) for (let b = 0; b < n; b++) {
    const x = (i + (a + dice(i * n + a, j * n + b, 1)) / n) * BLOCK, z = (j + (b + dice(i * n + a, j * n + b, 2)) / n) * BLOCK, [kind, y, colour = [0.09, 0.12, 0.04]] = ground(x, z), h = height(kind); if (!h) continue;
    const patch = 0.5 + 0.5 * Math.sin(x * 0.31 + 1.7 * Math.sin(z * 0.23)) * Math.cos(z * 0.27), wild = h > 0.3; if (wild && dice(a, b, i + j * 3) > 0.35 + 0.65 * patch) continue; // open land grows in patches
    out.push(x, y, z, h * (0.65 + 0.7 * dice(x, z, 3)) * (wild ? 0.6 + 0.6 * patch : 1), dice(x, z, 4) * 6.283, dice(x, z, 5), ...colour);
  }
  return out;
}
export class Meadow {
  constructor(scene, quality) { this.scene = scene; this.u = { eye: { value: new T.Vector3() }, reach: { value: 1 }, time: { value: 0 }, wind: { value: 0.3 } }; this.set(quality); }
  set(quality) {
    if (this.mesh) { this.scene.remove(this.mesh); this.mesh.geometry.dispose(); this.mesh.material.dispose(); this.mesh = null; }
    this.kind = KINDS[quality] === undefined ? KINDS.medium : KINDS[quality]; this.blocks = new Map(); this.nearby = null; this.lastWanted = null; this.shown = ''; this.count = 0; if (!this.kind) return;
    // A tuft: thin blades of one triangle each, spread over as much ground as it has to itself, so that no single tufts stand out
    const p = [], up = [], t = [], spread = 0.62 / Math.sqrt(this.kind.thick); for (let b = 0; b < 14; b++) { const a = b * 2.4, r = spread * Math.sqrt((b + 0.5) / 14), tip = a + (dice(b, 1, 1) - 0.5) * 3, lean = 0.25 + 0.5 * dice(b, 2, 2), tall = 0.6 + 0.4 * dice(b, 3, 3), w = 0.011, n = p.length / 3, x = Math.cos(a) * r, z = Math.sin(a) * r, c = Math.cos(a * 1.7), s = Math.sin(a * 1.7); p.push(x - c * w, 0, z - s * w, x + c * w, 0, z + s * w, x + Math.cos(tip) * lean * 0.2, tall, z + Math.sin(tip) * lean * 0.2); up.push(0, 0, tall); t.push(n, n + 1, n + 2); }
    const g = this.geometry = new T.InstancedBufferGeometry(); g.setAttribute('position', new T.Float32BufferAttribute(p, 3)); g.setAttribute('normal', new T.Float32BufferAttribute(p.map((_, i) => +(i % 3 === 1)), 3)); g.setAttribute('up', new T.Float32BufferAttribute(up, 1)); g.setIndex(t);
    this.room = Math.ceil(Math.PI * (this.kind.reach + BLOCK * 1.5) ** 2 * this.kind.thick * 1.2); this.data = new T.InstancedInterleavedBuffer(new Float32Array(this.room * ROW), ROW); this.data.setUsage(T.DynamicDrawUsage);
    g.setAttribute('at', new T.InterleavedBufferAttribute(this.data, 4, 0)); g.setAttribute('look', new T.InterleavedBufferAttribute(this.data, 2, 4)); g.setAttribute('tint', new T.InterleavedBufferAttribute(this.data, 3, 6)); g.instanceCount = 0;
    const m = new T.MeshLambertMaterial({ color: 0xffffff, side: T.DoubleSide }); m.onBeforeCompile = s => {
      Object.assign(s.uniforms, this.u);
      s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nattribute float up; attribute vec4 at; attribute vec2 look; attribute vec3 tint; varying vec3 vTint; uniform vec3 eye; uniform float reach, time, wind; varying float vUp; varying float vOwn;')
        .replace('#include <begin_vertex>', `float far = distance(at.xz, eye.xz), grown = at.w * smoothstep(reach, reach * 0.7, far) * smoothstep(0.25, 0.7, far); float c = cos(look.x), s = sin(look.x); vUp = up; vOwn = look.y; vTint = tint;
          vec3 blade = position; blade.xz = mat2(c, s, -s, c) * blade.xz; float gust = sin(time * 1.9 + at.x * 0.35 + at.z * 0.22) * 0.6 + sin(time * 4.3 + at.x * 1.7) * 0.25 + 0.5; blade.xz += vec2(0.8, 0.45) * wind * gust * up * up * grown; vec3 transformed = at.xyz + vec3(blade.x, blade.y * grown - 0.01, blade.z); if (grown < 0.01) transformed = at.xyz;`);
      s.fragmentShader = s.fragmentShader.replace('#include <common>', '#include <common>\nvarying vec3 vTint; varying float vUp; varying float vOwn;').replace('#include <color_fragment>', 'diffuseColor.rgb = vTint * mix(vec3(1.0), mix(vec3(1.9, 2.0, 1.3), vec3(2.6, 2.3, 1.3), vOwn * vOwn), vUp) * (0.85 + 0.3 * vOwn);').replace('#include <normal_fragment_begin>', 'vec3 normal = normalize(vNormal); vec3 nonPerturbedNormal = normal;');
    };
    this.mesh = new T.Mesh(g, m); this.mesh.frustumCulled = false; this.mesh.receiveShadow = true; this.mesh.name = 'meadow'; this.scene.add(this.mesh);
  }
  /** @param ground (x, z) => [kind, height]; @param low how high the camera is above the ground. @param ready whether the ground around has arrived. */
  frame(camera, dt, { ground, low, ready, weather }) {
    if (!this.mesh) return; const p = camera.position, { reach, thick } = this.kind, near = low < reach * 0.6 && weather !== 'snow'; this.mesh.visible = near; if (!near) return;
    this.u.time.value += dt; this.u.eye.value.copy(p); this.u.reach.value = reach; this.u.wind.value += ((weather === 'storm' ? 1.0 : weather === 'rain' ? 0.55 : 0.3) - this.u.wind.value) * Math.min(1, dt);
    const ci = Math.floor(p.x / BLOCK), cj = Math.floor(p.z / BLOCK), n = Math.ceil(reach / BLOCK);
    // Reuse the search while the camera is stationary. Membership can change even within one block.
    if (!this.nearby || this.nearby.x !== p.x || this.nearby.z !== p.z) {
      const wanted = [];
      for (let i = ci - n; i <= ci + n; i++) for (let j = cj - n; j <= cj + n; j++) {
        const d = Math.hypot((i + 0.5) * BLOCK - p.x, (j + 0.5) * BLOCK - p.z);
        if (d < reach + BLOCK * 0.7) wanted.push({ d, i, j, key: i + ',' + j });
      }
      wanted.sort((a, b) => a.d - b.d);
      this.nearby = { x: p.x, z: p.z, wanted };
    }
    const wanted = this.nearby.wanted; let left = ready ? BUDGET : 0, added = false;
    if (left && !this.nearby.complete) {
      let missing = false;
      for (const { i, j, key } of wanted) if (!this.blocks.has(key)) {
        if (!left) { missing = true; break; }
        this.blocks.set(key, sow(i, j, thick, ground)); left--; added = true;
      }
      this.nearby.complete = !missing;
    }
    if (!added && this.lastWanted === wanted) return;
    this.lastWanted = wanted;
    // Pick nearest blocks first if space is scarce, but pack them in stable order. A slight
    // camera movement should neither upload the same grass again nor leave the wrong blocks drawn.
    let at = 0; const selected = [];
    for (const { key } of wanted) { const b = this.blocks.get(key); if (!b?.length || at + b.length > this.data.array.length) continue; selected.push(key); at += b.length; }
    selected.sort(); const key = selected.join(';');
    if (this.blocks.size > 1200) for (const k of this.blocks.keys()) { const [i, j] = k.split(',').map(Number); if (Math.abs(i - ci) > n + 4 || Math.abs(j - cj) > n + 4) this.blocks.delete(k); }
    if (key === this.shown) return;
    this.shown = key; at = 0;
    for (const k of selected) { const b = this.blocks.get(k); this.data.array.set(b, at); at += b.length; }
    this.count = this.geometry.instanceCount = at / ROW; this.data.clearUpdateRanges(); this.data.addUpdateRange(0, at); this.data.needsUpdate = true;
  }
  /** After repairs, broken ground or new pieces of the map. */
  forget() { this.blocks.clear(); this.nearby = this.lastWanted = null; this.shown = ''; this.count = this.geometry ? (this.geometry.instanceCount = 0) : 0; }
}
