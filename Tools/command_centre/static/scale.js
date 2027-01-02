// SPDX-License-Identifier: Apache-2.0
// Keeps the picture fluid by drawing less of it. Nothing here is known to the simulation: whoever is not drawn goes on living there.
//   Sight    whether a house hides somebody, from the plans of the houses
//   Adapt    a coarser picture when the computer cannot keep up, and a finer one again when it can
const CELL = 40;
export class Sight {
  /** Every house counts as a little smaller than its plan, so that nobody vanishes who can be seen past a corner. */
  constructor(buildings, storey = 3.1) { this.cells = new Map(); this.query = 0; this.edgeA = {}; this.edgeB = {}; for (const b of buildings) { const w = b.w / 2 - 2.5, d = b.d / 2 - 2.5; if (!(b.floors > 0)) continue; const o = { x: b.x, z: b.y, w, d, c: Math.cos(b.h || 0), s: Math.sin(b.h || 0), foot: b.z || 0, top: (b.z || 0) + b.floors * storey * 0.85 }, r = Math.hypot(w, d) + 3.6; for (let i = Math.floor((b.x - r) / CELL); i <= Math.floor((b.x + r) / CELL); i++) for (let j = Math.floor((b.y - r) / CELL); j <= Math.floor((b.y + r) / CELL); j++) { const k = i + ',' + j; if (!this.cells.has(k)) this.cells.set(k, []); this.cells.get(k).push(o); } } }
  /** Whether a place lies inside a house, or so close to its wall that the camera would look through it. */
  inside(x, y, z) { return !!this.cells.get(Math.floor(x / CELL) + ',' + Math.floor(z / CELL))?.some(o => { const dx = x - o.x, dz = z - o.z; return y < o.top / 0.85 - o.foot * (1 / 0.85 - 1) + 0.5 && y > o.foot - 3 && Math.abs(dx * o.c + dz * o.s) < o.w + 3 && Math.abs(dz * o.c - dx * o.s) < o.d + 3; }); }
  crosses(o, a, b) {
    if (o.w < 1.5 || o.d < 1.5) return false;
    const ax0 = a.x - o.x, az0 = a.z - o.z, bx0 = b.x - o.x, bz0 = b.z - o.z;
    const ax = ax0 * o.c + az0 * o.s, az = az0 * o.c - ax0 * o.s;
    const bx = bx0 * o.c + bz0 * o.s, bz = bz0 * o.c - bx0 * o.s;
    let lo = 0, hi = 1;
    // The same slab intersection without allocating arrays and a closure per building.
    const dx = bx - ax, dz = bz - az;
    if (Math.abs(dx) < 1e-9) { if (Math.abs(ax) > o.w) return false; }
    else { const t0 = (-o.w - ax) / dx, t1 = (o.w - ax) / dx; lo = Math.max(lo, Math.min(t0, t1)); hi = Math.min(hi, Math.max(t0, t1)); if (lo >= hi) return false; }
    if (Math.abs(dz) < 1e-9) { if (Math.abs(az) > o.d) return false; }
    else { const t0 = (-o.d - az) / dz, t1 = (o.d - az) / dz; lo = Math.max(lo, Math.min(t0, t1)); hi = Math.min(hi, Math.max(t0, t1)); if (lo >= hi) return false; }
    return a.y + (b.y - a.y) * lo < o.top && a.y + (b.y - a.y) * hi < o.top;
  }
  /** Whether one house stands between the eye and both sides of what is there. */
  hidden(eye, x, y, z, half = 1) {
    const dx = x - eye.x, dz = z - eye.z, n = Math.hypot(dx, dz); if (n < 30) return false;
    const sx = -dz / n * half, sz = dx / n * half, a = this.edgeA, b = this.edgeB, query = ++this.query;
    a.x = x + sx; a.y = y; a.z = z + sz; b.x = x - sx; b.y = y; b.z = z - sz;
    let lastI, lastJ;
    for (let t = 0; t <= n; t += CELL / 2) {
      const i = Math.floor((eye.x + dx * t / n) / CELL), j = Math.floor((eye.z + dz * t / n) / CELL);
      if (i === lastI && j === lastJ) continue; lastI = i; lastJ = j;
      const l = this.cells.get(i + ',' + j);
      if (l) for (const o of l) { if (o.query === query) continue; o.query = query; if (this.crosses(o, eye, a) && this.crosses(o, eye, b)) return true; }
    }
    return false;
  }
}
const STEPS = [1, 0.85, 0.7, 0.58];
export class Adapt {
  constructor(changed) { this.changed = changed; this.on = true; this.step = 0; this.slow = 0; this.quick = 0; this.last = 16; }
  get scale() { return this.on ? STEPS[this.step] : 1; }
  get plain() { return this.on && this.step >= 3; }
  /** @param ms time of one picture. Three seconds below 45 pictures make it coarser, ten above 57 finer; single hitches do not count. */
  frame(ms) {
    if (!this.on || ms > 400) return; this.last += (ms - this.last) * 0.1; const s = ms / 1000; this.rest = Math.max(0, this.rest - s);
    if (this.trial && (this.trial.t += s) > 3) { const helped = this.last < this.trial.ms * 0.93; this.trial = null; if (!helped) { this.step--; this.rest = 60; this.slow = 0; this.changed(); return; } } // the size of the picture is not what makes it slow, or the screen shows no more
    this.slow = this.last > 22 ? this.slow + s : 0; this.quick = this.last < 17.6 ? this.quick + s : 0;
    if (this.slow > 3 && !this.trial && !this.rest && this.step < STEPS.length - 1) { this.trial = { t: 0, ms: this.last }; this.step++; this.slow = 0; this.changed(); } else if (this.quick > 10 * (1 + this.back) && this.step > 0) { this.step--; this.quick = 0; this.back++; this.changed(); }
  }
  trial = null; rest = 0;
  back = 0; // every return makes the next one later, so that it does not swing
  set(on) { this.on = on; this.step = 0; this.slow = this.quick = this.back = this.rest = 0; this.trial = null; this.changed(); }
}
