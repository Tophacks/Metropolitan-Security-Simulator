// SPDX-License-Identifier: Apache-2.0
// Feet that stay where they are put, bodies that lean into what they do, and positions that change speed instead of jumping between speeds.
// The clips give the step; this moves it onto the ground that is really there. It works on the finished pose and never on the simulation.
import * as T from './vendor/three.min.js';

/** Metres per second at which the feet of a clip stand still on the ground when it plays at its own pace. */
export const SPEED = { walk: 1.29, run: 3.0 };
const V = Array.from({ length: 8 }, () => new T.Vector3()), Q1 = new T.Quaternion(), Q2 = new T.Quaternion(), Q3 = new T.Quaternion();

/** Smooth course through four known places in time. Without the outer two, or across a jump, it is a straight line. */
export function course(p0, p1, p2, p3, t) {
  const d = p2.v - p1.v, line = p1.v + d * t, h = p2.t - p1.t; if (h <= 0 || Math.abs(d) > 40 * Math.max(1, h)) return line;
  const slope = (a, b, c) => { if (!a || !c) return d / h; const l = (b.v - a.v) / Math.max(1e-6, b.t - a.t), r = (c.v - b.v) / Math.max(1e-6, c.t - b.t); return l * r <= 0 ? 0 : 2 * l * r / (l + r); }; // never beyond the places themselves
  const m1 = slope(p0, p1, p2) * h, m2 = slope(p1, p2, p3) * h, t2 = t * t, t3 = t2 * t;
  return (2 * t3 - 3 * t2 + 1) * p1.v + (t3 - 2 * t2 + t) * m1 + (3 * t2 - 2 * t3) * p2.v + (t3 - t2) * m2;
}

/** Turn a bone about an axis of the world. */
function turn(bone, q) { bone.getWorldQuaternion(Q2).premultiply(q); bone.quaternion.copy(bone.parent.getWorldQuaternion(Q3).invert().multiply(Q2)); bone.updateWorldMatrix(false, true); }
/** Bends hip and knee so that the ankle comes to `goal`. The knee keeps the direction it already has, and the foot its slope. */
function reach(thigh, calf, foot, goal) {
  const h = V[0].setFromMatrixPosition(thigh.matrixWorld), k = V[1].setFromMatrixPosition(calf.matrixWorld), f = V[2].setFromMatrixPosition(foot.matrixWorld), flat = foot.getWorldQuaternion(new T.Quaternion());
  const a = h.distanceTo(k), b = k.distanceTo(f), want = V[3].copy(goal).sub(h), long = Math.min(want.length(), (a + b) * 0.998), now = h.distanceTo(f);
  const knee = (d) => Math.acos(T.MathUtils.clamp((a * a + b * b - d * d) / (2 * a * b), -1, 1)), axis = V[4].copy(k).sub(h).cross(V[5].copy(f).sub(k)); if (axis.lengthSq() < 1e-7) return;
  axis.normalize(); turn(calf, Q1.setFromAxisAngle(axis, knee(now) - knee(long)));
  f.setFromMatrixPosition(foot.matrixWorld); turn(thigh, Q1.setFromUnitVectors(V[5].copy(f).sub(h).normalize(), want.normalize()));
  foot.quaternion.copy(foot.parent.getWorldQuaternion(Q3).invert().multiply(flat)); foot.updateWorldMatrix(false, true);
}
const SOLE = 0.0245; // height of the ball of the foot above the ground
/** Holds the ball of each foot where it came down until it lifts again, and lifts or lowers the foot to kerbs, steps and slopes. The heel is free. */
export function plant(a, dt, ground) {
  const b = a.bones; if (!b?.ball_l || !b.thigh_l) return;
  const size = a.object.scale.y, base = a.floor; a.object.updateWorldMatrix(true, true); a.feet ||= { l: { w: 0 }, r: { w: 0 } };
  for (const s of ['l', 'r']) {
    const F = a.feet[s], foot = b['foot_' + s], at = V[6].setFromMatrixPosition(b['ball_' + s].matrixWorld), lift = at.y - base - SOLE * size, still = !(a.v > 0.25), low = lift < (still ? 0.05 : F.on ? 0.028 : 0.018) * size; // who stands, stands on both feet
    let off = F.on ? Math.hypot(F.x - at.x, F.z - at.z) : 0;
    if (F.on && (!low || off > 0.22)) F.on = false; // a foot that has been left too far behind is let go
    else if (!F.on && low && F.w < 0.4) { F.on = true; F.x = at.x; F.z = at.z; F.rise = T.MathUtils.clamp(ground(at.x, at.z) - base, -0.22, 0.28); }
    F.w = T.MathUtils.clamp(F.w + (F.on ? dt * 14 : -dt * 7), 0, 1); if (F.w === 0 || F.x === undefined) continue;
    if (F.on) { F.dx = F.x - at.x; F.dz = F.z - at.z; F.down = still ? lift : 0; } // once it lifts, what was left over fades while the leg swings
    const w = F.w * F.w * (3 - 2 * F.w); at.setFromMatrixPosition(foot.matrixWorld); reach(b['thigh_' + s], b['calf_' + s], foot, V[7].set(at.x + F.dx * w, at.y + (F.rise - F.down) * w, at.z + F.dz * w));
  }
}
/** The body goes with its movement: forward when it sets off, back when it stops, into a turn, and the eyes go where the way leads. */
export function carry(a, dt) {
  const b = a.bones; if (!b?.spine_01) return;
  const k = Math.min(1, dt * 5), gain = dt > 0 ? T.MathUtils.clamp(((a.v || 0) - (a.v1 ?? a.v ?? 0)) / dt, -4, 4) : 0, spin = dt > 0 ? T.MathUtils.clamp(Math.atan2(Math.sin(a.yaw - (a.yaw1 ?? a.yaw)), Math.cos(a.yaw - (a.yaw1 ?? a.yaw))) / dt, -3, 3) : 0; a.v1 = a.v; a.yaw1 = a.yaw;
  a.sway ||= { pitch: 0, roll: 0, look: 0 }; const w = a.sway; w.pitch += (gain * 0.045 + (a.v > 2.6 ? 0.09 : 0) - w.pitch) * k; w.roll += (spin * Math.min(2.5, a.v || 0) * 0.05 - w.roll) * k; w.look += (spin * 0.16 - w.look) * k;
  const yaw = a.yaw, side = V[0].set(Math.sin(yaw), 0, Math.cos(yaw)), front = V[1].set(Math.cos(yaw), 0, -Math.sin(yaw)); // right hand side and forward
  if (Math.abs(w.pitch) + Math.abs(w.roll) > 0.004) { b.spine_01.updateWorldMatrix(true, false); turn(b.spine_01, Q1.setFromAxisAngle(side, -w.pitch)); turn(b.spine_01, Q1.setFromAxisAngle(front, -w.roll)); }
  if (Math.abs(w.look) > 0.01 && b.neck_01) { b.neck_01.updateWorldMatrix(true, false); turn(b.neck_01, Q1.setFromAxisAngle(V[2].set(0, 1, 0), T.MathUtils.clamp(w.look, -0.5, 0.5))); }
}
