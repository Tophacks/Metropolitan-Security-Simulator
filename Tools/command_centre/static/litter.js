// SPDX-License-Identifier: Apache-2.0
// The stretcher between two people who carry a third. The simulation says who carries whom and where they are; from that follows the
// stretcher, how high the injured person lies and which way the arms of the two go. Nothing is carried on to the simulation.
import * as T from './vendor/three.min.js';

export const HEIGHT = 0.88; // of the top, as high as hands hang
const REACH = 1.25, MOST = 12;

/** Who lies between two bearers. `people`: [[key, doing, x, z]]. Returns patient -> { front, rear, yaw }, yaw as the viewer turns things. */
export function bearers(people) {
  const out = new Map(), free = people.filter(q => q[1] === 'carry'); if (free.length < 2) return out;
  for (const [key, doing, x, z] of people) {
    if (doing !== 'lie') continue;
    const two = free.map((q, i) => [Math.hypot(q[2] - x, q[3] - z), i]).filter(q => q[0] < REACH).sort((a, b) => a[0] - b[0]).slice(0, 2).map(q => free[q[1]]);
    if (two.length < 2) continue;
    const [a, b] = two, ax = a[2] - x, az = a[3] - z, bx = b[2] - x, bz = b[3] - z; if (ax * bx + az * bz > 0) continue; // both on one side: they only kneel there
    free.splice(free.indexOf(a), 1); free.splice(free.indexOf(b), 1); out.set(key, { ends: [a[0], b[0]], x: a[2] - b[2], z: a[3] - b[3] });
  }
  return out;
}
export class Litters {
  constructor(scene) {
    const make = (g, color, n, rough = 0.85) => { const m = new T.InstancedMesh(g, new T.MeshStandardMaterial({ color, roughness: rough }), n); m.count = 0; m.castShadow = true; m.frustumCulled = false; scene.add(m); return m; };
    this.bed = make(new T.BoxGeometry(1.5, 0.035, 0.46), 0xd9772b, MOST); this.poles = make(new T.CylinderGeometry(0.016, 0.016, 2.02, 8).rotateZ(Math.PI / 2), 0xb9bec2, 2 * MOST, 0.35); this.straps = make(new T.BoxGeometry(0.05, 0.02, 0.5), 0x20242a, 2 * MOST);
    this.up = new Map(); this.by = new Map(); this.now = new Map();
  }
  /** Before the people are placed: who is carried now. */
  begin(people, dt) {
    this.now = bearers(people); this.by.clear();
    for (const [k, c] of this.now) { this.up.set(k, Math.min(1, (this.up.get(k) ?? 0) + dt / 0.6)); for (const e of c.ends) this.by.set(e, k); }
    for (const k of this.up.keys()) if (!this.now.has(k)) this.up.delete(k);
  }
  /** How far above the ground somebody lies. */
  lift(key) { const u = this.up.get(key) || 0; return HEIGHT * u * u * (3 - 2 * u); }
  /** For one of the bearers: 1 walks behind, -1 walks in front with the arms behind them, 0 carries nobody. */
  side(key, heading) { const c = this.now.get(this.by.get(key)); if (!c) return 0; const first = c.ends[0] === key ? 1 : -1; return (c.x * Math.cos(heading) + c.z * Math.sin(heading)) * first > 0 ? -1 : 1; }
  /** After the people are placed. */
  frame(actors) {
    let n = 0; const m = new T.Matrix4(), at = new T.Vector3(), q = new T.Quaternion(), one = new T.Vector3(1, 1, 1), up = new T.Vector3(0, 1, 0), put = (mesh, i, x, y, z, o) => mesh.setMatrixAt(i, m.compose(at.set(x, y, z).applyQuaternion(q).add(o), q, one));
    for (const [k, c] of this.now) {
      const o = actors.get(k)?.object; if (!o?.visible || n >= MOST) continue; q.setFromAxisAngle(up, Math.atan2(-c.z, c.x));
      put(this.bed, n, 0, -0.03, 0, o.position); for (const s of [0, 1]) { put(this.poles, 2 * n + s, 0, -0.035, s ? 0.25 : -0.25, o.position); put(this.straps, 2 * n + s, s ? 0.42 : -0.35, -0.02, 0, o.position); } n++;
    }
    this.bed.count = n; this.poles.count = this.straps.count = 2 * n; for (const x of [this.bed, this.poles, this.straps]) { x.visible = n > 0; x.instanceMatrix.needsUpdate = true; }
  }
}
