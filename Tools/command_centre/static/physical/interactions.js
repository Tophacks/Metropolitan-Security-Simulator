// SPDX-License-Identifier: Apache-2.0
// What a character can do here and now. `offers` lists the possibilities, best first; `perform` starts one. Players see the first offer as
// a prompt; autonomous characters ask for one by key. Both pass the same checks.
import * as H from './health.js';

const REACH = 1.9;
/** Where a seated person's body is: seats stand still, vehicle seats move with the vehicle. The origin is below the hips, at foot level. */
export function seatPose(world, a) {
  const v = a.vehicle; if (!v) return { x: a.x, y: a.y, z: a.z, yaw: a.yaw, vx: 0, vz: 0 };
  const p = v.point(v.spec.driver[0], v.spec.driver[1], v.spec.driver[2]); return { ...p, yaw: v.yaw, vx: v.body.vx, vz: v.body.vz };
}
/** Places beside a vehicle where the driver's door can be used, near side first. */
export const doors = v => [-1, 1].map(s => ({ ...v.point(v.spec.driver[0] - 0.15, 0, s * (v.spec.width / 2 + 0.5)), yaw: v.yaw + s * Math.PI / 2 }));

export function offers(world, ch) {
  const out = [], add = (key, label, d, rank, start) => out.push({ key, label, d, rank, start });
  if (ch.mode === 'seated') { const v = ch.anchor.vehicle; if (!v) add('leave', 'Stand up', 0, 0, null); else if (v.speed < 2.5) add('leave', `Get out of the ${v.spec.name}`, 0, 0, null); return out; }
  if (ch.mode !== 'move' || !ch.capsule.grounded) return out;
  for (const o of world.near(ch.x, ch.z, REACH)) {
    if (o === ch || Math.abs(o.y - ch.y) > 1) continue;
    const d = Math.hypot(o.x - ch.x, o.z - ch.z);
    if (o.mode === 'down' && H.down(o.health) && !world.claims.get(o.id)) add('aid:' + o.id, 'Give first aid', d, 0, () => aid(world, ch, o));
    else if (o.mode === 'move' && o.role !== 'player' && !o.action && !o.guarding && o.threat === null && Math.hypot(o.vx, o.vz) < 2) add('talk:' + o.id, 'Talk', d, 4, () => talk(ch, o));
  }
  for (const v of world.vehicles.values()) {
    if (v.seat.claim !== null || v.speed > 1 || Math.hypot(v.x - ch.x, v.z - ch.z) > v.spec.length) continue;
    const [d, door] = doors(v).map(p => [Math.hypot(p.x - ch.x, p.z - ch.z), p]).sort((a, b) => a[0] - b[0])[0];
    if (d < REACH && Math.abs(door.y - ch.y) < 1) add(v.seat.key, `Drive the ${v.spec.name}`, d, 1, () => take(world, ch, v.seat, door));
  }
  for (const s of world.scene.seats) if (s.claim === null) { const dx = ch.x - s.x, dz = ch.z - s.z, d = Math.hypot(dx, dz); if (d < REACH && dx * Math.cos(s.yaw) - dz * Math.sin(s.yaw) > 0.1 /* not from behind the backrest */ && Math.abs(s.y - ch.y) < 0.8) add(s.key, 'Sit down', d, 3, () => take(world, ch, s, { x: s.x + Math.cos(s.yaw) * 0.62, z: s.z - Math.sin(s.yaw) * 0.62, yaw: s.yaw })); }
  for (const s of world.scene.switches) { const d = Math.hypot(s.x - ch.x, s.z - ch.z); if (d < REACH) add(s.key, s.open ? 'Close the gate' : 'Open the gate', d, 2, () => world.toggle(s)); }
  return out.sort((a, b) => a.rank - b.rank || a.d - b.d || (a.key < b.key ? -1 : 1));
}
export function perform(world, ch, key) {
  if (key === 'leave') return false;
  const o = key ? offers(world, ch).find(o => o.key === key) : offers(world, ch)[0]; if (!o?.start) return false;
  if (ch.stance === 'crouch') { if (!ch.capsule.setHeight('stand')) return false; ch.stance = 'stand'; }
  o.start(); world.emit('interact', { id: ch.id, key: o.key }); return true;
}
function take(world, ch, seat, front) { seat.claim = ch.id; ch.anchor = seat; ch.goal = { x: front.x, z: front.z, yaw: front.yaw, then: () => (seat.vehicle && seat.vehicle.speed > 2 ? (ch.release(), ch.set('move')) : ch.sit(seat)) }; ch.set('approach'); }
function aid(world, ch, o) {
  const dx = ch.x - o.x, dz = ch.z - o.z, d = Math.hypot(dx, dz) || 1, x = o.x + dx / d * 0.75, z = o.z + dz / d * 0.75; ch.anchor = { key: 'aid:' + o.id, claim: ch.id, patient: o };
  ch.goal = { x, z, yaw: Math.atan2(dz, -dx), then: () => { ch.vx = ch.vz = 0; ch.set('treat'); } }; ch.set('approach');
}
function talk(ch, o) { for (const [a, b] of [[ch, o], [o, ch]]) { a.goal = { with: b.id }; a.vx = a.vz = 0; a.set('talk'); } }
