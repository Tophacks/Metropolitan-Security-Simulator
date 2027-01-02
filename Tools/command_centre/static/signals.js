// SPDX-License-Identifier: Apache-2.0
// A read-only view of authoritative traffic phases. Never release traffic or advance
// the clock here. The clearance phase has both axes red, not an invented amber phase.
import * as T from './vendor/three.min.js';

/** Rows of x, y, height, lane and kerb offsets along an imported road. */
export const points = e => Array.from({ length: e.course.length / 7 }, (_, i) => e.course.slice(i * 7, i * 7 + 7));

export function signalApproaches(map) {
  const key = (x, y) => Math.round(x) + ':' + Math.round(y);
  // The map edge endpoints are rounded to metres, signal centres to decimetres.
  const junctions = new Map((map.traffic_signals || []).map(s => [key(s.x, s.y), s]));
  const out = [];
  const lit = new Set((map.traffic_signals || []).map(s => s.node));
  for (const e of map.edges || []) {
    if (e.course) { // an imported road ends at the edge of the junction, and the core says which phase it belongs to
      const p = e.course.map ? points(e) : [];
      for (const [node, i, j, side, kerb] of [[e.to, p.length - 1, p.length - 2, 0, 5], [e.from, 0, 1, 1, 6]]) {
        if (!lit.has(node) || !e.lanes[side]) continue;
        const a = p[i], b = p[j], l = Math.hypot(b[0] - a[0], b[1] - a[1]) || 1, ux = (b[0] - a[0]) / l, uz = (b[1] - a[1]) / l, off = a[kerb] + 0.65;
        out.push({ node, axis: e.axis[side], x: a[0] + uz * off, y: a[2], z: a[1] - ux * off, yaw: Math.atan2(ux, uz) });
      }
      continue;
    }
    if (e.kind !== 'street' && e.kind !== 'arterial') continue;
    for (const [x, z, tx, tz] of [[e.x1, e.y1, e.x2, e.y2], [e.x2, e.y2, e.x1, e.y1]]) {
      const node = junctions.get(key(x, z));
      const dx = tx - x, dz = tz - z, length = Math.hypot(dx, dz);
      if (!node || length === 0) continue;
      const ux = dx / length, uz = dz / length;
      const curb = (e.kind === 'arterial' ? 7.5 : 4.5) + 0.65;
      const along = Math.min(9, length * 0.3);
      // Toward the approaching driver, outside the right-hand edge of the road.
      out.push({ node: node.node, axis: Math.abs(dx) >= Math.abs(dz) ? 0 : 1,
        x: node.x + ux * along + uz * curb, z: node.y + uz * along - ux * curb,
        yaw: Math.atan2(ux, uz) });
    }
  }
  return out;
}

const bright = [0xff2929, 0xffae23, 0x20ff68], dark = [0x3a0c0c, 0x3b2505, 0x093e19];
const pose = (x, y, z, yaw, sx, sy, sz) => new T.Matrix4().compose(
  new T.Vector3(x, y, z), new T.Quaternion().setFromAxisAngle(new T.Vector3(0, 1, 0), yaw),
  new T.Vector3(sx, sy, sz));

export class SignalView {
  constructor(parent, map) {
    this.parent = parent;
    this.approaches = signalApproaches(map);
    this.meshes = [];
    this.phases = new Map();
    if (!this.approaches.length) return;
    const count = this.approaches.length;
    const body = new T.InstancedMesh(new T.BoxGeometry(1, 1, 1),
      new T.MeshStandardMaterial({ color: 0x252a2d, roughness: 0.75 }), count * 2);
    const lens = new T.InstancedMesh(new T.CylinderGeometry(0.125, 0.125, 0.045, 12).rotateX(Math.PI / 2),
      new T.MeshBasicMaterial({ color: 0xffffff, toneMapped: false }), count * 3);
    this.approaches.forEach((a, i) => {
      body.setMatrixAt(i * 2, pose(a.x, (a.y || 0) + 1.75, a.z, a.yaw, 0.15, 3.5, 0.15));
      body.setMatrixAt(i * 2 + 1, pose(a.x, (a.y || 0) + 3.3, a.z, a.yaw, 0.38, 1.02, 0.25));
      for (let k = 0; k < 3; k++) {
        lens.setMatrixAt(i * 3 + k, pose(a.x + Math.sin(a.yaw) * 0.143, (a.y || 0) + 3.61 - k * 0.31,
          a.z + Math.cos(a.yaw) * 0.143, a.yaw, 1, 1, 1));
        lens.setColorAt(i * 3 + k, new T.Color(dark[k]));
      }
    });
    this.lens = lens;
    body.instanceMatrix.needsUpdate = lens.instanceMatrix.needsUpdate = lens.instanceColor.needsUpdate = true;
    this.meshes.push(body, lens);
    parent.add(body, lens);
  }

  update(state) {
    if (!this.lens) return;
    const phases = new Map((state?.traffic_signals || []).map(s => [s.node, s.green_axis]));
    let changed = false;
    const c = new T.Color();
    this.approaches.forEach((a, i) => {
      const p = phases.get(a.node);
      if (p === this.phases.get(a.node)) return;
      const enabled = p === -1 || p === 0 || p === 1;
      const green = p === a.axis;
      for (let k = 0; k < 3; k++) {
        const lit = enabled && ((k === 0 && !green) || (k === 2 && green));
        this.lens.setColorAt(i * 3 + k, c.setHex(lit ? bright[k] : dark[k]));
      }
      changed = true;
    });
    this.phases = phases;
    if (changed) this.lens.instanceColor.needsUpdate = true;
  }

  dispose() {
    for (const m of this.meshes) { this.parent.remove(m); m.geometry.dispose(); m.material.dispose(); m.dispose(); }
    this.meshes = [];
    this.lens = null;
  }
}
