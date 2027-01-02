// SPDX-License-Identifier: Apache-2.0
// Fictional stage combat. Moves are arcade abstractions: broad swings, a shove, a guard, and an invented "pulse" that only knocks people
// over. Ranges, timings and damage are game numbers and nothing here is based on real technique or equipment.
import * as H from './health.js';

/** Times in ticks (60 per second), reach in metres, arc as the cosine of the half angle. */
export const MOVES = {
  strike: { ticks: 36, hit: 16, reach: 1.45, arc: 0.55, damage: 9, poise: 26, push: 1.2, stamina: 9, targets: 1 },
  shove: { ticks: 42, hit: 21, reach: 1.4, arc: 0.6, damage: 2, poise: 50, push: 3.4, stamina: 14, targets: 2 },
  pulse: { ticks: 48, hit: 20, reach: 9, arc: 0.965, damage: 4, poise: 90, push: 4.2, stamina: 0, targets: 1, cooldown: 240 },
};
export const POISE = 100;

export function begin(ch, name) {
  const m = MOVES[name];
  if (ch.action || ch.stamina < m.stamina || (m.cooldown && ch.pulseReady > 0)) return false;
  ch.stamina -= m.stamina; ch.action = name; ch.actionT = 0; if (m.cooldown) ch.pulseReady = m.cooldown;
  return true;
}
export function advance(world, ch) {
  if (!ch.action) return;
  const m = MOVES[ch.action]; ch.actionT++;
  if (ch.actionT === m.hit) land(world, ch, m);
  if (ch.actionT >= m.ticks) ch.action = null, ch.actionT = 0;
}
function land(world, ch, m) {
  const fx = Math.cos(ch.yaw), fz = -Math.sin(ch.yaw), hits = [];
  for (const t of world.near(ch.x, ch.z, m.reach + 0.5)) {
    if (t === ch || t.untouchable() || Math.abs(t.y - ch.y) > 1.3) continue;
    const dx = t.x - ch.x, dz = t.z - ch.z, d = Math.hypot(dx, dz) || 1e-6;
    if (d > m.reach || (dx * fx + dz * fz) / d < m.arc) continue;
    if (d > 0.6 && world.physics.ray(ch.x, ch.y + 1.1, ch.z, dx / d, 0, dz / d, d) < d - 0.1) continue; // a wall is in the way
    hits.push([d, t, dx / d, dz / d]);
  }
  hits.sort((a, b) => a[0] - b[0] || a[1].id - b[1].id);
  const power = H.effects(ch.health).power;
  for (const [, t, dx, dz] of hits.slice(0, m.targets)) {
    const roll = world.random();
    harm(world, t, { amount: m.damage * power, poise: m.poise * power, push: m.push, dx, dz, zone: roll < 0.1 ? 'head' : roll < 0.6 ? 'torso' : roll < 0.8 ? 'arms' : 'legs', cause: ch.action, by: ch });
  }
}
/** Every source of harm goes through here: moves, falls and vehicles, for players and autonomous characters alike.
 * `driver` is the number of whoever is at the wheel: named in the event, but not somebody one turns on. */
export function harm(world, t, { amount, poise = 0, push = 0, lift = 0, dx = 0, dz = 0, zone = 'torso', cause, by = null, driver = null, floor = false }) {
  let guarded = false;
  if (t.guarding && by && t.stamina > 5) {
    const facing = -(dx * Math.cos(t.yaw) - dz * Math.sin(t.yaw)); // 1 when the blow comes from straight ahead
    if (facing > 0.3) { guarded = true; amount *= 0.2; poise *= 0.35; push *= 0.4; t.stamina = Math.max(0, t.stamina - 12); }
  }
  H.hurt(t.health, amount, zone); t.poise = Math.max(0, t.poise - poise); t.poiseRest = 90;
  world.emit('hurt', { id: t.id, by: by?.id ?? driver, cause, zone, amount: Math.round(amount * 10) / 10, guarded });
  if (by) { t.threat = by.id; t.threatTicks = 480; }
  if (H.down(t.health) || t.poise === 0 || floor) t.knock(world, dx * push, 0.8 + lift, dz * push);
  else if (!guarded && poise >= 20) t.stagger(dx * push, dz * push);
}
