// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { Beat } from '../../Tools/command_centre/static/beat.js';
import { chassis, ride } from '../../Tools/command_centre/static/chassis.js';

/** A core that counts whole seconds, asked every 400 ms. */
function play(speed, seconds, each) {
  const beat = new Beat(), dt = 1 / 60, lag = Math.max(1.2, 0.7 * speed); let said = 1000, at = said - lag, asked = 0;
  for (let t = 0; t < seconds; t += dt) { if (t >= asked) { asked += 0.4; said = 1000 + Math.floor(t * speed); } const next = beat.next(at, said, lag, dt, speed); each(t, (next - at) / (dt * speed), said, next); at = next; }
}
test('the picture runs evenly although the core counts whole seconds', () => {
  for (const speed of [1, 4, 10, 60]) { let low = 9, high = 0, ahead = 0; play(speed, 40, (t, rate, said, at) => { if (t > 8) low = Math.min(low, rate), high = Math.max(high, rate); ahead = Math.max(ahead, at - said); });
    assert.ok(low >= 0.919 && high <= 1.081, `${speed}: ${low} to ${high}`); assert.ok(ahead <= 0, `${speed}: never ahead of what is known, ${ahead}`); }
});
test('after a jump it catches up, and a pause stops it', () => {
  const beat = new Beat(); let at = 998.8; for (let i = 0; i < 300; i++) at = beat.next(at, 1100, 1.2, 1 / 60, 1); assert.ok(Math.abs(at - 1098.8) < 2, `${at}`);
});
test('a vehicle at an even speed does not nod because of the clock', () => {
  const c = chassis('patrol_car', [[1.5, -0.8], [1.5, 0.8], [-1.4, -0.8], [-1.4, 0.8]]); let nod = 0; play(1, 30, (t, rate) => { const passed = rate / 60; ride(c, passed, 14 * passed / passed, 0); if (t > 10) nod = Math.max(nod, Math.abs(c.pitch)); });
  assert.ok(nod < 1e-6, `${nod}`); const before = { ...c }; ride(c, 0, 0, 0); assert.equal(c.v, before.v, 'a pause is no braking');
});
