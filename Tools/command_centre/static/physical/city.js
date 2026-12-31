// SPDX-License-Identifier: Apache-2.0
// "On foot" in the running city. The simulation core stays the authority on who lives here, where they are going and what is damaged. Near
// the player its residents get a body in a local physical world and walk after their simulated position. What happens to those bodies stays
// in this session, with one exception: a building hit by the player's vehicle is reported to the core as one severity from 0 to 1.
import { loadPhysics, TICK } from './physics.js';
import { World } from './world.js';
import { cityScene } from './scenes.js';
import { Library } from './pose.js';
import { PhysicalView } from './view.js';
import { Player } from './player.js';
import { Hud } from './hud.js';
import { severity } from './health.js';

const REACH = 240, NEAR = 70, FAR = 85, BODIES = 45, FACADE = [6, 60], TARGET_BUILDING = 1; // FACADE follows Physics/DamageModel.h, TARGET_BUILDING follows TargetKind
const SIZE = { city_bus: [12.6, 2.6, 3.2], fire_engine: [9, 2.6, 3.2], ambulance: [6.7, 2.2, 2.7], armoured_response: [6.4, 2.4, 2.8], delivery_van: [5.9, 2.1, 2.5], repair_van: [6.5, 2.3, 2.8], rescue_truck: [8.2, 2.6, 3.2], command_vehicle: [6.7, 2.2, 2.8], support_van: [7.3, 2.3, 3], armoured_rescue: [7.2, 2.6, 2.9], forensic_van: [5.9, 2.1, 2.5] };

export class CityWalk {
  /** @param o {scene, camera, canvas, map, load, actors(): Map of the observer's people and vehicles, detail, extra solids, report(building, severity)} */
  static async create(o) {
    const [J, clips, around] = await Promise.all([loadPhysics(), fetch('physical/clips.json').then(r => r.json()), o.solids?.(o.start.x, o.start.z, REACH)]);
    return new CityWalk(J, new Library(clips), o, around);
  }
  constructor(J, library, o, around) {
    this.o = o; const at = o.start, up = this.up = at.up || 0, data = around ? { ...cityScene({ name: o.map.name, buildings: [] }, { x: at.x, z: at.z }), solids: [], floor: 200 } : cityScene(o.map, { x: at.x, z: at.z, extra: o.extra });
    this.world = new World(J, data, 1); this.view = new PhysicalView({ J, scene: o.scene, library, data: this.world.scene, load: o.load, statics: false, detail: o.detail }); this.player = new Player(o.canvas); this.hud = new Hud(); this.bodies = new Map(); this.moving = new Set(); this.owed = 0; this.at = at; this.known = new Set(); if (around) this.surround(around, at);
    this.me = this.world.join({ model: o.avatar || 'investigative_agent', x: at.x, y: this.floor(at.x, at.z, up) + 0.3, z: at.z, yaw: at.along }); this.player.start(at.along); this.hud.show(true); this.hud.say('You are on foot. Injuries stay in this session; damage to buildings is reported to the city.'); this.step();
  }
  /** Height of the ground, a little above the paint in a flat city. */
  floor(x, z, about) { return this.o.ground ? this.o.ground(x, z, about) + 0.02 : 0.12; }
  /** Add what has not been added yet to both physical worlds: the shared one and the one for limbs and cameras. */
  surround({ ground, boxes }, at) {
    this.centre = { x: at.x, z: at.z };
    for (const w of [this.world.physics, this.view.local.world]) {
      for (const g of ground) if (!this.known.has(g.key)) w.addGround(g.positions, g.index);
      for (const b of boxes) if (!this.known.has(b.key)) w.addSolid(b);
      w.system.OptimizeBroadPhase();
    }
    for (const g of [...ground, ...boxes]) this.known.add(g.key);
  }
  self() { return this.frame.people.find(p => p.id === this.me); }
  /** Give nearby residents a body, and let go of those who have left. */
  populate() {
    const me = this.world.characters.get(this.me), seen = new Set(); let count = this.bodies.size;
    for (const [key, a] of this.o.actors()) {
      if (a.x === undefined) continue; const p = a.object.position, d = Math.hypot(p.x - me.x, p.z - me.z), b = this.bodies.get(key);
      if (a.person) {
        if (d > FAR || (!b && (d > NEAR || count >= BODIES))) continue; seen.add(key);
        if (!b) { const c = this.world.addCharacter({ model: a.id || 'civilian_a', role: 'shadow', x: p.x, y: p.y + 0.02, z: p.z, yaw: a.object.rotation.y, target: { x: p.x, z: p.z } }); this.bodies.set(key, { id: c.id, actor: a }); count++; a.object.visible = false; continue; }
        const c = this.world.characters.get(b.id); this.world.brains.get(b.id).memory.target = { x: p.x, z: p.z }; a.object.visible = false; if (b.actor !== a) b.actor = a;
        // The core moves on whatever happens here, so somebody left far behind catches up out of the way of the player.
        if (c.mode === 'move' && Math.hypot(p.x - c.x, p.z - c.z) > 18 && d > 12) { c.capsule.place(p.x, p.y + 0.02, p.z); c.take(); }
      } else if (d < FAR && !/boat|vessel|helicopter/.test(a.id || '')) { const [length, width, height] = SIZE[a.id] || [4.9, 1.9, 1.5]; seen.add(key); this.moving.add(key); this.world.traffic(key, { x: p.x, y: p.y, z: p.z, yaw: a.object.rotation.y, length, width, height }); }
    }
    for (const [key, b] of this.bodies) if (!seen.has(key)) { b.actor.object.visible = true; this.world.removeCharacter(b.id); this.bodies.delete(key); }
    for (const key of this.moving) if (!seen.has(key)) this.world.traffic(key, null), this.moving.delete(key);
  }
  step() {
    const me = this.world.characters.get(this.me);
    if (this.o.solids && !this.asked && Math.hypot(me.x - this.centre.x, me.z - this.centre.z) > REACH / 3) { this.asked = true; const at = { x: me.x, z: me.z }; this.o.solids(at.x, at.z, REACH).then(a => { if (!this.gone) this.surround(a, at); this.asked = false; }); }
    this.populate(); const car = this.frame && this.self()?.vehicle; this.world.control(this.me, this.player.intent(car !== null && car !== undefined)); this.world.tick(); this.frame = this.world.frame(this.me); this.view.push(this.frame); this.hud.hear(this.frame.events, this.me);
    for (const e of this.frame.events) if (e.type === 'crash' && e.driver === this.me) this.crash(e);
  }
  crash(e) {
    const s = severity(...FACADE, e.jolt); if (s <= 0) return; let best = null, near = 2.5;
    for (const b of this.o.map.buildings) {
      const c = Math.cos(b.h || 0), s = Math.sin(b.h || 0), dx = e.x - b.x, dz = e.z - b.y, d = Math.hypot(Math.max(0, Math.abs(dx * c + dz * s) - b.w / 2), Math.max(0, Math.abs(dz * c - dx * s) - b.d / 2)); if (d < near) near = d, best = b;
    }
    if (best) this.o.report(TARGET_BUILDING, best.id, Math.round(s * 1000) / 1000);
  }
  update(dt) {
    this.owed = Math.min(this.owed + dt, 0.12); while (this.owed >= TICK) { this.owed -= TICK; this.step(); }
    this.view.draw(this.owed / TICK, dt, this.o.camera); const f = this.view.figures.get(this.me), p = this.self(), car = p.vehicle !== null; if (f) this.player.camera(this.o.camera, { x: f.x, y: f.y, z: f.z, low: p.mode === 'down' || p.stance === 'crouch' }, dt, car, (...a) => this.view.local.world.ray(...a), p.yaw); this.hud.update(p, this.frame);
  }
  free() { this.gone = true; for (const b of this.bodies.values()) b.actor.object.visible = true; this.player.free(); this.hud.free(); this.view.free(); this.world.free(); }
}
