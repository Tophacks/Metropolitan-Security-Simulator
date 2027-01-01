// SPDX-License-Identifier: Apache-2.0
// How people hold a weapon. The weapon is placed in front of the body first, by its kind and by what the person does; then both arms are
// bent so that the hands close exactly on it. The recorded clips give the shape of the fingers and how the second hand lies on the first.
// Which weapon it is, and whether it is drawn, comes from the core.
import * as T from './vendor/three.min.js';
import { carryOver } from './pose.js';

export const LONG = new Set(['patrol_rifle', 'tactical_carbine', 'precision_rifle', 'shotgun', 'less_lethal_launcher']);
const FINGER = /^(index|middle|ring|pinky|thumb)_/, UP = new T.Vector3(0, 1, 0), RAD = Math.PI / 180;
/** What keeps the right hand busy, so that a long weapon hangs on the back and a pistol stays in the holster. */
const BUSY = new Set(['strike', 'shove', 'work', 'treat', 'radio', 'fall', 'lie', 'hurt', 'sit', 'dodge', 'stagger', 'rise_front', 'rise_back', 'talk', 'shield']);
const BUSY_WITH = new Set(['escort', 'treat', 'carry', 'drag', 'operate', 'handcuff', 'struggle', 'work', 'examine', 'record', 'direct', 'radio', 'talk', 'held', 'surrender', 'lie', 'sit', 'hurt', 'strike', 'shove', 'stagger']);

/** Hands that hold a wound, a patient or somebody else do not hold a weapon ready. */
const DOWN = new Set(['lie', 'sit', 'hurt', 'held', 'surrender', 'treat', 'carry', 'drag', 'operate', 'handcuff', 'struggle']);

/**
 * Where the grip is, from the middle of the shoulders (long weapons, whose stock lies at the shoulder, from the right one): forward, up and
 * to the right in metres; then how far the muzzle points down and to the left, in degrees.
 */
export const HOLDS = {
  pistol: { aim: [0.58, 0.14, 0.02, 0, 0], low: [0.42, -0.17, 0.02, 38, 0], walk: [0.47, 0.02, 0.02, 16, 0], run: [0.25, -0.13, 0.06, 48, 12], reload: [0.27, -0.01, 0.07, -22, 10], one: [0.50, 0.10, 0.13, 0, 0], side: [0.10, -0.50, 0.24, 78, 0] },
  long: { aim: [0.03, 0.04, -0.05, 0, 0], low: [0.03, 0.00, -0.04, 38, 6], walk: [0.03, 0.00, -0.04, 24, 6], run: [0.04, -0.06, -0.02, 42, 34], reload: [0.03, 0.00, -0.04, -8, 8] },
};

/** The way of holding that fits what somebody does, or null when the arms do something else. `clip` is a movement that answers a moment. */
export function wayOf(p, a, clip, ducking = false) {
  if (a.inHand === 'long' && !p.officer) return BUSY.has(clip) && clip !== 'aim' ? a.once?.why === 'reload' ? 'reload' : null : clip === 'aim' || (p.doing === 'threaten' && !(a.v > 0.25)) ? 'aim' : a.v > 2.6 ? 'run' : a.v > 0.25 ? 'walk' : 'low'; // of a group that fights
  if (p.doing === 'threaten' && p.holds === 'sidearm') return clip === 'aim' ? 'aim' : BUSY.has(clip) ? null : 'one';
  if (p.doing === 'hold' && p.holds === 'sidearm') return BUSY.has(clip) ? null : 'side';
  if (!a.inHand || DOWN.has(p.doing)) return null;
  if (p.doing === 'lead') return a.inHand === 'pistol' ? 'one' : null;
  if (clip === 'aim') return 'aim';
  if (clip === 'ready') return 'low';
  if (clip === 'work' && a.once?.why === 'reload') return 'reload';
  if (BUSY.has(clip)) return null;
  if (a.v > 2.6) return 'run';
  if (a.v > 0.25) return 'walk';
  return ['defend', 'overwatch', 'cover'].includes(p.doing) && p.drawn && !ducking ? 'aim' : 'low';
}

/** How far each joint of a finger bends around a grip, in degrees beyond the open hand. */
const CLOSED = { index: [48, 69, 22], middle: [58, 70, 12], ring: [60, 64, 22], pinky: [54, 50, 26], thumb: [0, 18, 24], trigger: [12, 26, 8] };
/** The second hand under the fore-end of a long weapon: its place across the barrel in metres and how far it is rolled from the clip, in degrees. */
export const CRADLE = { y: 0.006, z: 0, roll: 220 };
/** How far the chest turns away behind a long weapon, in degrees. */
const BLADED = 28;
/** Which of the issued weapons is in the hand; the others hang at the belt or on the back. One hand never holds two. */
export function armed(p, a, clip) {
  if (!p.officer) return p.holds !== 'sidearm' ? null : [...a.worn?.values() || []].some(o => LONG.has(o.userData.category)) ? 'long' : 'pistol';
  if (clip === 'present') return 'device';
  const free = !BUSY_WITH.has(p.doing) && (!BUSY.has(clip) || a.once?.why === 'reload'), items = [...a.worn?.values() || []].map(o => o.userData);
  if (p.drawn) return LONG.has(p.weapon) && items.some(i => i.category === p.weapon) ? 'long' : items.some(i => i.category === 'service_pistol') ? 'pistol' : null;
  return free && p.doing !== 'lead' && items.some(i => LONG.has(i.category) && i.socket === 'hand_r') ? 'long' : null;
}

/** Puts every issued weapon where it belongs: in the hand, in the holster or on the back. */
export function stow(a, p, clip) {
  a.inHand = armed(p, a, clip); a.weapon = null; let used = false;
  for (const o of a.worn?.values() || []) {
    const { category, socket } = o.userData, long = LONG.has(category), kind = long ? 'long' : category === 'service_pistol' ? 'pistol' : category === 'conducted_energy_device' ? 'device' : null;
    if (!kind) continue;
    const held = !used && kind === a.inHand && (!long || !p.drawn || category === p.weapon);
    if (held) { used = true; a.weapon = o; }
    const place = a.object.getObjectByName('SOCKET_' + (held ? 'hand_r' : socket !== 'hand_r' ? socket : long ? 'back' : kind === 'device' ? 'hip_l' : 'hip_r'));
    if (place && o.parent !== place) if (a.shown) carryOver(o, place); else place.add(o); // whoever comes into view holds it already
  }
}
/** The movement of the whole body on which the grip is laid. The clip for long weapons has the second hand far ahead of a pistol. */
export const basis = (a, name) => a.inHand === 'pistol' && ['aim', 'ready', 'idle', 'guard'].includes(name) ? 'present' : a.inHand === 'long' && ['idle', 'guard'].includes(name) ? 'ready' : name;

const v = () => new T.Vector3(), q = () => new T.Quaternion(), m = () => new T.Matrix4();
const X = { s: v(), e: v(), h: v(), t: v(), d: v(), n: v(), k: v(), o: v(), c: v(), f: v(), r: v(), one: new T.Vector3(1, 1, 1), qa: q(), qb: q(), qc: q(), qw: q(), qy: q(), W: m(), L: m(), H: m(), I: m() };
/** Once for each clip: how the left hand lies against the right one, and how the fingers bend. */
const lore = new Map();
function learn(a, clip) {
  if (lore.has(clip)) return lore.get(clip);
  const act = a.act[clip]; if (!act) return null;
  const body = T.cloneSkinned(a.object), mixer = new T.AnimationMixer(body); body.position.set(0, 0, 0); body.rotation.set(0, 0, 0);
  mixer.clipAction(act.getClip()).play(); mixer.update(0); body.updateMatrixWorld(true);
  const r = body.getObjectByName('SOCKET_hand_r'), l = body.getObjectByName('SOCKET_hand_l'), fingers = new Map();
  if (!r || !l) return null;
  body.traverse(o => { if (o.isBone && FINGER.test(o.name)) fingers.set(o.name, o.quaternion.clone()); });
  // The clips leave the hands open. The fingers close around the grip; the one at the trigger lies nearly straight along the frame.
  for (const [name, open] of fingers) {
    const [finger, joint, side] = name.split('_'), bend = CLOSED[finger === 'index' && side === 'r' ? 'trigger' : finger][joint - 1];
    open.multiply(new T.Quaternion().setFromAxisAngle(new T.Vector3(1, 0, 0), (side === 'l' ? bend : -bend) * RAD));
  }
  const known = { left: r.matrixWorld.clone().invert().multiply(l.matrixWorld), fingers }; lore.set(clip, known);
  return known;
}
const turnTo = (a, bone, world, w) => { // set a bone's direction in the world, by the share `w`
  if (!a.held5.has(bone)) a.held5.set(bone, bone.quaternion.clone());
  bone.quaternion.slerp(bone.parent.getWorldQuaternion(X.qa).invert().multiply(world), w); bone.updateMatrixWorld(true);
};
/** Bends one arm so that the socket of its hand comes to lie in the frame W. The elbow points down and outward. */
function reach(a, side, W, w) {
  const B = a.bones, up = B['upperarm_' + side], low = B['lowerarm_' + side], hand = B['hand_' + side], socket = a.sockets[side];
  X.H.copy(W).multiply(X.I.copy(socket.matrix).invert()); // the hand, whose child the socket is
  X.H.decompose(X.t, X.qw, X.k);
  X.s.setFromMatrixPosition(up.matrixWorld); X.e.setFromMatrixPosition(low.matrixWorld); X.h.setFromMatrixPosition(hand.matrixWorld);
  const l1 = X.s.distanceTo(X.e), l2 = X.e.distanceTo(X.h), far = Math.min(X.s.distanceTo(X.t), (l1 + l2) * 0.985);
  X.d.copy(X.t).sub(X.s).normalize(); X.t.copy(X.s).addScaledVector(X.d, far);
  const along = (l1 * l1 - l2 * l2 + far * far) / (2 * far), out = Math.sqrt(Math.max(0, l1 * l1 - along * along));
  X.n.copy(UP).negate().addScaledVector(X.r, side === 'r' ? 0.45 : -0.45); X.n.addScaledVector(X.d, -X.n.dot(X.d)).normalize();
  X.k.copy(X.s).addScaledVector(X.d, along).addScaledVector(X.n, out); // the elbow
  const swing = (bone, from, to) => { X.qc.setFromUnitVectors(from.normalize(), to.normalize()).multiply(bone.getWorldQuaternion(X.qb)); turnTo(a, bone, X.qc, w); };
  swing(up, X.o.copy(X.e).sub(X.s), X.f.copy(X.k).sub(X.s));
  X.e.setFromMatrixPosition(low.matrixWorld); X.h.setFromMatrixPosition(hand.matrixWorld);
  swing(low, X.o.copy(X.h).sub(X.e), X.f.copy(X.t).sub(X.e));
  turnTo(a, hand, X.qw, w);
}
/**
 * Legs that go where the person goes while chest and weapon stay on the target. `way` is the angle between the two, in radians: the hips
 * turn into it, and beyond a right angle the person steps backwards. Call `astride` before the clips move and `stepAside` after them.
 */
export const astride = way => { const back = Math.abs(way) > 1.75; return { back, turn: Math.max(-1.1, Math.min(1.1, back ? way - Math.sign(way) * Math.PI : way)) }; };
export function stepAside(a, turn) {
  if (Math.abs(turn) < 0.02) return;
  a.held5 ||= new Map();
  if (!a.bones) { a.bones = {}; a.object.traverse(o => { if (o.isBone) a.bones[o.name] = o; }); }
  if (!a.bones.pelvis || !a.bones.spine_01) return;
  a.object.updateMatrixWorld(true);
  for (const [bone, angle] of [[a.bones.pelvis, -turn], [a.bones.spine_01, turn]]) turnTo(a, bone, X.qc.setFromAxisAngle(UP, angle).multiply(bone.getWorldQuaternion(X.qb)), 1);
}
/** Undoes the last grip before the clips move the body again: they do not write bones that stand still in them. */
export function release(a) { if (a.held5) { for (const [b, r] of a.held5) b.quaternion.copy(r); a.held5.clear(); } }

/** Lays the hands on the weapon. Call it last, when legs and back have their pose. Returns the way of holding. */
export function grip(a, p, dt, clip, ducking) {
  const way = wayOf(p, a, clip, ducking), long = a.inHand === 'long';
  a.grasp ||= { w: 0, at: null }; const g = a.grasp;
  if (!way) { g.w = 0; g.at = null; return null; }
  a.held5 ||= new Map();
  if (!a.bones) { a.bones = {}; a.object.traverse(o => { if (o.isBone) a.bones[o.name] = o; }); }
  if (!a.sockets) { a.sockets = { l: a.object.getObjectByName('SOCKET_hand_l'), r: a.object.getObjectByName('SOCKET_hand_r') }; for (const s of Object.values(a.sockets)) s?.updateMatrix(); }
  const known = learn(a, long ? 'aim' : 'present');
  if (!known || !a.sockets.l || !a.sockets.r || !a.bones.upperarm_r) return null;
  const goal = HOLDS[long ? 'long' : 'pistol'][way], k = Math.min(1, dt * 9);
  g.w = dt > 0 ? Math.min(1, g.w + dt * 5) : g.w || 1; // while time stands still there is no movement to wait for
  g.at = g.at ? g.at.map((x, i) => x + (goal[i] - x) * k) : [...goal];
  let [ahead, high, right, down, left] = g.at;

  a.object.updateMatrixWorld(true);
  const turn = a.object.getWorldQuaternion(X.qy); X.f.set(1, 0, 0).applyQuaternion(turn); X.r.set(0, 0, 1).applyQuaternion(turn);
  if (long && a.bones.spine_02) { // the left shoulder comes forward, so that the second hand reaches the fore-end; the head stays on the target
    const twist = (bone, deg) => bone && turnTo(a, bone, X.qc.setFromAxisAngle(UP, deg * RAD).multiply(bone.getWorldQuaternion(X.qb)), 1);
    twist(a.bones.spine_02, -BLADED * g.w); twist(a.bones.neck_01, BLADED * g.w);
  }
  X.c.setFromMatrixPosition(a.bones.upperarm_r.matrixWorld);
  if (!long) X.c.add(X.s.setFromMatrixPosition(a.bones.upperarm_l.matrixWorld)).multiplyScalar(0.5);
  // The barrel is +X of the weapon and its top +Y; the turn is first to the side, then down.
  const aim = X.qc.copy(turn).multiply(X.qa.setFromAxisAngle(UP, left * RAD)).multiply(X.qb.setFromAxisAngle(X.o.set(0, 0, 1), -down * RAD));
  X.o.copy(X.c).addScaledVector(X.f, ahead).addScaledVector(UP, high).addScaledVector(X.r, right);
  if (long) X.o.addScaledVector(X.k.set(1, 0, 0).applyQuaternion(aim), a.weapon?.userData.stock ?? 0.26); // the stock stays at the shoulder, the grip is ahead of it
  const face = X.W.compose(X.o, aim, X.one).clone(), ahead_ = X.f.clone();
  reach(a, 'r', face, g.w);
  if (way !== 'one' && way !== 'side') {
    const L = X.L.copy(face);
    if (long) L.multiply(X.I.makeTranslation(a.weapon?.userData.support ?? 0.25, CRADLE.y, CRADLE.z)).multiply(X.I.makeRotationX(CRADLE.roll * RAD)).multiply(X.I.extractRotation(known.left)); // from below, palm up
    else L.multiply(known.left);
    if (way === 'reload') { // the free hand goes to the belt for a new magazine and comes back with it
      const u = Math.sin(Math.PI * Math.min(1, Math.max(0, 1 - (a.once?.left ?? 0) / 3))) ** 2;
      L.premultiply(X.I.makeTranslation(-0.16 * u * ahead_.x - 0.2 * u * X.r.x, -0.38 * u, -0.16 * u * ahead_.z - 0.2 * u * X.r.z));
    }
    reach(a, 'l', L.clone(), g.w);
  }
  for (const [name, r] of known.fingers) if (name.endsWith('_r') || (way !== 'one' && way !== 'side')) { const b = a.bones[name]; if (b) { if (!a.held5.has(b)) a.held5.set(b, b.quaternion.clone()); b.quaternion.slerp(r, g.w); } }
  return way;
}
/** Length of the stock and the place for the second hand, from the shape of the weapon. */
export function measure(holder, shape) {
  const box = new T.Box3().setFromObject(shape); if (box.isEmpty()) return;
  holder.userData.stock = Math.min(0.38, -box.min.x); holder.userData.support = Math.min(0.3, Math.max(0.2, 0.2 + (box.max.x - 0.334) * 0.3));
}
