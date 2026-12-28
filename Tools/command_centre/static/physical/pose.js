// SPDX-License-Identifier: Apache-2.0
// Poses as plain numbers: clip sampling, blending, forward and inverse kinematics. Nothing here needs a renderer, so all of it is tested
// without one. Every rotation is relative to the parent and expressed in character space (X forward, Y up, Z right), starting from the pose
// the models were built in. That is what CityAssets/core/skeleton.py writes, and it fits every character because they share a skeleton.
const Q = 4;
export const mul = (a, i, b, j, o, k) => { const ax = a[i], ay = a[i + 1], az = a[i + 2], aw = a[i + 3], bx = b[j], by = b[j + 1], bz = b[j + 2], bw = b[j + 3]; o[k] = aw * bx + ax * bw + ay * bz - az * by; o[k + 1] = aw * by - ax * bz + ay * bw + az * bx; o[k + 2] = aw * bz + ax * by - ay * bx + az * bw; o[k + 3] = aw * bw - ax * bx - ay * by - az * bz; };
export const turn = (q, i, x, y, z) => { const a = q[i], b = q[i + 1], c = q[i + 2], w = q[i + 3], tx = 2 * (b * z - c * y), ty = 2 * (c * x - a * z), tz = 2 * (a * y - b * x); return [x + w * tx + b * tz - c * ty, y + w * ty + c * tx - a * tz, z + w * tz + a * ty - b * tx]; };
/** Shortest rotation that takes direction a to direction b. */
export function between(a, b) {
  const l = Math.hypot(...a) * Math.hypot(...b) || 1, x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0], w = l + a[0] * b[0] + a[1] * b[1] + a[2] * b[2], n = Math.hypot(x, y, z, w);
  return n < 1e-9 ? [0, 0, 1, 0] : [x / n, y / n, z / n, w / n];
}
const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]], dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2], len = a => Math.hypot(a[0], a[1], a[2]);

/** Shared skeleton and clips. `size` is the number of floats in a pose: one quaternion per bone and the pelvis offset. */
export class Library {
  constructor(data) {
    this.height = data.height; this.names = data.bones.map(b => b.name); this.count = this.names.length; this.size = this.count * Q + 3; this.at = Object.fromEntries(this.names.map((n, i) => [n, i]));
    this.parent = data.bones.map(b => (b.parent ? this.at[b.parent] : -1)); this.head = data.bones.map(b => b.head); this.tail = data.bones.map(b => b.tail); this.clips = {};
    for (const [name, c] of Object.entries(data.clips)) {
      const f = new Float32Array(c.frames * this.size);
      for (let k = 0; k < c.frames; k++) { f.set(c.rotation.slice(k * this.count * Q, (k + 1) * this.count * Q), k * this.size); f.set(c.offset.slice(k * 3, k * 3 + 3), k * this.size + this.count * Q); }
      this.clips[name] = { data: f, frames: c.frames, seconds: c.seconds, loop: c.loop, stride: 0 };
    }
    // Runners also travel while neither foot is down, which the planted foot does not show; the factors stand for that flight.
    for (const [n, flight] of [['walk', 1], ['run', 1.1], ['sprint', 1.6], ['limp', 1], ['crouch_walk', 1]]) this.clips[n].stride = this.measure(n) * flight;
    // Upper body carries actions while the legs keep walking.
    const upper = new Set(['spine_01', 'spine_02', 'spine_03', 'neck_01', 'head', ...['l', 'r'].flatMap(s => ['clavicle_', 'upperarm_', 'lowerarm_', 'hand_'].map(b => b + s))]); this.upper = this.names.map(n => (upper.has(n) ? 1 : 0));
  }
  pose() { const p = new Float32Array(this.size); for (let i = 0; i < this.count; i++) p[i * Q + 3] = 1; return p; }
  /** Add a clip at a phase (0..1) to an accumulator with a weight. */
  add(out, name, phase, weight) {
    const c = this.clips[name], t = (c.loop ? phase - Math.floor(phase) : Math.max(0, Math.min(1, phase))) * (c.frames - 1), a = Math.min(c.frames - 2, Math.floor(t)), u = t - a, d = c.data, n = this.size, p = a * n, r = p + n, m = this.count * Q;
    for (let i = 0; i < m; i += Q) {
      const flip = d[p + i] * d[r + i] + d[p + i + 1] * d[r + i + 1] + d[p + i + 2] * d[r + i + 2] + d[p + i + 3] * d[r + i + 3] < 0 ? -u : u; let x = d[p + i] * (1 - u) + d[r + i] * flip, y = d[p + i + 1] * (1 - u) + d[r + i + 1] * flip, z = d[p + i + 2] * (1 - u) + d[r + i + 2] * flip, w = d[p + i + 3] * (1 - u) + d[r + i + 3] * flip;
      const s = out[i] * x + out[i + 1] * y + out[i + 2] * z + out[i + 3] * w < 0 ? -weight : weight; out[i] += x * s; out[i + 1] += y * s; out[i + 2] += z * s; out[i + 3] += w * s;
    }
    for (let i = m; i < n; i++) out[i] += (d[p + i] * (1 - u) + d[r + i] * u) * weight;
  }
  normalise(o) { for (let i = 0; i < this.count * Q; i += Q) { const n = Math.hypot(o[i], o[i + 1], o[i + 2], o[i + 3]) || 1; o[i] /= n; o[i + 1] /= n; o[i + 2] /= n; o[i + 3] /= n; } return o; }
  /** Mix pose b into pose a, optionally only where a per-bone mask allows it. */
  mix(a, b, weight, mask = null) {
    if (weight <= 0) return a;
    for (let k = 0; k < this.count; k++) {
      const u = mask ? weight * mask[k] : weight, i = k * Q; if (u <= 0) continue;
      const f = a[i] * b[i] + a[i + 1] * b[i + 1] + a[i + 2] * b[i + 2] + a[i + 3] * b[i + 3] < 0 ? -u : u; let n = 0; for (let j = i; j < i + 4; j++) { a[j] = a[j] * (1 - u) + b[j] * f; n += a[j] * a[j]; } n = Math.sqrt(n) || 1; for (let j = i; j < i + 4; j++) a[j] /= n;
    }
    const u = mask ? weight * mask[this.at.pelvis] : weight; for (let j = this.count * Q; j < this.size; j++) a[j] += (b[j] - a[j]) * u;
    return a;
  }
  /** Metres a clip carries a person of reference height in one cycle, read from how fast a planted foot moves back. */
  measure(name) {
    const c = this.clips[name], b = this.body(1), prev = this.pose(), n = 60; let sum = 0, count = 0, last = null;
    for (let k = 0; k <= n; k++) { prev.fill(0); this.add(prev, name, k / n, 1); this.normalise(prev); b.solve(prev); const now = ['l', 'r'].map(s => [...b.point(this.at['ball_' + s])]); if (last) for (const s of [0, 1]) if (now[s][1] < 0.05 && last[s][1] < 0.05 && now[s][0] < last[s][0]) { sum += last[s][0] - now[s][0]; count++; } last = now; }
    return count ? sum / count * n : 1;
  }
  body(scale) { return new Body(this, scale); }
}

/** One person's proportions and the world of its joints: global rotations and joint positions in character space. */
export class Body {
  constructor(lib, scale = 1) { this.lib = lib; this.scale = scale; this.g = new Float32Array(lib.count * Q); this.p = new Float32Array(lib.count * 3); this.head = lib.head.map(h => h.map(x => x * scale)); this.tail = lib.tail.map(h => h.map(x => x * scale)); this.solve(lib.pose()); }
  point(i) { return this.p.subarray(i * 3, i * 3 + 3); }
  /** Forward kinematics. */
  solve(pose) {
    const { lib, g, p, head } = this, m = lib.count * Q;
    for (let i = 0; i < lib.count; i++) {
      const a = lib.parent[i];
      if (a < 0) { g.set(pose.subarray(i * Q, i * Q + Q), i * Q); p.set(head[i], i * 3); continue; }
      mul(g, a * Q, pose, i * Q, g, i * Q); const d = sub(head[i], head[a]), v = turn(g, a * Q, d[0], d[1], d[2]); p[i * 3] = p[a * 3] + v[0]; p[i * 3 + 1] = p[a * 3 + 1] + v[1]; p[i * 3 + 2] = p[a * 3 + 2] + v[2];
      if (i === lib.at.pelvis) for (let j = 0; j < 3; j++) p[i * 3 + j] += pose[m + j] * this.scale;
    }
    return this;
  }
  /** Where a point fixed to a bone is now. The point is given in the build pose. */
  carry(i, at) { const v = turn(this.g, i * Q, at[0] - this.head[i][0], at[1] - this.head[i][1], at[2] - this.head[i][2]); return [this.p[i * 3] + v[0], this.p[i * 3 + 1] + v[1], this.p[i * 3 + 2] + v[2]]; }
  end(i) { return this.carry(i, this.tail[i]); }
  /** Replace a bone's global rotation and write the matching local rotation into the pose. */
  setGlobal(pose, i, q) { const a = this.lib.parent[i], inv = [-this.g[a * Q], -this.g[a * Q + 1], -this.g[a * Q + 2], this.g[a * Q + 3]]; this.g.set(q, i * Q); mul(inv, 0, q, 0, pose, i * Q); }

  /**
   * Two-bone inverse kinematics: bend `upper` and `lower` so that the joint `end` reaches `target`. The middle joint stays in the plane it is
   * in, or turns toward `pole` when the limb is straight. The end bone keeps its orientation. Out of reach targets are approached, not met.
   */
  reach(pose, upper, lower, end, target, pole = [1, 0, 0]) {
    const A = [...this.point(upper)], B = [...this.point(lower)], C = [...this.point(end)], a = len(sub(B, A)), b = len(sub(C, B)), t = sub(target, A), d0 = len(t) || 1e-6, d = Math.max(Math.abs(a - b) + 1e-3, Math.min((a + b) * 0.9995, d0)), u = t.map(x => x / d0);
    let side = sub(B, A); let k = dot(side, u); side = side.map((x, i) => x - u[i] * k); if (len(side) < 0.02 * a) { k = dot(pole, u); side = pole.map((x, i) => x - u[i] * k); }
    const n = len(side) || 1, along = (a * a + d * d - b * b) / (2 * d), out = Math.sqrt(Math.max(0, a * a - along * along)), knee = A.map((x, i) => x + u[i] * along + side[i] / n * out), foot = A.map((x, i) => x + u[i] * d);
    const keep = this.g.slice(end * Q, end * Q + Q), r1 = between(sub(B, A), sub(knee, A)), q = [0, 0, 0, 1];
    mul(r1, 0, this.g, upper * Q, q, 0); this.setGlobal(pose, upper, q);
    const low = turn(r1, 0, ...sub(C, B)), r2 = between(low, sub(foot, knee)), q2 = [0, 0, 0, 1]; mul(r1, 0, this.g, lower * Q, q, 0); mul(r2, 0, q, 0, q2, 0); this.setGlobal(pose, lower, q2); this.setGlobal(pose, end, keep);
    this.p.set(knee, lower * 3); this.p.set(foot, end * 3); return foot;
  }
}

/**
 * Put both feet on uneven ground. `ground(x, z)` answers with the height of the surface relative to the character's origin and its normal
 * [height, nx, ny, nz], in character space. The pelvis sinks so that the lower foot can reach. `memory` smooths over time.
 */
export function plantFeet(body, pose, ground, memory, dt, weight = 1) {
  const { lib } = body, k = 1 - Math.exp(-dt * 14), feet = ['l', 'r'].map(s => [lib.at['thigh_' + s], lib.at['calf_' + s], lib.at['foot_' + s]]); let low = 0;
  feet.forEach(([, , f], i) => {
    const toe = body.point(lib.at[i ? 'ball_r' : 'ball_l']), a = body.point(f), [h, nx, ny, nz] = ground((a[0] + toe[0]) / 2, (a[2] + toe[2]) / 2), m = (memory[i] ||= { h: 0, n: [0, 1, 0] });
    m.h += (Math.max(-0.45, Math.min(0.45, h * weight)) - m.h) * k; [nx * weight, ny * weight + 1 - weight, nz * weight].forEach((x, j) => { m.n[j] += (x - m.n[j]) * k; }); low = Math.min(low, m.h);
  });
  memory.drop = (memory.drop || 0) + (low - (memory.drop || 0)) * k; const targets = feet.map(([, , f], i) => { const a = body.point(f); return [a[0], a[1] + memory[i].h, a[2]]; });
  pose[lib.count * Q + 1] += memory.drop / body.scale; body.solve(pose);
  feet.forEach(([t, c, f], i) => { body.reach(pose, t, c, f, targets[i]); const tilt = between([0, 1, 0], memory[i].n), q = [0, 0, 0, 1]; mul(tilt, 0, body.g, f * Q, q, 0); body.setGlobal(pose, f, q); });
  body.solve(pose); return memory.drop;
}

/**
 * Hold a foot that carries weight at its place on the ground. Clips only match the speed of a person on average, so within a step the foot
 * would drift. `memory` keeps how far each foot is from its clip; that offset fades while the foot is in the air.
 */
export function lockFeet(body, pose, c, memory, dt) {
  const { lib, scale } = body, cos = Math.cos(c.yaw), sin = Math.sin(c.yaw), ahead = (c.vx * cos - c.vz * sin) * dt, right = (c.vx * sin + c.vz * cos) * dt, turned = memory.yaw === undefined ? 0 : Math.atan2(Math.sin(c.yaw - memory.yaw), Math.cos(c.yaw - memory.yaw)); memory.yaw = c.yaw;
  const runs = Math.hypot(c.vx, c.vz) > 2.4, balls = ['l', 'r'].map(s => [...body.point(lib.at['ball_' + s])]); // a runner stands on one foot at most
  ['l', 'r'].forEach((s, i) => {
    const b = balls[i], other = balls[1 - i], m = (memory[i] ||= { x: 0, z: 0, last: null }), now = b, low = now[1] < 0.05 * scale && (!runs || now[1] <= other[1]);
    if (low && m.last) { m.x += m.last[0] - now[0] - ahead - now[2] * turned; m.z += m.last[2] - now[2] - right + now[0] * turned; const d = Math.hypot(m.x, m.z), most = (runs ? 0.28 : 0.2) * scale; if (d > most) m.x *= most / d, m.z *= most / d; } else { const k = Math.exp(-dt * 14); m.x *= k; m.z *= k; }
    m.last = low ? now : null; if (Math.hypot(m.x, m.z) < 1e-4) return;
    const f = lib.at['foot_' + s], t = lib.at['thigh_' + s], n = lib.at['calf_' + s], a = body.point(f), h = body.point(t), leg = (len(sub(body.point(n), h)) + len(sub(a, body.point(n)))) * 0.999;
    // When the leg is too short for that, the heel comes up and the foot rolls over its ball, as it does for real walkers. What still is out of
    // reach slips along the ground.
    const rx = a[0] - b[0], ry = a[1] - b[1], ankle = r => [b[0] + m.x + rx * Math.cos(r) + ry * Math.sin(r), b[1] - rx * Math.sin(r) + ry * Math.cos(r), a[2] + m.z], far = r => len(sub(ankle(r), h)) > leg;
    let lift = 0; if (far(0) && m.x < 0) { let lo = 0, hi = 1; if (far(hi)) lo = hi; else for (let k = 0; k < 9; k++) { const mid = (lo + hi) / 2; if (far(mid)) lo = mid; else hi = mid; } lift = lo; }
    const to = ankle(lift), x = to[0] - h[0], z = to[2] - h[2], u = Math.min(1, Math.sqrt(Math.max(0, leg * leg - (to[1] - h[1]) ** 2)) / (Math.hypot(x, z) || 1)), ball = lib.at['ball_' + s], flat = body.g.slice(ball * Q, ball * Q + Q), q = [0, 0, 0, 1];
    body.reach(pose, t, n, f, [h[0] + x * u, to[1], h[2] + z * u]); if (lift > 0) { mul([0, 0, -Math.sin(lift / 2), Math.cos(lift / 2)], 0, body.g, f * Q, q, 0); body.setGlobal(pose, f, q); body.setGlobal(pose, ball, flat); }
  });
  body.solve(pose);
}

const GAIT = [['idle', 0], ['walk', 1.4], ['run', 3.6], ['sprint', 6.2]], SNEAK = [['crouch', 0], ['crouch_walk', 1.1]];
function spread(list, v) { if (v <= list[0][1]) return [[list[0][0], 1]]; for (let i = 1; i < list.length; i++) if (v <= list[i][1]) { const u = (v - list[i - 1][1]) / (list[i][1] - list[i - 1][1]); return [[list[i - 1][0], 1 - u], [list[i][0], u]]; } return [[list.at(-1)[0], 1]]; }
const smooth = u => (u <= 0 ? 0 : u >= 1 ? 1 : u * u * (3 - 2 * u));

/** Turns what the simulation says a person is doing into a pose. It only presents: nothing here is read back by the simulation. */
export class Animator {
  constructor(lib, scale = 1) { this.lib = lib; this.body = lib.body(scale); this.out = lib.pose(); this.from = lib.pose(); this.layer = lib.pose(); this.held = {}; this.phase = Math.random(); this.time = Math.random() * 10; this.key = ''; this.fade = 1; this.fadeFor = 0.2; this.crouch = 0; this.guard = 0; this.act = 0; this.acting = null; this.feet = {}; this.speed = 0; this.planted = 0;
    // Somebody can be knocked down before being drawn for the first time, and a ragdoll starts from the last pose.
    this.out.fill(0); lib.add(this.out, 'idle', 0, 1); this.body.solve(lib.normalise(this.out));
  }
  /** Continue from a given pose, for example the last one of a ragdoll. */
  take(pose, seconds) { this.from.set(pose); this.out.set(pose); this.fade = 0; this.fadeFor = seconds; }
  /** @param c a person from a frame @param ticks how far the simulation is into the state, as a fraction of a tick may have passed since */
  update(c, dt, times, ground = null, rise = 'rise_back') {
    const { lib } = this, o = this.out, mode = c.mode === 'approach' ? 'move' : c.mode, air = mode === 'move' && !c.grounded, key = air ? 'air' : mode === 'enter' || mode === 'exit' || mode === 'seated' ? 'seat' : mode; this.time += dt;
    if (key !== this.key) { if (this.key) { this.from.set(o); this.fade = 0; this.fadeFor = { down: 0.12, dodge: 0.08, reel: 0.08, air: 0.12, seat: 0.45, rise: 0.35, treat: 0.35 }[key] ?? (this.key === 'seat' ? 0.4 : 0.18); } this.key = key; }
    const v = Math.hypot(c.vx, c.vz), back = c.vx * Math.cos(c.yaw) - c.vz * Math.sin(c.yaw) < -0.2; this.speed += (v - this.speed) * Math.min(1, dt * 12);
    this.crouch += Math.max(-dt * 5, Math.min(dt * 5, (c.stance === 'crouch' ? 1 : 0) - this.crouch)); o.fill(0);
    if (mode === 'move' && !air) {
      const parts = []; for (const [n, w] of spread(GAIT, this.speed)) { const limp = n === 'walk' ? c.limp : n === 'run' ? c.limp * 0.6 : 0; parts.push([n, w * (1 - limp) * (1 - this.crouch)], ['limp', w * limp * (1 - this.crouch)]); } for (const [n, w] of spread(SNEAK, this.speed)) parts.push([n, w * this.crouch]);
      // Steps keep time with the ground covered: that is what stops the feet from sliding.
      let stride = 0, weight = 0; for (const [n, w] of parts) if (lib.clips[n].stride) stride += w * lib.clips[n].stride, weight += w; if (weight > 0) this.phase += (back ? -1 : 1) * this.speed * dt / (stride / weight * this.body.scale); this.phase -= Math.floor(this.phase);
      for (const [n, w] of parts) if (w > 0.001) lib.add(o, n, lib.clips[n].stride ? this.phase : this.time / lib.clips[n].seconds, w);
    } else if (air) { const u = smooth(0.5 - c.vy / 3); lib.add(o, 'jump', c.modeT / 24, 1 - u); if (u > 0) lib.add(o, 'fall', this.time / 1.2, u); }
    else if (key === 'seat') { const n = c.vehicle !== null || (this.wheel && mode === 'exit') ? 'drive' : 'sit', t = mode === 'exit' ? 1 - smooth(c.modeT / times.exit) : 1; this.wheel = n === 'drive'; lib.add(o, n, this.time / lib.clips[n].seconds, t); if (t < 1) lib.add(o, 'idle', 0, 1 - t); }
    else if (mode === 'dodge') lib.add(o, 'dodge', c.modeT / times.dodge, 1);
    else if (mode === 'reel') lib.add(o, 'stagger', c.modeT / times.stagger, 1);
    else if (mode === 'rise') lib.add(o, rise, c.modeT / times.rise, 1);
    else if (mode === 'down') lib.add(o, 'lie', this.time / 4, 1);
    else lib.add(o, lib.clips[mode] ? mode : 'idle', this.time / (lib.clips[mode] || lib.clips.idle).seconds, 1);
    lib.normalise(o);
    // Layers over the base: guarding, moves and landings. Standing still they use the whole body, walking only the upper half.
    const mask = this.speed > 0.6 ? lib.upper : null, layer = (name, phase, w) => { if (w <= 0) return; this.layer.fill(0); lib.add(this.layer, name, phase, 1); lib.normalise(this.layer); lib.mix(o, this.layer, w, mask); };
    this.guard += Math.max(-dt * 7, Math.min(dt * 7, (c.guarding || c.action ? 1 : 0) - this.guard)); layer('guard', this.time / 1.6, smooth(this.guard));
    if (c.action) this.acting = [c.action, c.actionT / (times[c.action] || 40)]; this.act += Math.max(-dt * 8, Math.min(dt * 14, (c.action ? 1 : 0) - this.act)); if (this.acting) layer(this.acting[0], this.acting[1], this.act);
    if (mode === 'move' && !air && c.landed < times.land && c.impact > 2) layer('land', c.landed / times.land, Math.min(1, (c.impact - 1.5) / 4) * (1 - c.landed / times.land));
    if (this.fade < 1) { this.fade = Math.min(1, this.fade + dt / this.fadeFor); const u = smooth(this.fade); this.layer.set(o); o.set(this.from); lib.mix(o, this.layer, u); }
    this.body.solve(o);
    const stand = ground && !air && (mode === 'move' || mode === 'talk' || mode === 'reel') ? 1 : 0; this.planted += Math.max(-dt * 6, Math.min(dt * 6, stand - this.planted));
    if (stand) lockFeet(this.body, o, c, this.held, dt); else this.held = {};
    if (ground && this.planted > 0.01) plantFeet(this.body, o, ground, this.feet, dt, this.planted);
    if (key === 'seat' && c.vehicle !== null && mode === 'seated') this.hold(o, c.steer);
    return o;
  }
  /** Both hands on the steering wheel, turning with it. */
  hold(o, steer) {
    const { lib, body } = this, chest = body.point(lib.at.spine_03), s = body.scale, cx = chest[0] + 0.45 * s, cy = chest[1] - 0.12 * s, a = steer * 1.5;
    for (const [side, z] of [['l', -1], ['r', 1]]) { const y = -Math.sin(a) * z * 0.17, w = Math.cos(a) * z * 0.17; body.reach(o, lib.at['upperarm_' + side], lib.at['lowerarm_' + side], lib.at['hand_' + side], [cx - y * 0.35, cy + y, w], [0, -1, z * 0.4]); }
    body.solve(o);
  }
}
