// SPDX-License-Identifier: Apache-2.0
// Bodies in the city and in Operations Mode, with the parts that the training yard uses: its ragdoll, its skeleton and its animator. The core
// says who falls, when, where and who gets up; this works out how the limbs come to lie, and keeps figures out of walls and vehicles. It reads
// positions and never hands one back: nothing here knows of the server, and `x`, `z` of a figure stay what the core said.
import * as T from './vendor/three.min.js';

const REACH = 60, MOVE_ON = 20, CELL = 6, GIRTH = 0.24, MOST = 0.5; // metres
const wrap = v => Math.atan2(Math.sin(v), Math.cos(v)), smooth = u => (u <= 0 ? 0 : u >= 1 ? 1 : u * u * (3 - 2 * u));
const P = new T.Quaternion(), Q = new T.Quaternion(), V = new T.Vector3();

let yard = null;
/** The yard's own modules, loaded once and only when somebody may need them: they bring the physics library with them. */
export const loadYard = (clips = () => fetch('physical/clips.json').then(r => r.json())) => (yard ||= Promise.all([import('./physical/physics.js').then(m => m.loadPhysics()), import('./physical/ragdoll.js'), import('./physical/pose.js'), import('./physical/view.js'), import('./physical/character.js'), clips()])
  .then(([J, ragdoll, pose, view, character, data]) => ({ J, ...ragdoll, ...pose, prepare: view.prepare, apply: view.apply, rise: character.TIMES.rise / 60, library: new pose.Library(data) })));

/** The pose that a figure shows now, in the terms of the yard: the opposite of `apply` in physical/view.js. */
export function read(f, out) {
  const { rest, scale } = f.rig, n = f.bones.length;
  for (let i = 0; i < n; i++) { P.copy(rest[i].parent).invert().multiply(f.bones[i].quaternion).multiply(Q.copy(rest[i].own).invert()); out[i * 4] = P.x; out[i * 4 + 1] = P.y; out[i * 4 + 2] = P.z; out[i * 4 + 3] = P.w; }
  const k = f.pelvis; V.copy(f.bones[k].position).sub(rest[k].position).applyQuaternion(P.copy(rest[k].parent).invert()).divideScalar(scale); out[n * 4] = V.x; out[n * 4 + 1] = V.y; out[n * 4 + 2] = V.z;
  return out;
}

/** What stands around a place, as boxes in a grid, and a physical world made of it once somebody falls there. */
class Area {
  constructor(x, z, { ground = [], boxes = [] }) {
    Object.assign(this, { x, z, ground, boxes, cells: new Map(), local: null, cars: new Map() });
    for (const b of boxes) { b.c ??= Math.cos(b.yaw || 0); b.s ??= -Math.sin(b.yaw || 0); if (!b.tilt) each(b, k => { const l = this.cells.get(k); l ? l.push(b) : this.cells.set(k, [b]); }); }
  }
  near(x, z) { return this.cells.get(Math.floor(x / CELL) + ',' + Math.floor(z / CELL)) || NONE; }
  physics({ J, LocalPhysics }, limit) {
    if (!this.local) { this.local = new LocalPhysics(J, this.boxes, limit); for (const g of this.ground) this.local.world.addGround(g.positions, g.index); this.local.world.system.OptimizeBroadPhase(); }
    this.local.limit = limit; return this.local;
  }
  /** Vehicles near a place are solid for limbs: the body up to the windows and the cabin above it. */
  park(cars, x, z) {
    const w = this.local.world;
    for (const c of cars) {
      if (Math.hypot(c.x - x, c.z - z) > 9) continue;
      const old = this.cars.get(c.key), at = [c.x, c.z, c.yaw].map(v => v.toFixed(2)).join(); if (old === at) continue;
      if (old) for (const k of ['a', 'b']) w.removeSolid(c.key + k);
      this.cars.set(c.key, at); const mid = c.heavy ? c.height : c.height * 0.62, half = (mid - 0.22) / 2;
      w.addSolid({ id: c.key + 'a', x: c.x, y: c.y + 0.22 + half, z: c.z, hx: c.length / 2, hy: half, hz: c.width / 2, yaw: c.yaw });
      if (!c.heavy) w.addSolid({ id: c.key + 'b', x: c.x - Math.cos(c.yaw) * 0.25, y: c.y + (mid + c.height) / 2, z: c.z + Math.sin(c.yaw) * 0.25, hx: c.length * 0.24, hy: (c.height - mid) / 2, hz: c.width * 0.42, yaw: c.yaw });
    }
  }
  free() { this.local?.free(); this.local = null; this.cars.clear(); }
}
const NONE = [];
function each(b, f) {
  const r = Math.abs(b.hx * b.c) + Math.abs(b.hz * b.s) + GIRTH, q = Math.abs(b.hx * b.s) + Math.abs(b.hz * b.c) + GIRTH;
  for (let i = Math.floor((b.x - r) / CELL); i <= Math.floor((b.x + r) / CELL); i++) for (let j = Math.floor((b.z - q) / CELL); j <= Math.floor((b.z + q) / CELL); j++) f(i + ',' + j);
}
/** The shortest way out of a box for a round body, or null when it does not reach in, or so far that it belongs there. */
export function wayOut(b, x, z, girth = GIRTH, most = MOST) {
  const dx = x - b.x, dz = z - b.z, u = dx * b.c + dz * b.s, v = -dx * b.s + dz * b.c, p = b.hx + girth - Math.abs(u), q = b.hz + girth - Math.abs(v);
  if (p <= 0 || q <= 0) return null;
  if (Math.min(p, q) > most + girth) return null;
  return p < q ? [Math.sign(u) * p * b.c, Math.sign(u) * p * b.s] : [-Math.sign(v) * q * b.s, Math.sign(v) * q * b.c];
}

export class Bodies {
  /**
   * @param o {model(id, lod), solids(x, z, reach): {ground, boxes} or a promise of them, cars(): standing vehicles, limit(): how many fall with
   * limbs of their own at the same time; none means that the recorded clips are used}
   */
  constructor(o) { this.o = o; this.area = null; this.old = new Set(); this.rigs = new Map(); this.cars = new Map(); this.list = []; this.tools = null; this.stats = { falls: 0, clips: 0, pushed: 0, ms: 0, active: 0 }; }

  /** Call it once per frame with the place that is looked at from close by, or without one. */
  frame(dt, at = null) {
    const t0 = performance.now(); this.stats.pushed = 0;
    if (at && this.o.limit() > 0) {
      if (!this.tools && !this.wanted) { this.wanted = true; loadYard().then(t => { this.tools = t; }).catch(() => {}); }
      if (!this.asked && (!this.area || Math.hypot(at.x - this.area.x, at.z - this.area.z) > MOVE_ON)) {
        this.asked = true; const turn = this.turn;
        Promise.resolve(this.o.solids(at.x, at.z, REACH)).then(s => { if (turn === this.turn) this.enter(new Area(at.x, at.z, s)); }).catch(() => {}).finally(() => { this.asked = false; });
      }
    }
    this.cars.clear(); this.list = at ? [...this.o.cars()].filter(c => Math.hypot(c.x - at.x, c.z - at.z) < REACH) : [];
    for (const c of this.list) { c.c = Math.cos(c.yaw); c.s = -Math.sin(c.yaw); c.hx = c.length / 2; c.hz = c.width / 2; each(c, k => { const l = this.cars.get(k); l ? l.push(c) : this.cars.set(k, [c]); }); }
    this.stats.active = 0;
    for (const a of [this.area, ...this.old]) if (a?.local) { this.stats.active += a.local.dolls.size; if (dt > 0) a.local.advance(dt); }
    for (const a of this.old) if (!a.local?.dolls.size) a.free(), this.old.delete(a);
    this.stats.ms = performance.now() - t0;
  }
  enter(area) { if (this.area) this.area.local?.dolls.size ? this.old.add(this.area) : this.area.free(); this.area = area; }
  /** Everything from before belongs to another place: another save, another house. */
  reset() { this.turn = (this.turn || 0) + 1; this.area?.free(); this.area = null; for (const a of this.old) a.free(); this.old.clear(); }

  // --- walls and vehicles ----------------------------------------------------------------------------------------------------------------
  /** Moves the picture of somebody out of what stands there, by half a metre at most. Whoever is deeper in it, in a doorway or a seat, is left alone. */
  clear(a, x, y, z, dt, free = true) {
    let gx = 0, gz = 0;
    if (free && this.area) for (let n = 0; n < 2; n++) { // out of one may be into the next
      const px = x + gx, pz = z + gz; let hit = null, far = Infinity;
      const see = (b, low, high) => { if (high < y + 0.4 || low > y + 1.5) return; const w = wayOut(b, px, pz); if (!w) return; const d = Math.hypot(...w); if (d < far) far = d, hit = w; };
      for (const b of this.area.near(px, pz)) see(b, b.y - b.hy, b.y + b.hy);
      for (const c of this.cars.get(Math.floor(px / CELL) + ',' + Math.floor(pz / CELL)) || NONE) if (!c.open) see(c, c.y, c.y + c.height);
      if (!hit) break; gx += hit[0]; gz += hit[1];
    }
    const s = a.shift ||= { x: 0, z: 0 }, d = Math.hypot(gx, gz), k = Math.min(1, dt * 6); if (d > MOST) gx *= MOST / d, gz *= MOST / d; if (d > 0.01) this.stats.pushed++;
    s.x += (gx - s.x) * k; s.z += (gz - s.z) * k; if (Math.abs(s.x) + Math.abs(s.z) < 0.002 && !d) s.x = s.z = 0;
    return s;
  }

  // --- falling and getting up ------------------------------------------------------------------------------------------------------------
  rig(id) { // how the bones of a model rest, in the terms of the yard
    const r = this.rigs.get(id); if (r) return r.rest ? r : null;
    this.rigs.set(id, {}); this.o.model(id, 2).then(g => this.rigs.set(id, this.tools.prepare(g.scene, this.tools.library))).catch(() => {}); return null;
  }
  /** Somebody close by, who may fall: what their model needs for it is fetched, once, before it is needed. */
  expect(a) { if (this.tools && this.o.limit() > 0) this.rig(a.id); }
  /**
   * Call it before the last frame's additions are taken off the bones, and `drive` afterwards. A fall begins from the pose that is on the screen,
   * with what was in the hands. Without room for another one, or before everything is loaded, nothing happens and the clip plays.
   */
  take(a) {
    if (a.fell || a.once?.why !== 'fall' || a.once.asked || !(this.o.limit() > 0)) return;
    a.once.asked = true; const t = this.tools, rig = t && this.rig(a.id), o = a.object.position;
    if (!rig || !this.area || Math.hypot(o.x - this.area.x, o.z - this.area.z) > REACH - 8 || this.area.near(o.x, o.z).some(b => b.y + b.hy > o.y + 0.5 && b.y - b.hy < o.y + 1.5 && within(b, o.x, o.z))) { this.stats.clips++; return; }
    const names = t.library.names, f = { rig, bones: names.map(n => bone(a, n)), pelvis: t.library.at.pelvis, anim: null }; if (f.bones.some(b => !b)) { this.stats.clips++; return; }
    const local = this.area.physics(t, this.o.limit()); if (local.dolls.size >= local.limit) { this.stats.clips++; return; }
    f.anim = new t.Animator(t.library, rig.scale * a.object.scale.y); read(f, f.anim.out); f.anim.body.solve(f.anim.out);
    this.area.park(this.list, o.x, o.z); const h = a.lastHit, push = h ? (h.hard ? 1.7 : 1.0) : 0.35, yaw = a.object.rotation.y, side = h ? [h.x, h.z] : [Math.cos(yaw), -Math.sin(yaw)];
    f.area = this.area; f.doll = local.add(f.anim.body, { x: o.x, y: o.y, z: o.z, yaw }, [side[0] * push + (a.gx || 0) * 0.8, h?.hard ? 0.5 : 0.1, side[1] * push + (a.gz || 0) * 0.8]);
    if (!f.doll) { this.stats.clips++; return; }
    f.age = f.still = 0; f.phase = 'down'; a.fell = f; this.stats.falls++;
  }
  /** Poses somebody who has fallen. `low` says whether the core has them on the ground. Returns false when the clips go on. */
  drive(a, low, dt) {
    const f = a.fell; if (!f) return false; const t = this.tools, o = a.object.position, { anim } = f;
    f.kept ||= f.bones.map(b => [b, b.quaternion.clone(), b.position.clone()]); // as the clips left them
    if (f.phase === 'down') {
      const at = { x: o.x, y: o.y, z: o.z, yaw: a.yaw ?? a.object.rotation.y }, pulled = low && f.age > 0.9 && a.v > 0.25;
      if (f.doll) {
        f.doll.target.x = o.x; f.doll.target.z = o.z; f.doll.read(anim.out, at); f.lying = f.doll.lying(); f.yaw = at.yaw; f.age += dt;
        const v = f.doll.parts[0][1].GetLinearVelocity(); f.still = Math.hypot(v.GetX(), v.GetY(), v.GetZ()) < 0.06 ? f.still + dt : 0;
        if (f.still > 0.5 && f.age > 1 || f.age > 6 || pulled && f.doll.parts[1][1].GetPosition().GetY() < o.y + 0.35) { f.doll.free(); f.doll = null; } // it lies; from now on that is just a pose
      } else if (pulled) { // head first, to whoever pulls
        const to = Math.atan2(-a.gz, a.gx), by = wrap(to - f.lying.yaw - (f.lying.clip === 'rise_back' ? Math.PI : 0)) * Math.min(1, dt * 3);
        f.yaw = wrap(f.yaw + by); f.lying.yaw = wrap(f.lying.yaw + by);
      }
      a.object.rotation.y = f.face = f.yaw; t.apply(f, anim.out);
      if (low || f.age < 0.9) return true;
      if (f.doll) { f.doll.free(); f.doll = null; }
      // The body lies some other way than the person looks, so the pose is written down again for the direction in which they get up.
      f.turn = wrap(f.lying.yaw - f.yaw); spin(anim.out, -f.turn, t.library); f.from = f.yaw; f.phase = 'rise'; f.t = 0; anim.take(anim.out, 0.45); anim.key = 'rise';
    }
    f.t += dt; const u = Math.min(1, f.t / t.rise), yaw = a.yaw ?? f.from;
    anim.update({ mode: 'rise', modeT: u * 100, vx: 0, vz: 0, yaw, stance: 'stand', grounded: true, vehicle: null, limp: 0, landed: 99, impact: 0 }, dt, { rise: 100, land: 1 }, null, f.lying.clip);
    a.object.rotation.y = f.face = yaw + wrap(f.from + f.turn - yaw) * (1 - smooth(u)); t.apply(f, anim.out);
    if (u >= 1) this.release(a);
    return true;
  }
  /** Hands the bones back to the clips; the way from this pose into the next one is made by pose.js. */
  release(a) {
    const f = a.fell; if (!f) return; f.doll?.free(); f.doll = null;
    if (a.shown && a.settled) { a.settled.forEach((b, i) => a.shown.q[i].copy(b.quaternion)); a.shown.y = 0; a.shown.key = 'risen'; a.over = null; }
    for (const [b, q, p] of f.kept || []) b.quaternion.copy(q), b.position.copy(p);
    a.fell = null; a.once = null; a.toppled = false; a.low = false; a.lies = null; a.lastHit = null; a.feet = null; a.sunk = 0;
  }
  /** Somebody leaves the picture. */
  drop(a) { a.fell?.doll?.free(); a.fell = null; }
}
const within = (b, x, z) => { const dx = x - b.x, dz = z - b.z; return Math.abs(dx * b.c + dz * b.s) < b.hx - 0.02 && Math.abs(-dx * b.s + dz * b.c) < b.hz - 0.02; };
function bone(a, name) { if (!a.bones) { a.bones = {}; a.object.traverse(o => { if (o.isBone) a.bones[o.name] = o; }); } return a.bones[name]; }
/** Turns a pose about the vertical through the feet. The pelvis carries it, as it does when a ragdoll is read, so that the root stays upright. */
export function spin(pose, angle, lib) {
  const i = lib.at.pelvis, n = lib.count * 4, r = lib.at.root, d = lib.head[i].map((x, k) => x - lib.head[r][k]), c = Math.cos(angle), s = Math.sin(angle), x = d[0] + pose[n], z = d[2] + pose[n + 2];
  Q.set(0, Math.sin(angle / 2), 0, Math.cos(angle / 2)).multiply(P.fromArray(pose, i * 4)).toArray(pose, i * 4); pose[n] = x * c + z * s - d[0]; pose[n + 2] = z * c - x * s - d[2];
}
