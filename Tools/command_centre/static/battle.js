// SPDX-License-Identifier: Apache-2.0
// People who take part in an engagement, as the observer shows them: what they carry, how low they go, how they pass from one
// place to the next, and where a camera sees most of it. Who is where and what they do comes from the simulation (`side`,
// `posture`, `act` and `arm` of a person).
export const BATTLE = -10000000; // the encounters of whole engagements have numbers from here downwards
const RIFLES = { carbine: ['patrol_rifle', 'rifle_corvane_r2'], rifle: ['precision_rifle', 'rifle_aldane_ranger'], shotgun: ['shotgun', 'shotgun_tarnfield_bulwark'], automatic: ['tactical_carbine', 'carbine_hexley_strand'] };
export const fights = p => p?.side !== undefined;

/** The equipment of somebody who has no locker at a station: the long weapon that they fight with. */
export function kitOf(p) {
  const long = fights(p) && !p.officer && RIFLES[p.arm];
  return long ? { category: long[0], equipment: [{ category: long[0], asset: long[1], socket: 'back', state: 'carried' }] } : null;
}
/** How low somebody goes: 'prowl' on the move, 'kneel' and 'duck' at one place, 'none' upright. */
export function lowness(p, v) {
  if (v > 0.25) return p.posture === 'crouch' && v < 3.6 ? 'prowl' : 'none';
  if (p.act === 'pinned' || p.act === 'shelter' || (p.act === 'reload' && p.posture === 'crouch')) return 'duck';
  return p.posture === 'crouch' || p.posture === 'kneel' ? 'kneel' : 'none';
}
/** One coordinate between the second and the third of four known places, without a jerk at either: whoever sets off gathers speed. */
export function glide([t0, x0], [t1, x1], [t2, x2], [t3, x3], t) {
  const long = t2 - t1;
  if (long <= 0) return x2;
  const slope = (a, b, ta, tb) => tb > ta ? (b - a) / (tb - ta) : 0;
  // The harmonic mean of the paces before and after a place: zero where somebody stops or turns back, so nobody goes past it.
  const both = (a, b) => a * b > 0 ? 2 * a * b / (a + b) : 0, mid = slope(x1, x2, t1, t2);
  const m1 = both(slope(x0, x1, t0, t1), mid), m2 = both(mid, slope(x2, x3, t2, t3));
  const u = (t - t1) / long, u2 = u * u, u3 = u2 * u;
  return (2 * u3 - 3 * u2 + 1) * x1 + (u3 - 2 * u2 + u) * long * m1 + (3 * u2 - 2 * u3) * x2 + (u3 - u2) * long * m2;
}
/**
 * Whom the camera accompanies: somebody who shoots or moves, with others around, and whom they face. It stays with them for some
 * seconds. `people` are { id, x, z, side, act }.
 */
export function focusOf(people, was, now) {
  const able = people.filter(p => !['down', 'gone', 'surrender'].includes(p.act));
  if (!able.length) return null;
  const foe = p => able.filter(q => q.side !== p.side).sort((a, b) => Math.hypot(a.x - p.x, a.z - p.z) - Math.hypot(b.x - p.x, b.z - p.z))[0];
  const old = was && now < was.until && able.find(p => p.id === was.id);
  if (old) return { ...was, who: old, foe: foe(old) };
  const worth = p => ({ fire: 5, run: 4, walk: 3, reload: 3, treat: 3, drag: 5, fall_back: 3, aim: 2 }[p.act] || 0) + Math.min(3, able.filter(q => q.side === p.side && q !== p && Math.hypot(q.x - p.x, q.z - p.z) < 9).length) + (p.side === 0 ? 1 : 0) - (p.id === was?.id ? 3 : 0) - Math.min(3, Math.hypot(p.x - (foe(p)?.x ?? p.x), p.z - (foe(p)?.z ?? p.z)) / 25);
  const who = able.reduce((a, b) => worth(b) > worth(a) ? b : a);
  return { id: who.id, who, foe: foe(who), until: now + 7000 };
}
