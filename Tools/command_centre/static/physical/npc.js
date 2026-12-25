// SPDX-License-Identifier: Apache-2.0
// Autonomous characters. A brain looks at the world ten times a second and answers with an Intent, the same request a player's keyboard
// makes. It cannot move, hurt or seat anybody itself, so every rule that binds a player binds an autonomous character too.
import * as H from './health.js';
import { angle } from './character.js';

const dist = (a, b) => Math.hypot(a.x - b.x, a.z - b.z), yawTo = (a, b) => Math.atan2(-(b.z - a.z), b.x - a.x);
const pick = (w, list) => list[Math.floor(w.random() * list.length)];

/** Walk to a point, giving way to people and vehicles and feeling along walls. Returns null on arrival. */
function go(w, c, m, to, gait = 'walk', near = 0.5) {
  let dx = to.x - c.x, dz = to.z - c.z; const d = Math.hypot(dx, dz); if (d < near) { m.stuck = 0; return null; }
  dx /= d; dz /= d;
  for (const o of w.near(c.x, c.z, 1.3)) if (o !== c && o.mode !== 'down') { const ox = c.x - o.x, oz = c.z - o.z, r = Math.hypot(ox, oz) || 0.01, k = (1.3 - r) * 0.9; dx += ox / r * k - dz * k * 0.5; dz += oz / r * k + dx * k * 0.5; }
  for (const v of w.vehicles.values()) {
    if (v.speed < 1 || Math.hypot(v.x - c.x, v.z - c.z) > 11) continue;
    const ox = c.x - v.x, oz = c.z - v.z, ahead = (ox * v.body.vx + oz * v.body.vz) / v.speed, side = (-ox * v.body.vz + oz * v.body.vx) / v.speed;
    if (ahead > -1 && ahead < 2 + v.speed * 1.3 && Math.abs(side) < 2.1) { const s = side >= 0 ? 1 : -1; return { mx: -v.body.vz / v.speed * s, mz: v.body.vx / v.speed * s, gait: 'run' }; }
    if (ahead > 0 && ahead < 10 && Math.abs(side) < 4.5) return {}; // wait at the kerb
  }
  const moved = Math.hypot(c.x - (m.lx ?? 1e9), c.z - (m.lz ?? 1e9)); m.lx = c.x; m.lz = c.z; m.stuck = moved < 0.04 && c.mode === 'move' ? (m.stuck || 0) + 1 : 0;
  if (m.stuck > 4 && !(m.detour > 0)) { m.detour = 9; m.turn = w.random() < 0.5 ? 1.3 : -1.3; }
  let a = Math.atan2(dz, dx); if (m.detour > 0) m.detour--, a += m.turn;
  const clear = t => w.physics.ray(c.x, c.y + 0.6, c.z, Math.cos(t), 0, Math.sin(t), 1.3) === Infinity;
  if (d > 1.3 && !clear(a)) for (const t of [0.6, -0.6, 1.2, -1.2, 1.8, -1.8]) if (clear(a + t)) { a += t; break; }
  return { mx: Math.cos(a), mz: Math.sin(a), gait, jump: m.stuck > 9 };
}
/** What everybody does before minding their own business. */
function first(w, c, m) {
  if (c.mode === 'down' || c.mode === 'rise') return {};
  const threat = c.threat !== null && w.characters.get(c.threat);
  if (threat && m.role !== 'spar') { if (c.mode === 'seated') return c.anchor.vehicle ? null : { use: 'leave' }; if (dist(c, threat) < 14) { const a = Math.atan2(c.z - threat.z, c.x - threat.x); return go(w, c, m, { x: c.x + Math.cos(a) * 4, z: c.z + Math.sin(a) * 4 }, 'sprint') || {}; } }
  if (H.needsCare(c.health) && c.mode !== 'seated' && w.scene.stations.length && (m.role !== 'spar' || c.health.stable)) m.care = true; // trainees go on until one of them needs first aid
  if (m.care) { const s = w.scene.stations.toSorted((a, b) => dist(a, c) - dist(b, c))[0]; if (!s || (c.health.hp >= 98 && !H.needsCare(c.health))) { m.care = false; return null; } const spot = m.bed ||= { x: s.x + (w.random() - 0.5) * s.r, z: s.z + (w.random() - 0.5) * s.r }; return go(w, c, m, spot, 'walk', 0.6) || {}; }
  m.bed = null; return null;
}

const ROLES = {
  /** Wander between places, sit down now and then, sometimes jog. */
  stroll(w, c, m) {
    if (c.mode === 'seated') { if (--m.wait > 0) return {}; m.to = null; return { use: 'leave' }; }
    if (c.mode !== 'move') return {};
    if (m.wait > 0) { m.wait--; return {}; }
    if (m.seat) { const s = w.scene.seats[m.seat - 1], front = { x: s.x + Math.cos(s.yaw) * 0.8, z: s.z - Math.sin(s.yaw) * 0.8 }; if (s.claim !== null || --m.patience < 0) { m.seat = 0; return {}; } const i = go(w, c, m, front, 'walk', 0.9); if (i) return i; m.seat = 0; m.wait = 60 + Math.floor(w.random() * 90); return { use: s.key }; }
    if (!m.to) { const r = w.random(); if (r < 0.22 && w.scene.seats.length) { m.seat = 1 + Math.floor(w.random() * w.scene.seats.length); m.patience = 300; return {}; } m.to = pick(w, w.scene.points); m.gait = r > 0.88 ? 'run' : 'walk'; m.patience = 400; }
    const i = --m.patience < 0 ? null : go(w, c, m, m.to, m.gait, 1); if (i) return i; m.to = null; m.wait = Math.floor(w.random() * 40); return {};
  },
  /** Two trainees in the ring. They stop when either has had enough, and wait politely while the other gets up. */
  spar(w, c, m) {
    if (c.mode !== 'move') return {};
    const o = [...w.characters.values()].find(o => o !== c && w.brains.get(o.id)?.memory.pair === m.pair), ring = w.scene.ring; if (!o || !ring) return ROLES.stroll(w, c, m);
    const d = dist(c, o), face = yawTo(c, o), out = Math.hypot(o.x - ring.x, o.z - ring.z) > ring.r + 0.5 || w.brains.get(o.id).memory.care;
    if (Math.hypot(c.x - ring.x, c.z - ring.z) > ring.r) return go(w, c, m, ring, 'walk', 1) || {};
    if (out || o.mode === 'down' || o.mode === 'rise') return d < 2.2 ? { mx: (c.x - o.x) / d, mz: (c.z - o.z) / d, face, guard: true } : { face };
    if (m.block > 0) { m.block--; return { guard: true, face }; }
    if (d > 1.25) return { mx: (o.x - c.x) / d, mz: (o.z - c.z) / d, gait: d > 3 ? 'run' : 'walk', face };
    const r = w.random();
    if (o.action && r < 0.45) { m.block = 4; return { guard: true, face }; }
    if (r < 0.16) return { strike: true, face }; if (r < 0.21) return { shove: true, face };
    if (r < 0.225 && c.stamina > 40) { const s = w.random() < 0.5 ? 1 : -1; return { dodge: true, mx: (c.z - o.z) / d * s, mz: -(c.x - o.x) / d * s }; }
    if (r < 0.30) m.block = 5; return { face, guard: c.stamina < 25 };
  },
  /** Runs to whoever is down and gives first aid. */
  medic(w, c, m) {
    if (c.mode !== 'move') return {};
    const o = [...w.characters.values()].filter(o => o !== c && o.mode === 'down' && H.down(o.health) && (w.claims.get(o.id) ?? c.id) === c.id).sort((a, b) => dist(a, c) - dist(b, c) || a.id - b.id)[0];
    if (o) return go(w, c, m, o, dist(o, c) > 4 ? 'sprint' : 'run', 1.3) || { use: 'aid:' + o.id };
    return go(w, c, m, c.home, 'walk', 0.8) || { face: c.home.yaw };
  },
  /** Walks to a parked vehicle, drives some laps, parks and takes a break. */
  drive(w, c, m) {
    const path = w.scene.circuit;
    if (c.mode === 'seated' && c.anchor.vehicle) {
      const v = c.anchor.vehicle; if (m.next === undefined) { m.laps = 1 + Math.floor(w.random() * 2); m.next = path.reduce((b, p, i) => { const f = angle(yawTo(v, p) - v.yaw), k = dist(p, v) + 10 * Math.abs(f); return k < b[0] ? [k, i] : b; }, [1e9, 0])[1]; m.left = m.laps * path.length; }
      if (m.left <= 0) { if (v.speed < 0.6) { m.next = undefined; m.wait = 80 + Math.floor(w.random() * 80); m.to = null; return { use: 'leave' }; } return { brake: 0.7 }; }
      const p = path[m.next]; if (dist(p, v) < 5) { m.next = (m.next + 1) % path.length; m.left--; }
      const e = angle(yawTo(v, p) - v.yaw), corner = Math.abs(angle(yawTo(p, path[(m.next + 1) % path.length]) - yawTo(v, p))), limit = Math.abs(e) > 0.5 || (dist(p, v) < 11 && corner > 0.4) ? 3.6 : 8.5;
      for (const [o, r] of [...w.near(v.x, v.z, 13).filter(o => o !== c).map(o => [o, 1.6]), ...[...w.vehicles.values()].filter(o => o !== v).map(o => [o, 2.3])]) { const ox = o.x - v.x, oz = o.z - v.z, ahead = ox * v.fx + oz * v.fz, side = Math.abs(-ox * v.fz + oz * v.fx); if (ahead > 1 && ahead < 5 + v.speed * 0.9 && side < r) return (m.held = (m.held || 0) + 1) > 60 && ahead > 4 ? { throttle: 0.3, steer: 0.8 } : { brake: 1 }; }
      m.held = 0; if (v.contact === 0) return {};
      m.jam = v.speed < 0.3 ? (m.jam || 0) + 1 : Math.max(0, (m.jam || 0) - 1); if (m.jam > 25) m.back = 14, m.jam = 0; if (m.back > 0) { m.back--; return { throttle: -0.8, steer: e > 0 ? 0.8 : -0.8 }; }
      return { throttle: v.along < limit ? 0.75 : 0, brake: v.along > limit + 1.5 ? 0.6 : 0, steer: Math.max(-1, Math.min(1, -e * 1.8)) };
    }
    if (c.mode !== 'move') return {};
    if (m.wait > 0) return ROLES.stroll(w, c, m);
    const v = [...w.vehicles.values()].filter(v => v.seat.claim === null && v.damage < 0.6 && v.speed < 0.5).sort((a, b) => dist(a, c) - dist(b, c))[0]; if (!v) return ROLES.stroll(w, c, m);
    const door = v.point(v.spec.driver[0], 0, -v.spec.width / 2 - 0.7), side = v.point(v.spec.driver[0], 0, v.spec.width / 2 + 0.7), near = dist(door, c) <= dist(side, c) ? door : side;
    return go(w, c, m, near, 'walk', 0.8) || { use: v.seat.key };
  },
  /** Runs the obstacle course: each leg says how to take it. */
  course(w, c, m) {
    if (c.mode !== 'move') return {};
    if (m.wait > 0) { m.wait--; return {}; }
    const legs = w.scene.course; if (!legs.length) return ROLES.stroll(w, c, m); m.leg ??= 0;
    const leg = legs[m.leg], i = go(w, c, m, leg, leg.gait || 'run', 0.7);
    if (!i) { m.leg = (m.leg + 1) % legs.length; if (m.leg === 0) m.wait = 40; return leg.at === 'dodge' ? { dodge: true, mx: Math.cos(c.yaw), mz: -Math.sin(c.yaw) } : { mx: Math.cos(c.yaw), mz: -Math.sin(c.yaw), gait: leg.gait || 'run', jump: leg.at === 'jump', crouch: !!leg.crouch }; }
    i.crouch = !!leg.crouch; return i;
  },
  /** Follows a point that somebody else moves: this is how a resident of the simulated city gets a body. */
  shadow(w, c, m) {
    if (c.mode === 'seated') return { use: 'leave' }; if (c.mode !== 'move' || !m.target) return {};
    const d = dist(m.target, c); return go(w, c, m, m.target, d > 9 ? 'sprint' : d > 3 ? 'run' : 'walk', 0.45) || {};
  },
  stand() { return {}; },
};
export const roles = Object.keys(ROLES);
export function brain(role, { pair = 0, target = null } = {}) {
  if (!ROLES[role]) throw new Error('unknown role: ' + role);
  const memory = { role, pair, target, wait: 0 };
  return { memory, think: (w, c) => first(w, c, memory) || ROLES[role](w, c, memory) };
}
