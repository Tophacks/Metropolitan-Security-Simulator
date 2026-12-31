// SPDX-License-Identifier: Apache-2.0
// Drones and small robots that technicians have sent ahead. Where they are and which way they look comes from the core.
import * as T from './vendor/three.min.js';

const FAR = 90; // metres from which the coarse shape is enough

export class Devices {
  /** `model(id, lod)` loads a model; `ground(x, z)` gives the height of the street. */
  constructor({ scene, model, ground, detail }) { Object.assign(this, { scene, model, ground, detail, shown: new Map() }); }
  /** Between two readings `a` and `b` of the core, `t` from 0 to 1. */
  show(a, b, t, camera, time) {
    const seen = new Set();
    for (const [id, q] of b || []) {
      if (q.building !== undefined) continue; // it has gone through the door
      seen.add(id);
      let o = this.shown.get(id);
      if (!o) {
        o = { group: new T.Group(), asset: q.asset }; this.shown.set(id, o); this.scene.add(o.group);
        for (const far of [false, true]) this.model(q.asset, far ? 2 : this.detail()).then(g => { const m = g.scene.clone(); m.userData.far = far; m.traverse(x => { if (x.isMesh) x.castShadow = !far; }); o.group.add(m); }).catch(() => {});
      }
      const p = a?.get(id) || q, x = p.x + (q.x - p.x) * t, z = p.y + (q.y - p.y) * t, up = p.z + (q.z - p.z) * t, turn = Math.atan2(Math.sin(q.h - p.h), Math.cos(q.h - p.h));
      const flies = q.kind === 'observation_drone', air = Math.min(1, up / 3);
      o.group.position.set(x, this.ground(x, z) + up + (flies ? 0.06 * air * Math.sin(time * 2.1 + id) : 0), z);
      const v = Math.hypot(q.x - p.x, q.y - p.y);
      o.tilt = (o.tilt || 0) + ((flies ? Math.min(0.28, v * 0.03) : 0) - (o.tilt || 0)) * 0.1;
      o.group.rotation.order = 'YZX'; o.group.rotation.set(flies ? 0.03 * air * Math.sin(time * 1.3 + id) : 0, -(p.h + turn * t), -o.tilt);
      const far = o.group.position.distanceTo(camera.position) > FAR;
      for (const m of o.group.children) m.visible = m.userData.far === far;
    }
    for (const [id, o] of this.shown) if (!seen.has(id)) { this.scene.remove(o.group); this.shown.delete(id); }
  }
}
