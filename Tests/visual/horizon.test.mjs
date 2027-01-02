// SPDX-License-Identifier: Apache-2.0
// What the horizon hides is really hidden: every claim is checked with rays from the eye and from places it may have moved to.
import test from 'node:test';
import assert from 'node:assert/strict';
import { cores, Horizon } from '../../Tools/command_centre/static/horizon.js';

let seed = 7; const rnd = () => (seed = (seed * 1103515245 + 12345) % 2147483648) / 2147483648, of = (a, b) => a + (b - a) * rnd();
const block = (x0, y0, z0, x1, y1, z1) => { const p = [[x0, y0, z0], [x1, y0, z0], [x1, y0, z1], [x0, y0, z1], [x0, y1, z0], [x1, y1, z0], [x1, y1, z1], [x0, y1, z1]].flat(); return [p, [0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6, 3, 0, 4, 3, 4, 7]]; };
/** Whether the line from a to b passes through a turned block that stands on ground far below. */
function crosses(a, b, k) {
  const into = p => [(p[0] - k.x) * k.c + (p[2] - k.z) * k.s, p[1], -(p[0] - k.x) * k.s + (p[2] - k.z) * k.c], p = into(a), q = into(b), lo = [k.b[0], -1e6, k.b[1]], hi = [k.b[2], k.b[4], k.b[3]]; let t0 = 0, t1 = 1;
  for (let i = 0; i < 3; i++) { const d = q[i] - p[i]; if (Math.abs(d) < 1e-12) { if (p[i] < lo[i] || p[i] > hi[i]) return false; continue; } const u = (lo[i] - p[i]) / d, v = (hi[i] - p[i]) / d; t0 = Math.max(t0, Math.min(u, v)); t1 = Math.min(t1, Math.max(u, v)); }
  return t0 < t1;
}
test('nothing that is called hidden can be seen, wherever the eye moves until the next choice', () => {
  const h = new Horizon(); let hidden = 0, asked = 0;
  for (let town = 0; town < 60; town++) {
    const blocks = Array.from({ length: 40 }, () => { const a = of(0, 6.3), d = of(30, 300), w = of(6, 30), l = of(6, 30), t = of(0, 6.3); return { x: Math.cos(a) * d, z: Math.sin(a) * d, c: Math.cos(t), s: Math.sin(t), b: [-w, -l, w, l, of(8, 160)] }; });
    const slack = 4, eye = [0, town % 3 ? 2 : of(20, 200), 0]; h.from(...eye, slack); for (const k of blocks) h.cover(k.x, k.z, k.c, k.s, ...k.b);
    for (let n = 0; n < 60; n++) {
      const a = of(0, 6.3), d = of(360, 900), r = of(5, 30), top = of(5, 150), x = Math.cos(a) * d, z = Math.sin(a) * d; asked++; if (!h.hides(x, z, r, top)) continue; hidden++;
      for (let ray = 0; ray < 60; ray++) { const m = of(0, 6.3), up = of(-1, 1), flat = Math.sqrt(1 - up * up) * slack * 0.999, from = [eye[0] + Math.cos(m) * flat, eye[1] + up * slack * 0.999, eye[2] + Math.sin(m) * flat], q = of(0, 6.3), at = [x + Math.cos(q) * r, of(0, 1) < 0.5 ? top : of(0, top), z + Math.sin(q) * r]; assert.ok(blocks.some(k => crosses(from, at, k)), `town ${town}`); }
    }
  }
  assert.ok(hidden > asked * 0.15, `${hidden} of ${asked}`);
});
test('the solid core of a building leaves out its lower parts, wings and courts', () => {
  const join = (...l) => { const p = [], t = []; for (const [q, i] of l) { const n = p.length / 3; p.push(...q); t.push(...i.map(k => k + n)); } return [p, t]; };
  const [p, t] = join(block(0, 0, 0, 40, 15, 40), block(10, 15, 10, 30, 100, 30)), c = cores(p, t, [0, 0, 0], [40, 100, 40]);
  assert.equal(c.length, 2); const [tower, base] = c; assert.ok(tower[0] >= 10 && tower[2] <= 30 && tower[2] - tower[0] > 15 && tower[4] === 97); assert.ok(base[0] >= 0 && base[2] - base[0] > 35 && base[4] === 15);
  const [u, v] = join(block(0, 0, 0, 40, 30, 8), block(0, 0, 0, 8, 30, 40), block(32, 0, 0, 40, 30, 40)); for (const b of cores(u, v, [0, 0, 0], [40, 30, 40])) assert.ok(b[3] <= 8 || b[2] <= 8 || b[0] >= 32, 'not over the court');
  const [f, g] = block(0, 0, 0, 20, 4, 20); assert.deepEqual(cores(f, g, [0, 0, 0], [20, 4, 20]), [], 'a shed covers nothing');
});
test('an eye inside or right beside a block is not covered by it', () => { const h = new Horizon(); h.from(0, 2, 0, 4); assert.equal(h.cover(0, 0, 1, 0, -20, -20, 20, 20, 50), false); assert.equal(h.hides(200, 0, 5, 10), false); assert.equal(h.cover(60, 0, 1, 0, -20, -20, 20, 20, 90), true); assert.equal(h.hides(200, 0, 5, 10), true); assert.equal(h.hides(200, 0, 5, 400), false); assert.equal(h.hides(-200, 0, 5, 10), false); });
