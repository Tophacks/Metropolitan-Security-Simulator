// SPDX-License-Identifier: Apache-2.0
// The lights of vehicles: what they throw on the road, their glare, turn signals and brakes, and the wash of a beacon. All vehicles together are
// four draw calls. What a vehicle does is read from its movement; nothing here has a say in it.
import * as T from './vendor/three.min.js';

const MOST = 160;
const picture = draw => { const c = Object.assign(document.createElement('canvas'), { width: 128, height: 128 }); draw(c.getContext('2d')); const t = new T.CanvasTexture(c); t.colorSpace = T.SRGBColorSpace; return t; };
const round = () => picture(g => { const f = g.createRadialGradient(64, 64, 0, 64, 64, 64); f.addColorStop(0, '#fff'); f.addColorStop(0.12, 'rgba(255,255,255,0.75)'); f.addColorStop(0.4, 'rgba(255,255,255,0.16)'); f.addColorStop(1, 'rgba(255,255,255,0)'); g.fillStyle = f; g.fillRect(0, 0, 128, 128); });
/** The two overlapping cones of a pair of headlamps, seen from above; the vehicle stands at the left edge. */
const beam = () => picture(g => { const d = g.createImageData(128, 128); for (let y = 0; y < 128; y++) for (let x = 0; x < 128; x++) { let v = 0; const u = (x + 0.5) / 128; for (const s of [-0.06, 0.06]) { const w = (y + 0.5) / 128 - 0.5 - s, half = 0.05 + 0.34 * u; v += Math.exp(-((w / half) ** 2) * 2.2) * Math.min(1, u * 9) * (1 - u) ** 1.6; } d.data.set([255, 255, 255, 255 * Math.min(1, v * 0.8)], (y * 128 + x) * 4); } g.putImageData(d, 0, 0); });
const quads = (geometry, map, flat) => { const m = new T.InstancedMesh(geometry, new T.MeshBasicMaterial({ map, transparent: true, depthWrite: false, blending: T.AdditiveBlending, toneMapped: true, fog: true, ...(flat ? { polygonOffset: true, polygonOffsetFactor: -5, polygonOffsetUnits: -5 } : {}) }), MOST * (flat ? 1 : 8)); m.setColorAt(0, new T.Color(0)); m.count = 0; m.frustumCulled = false; m.renderOrder = flat ? 2 : 5; return m; };

/** Reads from speed, turning and status which lights are on. Kept apart from the drawing so that it can be tested. */
export function signals(a, p, dt, dark) {
  const s = a.lamps ||= { brake: 0, turn: 0, v: a.v || 0, yaw: a.yaw || 0, bend: 0, hold: 0 }, v = a.v || 0;
  if (dt > 0) {
    const slows = (s.v - v) / dt; s.brake = slows > 0.7 || (v < 0.15 && p.moving) ? 0.35 : Math.max(0, s.brake - dt);
    const spin = Math.atan2(Math.sin((a.yaw || 0) - s.yaw), Math.cos((a.yaw || 0) - s.yaw)) / dt; s.bend += (spin - s.bend) * Math.min(1, dt * 4);
    if (Math.abs(s.bend) > 0.16 && v > 0.5) { s.turn = Math.sign(s.bend); s.hold = 1.2; } else if ((s.hold -= dt) <= 0) s.turn = 0;
    s.v += (v - s.v) * Math.min(1, dt * 5); s.yaw = a.yaw || 0;
  }
  const works = p.status === 'responding' || p.status === 'on_scene';
  return { head: dark > 0.15 && (p.moving || works), brake: s.brake > 0, left: s.turn > 0 || (p.status === 'on_scene' && !p.moving), right: s.turn < 0 || (p.status === 'on_scene' && !p.moving), beacon: works, wheel: v > 0.4 ? T.MathUtils.clamp(Math.atan(2.8 * s.bend / Math.max(v, 1.5)), -0.55, 0.55) : a.wheel || 0 };
}

/** Where a pair of lamps sits: ahead, up and to the side, from the shape of the lamps themselves. Mirrors and push bars make a vehicle larger than its lamps. */
export function lampPlaces(meshes, root) {
  const out = {}, v = new T.Vector3(), back = root.matrixWorld.clone().invert();
  for (const [kind, sign] of [['head', 1], ['tail', -1]]) {
    const at = []; for (const [o, k] of meshes) if (k === kind) { const m = back.clone().multiply(o.matrixWorld), g = o.geometry.attributes.position; for (let i = 0; i < g.count; i++) { v.fromBufferAttribute(g, i).applyMatrix4(m); at.push([v.x * sign, v.y, Math.abs(v.z)]); } }
    if (!at.length) continue; const end = Math.max(...at.map(p => p[0])), near = at.filter(p => p[0] > end - 0.6), mean = i => near.reduce((s, p) => s + p[i], 0) / near.length; // what sits at that end, not a lamp on the roof
    out[kind] = [end * sign, mean(1), mean(2)];
  }
  return out;
}

export class CarLights {
  constructor(scene) {
    this.group = new T.Group(); const flat = new T.PlaneGeometry(1, 1).rotateX(-Math.PI / 2), ray = flat.clone().translate(0.5, 0, 0);
    this.pool = quads(flat, round(), true); this.beam = quads(ray, beam(), true); this.glare = quads(new T.PlaneGeometry(1, 1), this.pool.material.map, false); this.group.add(this.pool, this.beam, this.glare); scene.add(this.group);
    this.m = new T.Matrix4(); this.p = new T.Vector3(); this.q = new T.Quaternion(); this.s = new T.Vector3(); this.c = new T.Color(); this.e = new T.Euler(); this.wash = [];
  }
  put(mesh, r, g, b) { if (mesh.count >= mesh.instanceMatrix.count) return; mesh.setMatrixAt(mesh.count, this.m.compose(this.p, this.q, this.s)); mesh.setColorAt(mesh.count++, this.c.setRGB(r, g, b)); }
  frame(actors, camera, dt, dark, now) {
    for (const m of [this.pool, this.beam, this.glare]) m.count = 0; this.wash.length = 0;
    const blink = now % 0.72 < 0.38, flash = Math.floor(now / 0.18) % 2 === 0, near = [];
    for (const a of actors.values()) {
      if (a.person || a.x === undefined || !a.shape || a.p?.on !== undefined) continue;
      const L = signals(a, a.p, dt, dark), far = Math.hypot(a.x - camera.position.x, a.z - camera.position.z); a.wheel = (a.wheel || 0) + (L.wheel - (a.wheel || 0)) * Math.min(1, dt * 6);
      for (const [m, kind] of a.lit || []) m.emissiveIntensity = kind === 'tail' ? (L.brake ? 7 : L.head ? 1.6 : 0.12) : L.head ? 6 : 0.25;
      if (far < 260) near.push([far, a, L]);
    }
    near.sort((x, y) => x[0] - y[0]);
    for (const [far, a, L] of near) {
      const cos = Math.cos(a.yaw), sin = -Math.sin(a.yaw), long = a.long / 2, wide = a.wide / 2, at = (f, h, s) => this.p.set(a.x + cos * f - sin * s, a.floor + h, a.z + sin * f + cos * s), lit = 0.05 + 0.95 * dark, H = a.places?.head || [long * 0.95, a.lampAt, wide * 0.72], B = a.places?.tail || [-long, a.lampAt + 0.12, wide * 0.76];
      const spot = (f, h, s, size, r, g, b, facing) => { at(f, h, s); const dx = camera.position.x - this.p.x, dz = camera.position.z - this.p.z, d = Math.hypot(dx, dz) || 1, seen = facing ? Math.max(0, (dx * cos + dz * sin) * facing / d) : 1; if (seen < 0.05) return; this.q.copy(camera.quaternion); this.s.setScalar(size); this.put(this.glare, r * seen, g * seen, b * seen); };
      if (L.head) {
        this.e.set(0, a.yaw, 0); this.q.setFromEuler(this.e); at(H[0] + 0.25, 0.05, 0); this.s.set(17, 1, 11); this.put(this.beam, 0.115 * dark, 0.105 * dark, 0.085 * dark);
        for (const s of [-1, 1]) spot(H[0] + 0.03, H[1], s * H[2], 0.7, 0.6 * dark, 0.57 * dark, 0.5 * dark, 1);
      }
      if (L.brake || L.head) { const k = L.brake ? 0.9 : 0.28; for (const s of [-1, 1]) spot(B[0] - 0.03, B[1], s * B[2], L.brake ? 0.8 : 0.5, k * lit, 0.05 * k * lit, 0.03 * k * lit, -1); if (dark > 0.3) { this.e.set(0, a.yaw, 0); this.q.setFromEuler(this.e); at(B[0] - 1.1, 0.05, 0); this.s.set(3.4, 1, 3.6); this.put(this.pool, 0.30 * k * dark, 0.02 * k * dark, 0.01); } }
      if (blink) for (const [on, s] of [[L.left, -1], [L.right, 1]]) if (on) for (const f of [-1, 1]) spot(f > 0 ? H[0] : B[0], f > 0 ? H[1] : B[1], s * ((f > 0 ? H[2] : B[2]) + 0.12), 0.55, 1.0 * lit, 0.42 * lit, 0.03, 0);
      if (L.beacon && a.beacons) {
        const c = flash ? [0.10, 0.22, 1.3] : a.beacons > 1 ? [1.3, 0.09, 0.07] : [0, 0, 0]; if (a.beacons > 1 || flash) spot(0, a.shape.y + 0.02, (flash ? -1 : 1) * wide * 0.4, 1.5, c[0] * 0.55 * lit, c[1] * 0.55 * lit, c[2] * 0.55 * lit, 0);
        if (dark > 0.1) { this.q.identity(); at(0, 0.05, 0); this.s.set(20, 1, 20); this.put(this.pool, c[0] * 0.05 * dark, c[1] * 0.05 * dark, c[2] * 0.05 * dark); if (this.wash.length < 2 && far < 60) this.wash.push([a.x, a.floor + a.shape.y + 0.5, a.z, c]); }
      }
    }
    for (const m of [this.pool, this.beam, this.glare]) { m.instanceMatrix.needsUpdate = true; if (m.instanceColor) m.instanceColor.needsUpdate = true; m.visible = m.count > 0; }
  }
}
