// What the Tactical camera draws on the ground: who watches which way with a weapon in the hand, as the simulation has them stand.
import * as T from './vendor/three.min.js';

const REACH = 11, HALF = 0.32;
const OFFICER = 0x6fb7ff, OTHER = 0xffa25e;
/** A wedge that fades out with the distance, lying flat with its point at the origin and open towards +x. */
function wedge() {
  const g = new T.BufferGeometry(), at = [0, 0, 0], colour = [1, 1, 1, 0.42], index = [], n = 12;
  for (let i = 0; i <= n; i++) { const s = HALF * (2 * i / n - 1); at.push(Math.cos(s) * REACH, 0, Math.sin(s) * REACH); colour.push(1, 1, 1, 0); if (i) index.push(0, i + 1, i); }
  g.setAttribute('position', new T.Float32BufferAttribute(at, 3)); g.setAttribute('color', new T.Float32BufferAttribute(colour, 4)); g.setIndex(index);
  return g;
}
export class Angles {
  constructor(scene) { this.scene = scene; this.shape = wedge(); this.ring = new T.RingGeometry(0.42, 0.52, 28).rotateX(-Math.PI / 2); this.marks = new Map(); }
  frame(on, actors, dt) {
    const seen = new Set();
    if (on) for (const [k, a] of actors) {
      if (!a.person || !a.p || !(a.p.drawn || a.p.holds === 'sidearm')) continue;
      seen.add(k);
      let m = this.marks.get(k);
      if (!m) {
        const colour = a.p.officer ? OFFICER : OTHER, paint = o => new T.MeshBasicMaterial({ color: colour, transparent: true, depthWrite: false, side: T.DoubleSide, ...o });
        m = new T.Group(); m.add(new T.Mesh(this.shape, paint({ vertexColors: true, opacity: 0 })), new T.Mesh(this.ring, paint({ opacity: 0 }))); m.shown = 0;
        this.scene.add(m); this.marks.set(k, m);
      }
      m.position.set(a.object.position.x, a.floor + 0.09, a.object.position.z); m.rotation.y = a.yaw;
    }
    for (const [k, m] of this.marks) {
      m.shown = Math.max(0, Math.min(1, m.shown + (seen.has(k) ? 3 : -3) * dt));
      m.children[0].material.opacity = m.shown; m.children[1].material.opacity = 0.85 * m.shown;
      if (!m.shown && !seen.has(k)) { this.scene.remove(m); m.children.forEach(o => o.material.dispose()); this.marks.delete(k); }
    }
  }
}
