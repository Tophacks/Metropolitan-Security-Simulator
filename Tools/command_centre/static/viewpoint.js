// SPDX-License-Identifier: Apache-2.0
// The camera that the player moves. It only turns input and time into a place and a direction: no page, no drawing, no simulation, so the city, the
// replays and the training yard use the same one, and the clock of the simulation does not matter to it.
//   free, street                 the eye is moved; street keeps it at the height of a person
//   strategic, tactical, follow  a place is looked at from a distance; follow keeps it on somebody or something
// Directions: yaw 0 looks along +x, pitch is negative downwards.
export const REACH = { // nearest and farthest distance, steepest and flattest angle, and where it begins
  strategic: { near: 150, far: 5000, low: -1.55, high: -0.45, start: 1100, tilt: -0.95 },
  tactical: { near: 7, far: 260, low: -1.52, high: -0.12, start: 42, tilt: -0.78 },
  follow: { near: 2, far: 140, low: -1.45, high: 0.35, start: 12, tilt: -0.28 },
};
export const EYE = 1.75;
export const DEFAULTS = { speed: 1, smooth: 1, fov: 55, sense: 1, collide: true, track: true, flat: false };
export const LIMITS = { speed: [0.1, 12], smooth: [0, 3], fov: [15, 100], sense: [0.2, 3] };
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v)), turned = a => Math.atan2(Math.sin(a), Math.cos(a));
/** Share of the way that is gone after dt when `tau` seconds bring it to 63 %. The same at every frame rate. */
export const share = (dt, tau) => tau <= 0 ? 1 : 1 - Math.exp(-dt / tau);

/** Keeps only what is a number within its limits, so that a damaged setting cannot lose the camera. */
export function settings(kept) {
  const out = { ...DEFAULTS };
  for (const [k, v] of Object.entries(kept || {})) if (k in LIMITS ? Number.isFinite(v) : typeof v === typeof DEFAULTS[k]) out[k] = k in LIMITS ? clamp(v, ...LIMITS[k]) : v;
  return out;
}

export class Viewpoint {
  /** @param ground (x, z, about) => height of the ground there @param solid (x, y, z) => whether a building is there; used when `collide` is on */
  constructor({ ground = () => 0, solid = () => false, set = {} } = {}) {
    this.ground = ground; this.solid = solid; this.set = settings(set); this.mode = 'free';
    this.eye = { x: 0, y: 10, z: 0 }; this.at = { x: 0, y: 0, z: 0 }; this.yaw = 0; this.pitch = -0.4; this.dist = 40;
    this.v = { x: 0, y: 0, z: 0 }; this.want = { yaw: 0, pitch: -0.4, dist: 40 }; this.tracking = false; this.held = false; this.near = 1;
  }
  get orbits() { return this.mode in REACH; }
  get way() { const c = Math.cos(this.pitch); return { x: Math.cos(this.yaw) * c, y: Math.sin(this.pitch), z: Math.sin(this.yaw) * c }; }

  /** Take over from any other camera without a jump: `eye` and `way` are where it is and looks, `at` what it looks at if that is known. */
  take(mode, eye, way, { at = null, dist = null } = {}) {
    const flat = Math.hypot(way.x, way.z); this.mode = mode; this.v = { x: 0, y: 0, z: 0 }; this.held = false;
    if (flat > 1e-4) this.yaw = Math.atan2(way.z, way.x);
    this.pitch = Math.atan2(way.y, flat); this.eye = { x: eye.x, y: eye.y, z: eye.z };
    if (this.orbits) {
      const r = REACH[mode], g = this.ground(eye.x, eye.z), t = way.y < -0.05 ? Math.min(600, Math.max(0, eye.y - g) / -way.y) : 25;
      this.at = at ? { ...at } : { x: eye.x + way.x * t, y: 0, z: eye.z + way.z * t }; if (!at) this.at.y = this.ground(this.at.x, this.at.z);
      const now = Math.hypot(this.at.x - eye.x, this.at.y - eye.y, this.at.z - eye.z), fits = now >= r.near && now <= r.far && mode !== 'strategic' && now < 3 * r.start;
      this.dist = clamp(dist ?? (fits ? now : r.start), r.near, r.far); this.pitch = this.pitch < r.high - 0.1 && this.pitch > r.low ? this.pitch : r.tilt;
    } else { this.pitch = clamp(this.pitch, -1.5, 1.5); if (mode === 'street') { this.eye.y = this.ground(eye.x, eye.z) + EYE; this.pitch = clamp(this.pitch, -0.35, 0.35); } }
    this.want = { yaw: this.yaw, pitch: this.pitch, dist: this.dist }; this.place(); return this;
  }

  // --- input ------------------------------------------------------------------------------------------------------------------------------
  /** Pixels of the mouse. Around a place the picture follows the hand, from the eye the view does. */
  turn(dx, dy) {
    const s = 0.005 * this.set.sense, r = REACH[this.mode], [lo, hi] = r ? [r.low, r.high] : [-1.5, 1.5];
    this.want.yaw += (r ? 1 : -1) * dx * s; this.want.pitch = clamp(this.want.pitch + (r ? -1 : 1) * dy * s * 0.8, lo, hi);
  }
  /** Drag the ground along with the mouse. Moving by hand ends the following of an incident. */
  pan(dx, dy, height = 700) {
    if (!this.orbits || this.mode === 'follow') return this.turn(dx, dy);
    const m = 2 * this.dist * Math.tan(this.set.fov * Math.PI / 360) / height, c = Math.cos(this.yaw), s = Math.sin(this.yaw), f = dy * m / Math.max(0.35, Math.sin(-this.pitch));
    this.slide(c * f + s * dx * m, s * f - c * dx * m); this.tracking = false;
  }
  /** One notch of a wheel is about 100. Around a place the distance changes, from the eye the camera goes along its view. */
  zoom(delta) {
    const r = REACH[this.mode];
    if (r) this.want.dist = clamp(this.want.dist * Math.exp(delta * 0.0012), r.near, r.far);
    else if (this.mode === 'free') { const k = -delta * 0.0022 * this.pace(), w = this.way; this.v.x += w.x * k * 4; this.v.y += w.y * k * 4; this.v.z += w.z * k * 4; }
    else this.lens(delta * 0.03);
  }
  lens(degrees) { this.set.fov = clamp(this.set.fov + degrees, ...LIMITS.fov); }
  faster(k) { this.set.speed = clamp(this.set.speed * k, ...LIMITS.speed); }
  /** Metres in a second. High up the same key goes farther, so that crossing the city and crossing a street both take a few seconds. */
  pace() {
    if (this.mode === 'street') return 3.2 * this.set.speed;
    return (this.orbits ? 4 + this.dist * 0.9 : 7 + Math.max(0, this.eye.y - this.ground(this.eye.x, this.eye.z, this.eye.y)) * 0.8) * this.set.speed;
  }

  // --- time -------------------------------------------------------------------------------------------------------------------------------
  /** @param keys { ahead, right, up, turn, fast, slow } from -1 to 1 @param target what is followed: { x, y, z, yaw } or null */
  step(dt, keys = {}, target = null) {
    const { ahead = 0, right = 0, up = 0, turn = 0, fast = false, slow = false } = keys, s = this.set.smooth, long = Math.hypot(ahead, right, up) || 1, v = this.pace() * (fast ? 4 : slow ? 0.25 : 1);
    const c = Math.cos(this.yaw), z = Math.sin(this.yaw), go = { x: (c * ahead - z * right) * v / Math.max(1, long), y: (this.mode === 'free' ? up : 0) * v / Math.max(1, long), z: (z * ahead + c * right) * v / Math.max(1, long) };
    const k = share(dt, 0.14 * s), a = share(dt, 0.05 * s), before = { ...this.v };
    for (const i of 'xyz') this.v[i] += (go[i] - this.v[i]) * k;
    if (Math.hypot(this.v.x, this.v.y, this.v.z) < 0.02 * this.set.speed && !ahead && !right && !up) this.v = { x: 0, y: 0, z: 0 };
    this.want.yaw += turn * dt * 1.6; if (this.set.flat && this.mode !== 'street') this.want.pitch = Math.min(this.want.pitch, -0.6); // without perspective a flat view would only show the nearest walls
    this.yaw += (this.want.yaw - this.yaw) * a; this.pitch += (this.want.pitch - this.pitch) * a; this.dist *= Math.exp(Math.log(this.want.dist / this.dist) * share(dt, 0.1 * s));
    const move = i => (before[i] + this.v[i]) / 2 * dt; // even pace whatever the frame rate
    if (this.orbits) {
      if (this.mode !== 'follow' && (ahead || right)) this.tracking = false;
      if (this.mode === 'follow') this.chase(dt, target, 0.07); else if (this.tracking && target) this.chase(dt, target, 0.5);
      else { this.slide(move('x'), move('z')); const g = this.ground(this.at.x, this.at.z); this.at.y += (g - this.at.y) * share(dt, 0.25 * s); }
    } else this.fly(move('x'), move('y'), move('z'), dt);
    this.place(share(dt, 0.1));
  }
  /** Moves the place that is looked at. It passes over houses that are lower than the eye and along those that are higher, where the view would end in a wall. */
  slide(dx, dz) {
    const a = this.at, high = a.y - this.way.y * this.dist, stop = (x, z) => this.set.collide && this.mode !== 'strategic' && this.solid(x, high, z) && !this.solid(a.x, high, a.z);
    if (stop(a.x + dx, a.z)) this.v.x = dx = 0; a.x += dx; if (stop(a.x, a.z + dz)) this.v.z = dz = 0; a.z += dz;
  }
  chase(dt, target, tau) {
    if (!target) return;
    const far = Math.hypot(target.x - this.at.x, target.z - this.at.z), k = far > 400 ? 1 : share(dt, tau * Math.max(0.2, this.set.smooth));
    this.at.x += (target.x - this.at.x) * k; this.at.y += (target.y - this.at.y) * k; this.at.z += (target.z - this.at.z) * k;
    // Behind whoever drives or walks, until the player turns the view.
    if (target.yaw !== undefined && this.behind) { this.want.yaw += turned(target.yaw - this.want.yaw) * share(dt, 0.8); this.want.yaw = this.yaw + turned(this.want.yaw - this.yaw); }
  }
  /** The ground below a height, or null where there is none: then `ground` only gives back the height it was asked about, and whoever kept above that would climb for ever. */
  floor(x, z, about) { const g = this.ground(x, z, about); return g === about && !(this.ground(x, z) > about) ? null : g; }
  fly(dx, dy, dz, dt) {
    const e = this.eye, wall = (x, y, z) => this.set.collide && this.solid(x, y, z) && !this.solid(e.x, e.y, e.z); // whoever is inside already may leave
    if (wall(e.x + dx, e.y, e.z)) this.v.x = dx = 0; e.x += dx; // each way for itself, so that the camera slides along a wall
    if (wall(e.x, e.y, e.z + dz)) this.v.z = dz = 0; e.z += dz;
    if (this.mode === 'street') { const g = this.floor(e.x, e.z, e.y - EYE + 0.4); if (g !== null) e.y += (g + EYE - e.y) * share(dt, 0.09); return; }
    if (wall(e.x, e.y + dy, e.z)) this.v.y = dy = 0; e.y += dy;
    const g = this.floor(e.x, e.z, e.y), least = g === null ? -Infinity : g + 0.4; if (e.y < least) { e.y = least; this.v.y = Math.max(0, this.v.y); }
  }
  /** Where the eye of a view around a place is. It never goes below the ground, and with `collide` it moves softly out of a house. */
  place(soft = 1) {
    if (!this.orbits) return;
    const w = this.way, free = k => { const d = this.dist * k; return !this.solid(this.at.x - w.x * d, this.at.y - w.y * d, this.at.z - w.z * d); };
    let to = 1; // closer, or farther when the place itself lies in a house
    if (this.set.collide && this.mode !== 'strategic' && !free(1)) { const closer = !this.solid(this.at.x, this.at.y + 1, this.at.z); for (let i = 0; i < 14; i++) { to *= closer ? 0.85 : 1.15; if (to * this.dist < 2.5) break; if (free(to)) break; } if (!free(to)) to = 1; }
    this.near += (to - this.near) * soft; const d = this.dist * this.near;
    this.eye = { x: this.at.x - w.x * d, y: this.at.y - w.y * d, z: this.at.z - w.z * d };
    this.eye.y = Math.max(this.eye.y, this.ground(this.eye.x, this.eye.z, this.eye.y) + 0.6);
  }
  /** What to look at from the eye. */
  get goal() { if (this.orbits) return this.at; const w = this.way, e = this.eye; return { x: e.x + w.x, y: e.y + w.y, z: e.z + w.z }; }
  /** Half the height of the picture in metres when there is no perspective: as much as the perspective shows at the place that is looked at. */
  half() { const d = this.orbits ? this.dist : Math.max(6, this.eye.y - this.ground(this.eye.x, this.eye.z, this.eye.y)) * 1.4; return d * Math.tan(this.set.fov * Math.PI / 360); }

  // --- bookmarks --------------------------------------------------------------------------------------------------------------------------
  save() { const r = n => Math.round(n * 1000) / 1000, p = o => [r(o.x), r(o.y), r(o.z)]; return { mode: this.mode === 'follow' ? 'free' : this.mode, eye: p(this.eye), at: p(this.at), yaw: r(this.yaw), pitch: r(this.pitch), dist: r(this.dist), fov: r(this.set.fov), flat: this.set.flat }; }
  load(b) {
    if (!b || !(b.mode in REACH || b.mode === 'free' || b.mode === 'street') || ![...(b.eye || []), ...(b.at || []), b.yaw, b.pitch, b.dist].every(Number.isFinite) || b.eye?.length !== 3 || b.at?.length !== 3) return false;
    const o = ([x, y, z]) => ({ x, y, z }); this.mode = b.mode; this.eye = o(b.eye); this.at = o(b.at); this.yaw = b.yaw; this.pitch = b.pitch; this.dist = Math.max(1, b.dist); this.want = { yaw: b.yaw, pitch: b.pitch, dist: this.dist }; this.v = { x: 0, y: 0, z: 0 }; this.tracking = false;
    this.set = settings({ ...this.set, fov: b.fov, flat: b.flat }); this.place(); return true;
  }
}

/** The way from one picture to the next: starts and ends at rest, and over a long way it rises above the roofs. */
export function passage(from, to) {
  const d = Math.hypot(to.x - from.x, to.y - from.y, to.z - from.z);
  return { time: clamp(0.45 + d / 500, 0.5, 1.6), rise: d > 120 ? Math.min(300, d * 0.22) : 0 };
}
export const ease = t => { t = clamp(t, 0, 1); return t * t * t * (t * (6 * t - 15) + 10); };
