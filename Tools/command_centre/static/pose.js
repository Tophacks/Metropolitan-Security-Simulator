// SPDX-License-Identifier: Apache-2.0
// Between two poses. Clips fade into each other in the mixer, but arms that are laid on a weapon, raised hands and bent knees are set directly
// each frame. This module remembers how a body stood when what it does changed, and lets it move from there into the new pose, so that nothing
// jumps. It also holds two postures that no clip has: walking hurt, and kneeling with raised hands. And it decides how often a figure is worth
// moving: what is far away or out of the picture costs little.
import * as T from './vendor/three.min.js';

const BONES = ['pelvis', 'spine_01', 'spine_02', 'neck_01', ...['l', 'r'].flatMap(s => ['upperarm_', 'lowerarm_', 'hand_', 'thigh_', 'calf_', 'foot_'].map(b => b + s))];
/** Seconds that a change takes: hands to a weapon are quick, going down on the knees is not. */
export const CHANGE = { quick: 0.22, usual: 0.32, slow: 0.6 };
const SLOW = new Set(['kneel', 'lie', 'sit', 'crouch', 'treat']);

export function bonesOf(a) {
  if (!a.bones) { a.bones = {}; a.object.traverse(o => { if (o.isBone) a.bones[o.name] = o; }); }
  return a.bones;
}
/** Call it last, when the pose of this frame is complete. `key` names what the body does; when it changes, the way over begins. */
export function settle(a, key, dt, kind = '') {
  const bones = a.settled ||= BONES.map(n => bonesOf(a)[n]).filter(Boolean), sunk = a.sunk || 0;
  a.shown ||= { q: bones.map(b => b.quaternion.clone()), y: sunk, key, kind };
  if (a.shown.key !== key) {
    a.over = { q: a.shown.q.map(q => q.clone()), y: a.shown.y, t: 0, long: SLOW.has(kind) || SLOW.has(a.shown.kind) ? CHANGE.slow : /reload|aim|low|one/.test(key) ? CHANGE.quick : CHANGE.usual };
    a.shown.key = key;
  }
  a.shown.kind = kind;
  if (a.over) {
    a.over.t += dt; const u = Math.min(1, a.over.t / a.over.long), w = u * u * (3 - 2 * u);
    if (u >= 1) a.over = null;
    else {
      a.held5 ||= new Map();
      bones.forEach((b, i) => { if (!a.held5.has(b)) a.held5.set(b, b.quaternion.clone()); b.quaternion.copy(blend.copy(a.over.q[i]).slerp(b.quaternion, w)); });
      const y = a.over.y + (sunk - a.over.y) * w; a.object.position.y += sunk - y; a.sunk = y;
    }
  }
  bones.forEach((b, i) => a.shown.q[i].copy(b.quaternion)); a.shown.y = a.sunk || 0;
}
const blend = new T.Quaternion();

/** A tool that changes its place on the body (from the holster into the hand, from the hands onto the back) travels there. */
export function carryOver(o, place) { place.attach(o); o.userData.way = 0; }
export function arrive(a, dt) {
  for (const o of a.worn?.values() || []) {
    const d = o.userData; if (d.way === undefined) continue;
    const before = d.way; d.way += Math.max(0, dt) / 0.24;
    if (d.way >= 1) { o.position.set(0, 0, 0); o.quaternion.identity(); o.scale.set(1, 1, 1); d.way = undefined; continue; }
    const ease = t => t * t * (3 - 2 * t), previous = ease(before);
    const k = (ease(d.way) - previous) / (1 - previous); o.position.multiplyScalar(1 - k); o.quaternion.slerp(REST, k); o.scale.lerp(ONE, k);
  }
}
const REST = new T.Quaternion(), ONE = new T.Vector3(1, 1, 1);

/** Extra bends in radians for [left thigh, left shin, right thigh, right shin, back], see `crouch` in observer.js. */
export const KNEEL = [0.12, 1.42, 0.12, 1.42, 0.06];
/** Whoever is hurt but still on their feet goes bent over and drags one leg. */
export const wounded = p => p.health !== undefined && p.health < 0.72 && !['lie', 'sit', 'hurt', 'kneel'].includes(p.doing);
export const limp = (a, t) => { const step = a.v > 0.25 ? Math.sin(t * 5.2) : 0; return [0.1 + 0.05 * step, 0.12, 0.02, 0.05 + 0.04 * step, 0.3]; };

// --- how often ------------------------------------------------------------------------------------------------------------------------------
const TIERS = [[28, 1], [60, 2], [110, 3], [Infinity, 5]], LONGEST = 0.12;
const ball = new T.Sphere(), M = new T.Matrix4();
export class Pace {
  constructor() { this.frustum = new T.Frustum(); this.n = 0; this.moved = this.rested = this.hidden = 0; }
  begin(camera) { this.n++; this.moved = this.rested = this.hidden = 0; camera.updateMatrixWorld(); this.frustum.setFromProjectionMatrix(M.multiplyMatrices(camera.projectionMatrix, camera.matrixWorldInverse)); }
  /** Whether any of it, or of its shadow, can be in the picture. */
  sees(x, y, z, r) { ball.center.set(x, y, z); ball.radius = r; return this.frustum.intersectsSphere(ball); }
  /** Seconds by which the figure has to be moved on in this frame, or 0 when its last pose will do. */
  step(a, seen, distance, dt, always) {
    a.owed = Math.min(0.3, (a.owed || 0) + dt);
    if (!seen && !always) { this.hidden++; return 0; }
    const every = always ? 1 : TIERS.find(([d]) => distance < d)[1];
    if (a.fresh !== false || (this.n + (a.turnOf ??= this.next = (this.next || 0) + 1)) % every === 0 || a.owed >= LONGEST) { a.fresh = false; const owed = a.owed; a.owed = 0; this.moved++; return Math.max(owed, 1e-6); }
    this.rested++; return 0;
  }
}
