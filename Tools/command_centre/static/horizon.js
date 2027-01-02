// SPDX-License-Identifier: Apache-2.0
// Which buildings nobody can see because others stand before them. Around the eye the horizon is kept as the steepest slope that is covered in each
// of many directions. Everything errs on the side of drawing: what covers is the solid core of a building, made smaller by the distance the eye may
// move until the next choice, and what is covered is its whole box, made larger by the same distance. No drawing and no state of the city here.
const WAYS = 2048, TURN = Math.PI * 2, GRID = 28, LOWEST = 6;

/** Up to three solid blocks [x0, z0, x1, z1, top] inside a model, from its triangles: where its roof, seen from above, is at least that high. */
export function cores(position, index, lo, hi) {
  const w = (hi[0] - lo[0]) / GRID, d = (hi[2] - lo[2]) / GRID, roof = new Float32Array(GRID * GRID).fill(-Infinity); if (!(w > 0 && d > 0)) return [];
  for (let t = 0; t < index.length; t += 3) {
    const [a, b, c] = [index[t] * 3, index[t + 1] * 3, index[t + 2] * 3], ax = position[a], az = position[a + 2], bx = position[b], bz = position[b + 2], cx = position[c], cz = position[c + 2], area = (bz - cz) * (ax - cx) + (cx - bx) * (az - cz);
    if (Math.abs(area) < 1e-6) continue;
    const i0 = Math.max(0, Math.ceil((Math.min(ax, bx, cx) - lo[0]) / w - 0.5)), i1 = Math.min(GRID - 1, Math.floor((Math.max(ax, bx, cx) - lo[0]) / w - 0.5)), j0 = Math.max(0, Math.ceil((Math.min(az, bz, cz) - lo[2]) / d - 0.5)), j1 = Math.min(GRID - 1, Math.floor((Math.max(az, bz, cz) - lo[2]) / d - 0.5));
    for (let i = i0; i <= i1; i++) for (let j = j0; j <= j1; j++) {
      const x = lo[0] + (i + 0.5) * w, z = lo[2] + (j + 0.5) * d, u = ((bz - cz) * (x - cx) + (cx - bx) * (z - cz)) / area, v = ((cz - az) * (x - cx) + (ax - cx) * (z - cz)) / area; if (u < 0 || v < 0 || u + v > 1) continue;
      const y = u * position[a + 1] + v * position[b + 1] + (1 - u - v) * position[c + 1]; if (y > roof[i * GRID + j]) roof[i * GRID + j] = y;
    }
  }
  const out = [], heights = [...new Set([0.97, 0.85, 0.7, 0.5, 0.3, 0.15].map(f => lo[1] + (hi[1] - lo[1]) * f))].filter(h => h - lo[1] >= LOWEST);
  for (const h of heights) {
    const r = largest(roof, h); if (!r) continue;
    const [i0, j0, i1, j1] = r, box = [lo[0] + (i0 + 0.5) * w, lo[2] + (j0 + 0.5) * d, lo[0] + (i1 + 0.5) * w, lo[2] + (j1 + 0.5) * d, h], size = (box[2] - box[0]) * (box[3] - box[1]); // from middle to middle of the outer squares
    if (size > 20 && !out.some(o => (o[2] - o[0]) * (o[3] - o[1]) > size * 0.85)) out.push(box);
    if (out.length === 3) break;
  }
  return out;
}
/** The largest rectangle of squares that are all at least `h` high, as [i0, j0, i1, j1]. */
function largest(roof, h) {
  const run = new Int32Array(GRID); let best = 0, out = null;
  for (let i = 0; i < GRID; i++) {
    for (let j = 0; j < GRID; j++) run[j] = roof[i * GRID + j] >= h ? run[j] + 1 : 0;
    for (let j = 0; j < GRID; j++) { let low = run[j]; for (let k = j; k < GRID && low; k++) { low = Math.min(low, run[k]); const size = (low - 1) * (k - j); if (size > best) best = size, out = [i - low + 1, j, i, k]; } }
  }
  return out;
}

export class Horizon {
  constructor() { this.slope = new Float64Array(WAYS); }
  /** @param slack how far the eye may move before the next choice. */
  from(x, y, z, slack) { this.slope.fill(-Infinity); this.x = x; this.y = y; this.z = z; this.slack = slack; }
  /** A solid block stands at (px, pz), turned by the directions (c, s) of its x axis. Returns false when it is too small or the eye too near. */
  cover(px, pz, c, s, x0, z0, x1, z1, top) {
    const k = this.slack; x0 += k; z0 += k; x1 -= k; z1 -= k; if (x1 - x0 < 1 || z1 - z0 < 1) return false;
    // The eye in the axes of the block, where the block lies along them
    const ex = (this.x - px) * c + (this.z - pz) * s, ez = -(this.x - px) * s + (this.z - pz) * c; if (ex > x0 - 1 && ex < x1 + 1 && ez > z0 - 1 && ez < z1 + 1) return false;
    const rise = top - k - this.y, mid = Math.atan2((z0 + z1) / 2 - ez, (x0 + x1) / 2 - ex); let from = 0, to = 0;
    for (const [x, z] of [[x0, z0], [x1, z0], [x1, z1], [x0, z1]]) { let a = Math.atan2(z - ez, x - ex) - mid; a -= TURN * Math.round(a / TURN); from = Math.min(from, a); to = Math.max(to, a); }
    const turn = Math.atan2(s, c) + mid, first = Math.ceil((turn + from) / TURN * WAYS), last = Math.floor((turn + to) / TURN * WAYS); // only directions between two lines that both meet it
    let before = null;
    for (let i = first; i <= last; i++) {
      const a = i / WAYS * TURN - turn + mid, dx = Math.cos(a), dz = Math.sin(a), ux = (x0 - ex) / dx, vx = (x1 - ex) / dx, uz = (z0 - ez) / dz, vz = (z1 - ez) / dz;
      const enter = Math.max(Math.min(ux, vx), Math.min(uz, vz)), leave = Math.min(Math.max(ux, vx), Math.max(uz, vz)), here = enter < leave && enter > 0 ? rise / (rise > 0 ? enter : leave) : -Infinity;
      if (before !== null) { const q = ((i - 1) % WAYS + WAYS) % WAYS, v = Math.min(before, here); if (v > this.slope[q]) this.slope[q] = v; }
      before = here;
    }
    return true;
  }
  /** Whether a box of half width `r` around (x, z) that reaches up to `top` is completely behind what was covered so far. */
  hides(x, z, r, top) {
    const dx = x - this.x, dz = z - this.z, d = Math.hypot(dx, dz), wide = r + this.slack; if (d <= wide * 1.05) return false;
    const rise = top + this.slack - this.y, need = rise / (rise > 0 ? d - wide : d + wide), mid = Math.atan2(dz, dx), half = Math.asin(wide / d), last = Math.floor((mid + half) / TURN * WAYS);
    for (let i = Math.floor((mid - half) / TURN * WAYS); i <= last; i++) if (this.slope[(i % WAYS + WAYS) % WAYS] < need) return false;
    return true;
  }
}
