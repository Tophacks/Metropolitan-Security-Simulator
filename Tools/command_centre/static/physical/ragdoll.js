// SPDX-License-Identifier: Apache-2.0
// Limbs of people who have lost their footing. This is local physics: a second world that belongs to the viewer, seeded from what is on the
// screen. The simulation knows only that somebody is down, where, and with which push. Two viewers may see different limbs and still agree
// on everything that counts.
import { Physics, TICK, LIMB } from './physics.js';
import { mul, turn } from './pose.js';

const SLACK = 40; // ticks after which the joints no longer resist, so that no arm stays up in the air
const DEG = Math.PI / 180, ELBOW = [Math.cos(52 * DEG), Math.sin(52 * DEG)]; // the elbow's axis is square to an arm built 52 degrees below horizontal
/** bone, radius, end of the capsule as [bone, tail?], joint: a hinge (about the character's side axis unless given) or a cone with twist, in degrees. */
const PARTS = [
  ['pelvis', 0.115, 'spine_02'], ['spine_03', 0.12, 'neck_01', { parent: 'pelvis', cone: 28, twist: 24, from: 'spine_01' }], ['head', 0.095, null, { parent: 'spine_03', cone: 38, twist: 40, from: 'neck_01' }],
  ...['l', 'r'].flatMap(s => [['upperarm_' + s, 0.05, 'lowerarm_' + s, { parent: 'spine_03', cone: 80, twist: 50 }], ['lowerarm_' + s, 0.042, 'hand_' + s, { parent: 'upperarm_' + s, hinge: [-135, 2], axis: [0, s === 'l' ? ELBOW[0] : -ELBOW[0], -ELBOW[1]] }], ['thigh_' + s, 0.075, 'calf_' + s, { parent: 'pelvis', cone: 62, twist: 22 }], ['calf_' + s, 0.055, 'foot_' + s, { parent: 'thigh_' + s, hinge: [-2, 140] }]]),
];
const conj = q => [-q[0], -q[1], -q[2], q[3]], times = (a, b) => { const o = [0, 0, 0, 1]; mul(a, 0, b, 0, o, 0); return o; }, about = yaw => [0, Math.sin(yaw / 2), 0, Math.cos(yaw / 2)];

export class LocalPhysics {
  constructor(J, solids, limit = 12) { this.world = new Physics(J, solids, { maxBodies: 4096 }); this.limit = limit; this.dolls = new Set(); this.owed = 0; }
  /** Height of static ground and its normal, for feet. */
  surface(x, y, z) { const w = this.world, h = y + 0.55 - w.ray(x, y + 0.55, z, 0, -1, 0, 1.2); if (h === -Infinity) return null; const e = 0.06, hx = w.ground(x + e, y + 0.55, z, 1.2, h), hz = w.ground(x, y + 0.55, z + e, 1.2, h); let nx = -(hx - h) / e, nz = -(hz - h) / e; if (Math.hypot(nx, nz) > 0.8) nx = nz = 0; const n = Math.hypot(nx, 1, nz); return [h, nx / n, 1 / n, nz / n]; }
  /** Returns null when too many are active; the viewer then plays a clip instead. */
  add(body, at, velocity) { if (this.dolls.size >= this.limit) return null; const d = new Ragdoll(this, body, at, velocity); this.dolls.add(d); return d; }
  advance(dt) { if (!this.dolls.size) { this.owed = 0; return; } this.owed = Math.min(0.1, this.owed + dt); while (this.owed >= TICK) { for (const d of this.dolls) d.hold(); this.world.step(); this.owed -= TICK; } }
  free() { for (const d of [...this.dolls]) d.free(); this.world.free(); }
}

export class Ragdoll {
  /** @param body a solved Body @param at {x, y, z, yaw} of the character @param velocity of the whole person */
  constructor(local, body, at, velocity) {
    this.local = local; this.body = body; this.yaw = at.yaw; this.q0 = about(at.yaw); this.target = { x: at.x, z: at.z }; this.parts = []; this.joints = []; this.slack = []; this.age = 0;
    const w = local.world, { J } = w, { lib, head, tail, scale } = body, byName = {};
    for (const [name, r0, to, joint] of PARTS) {
      const i = lib.at[name], a = head[i], b = to ? head[lib.at[to]] : tail[i], r = r0 * scale, d = [b[0] - a[0], b[1] - a[1], b[2] - a[2]], n = Math.hypot(...d), g = times(this.q0, body.g.slice(i * 4, i * 4 + 4)), p = turn(this.q0, 0, ...body.point(i));
      // The body's own frame is the bone's: position at the joint, rotation equal to the bone's, so reading it back needs no conversion.
      w.v.Set(d[0] / n, d[1] / n, d[2] / n); w.v2.Set(0, 1, 0); const lay = J.Quat.prototype.sFromTo(w.v2, w.v); w.v.Set(d[0] / 2, d[1] / 2, d[2] / 2);
      const settings = new J.RotatedTranslatedShapeSettings(w.v, lay, new J.CapsuleShapeSettings(Math.max(0.01, n / 2 - r * 0.6), r)), shape = settings.Create().Get(); w.q.Set(...g);
      const made = w.body(shape, at.x + p[0], at.y + p[1], at.z + p[2], J.EMotionType_Dynamic, LIMB, s => { s.mFriction = 0.7; s.mLinearDamping = 0.1; s.mAngularDamping = 1.2; s.mMaxAngularVelocity = 14; }); w.v.Set(...velocity); w.bodies.SetLinearVelocity(made.GetID(), w.v);
      byName[name] = { body: made, g, i }; this.parts.push([i, made]);
      if (joint) {
        const parent = byName[joint.parent], at0 = lib.at[joint.from || name], spot = turn(this.q0, 0, ...body.point(at0)), axis = d.map(x => x / n), dir = (q, v) => turn(q, 0, ...v), set = v => { w.v.Set(...v); return w.v; }; w.r.Set(at.x + spot[0], at.y + spot[1], at.z + spot[2]); let s;
        if (joint.hinge) { s = new J.HingeConstraintSettings(); s.mPoint1 = w.r; s.mPoint2 = w.r; s.mHingeAxis1 = set(dir(parent.g, joint.axis || [0, 0, -1])); s.mHingeAxis2 = set(dir(g, joint.axis || [0, 0, -1])); s.mNormalAxis1 = set(dir(parent.g, [1, 0, 0])); s.mNormalAxis2 = set(dir(g, [1, 0, 0])); s.mLimitsMin = joint.hinge[0] * DEG; s.mLimitsMax = joint.hinge[1] * DEG; s.mMaxFrictionTorque = 3; }
        else {
          // The cone is centred on the direction the bone had in the build pose, so limits do not depend on the pose at the moment of the fall.
          const flat = Math.hypot(axis[0], axis[1]), plane = [axis[1] / flat, -axis[0] / flat, 0]; s = new J.SwingTwistConstraintSettings(); s.mPosition1 = w.r; s.mPosition2 = w.r; s.mTwistAxis1 = set(dir(parent.g, axis)); s.mTwistAxis2 = set(dir(g, axis)); s.mPlaneAxis1 = set(dir(parent.g, plane)); s.mPlaneAxis2 = set(dir(g, plane));
          s.mNormalHalfConeAngle = s.mPlaneHalfConeAngle = joint.cone * DEG; s.mTwistMinAngle = -joint.twist * DEG; s.mTwistMaxAngle = joint.twist * DEG; s.mMaxFrictionTorque = 6;
        }
        const c = s.Create(parent.body, made); c.AddRef(); J.destroy(s); w.system.AddConstraint(c); this.joints.push(c); this.slack.push(J.castObject(c, joint.hinge ? J.HingeConstraint : J.SwingTwistConstraint));
      }
    }
  }
  /** Limbs are free, but the person as a whole stays with the authoritative position. */
  hold() { if (++this.age === SLACK) for (const c of this.slack) c.SetMaxFrictionTorque(0.4); const w = this.local.world, b = this.parts[0][1], p = b.GetPosition(), dx = this.target.x - p.GetX(), dz = this.target.z - p.GetZ(), d = Math.hypot(dx, dz); if (d < 0.18) return; const v = b.GetLinearVelocity(), k = Math.min(1, (d - 0.18) * 2.5); w.v.Set(v.GetX() * (1 - 0.1 * k) + dx / d * k * 0.9, v.GetY(), v.GetZ() * (1 - 0.1 * k) + dz / d * k * 0.9); w.bodies.SetLinearVelocity(b.GetID(), w.v); }
  /** Write the limbs into a pose for a character standing at `at`. Bones without a limb of their own share the bend of their neighbours. */
  read(pose, at) {
    const { body } = this, { lib } = body, inv = conj(about(at.yaw)), g = {}, n = lib.count * 4;
    for (const [i, b] of this.parts) { const q = b.GetRotation(); g[i] = times(inv, [q.GetX(), q.GetY(), q.GetZ(), q.GetW()]); }
    const A = lib.at, half = (a, b, u) => { const s = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0 ? -u : u, o = a.map((x, k) => x * (1 - u) + b[k] * s), l = Math.hypot(...o); return o.map(x => x / l); };
    g[A.root] = [0, 0, 0, 1]; g[A.spine_01] = half(g[A.pelvis], g[A.spine_03], 0.35); g[A.spine_02] = half(g[A.pelvis], g[A.spine_03], 0.7); g[A.neck_01] = half(g[A.spine_03], g[A.head], 0.5);
    for (let i = 0; i < lib.count; i++) { const p = lib.parent[i], own = g[i] ||= p < 0 ? [0, 0, 0, 1] : g[p]; pose.set(p < 0 ? own : times(conj(g[p]), own), i * 4); }
    const p = this.parts[0][1].GetPosition(), v = turn(inv, 0, p.GetX() - at.x, p.GetY() - at.y, p.GetZ() - at.z), h = body.head[A.pelvis]; for (let k = 0; k < 3; k++) pose[n + k] = (v[k] - h[k]) / body.scale;
    return pose;
  }
  /** Which way is the chest pointing, and in which direction does the head lie? Used to choose how to get up. */
  lying() { const [, chest] = this.parts[1], q = chest.GetRotation(), a = [q.GetX(), q.GetY(), q.GetZ(), q.GetW()], front = turn(a, 0, 1, 0, 0), up = turn(a, 0, 0, 1, 0), back = front[1] > 0; return { clip: back ? 'rise_back' : 'rise_front', yaw: back ? Math.atan2(up[2], -up[0]) : Math.atan2(-up[2], up[0]) }; }
  free() { const w = this.local.world; for (const c of this.joints) w.system.RemoveConstraint(c), c.Release(); for (const [, b] of this.parts) w.removeBody(b); this.local.dolls.delete(this); }
}
