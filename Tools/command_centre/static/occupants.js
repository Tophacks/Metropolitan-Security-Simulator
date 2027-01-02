// SPDX-License-Identifier: Apache-2.0
// The people who sit in the vehicles of the city. The core says who is in which seat; they wear what they wear outside, and the animator of the
// training yard seats them: the driver has both hands on the wheel, and it turns with the front wheels.
import * as T from './vendor/three.min.js';
import { bonesOf } from './pose.js';

/** From the hips, where the model of a vehicle marks its driver, to the ground below somebody who sits like that. */
const BELOW = [-0.083, -0.56, 0], ROW = 0.88;
/** Where the feet of somebody in a seat would be, in the frame of the vehicle. `driver` is the marked place, or null without a mark. */
export function seatAt(seat, driver, long, heavy) {
  const d = driver || (heavy ? [long / 2 - 1.75, 1.12, -0.55] : [0.2, 0.52, -0.36]), side = seat % 2 ? 1 : -1, row = seat >> 1;
  return [d[0] + BELOW[0] - row * ROW, d[1] + BELOW[1], side * Math.abs(d[2]) + BELOW[2]];
}
/** Seats that can be seen through a window. Whoever rides in the back of an ambulance or a bus is there, but behind a wall or too many others. */
export const visibleSeat = (seat, heavy) => seat >= 0 && seat < (heavy ? 2 : 4);

export class Occupants {
  /** @param o {figure(id, p), modelOf(p), bodies, limit(), drop(a)} */
  constructor(o) { Object.assign(this, { o, cars: new Map(), count: 0, loading: 0 }); }
  /** `list` holds [distance, key, vehicle as drawn] of those close by, nearest first. */
  frame(list, dt) {
    const t = this.o.bodies.tools, most = this.o.limit(), seen = new Set(); this.count = 0;
    if (t) for (const [away, key, a] of list) {
      a.clear ??= glazed(a.object); if (!a.clear) continue;
      const all = (a.p?.aboard || []).filter(p => visibleSeat(p.seat, a.heavy)); if (!all.length || this.count + all.length > most) continue;
      seen.add(key); let c = this.cars.get(key); if (c && c.car !== a) { this.empty(key); c = null; } if (!c) this.cars.set(key, c = { car: a, people: new Map() });
      a.driverAt ??= socket(a.object);
      for (const p of all) { this.count++; this.seat(c, p, a, t, away, dt); }
      const here = new Set(all.map(p => p.key)); for (const [k, f] of c.people) if (!here.has(k)) this.leave(c, k, f);
    }
    for (const key of [...this.cars.keys()]) if (!seen.has(key)) this.empty(key);
  }
  seat(c, p, a, t, away, dt) {
    let f = c.people.get(p.key);
    if (!f) {
      if (this.loading > 2) return; c.people.set(p.key, f = { seat: p.seat }); this.loading++; const q = { ...p, person: true, officer: p.agency !== undefined, vehicle: a.p.vehicle }, id = this.o.modelOf(q);
      this.o.figure(id, q).then(v => { if (c.people.get(p.key) !== f) return this.o.drop(v); f.a = v; v.p = q; v.object.traverse(o => { if (o.isMesh) o.castShadow = false; }); c.car.object.add(v.object); v.object.visible = false; }).catch(() => c.people.delete(p.key)).finally(() => { this.loading--; });
      return;
    }
    if (!f.a) return; const rig = this.o.bodies.rig(f.a.id); if (!rig) return;
    if (!f.anim) { const bones = bonesOf(f.a); f.rig = rig; f.bones = t.library.names.map(n => bones[n]); if (f.bones.some(b => !b)) return; f.anim = new t.Animator(t.library, rig.scale * f.a.object.scale.y); f.late = 1; }
    f.late += dt; if (f.late < (away < 12 ? 0 : 0.1)) return; // hardly anything of it can be seen from further away
    const drives = p.seat === 0, steer = -(a.chassis?.steer || 0) / 0.56;
    f.anim.update({ mode: 'seated', modeT: 99, vehicle: drives ? 1 : null, steer, yaw: 0, vx: 0, vz: 0, stance: 'stand', grounded: true, limp: 0, landed: 99, impact: 0 }, Math.min(f.late, 0.2), { enter: 40, exit: 34 }); f.late = 0;
    const o = f.a.object; o.position.set(...seatAt(p.seat, a.driverAt, a.long, a.heavy)); o.rotation.y = 0; o.visible = true; t.apply(f, f.anim.out);
  }
  leave(c, k, f) { c.people.delete(k); if (f.a) { f.a.object.removeFromParent(); this.o.drop(f.a); } }
  empty(key) { const c = this.cars.get(key); if (!c) return; for (const [k, f] of [...c.people]) this.leave(c, k, f); this.cars.delete(key); }
  clear() { for (const k of [...this.cars.keys()]) this.empty(k); }
}
/** Whether one can look into it at all: a licensed model has windows that are painted on. */
function glazed(object) { let clear = false; object.traverse(o => { if (o.isMesh && [].concat(o.material).some(m => /car_glass/.test(m.name))) clear = true; }); return clear; }
function socket(object) { const o = object.getObjectByName('SOCKET_driver'); if (!o) return null; object.updateMatrixWorld(true); return object.worldToLocal(o.getWorldPosition(new T.Vector3())).toArray(); }
