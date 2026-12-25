// SPDX-License-Identifier: Apache-2.0
// The authoritative physical world. It advances in fixed ticks and depends only on its scene, its seed and the intents it is given, so the
// same three give the same result. It has no reference to a viewer: `frame()` hands out a copy, which viewers interpolate as they like.
import { Physics, TICK } from './physics.js';
import { Character, NOTHING, EDGES, clean } from './character.js';
import { Vehicle, runOver } from './vehicles.js';
import { offers, seatPose, doors } from './interactions.js';
import { brain } from './npc.js';
import * as H from './health.js';

const CELL = 4, THINK = 6; // metres; ticks between two decisions of an autonomous character
export class World {
  constructor(J, scene, seed = 1) {
    this.seed = seed >>> 0; this.rng = this.seed ^ 0x9e3779b9; this.now = 0; this.next = 1; this.events = []; this.log = [];
    this.scene = { ...scene, seats: scene.seats.map((s, i) => ({ ...s, key: 'seat:' + i, claim: null })), switches: scene.switches.map((s, i) => ({ ...s, key: 'gate:' + i, open: false })) };
    this.physics = new Physics(J, scene.solids); this.characters = new Map(); this.vehicles = new Map(); this.crates = []; this.intents = new Map(); this.brains = new Map(); this.claims = new Map(); this.grid = new Map(); this.movers = new Map();
    for (const s of this.scene.switches) this.physics.addSolid({ ...s.gate, id: s.key });
    for (const v of scene.vehicles) this.addVehicle(v);
    for (const c of scene.crates) this.crates.push(this.physics.addCrate(c.x, c.y, c.z, c.half, c.mass));
    for (const p of scene.people) this.addCharacter(p);
  }
  /** Uniform in [0, 1): one 32-bit generator for the whole world, so that a result never depends on Math.random. */
  random() { let t = (this.rng = (this.rng + 0x6d2b79f5) | 0); t = Math.imul(t ^ (t >>> 15), t | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) / 2 ** 32; }
  emit(type, data) { this.events.push({ tick: this.now, type, ...data }); }

  addCharacter(p) { const c = new Character(this, this.next++, p); this.characters.set(c.id, c); this.intents.set(c.id, { ...NOTHING }); if (p.role && p.role !== 'player') this.brains.set(c.id, brain(p.role, p)); this.index(); return c; }
  removeCharacter(id) { const c = this.characters.get(id); if (!c) return; c.release(); c.capsule.free(); this.characters.delete(id); this.intents.delete(id); this.brains.delete(id); this.index(); }
  addVehicle(v) { const o = new Vehicle(this, this.next++, v); this.vehicles.set(o.id, o); return o; }
  removeVehicle(id) { const v = this.vehicles.get(id); if (!v || v.seat.claim !== null) return false; v.body.free(); return this.vehicles.delete(id); }

  /** Players come and go through these two, so that a recorded log is complete. */
  join(p) { this.log.push([this.now, 'join', { ...p, role: 'player' }]); const id = this.addCharacter({ ...p, role: 'player' }).id; this.emit('join', { id }); return id; }
  leave(id) { if (!this.characters.has(id) || this.brains.has(id)) return; this.log.push([this.now, 'leave', id]); this.removeCharacter(id); }
  /** The only way in for a player. Presses stay pending until a tick has seen them. */
  control(id, intent) {
    if (!this.intents.has(id) || this.brains.has(id)) return false;
    const i = clean(intent), old = this.intents.get(id);
    if (Object.keys(i).some(k => i[k] !== old[k])) this.log.push([this.now, 'intent', id, { ...i }]); // an intent holds until the next one, so only changes are recorded
    for (const e of EDGES) i[e] ||= old[e];
    this.intents.set(id, i); return true;
  }

  // Neighbours by grid cell. People are looked up far more often than they move between cells.
  index() { this.grid.clear(); for (const c of this.characters.values()) { const k = Math.floor(c.x / CELL) * 73856093 ^ Math.floor(c.z / CELL) * 19349663, l = this.grid.get(k); if (l) l.push(c); else this.grid.set(k, [c]); } }
  near(x, z, r) {
    const out = [], x1 = Math.floor((x + r) / CELL), z1 = Math.floor((z + r) / CELL);
    for (let i = Math.floor((x - r) / CELL); i <= x1; i++) for (let j = Math.floor((z - r) / CELL); j <= z1; j++) for (const c of this.grid.get(i * 73856093 ^ j * 19349663) || []) if ((c.x - x) ** 2 + (c.z - z) ** 2 <= r * r && Math.floor(c.x / CELL) === i && Math.floor(c.z / CELL) === j) out.push(c);
    return out;
  }

  tick() {
    this.events.length = 0; this.now++; this.index(); this.claims.clear();
    for (const c of this.characters.values()) if (c.anchor?.patient) this.claims.set(c.anchor.patient.id, c.id);
    for (const [id, b] of this.brains) if ((this.now + id) % THINK === 0) this.intents.set(id, clean(b.think(this, this.characters.get(id))));
    for (const [id, c] of this.characters) { const i = this.intents.get(id); c.step(this, i); for (const e of EDGES) i[e] = NOTHING[e]; }
    for (const s of this.scene.stations) for (const c of this.near(s.x, s.z, s.r)) if (c.mode !== 'down' && c.health.sinceHurt > 1 && H.care(c.health, TICK) && !c.cared) this.emit('recovered', { id: c.id }), c.cared = true; else if (c.health.hp < 90) c.cared = false;
    for (const v of this.vehicles.values()) v.steer(this);
    this.physics.step();
    for (const v of this.vehicles.values()) v.settle(this);
    for (const m of this.movers.values()) runOver(this, m, Math.cos(m.yaw), -Math.sin(m.yaw));
    for (const c of this.crates) c.read();
    for (const c of this.characters.values()) if (c.mode === 'seated' && c.anchor?.vehicle) c.follow(this, 1); // the seat has moved since
  }
  /** Run to a tick, applying a recorded log of player input. */
  replay(log, ticks) { let k = 0; while (this.now < ticks) { while (k < log.length && log[k][0] === this.now) { const [, kind, a, b] = log[k++]; if (kind === 'intent') this.control(a, b); else this[kind](a); } this.tick(); } }
  /** Vehicles that something else moves, such as the traffic of the simulated city: solid to everybody here, and moved by nobody here. */
  traffic(key, at) {
    const old = this.movers.get(key); if (!at) { if (old) old.body.free(), this.movers.delete(key); return; }
    if (!old) this.movers.set(key, { ...at, vx: 0, vz: 0, hits: new Map(), body: this.physics.addMover(at) }); else { const far = Math.hypot(at.x - old.x, at.z - old.z) > 3; Object.assign(old, at, { vx: far ? 0 : (at.x - old.x) / TICK, vz: far ? 0 : (at.z - old.z) / TICK }); old.body.move(at, far); }
  }

  toggle(s) { const busy = s.open && this.near(s.gate.x, s.gate.z, 2.5).some(c => Math.abs(c.x - s.gate.x) < s.gate.hx + 0.35 && Math.abs(c.z - s.gate.z) < s.gate.hz + 0.35); if (busy) return this.emit('blocked', { gate: s.key }); s.open = !s.open; if (s.open) this.physics.removeSolid(s.key); else this.physics.addSolid({ ...s.gate, id: s.key }); this.emit('gate', { key: s.key, open: s.open }); }
  /** A free place to stand after leaving a seat, or null when everything around it is blocked. */
  exitFor(ch) {
    const a = ch.anchor, v = a.vehicle, s = seatPose(this, a);
    const spots = v ? [...doors(v), ...[-1, 1].map(k => ({ ...v.point(k * (v.spec.length / 2 + 0.6), 0, 0), yaw: v.yaw }))] : [0, 0.7, -0.7, Math.PI].map(t => ({ x: s.x + Math.cos(s.yaw + t) * 0.72, y: s.y, z: s.z - Math.sin(s.yaw + t) * 0.72, yaw: s.yaw }));
    for (const p of spots) { const y = this.physics.ground(p.x, p.y + 0.9, p.z, 3, null); if (y !== null && ch.capsule.fits(p.x, y + 0.03, p.z)) return { ...p, y: y + 0.03 }; }
    return null;
  }
  offers(id) { const c = this.characters.get(id); return c ? offers(this, c).map(({ key, label }) => ({ key, label })) : []; }

  /** A copy of everything a viewer may know. Viewers never touch live objects. */
  frame(focus = null) {
    const people = [], vehicles = [], crates = [];
    for (const c of this.characters.values()) {
      const v = c.anchor?.vehicle ?? null;
      people.push({ id: c.id, model: c.model, role: c.role, x: c.x, y: c.y, z: c.z, yaw: c.yaw, vx: c.vx, vy: c.vy, vz: c.vz, mode: c.mode, modeT: c.modeT, stance: c.stance, grounded: c.capsule.grounded, guarding: c.guarding, action: c.action, actionT: c.actionT, landed: c.landed, impact: c.impact, limp: H.effects(c.health).limp, hp: c.health.hp, condition: H.condition(c.health), stamina: c.stamina, knocks: c.knocks, push: c.push, vehicle: c.mode === 'enter' || c.mode === 'seated' ? v?.id ?? null : null, steer: v ? v.steering : 0 });
    }
    for (const v of this.vehicles.values()) { const b = v.body; vehicles.push({ id: v.id, model: v.model, x: b.x, y: b.y, z: b.z, qx: b.qx, qy: b.qy, qz: b.qz, qw: b.qw, speed: v.along, spin: [...b.spin], drop: [...b.drop], steer: b.steer, damage: v.damage, driver: v.driver, braking: v.controls.brake > 0 }); }
    for (const b of this.crates) crates.push([b.x, b.y, b.z, b.qx, b.qy, b.qz, b.qw]);
    return { tick: this.now, people, vehicles, crates, gates: this.scene.switches.map(s => s.open), events: [...this.events], offers: focus === null ? [] : this.offers(focus) };
  }
  /** Fingerprint of the authoritative state. */
  hash() {
    const text = JSON.stringify([this.now, this.rng, [...this.characters.values()].map(c => c.state()), [...this.vehicles.values()].map(v => v.state()), this.crates.map(c => [c.x, c.y, c.z, c.qw]), this.scene.switches.map(s => s.open)]);
    let h = 2166136261; for (let i = 0; i < text.length; i++) h = Math.imul(h ^ text.charCodeAt(i), 16777619) >>> 0; return h.toString(16).padStart(8, '0');
  }
  free() { this.physics.free(); }
}
