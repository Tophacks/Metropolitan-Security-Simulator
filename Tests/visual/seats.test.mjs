// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { TIME, getIn, getOut, seatOf } from '../../Tools/command_centre/static/seats.js';

const car = yaw => ({ x: 10, z: -4, yaw, wide: 1.9, long: 4.9, heavy: false });
const local = (c, x, z) => { const dx = x - c.x, dz = z - c.z; return [dx * Math.cos(c.yaw) - dz * Math.sin(c.yaw), dx * Math.sin(c.yaw) + dz * Math.cos(c.yaw)]; };
test('people take the seat on their own side, and the door stands outside the vehicle', () => {
  for (const yaw of [0, 0.7, 2.5, -1.9]) for (const side of [-1, 1]) {
    const c = car(yaw), cos = Math.cos(yaw), sin = -Math.sin(yaw), w = seatOf(c, c.x + cos * 0.4 - sin * side * 1.8, c.z + sin * 0.4 + cos * side * 1.8);
    const seat = local(c, ...w.seat), door = local(c, ...w.door);
    assert.ok(seat[1] * side > 0.2 && seat[1] * side < 0.6, `seat ${seat}`); assert.ok(door[1] * side > c.wide / 2, `door ${door}`); assert.ok(Math.abs(seat[0] - door[0]) < 1e-9);
  }
});
test('nobody jumps: both ways begin and end where they should and no step is faster than a quick walk', () => {
  const c = car(0.4), from = { x: 11, z: -2.2, yaw: 2 }, w = seatOf(c, from.x, from.z);
  for (const [way, time, start, end] of [[t => getIn(w, from, t), TIME.in, [from.x, from.z], w.seat], [t => getOut(w, from, t), TIME.out, w.seat, [from.x, from.z]]]) {
    const near = (p, q) => assert.ok(Math.hypot(p.x - q[0], p.z - q[1]) < 1e-6, JSON.stringify([p, q])); near(way(0), start); near(way(time), end); assert.ok(way(time).done && !way(time - 0.05).done);
    for (let t = 0, last = way(0); t < time; t += 1 / 60) { const p = way(t); assert.ok(Math.hypot(p.x - last.x, p.z - last.z) * 60 < 3.2, `speed at ${t}`); assert.ok(p.y >= 0 && p.y <= w.y); last = p; }
  }
});
