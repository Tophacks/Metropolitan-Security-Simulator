// SPDX-License-Identifier: Apache-2.0
// Vehicles as game objects: who may drive, how input becomes motion, and what happens when they hit people or things.
import { TICK } from './physics.js';
import { severity } from './health.js';
import { harm } from './combat.js';

const layout = (front, rear, half) => [[front, -half], [front, half], [rear, -half], [rear, half]]; // front left, front right, rear left, rear right
/** Sizes follow CityAssets/registry.json and a test compares them. `driver` places the origin of a seated person, so that the hips meet the seat. */
export const SPECS = {
  sedan: { name: 'sedan', length: 4.91, width: 1.88, height: 1.46, clear: 0.2, radius: 0.34, mass: 1450, torque: 520, wheels: layout(1.475, -1.375, 0.8075), driver: [0.117, -0.04, -0.36] },
  hatchback: { name: 'hatchback', length: 4.14, width: 1.8, height: 1.5, clear: 0.19, radius: 0.315, mass: 1200, torque: 430, wheels: layout(1.33, -1.23, 0.7775), driver: [0.029, -0.02, -0.36] },
  suv: { name: 'SUV', length: 4.98, width: 1.96, height: 1.85, clear: 0.25, radius: 0.385, mass: 1900, torque: 620, wheels: layout(1.5, -1.4, 0.8525), driver: [0.206, 0.12, -0.36] },
  patrol_car: { name: 'patrol car', length: 5, width: 1.88, height: 1.46, clear: 0.2, radius: 0.34, mass: 1550, torque: 600, wheels: layout(1.475, -1.375, 0.8075), driver: [0.117, -0.04, -0.36] },
};

/** People touched by a moving box: {x, y, z, vx, vz, length, width, height, hits}. fx, fz is where its front points. */
export function runOver(world, box, fx, fz) {
  for (const [id, t] of box.hits) if (t < world.now - 60) box.hits.delete(id);
  if (Math.hypot(box.vx, box.vz) < 1.5) return;
  for (const p of world.near(box.x, box.z, box.length / 2 + 0.8)) {
    if (p.untouchable() || box.hits.has(p.id) || p.y > box.y + box.height - 0.2) continue;
    const dx = p.x - box.x, dz = p.z - box.z, a = dx * fx + dz * fz, b = -dx * fz + dz * fx, ha = box.length / 2 + 0.36, hb = box.width / 2 + 0.36;
    if (Math.abs(a) > ha || Math.abs(b) > hb) continue;
    // Outward normal of the nearer side, and how fast that side moves toward the person.
    const end = ha - Math.abs(a) < hb - Math.abs(b), nx = end ? fx * Math.sign(a) : -fz * Math.sign(b), nz = end ? fz * Math.sign(a) : fx * Math.sign(b), closing = (box.vx - p.vx) * nx + (box.vz - p.vz) * nz;
    if (closing < 1.6) continue;
    box.hits.set(p.id, world.now); harm(world, p, { amount: 80 * severity(2, 15, closing), floor: true, push: closing * 0.75, lift: Math.min(3, closing * 0.22), dx: nx, dz: nz, zone: world.random() < 0.6 ? 'legs' : 'torso', cause: 'vehicle', driver: box.driver ?? null });
  }
}

export class Vehicle {
  constructor(world, id, { model, x, y = 0.05, z, yaw = 0 }) {
    this.id = id; this.model = model; this.spec = SPECS[model]; this.body = world.physics.addVehicle(this.spec, x, y, z, yaw);
    this.seat = { key: 'drive:' + id, claim: null, vehicle: this }; this.controls = { throttle: 0, steer: 0, brake: 1 }; this.steering = 0; this.damage = 0; this.upset = 0; this.hits = new Map(); this.driver = null; this.track();
  }
  track() { const b = this.body, { qx, qy, qz, qw } = b; this.x = b.x; this.y = b.y; this.z = b.z; this.fx = 1 - 2 * (qy * qy + qz * qz); this.fz = 2 * (qx * qz - qw * qy); this.up = 1 - 2 * (qx * qx + qz * qz); this.yaw = Math.atan2(-this.fz, this.fx); this.along = b.vx * this.fx + b.vz * this.fz; this.speed = Math.hypot(b.vx, b.vz); }
  /** Vehicle space to world space. */
  point(x, y, z) {
    const { qx, qy, qz, qw } = this.body, tx = 2 * (qy * z - qz * y), ty = 2 * (qz * x - qx * z), tz = 2 * (qx * y - qy * x);
    return { x: this.x + x + qw * tx + qy * tz - qz * ty, y: this.y + y + qw * ty + qz * tx - qx * tz, z: this.z + z + qw * tz + qx * ty - qy * tx };
  }
  /** Before the physics step: turn the driver's wishes into pedal positions. */
  steer(world) {
    const ch = this.seat.claim === null ? null : world.characters.get(this.seat.claim); this.driver = ch?.mode === 'seated' ? ch.id : null;
    let { throttle, steer, brake } = this.driver === null ? { throttle: 0, steer: 0, brake: 0 } : this.controls;
    if (throttle * this.along < 0 && Math.abs(this.along) > 1.2) brake = Math.max(brake, Math.abs(throttle)), throttle = 0; // the opposite pedal slows down first
    if (throttle > 0 && this.along > 24) throttle = 0; if (throttle < 0 && this.along < -6) throttle = 0;
    throttle *= 1 - 0.5 * this.damage; const want = steer / (1 + Math.abs(this.along) / 12); this.steering += Math.max(-3 * TICK, Math.min(3 * TICK, want - this.steering));
    this.body.drive(throttle, this.steering, brake, this.driver === null ? 1 : 0); this.before = [this.body.vx, this.body.vz];
    this.upset = this.up < 0.4 && this.speed < 1 ? this.upset + 1 : 0; if (this.upset > 150) this.body.right(this.yaw), this.upset = 0;
  }
  /** After the physics step: crashes are read from the sudden change of speed. */
  settle(world) {
    this.body.read(); this.track();
    const jolt = Math.hypot(this.body.vx - this.before[0], this.body.vz - this.before[1]);
    if (jolt > 2.5) {
      const s = severity(2, 26, jolt), end = this.spec.length / 2 * (this.before[0] * this.fx + this.before[1] * this.fz < 0 ? -1 : 1); // the end that led before the impact
      this.damage = this.damage + s - this.damage * s; world.emit('crash', { id: this.id, jolt: Math.round(jolt * 100) / 100, driver: this.driver, x: this.x + this.fx * end, z: this.z + this.fz * end });
      const d = this.driver !== null && world.characters.get(this.driver); if (d && jolt > 6) harm(world, d, { amount: 55 * severity(6, 14, jolt), zone: 'torso', cause: 'crash' });
    }
    runOver(world, { x: this.x, y: this.y, z: this.z, vx: this.body.vx, vz: this.body.vz, hits: this.hits, ...this.spec, driver: this.driver }, this.fx, this.fz);
  }
  state() { const b = this.body; return [this.id, b.x, b.y, b.z, b.qx, b.qy, b.qz, b.qw, b.vx, b.vy, b.vz, this.damage, this.steering, this.seat.claim]; }
}
