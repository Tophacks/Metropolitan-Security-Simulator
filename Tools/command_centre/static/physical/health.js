// SPDX-License-Identifier: Apache-2.0
// Game health. Numbers are tuned for play and do not describe real injuries, weapons or medicine. Nobody dies: at zero a person is down
// until somebody helps or a second wind comes. The 0..1 injury scale adds up the way Physics/DamageModel.h does in the simulation core.
export const ZONES = ['head', 'torso', 'arms', 'legs'];
const SECOND_WIND = 40, SCAR = 0.35; // seconds; share of the health cap that a full injury takes away

export const healthy = () => ({ hp: 100, injury: { head: 0, torso: 0, arms: 0, legs: 0 }, stable: true, sinceHurt: 1e3, downFor: 0 });
/** The same rule as metro::physics::severity: nothing below the threshold, one at threshold + capacity. */
export const severity = (threshold, capacity, impulse) => Math.max(0, Math.min(1, (impulse - threshold) / capacity));
const worst = h => Math.max(...ZONES.map(z => h.injury[z]));
/** Most health a person can regain without treatment. */
export const cap = h => 100 * (1 - SCAR * worst(h));

export function hurt(h, amount, zone) {
  if (!(amount > 0) || !(zone in h.injury)) return;
  const was = h.hp; h.hp = Math.max(0, h.hp - amount * (zone === 'head' ? 1.3 : 1));
  const s = Math.min(1, amount / 60); h.injury[zone] = h.injury[zone] + s - h.injury[zone] * s;
  h.sinceHurt = 0; h.stable = false; if (h.hp === 0 && was > 0) h.downFor = 0;
}
/** Time passing: slow recovery up to the cap once things have been quiet for a while. Returns true when a second wind arrives. */
export function rest(h, dt, resting = false) {
  h.sinceHurt += dt;
  if (h.hp === 0) { h.downFor += dt; if (h.downFor >= SECOND_WIND) { h.hp = 12; h.sinceHurt = 0; return true; } return false; }
  if (h.sinceHurt > 6) h.hp = Math.min(Math.max(h.hp, cap(h)), h.hp + dt * (resting ? 2.5 : 0.8) * (h.stable ? 1.5 : 1));
  if (h.stable && h.sinceHurt > 6) for (const z of ZONES) h.injury[z] = Math.max(0, h.injury[z] - dt * (resting ? 0.012 : 0.004));
  return false;
}
/** First aid gets a person back on their feet and lets injuries start to heal. */
export function firstAid(h) { h.stable = true; h.hp = Math.max(h.hp, 35); h.downFor = 0; for (const z of ZONES) h.injury[z] *= 0.7; }
/** Care at a medical post, per second: complete recovery in well under a minute. */
export function care(h, dt) { h.stable = true; h.hp = Math.min(100, h.hp + 9 * dt); for (const z of ZONES) h.injury[z] = Math.max(0, h.injury[z] - 0.05 * dt); return h.hp >= 100 && worst(h) === 0; }

export const down = h => h.hp <= 0;
export const needsCare = h => h.hp < 60 || worst(h) > 0.3;
export const condition = h => h.hp <= 0 ? 'down' : h.hp < 25 ? 'critical' : h.hp < 60 || worst(h) > 0.45 ? 'injured' : h.hp < 90 || worst(h) > 0.12 ? 'bruised' : 'healthy';
/** What injuries do to a body: movement speed, whether sprinting is possible, strength of blows, and how much the person limps (0..1). */
export const effects = h => ({ speed: 1 - 0.45 * h.injury.legs - (h.hp < 25 ? 0.2 : 0), sprint: h.injury.legs < 0.35 && h.hp >= 25, power: 1 - 0.5 * h.injury.arms, limp: Math.max(severity(0.12, 0.4, h.injury.legs), h.hp > 0 && h.hp < 25 ? 0.7 : 0) });
