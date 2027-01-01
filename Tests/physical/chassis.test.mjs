// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { J, root, TICK } from './common.mjs';
import { Physics } from '../../Tools/command_centre/static/physical/physics.js';
import { CHASSIS, TRAVEL, chassis, held, ride } from '../../Tools/command_centre/static/chassis.js';

const four = (b = 2.95, t = 1.6) => [[b / 2, -t / 2], [b / 2, t / 2], [-b / 2, -t / 2], [-b / 2, t / 2]];
const drive = (c, seconds, speed, turn = () => 0, dt = 1 / 30) => { let yaw = 0; for (let t = 0; t < seconds; t += dt) { yaw += turn(t) * dt; ride(c, dt, speed(t), yaw); } return c; };

test('wheelbase, height and springs are those of the vehicles in the core', () => {
  const text = readFileSync(new URL('Simulation/Institutions/Fleet.h', root), 'utf8'), specs = {};
  for (const [, kind, row] of text.matchAll(/case VehicleKind::(\w+):\s*(?:\/\/[^\n]*)?\s*return \{([^}]*)\}/g)) specs[kind.replace(/(?!^)([A-Z])/g, '_$1').toLowerCase()] = row.split(',').map(Number);
  specs.other = text.match(/default:\s*return \{([^}]*)\}/)[1].split(',').map(Number);
  for (const [kind, [base, , high, spring]] of Object.entries(CHASSIS)) { assert.ok(specs[kind], kind); assert.deepEqual([base, high, spring], [specs[kind][3], specs[kind][4], specs[kind][11]], kind); }
});

test('a body dives when it brakes, squats when it pulls away, leans out of a bend, and never far', () => {
  const brake = drive(chassis('patrol_car', four()), 1.2, t => 20 - 7 * t), pull = drive(chassis('patrol_car', four()), 1.2, t => 3 * t);
  assert.ok(brake.pitch < -0.005 && pull.pitch > 0.002, `${brake.pitch} ${pull.pitch}`);
  const left = drive(chassis('patrol_car', four()), 1.5, () => 12, () => 0.4), right = drive(chassis('patrol_car', four()), 1.5, () => 12, () => -0.4);
  assert.ok(left.roll > 0.01 && Math.abs(left.roll + right.roll) < 1e-9); // yaw grows to the left, so it leans to its right
  for (const kind of Object.keys(CHASSIS)) { const c = drive(chassis(kind, four(CHASSIS[kind][0], CHASSIS[kind][1])), 2, t => 25 - 25 * (t % 1), t => Math.sin(t * 9) * 3); assert.ok(Math.abs(c.pitch) < 0.2 && Math.abs(c.roll) < 0.35 && Math.abs(c.heave) <= TRAVEL, `${kind} ${c.pitch} ${c.roll}`); }
});

test('it comes to rest level, whatever the frame rate', () => {
  for (const dt of [1 / 144, 1 / 60, 1 / 20, 1 / 7]) { const c = drive(chassis('suv', four()), 5, t => Math.max(0, 10 - 6 * t), () => 0, dt); assert.ok(Math.abs(c.pitch) < 1e-3 && Math.abs(c.roll) < 1e-3, `${dt}: ${c.pitch}`); }
});

test('wheels stay on the road: a kerb under one side tips the body and is taken up by the springs', () => {
  const c = chassis('patrol_car', four()); for (let i = 0; i < 300; i++) ride(c, 1 / 60, 3, 0, [0, 0.1, 0, 0.1]);
  assert.ok(Math.abs(c.heave - 0.05) < 1e-3); assert.ok(c.roll < -0.03, String(c.roll));
  c.wheels.forEach(([, z], i) => { const road = z > 0 ? 0.1 : 0, wheel = c.heave - Math.sin(c.roll) * z + c.drop[i]; assert.ok(Math.abs(wheel - road) < 0.005, `${i}: ${wheel} ${road}`); });
});

test('the core has the last word in a crash, and a jump in time leaves no swing behind', () => {
  const c = chassis('patrol_car', four()); for (let i = 0; i < 60; i++) ride(c, 1 / 60, 0, 0, null, [0.1, 0.3]);
  assert.ok(Math.abs(c.pitch + 0.1) < 1e-3 && Math.abs(c.roll + 0.3) < 1e-3);
  ride(c, 30, 20, 2); assert.equal(c.pitch, 0); assert.equal(c.roll, 0); assert.ok(Number.isFinite(c.steer));
});

test('front wheels point into the bend, also in reverse', () => {
  const ahead = drive(chassis('patrol_car', four()), 1.5, () => 6, () => 0.5), back = drive(chassis('patrol_car', four()), 1.5, () => -6, () => 0.5);
  assert.ok(Math.abs(ahead.steer - Math.atan(2.95 * 0.5 / 6)) < 0.03, String(ahead.steer)); assert.ok(Math.abs(back.steer + ahead.steer) < 0.02);
});

test('the yard\'s physical car and the city\'s drawn one dive the same way and about as far', () => {
  const p = new Physics(J), b = p.addGround ? p.addSolid({ x: 0, y: -0.5, z: 0, hx: 300, hy: 0.5, hz: 300 }) : null, spec = { length: 4.7, width: 1.9, height: 1.45, clear: 0.3, radius: 0.34, mass: 1500, torque: 900, wheels: four() };
  const car = p.addVehicle(spec, 0, 0.1, 0, 0), pitch = () => { const q = car.b.GetRotation(); return Math.asin(Math.max(-1, Math.min(1, 2 * (q.GetX() * q.GetY() + q.GetW() * q.GetZ())))); };
  const c = chassis('patrol_car', four()); c.w = 2 * Math.PI * 1.7; let least = 0, drawn = 0, was = 0, speed = 0;
  for (let i = 0; i < 60 * 9; i++) { car.drive(i > 60 && i < 360 ? 1 : 0, 0, i >= 360 ? 1 : 0, 0); p.step?.() ?? p.tick?.(); car.read(); speed = (car.x - was) / TICK; was = car.x; ride(c, TICK, speed, 0); if (i > 360) least = Math.min(least, pitch()), drawn = Math.min(drawn, c.pitch); }
  assert.ok(least < -0.003, `yard ${least}`); assert.ok(drawn < -0.003, `city ${drawn}`); assert.ok(drawn / least > 0.3 && drawn / least < 3, `yard ${least}, city ${drawn}`);
  p.free?.();
});
assert.ok(held(5, 0.55, 2.95, 10) > 0);
