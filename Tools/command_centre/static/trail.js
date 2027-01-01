// SPDX-License-Identifier: Apache-2.0
// What moving vehicles leave behind them in the air: dust on earth and grass, spray on wet roads, foam behind boats. It is read from the movement,
// the ground below the wheels and the weather of the simulation, costs one draw call however many vehicles there are, and has no say in anything.
import * as T from './vendor/three.min.js';

const ROOM = { low: 0, medium: 400, high: 900, ultra: 1600 }, NEAR = 160;
const BOATS = new Set(['patrol_boat', 'cutter_vessel', 'cargo_vessel']);
/** What a vehicle throws up: how many pieces a second and of which kind (0 dust, 1 spray, 2 foam). Apart from the drawing, so that it can be tested. */
export function thrown(vehicle, speed, ground, wet) {
  if (speed < 2.5) return null; const fast = Math.min(1, (speed - 2.5) / 16);
  if (BOATS.has(vehicle)) return { kind: 2, rate: 10 + 30 * fast, size: 0.9 + fast };
  const loose = /grass|landscape|dirt|gravel|soil|sand|mud/i.test(ground || '');
  if (wet > 0.25) return { kind: 1, rate: (6 + 40 * fast) * wet, size: 0.35 + 0.75 * fast };
  if (loose) return { kind: 0, rate: (5 + 26 * fast) * (1 - wet * 3), size: 0.6 + 0.9 * fast };
  if (/Road_Rural/.test(ground)) return { kind: 0, rate: 9 * fast + 1, size: 0.5 + 0.4 * fast };
  return speed > 9 ? { kind: 0, rate: 2.5 * fast, size: 0.35 } : null; // grit from the edge of the road
}
export class Trail {
  constructor(scene, quality) { this.scene = scene; this.set(quality); }
  set(quality) {
    if (this.points) { this.scene.remove(this.points); this.points.geometry.dispose(); this.points.material.dispose(); this.points = null; }
    this.room = ROOM[quality] ?? 900; this.next = 0; this.now = 0; if (!this.room) return;
    const g = new T.BufferGeometry(), a = (n, name) => { const b = new T.BufferAttribute(new Float32Array(this.room * n), n); b.setUsage(T.DynamicDrawUsage); g.setAttribute(name, b); return b; };
    this.at = a(3, 'position'); this.go = a(3, 'go'); this.born = a(4, 'born'); this.born.array.fill(-1e6); // born: when, how long, size, kind
    this.u = { now: { value: 0 }, tall: { value: 600 }, light: { value: new T.Color(1, 1, 1) } };
    const m = new T.ShaderMaterial({ uniforms: this.u, transparent: true, depthWrite: false, vertexShader: `
      attribute vec3 go; attribute vec4 born; uniform float now, tall; varying float vA; varying float vKind; varying float vTurn;
      void main() { float t = now - born.x, life = t / born.y; vKind = born.w; vTurn = born.x * 7.0 + position.x;
        if (life < 0.0 || life >= 1.0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); gl_PointSize = 0.0; return; }
        float slow = (1.0 - exp(-t * 2.2)) / 2.2; vec3 p = position + go * slow; p.y += born.w == 0.0 ? 0.25 * t : 0.0; if (born.w > 0.5) p.y -= 1.6 * t * t;
        vec4 e = viewMatrix * vec4(p, 1.0); gl_Position = projectionMatrix * e; float size = born.z * (0.45 + (born.w == 0.0 ? 2.1 : 1.3) * sqrt(life));
        gl_PointSize = min(tall * 0.4, size * tall * projectionMatrix[1][1] * 0.5 / max(0.3, -e.z)); vA = smoothstep(0.0, 0.12, life) * (1.0 - life) * smoothstep(1.0, 4.0, -e.z); }`, fragmentShader: `
      uniform vec3 light; varying float vA; varying float vKind; varying float vTurn;
      float h(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); } float n(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f); return mix(mix(h(i), h(i + vec2(1, 0)), f.x), mix(h(i + vec2(0, 1)), h(i + 1.0), f.x), f.y); }
      void main() { vec2 q = gl_PointCoord - 0.5; float r = length(q) * 2.0; if (r > 1.0) discard; float c = cos(vTurn), s = sin(vTurn); vec2 k = mat2(c, s, -s, c) * q; float cloud = n(k * 5.0 + vTurn) * 0.65 + n(k * 13.0) * 0.35;
        float a = smoothstep(1.0, 0.15, r + (cloud - 0.5) * 0.9) * vA * (vKind < 0.5 ? 0.30 : vKind < 1.5 ? 0.26 : 0.55); vec3 tone = vKind < 0.5 ? vec3(0.46, 0.39, 0.30) : vec3(0.74, 0.78, 0.82);
        gl_FragColor = vec4(tone * light * (0.75 + 0.4 * cloud), a);
        #include <tonemapping_fragment>
        #include <colorspace_fragment>
      }` });
    this.points = new T.Points(g, m); this.points.frustumCulled = false; this.points.renderOrder = 4; this.scene.add(this.points);
  }
  put(x, y, z, vx, vy, vz, life, size, kind) {
    const i = this.next; this.next = (i + 1) % this.room; this.at.setXYZ(i, x, y, z); this.go.setXYZ(i, vx, vy, vz); this.born.setXYZW(i, this.now, life, size, kind); this.changed = true;
  }
  /** @param dt seconds since the last picture, 0 while the city stands still; @param pace how much faster than life it runs. */
  frame(actors, camera, dt, { wet, bright, ground, tall, pace = 1 }) {
    if (!this.room) return; this.now += Math.max(0, Math.min(dt, 0.25)); this.u.now.value = this.now; this.u.tall.value = tall; this.u.light.value.setScalar(bright); this.changed = false;
    if (dt > 0 && pace <= 10) for (const a of actors.values()) {
      const v = Math.min(45, (a.v || 0) / pace); if (a.person || !a.long || !a.p || a.p.on !== undefined || a.floor === undefined || !a.object.visible || v < 2.5) continue;
      const far = Math.hypot(a.x - camera.position.x, a.z - camera.position.z); if (far > NEAR) continue;
      if (!((a.under = (a.under ?? 0) - dt) > 0)) { a.under = 0.5; a.on = ground(a.x, a.z, a.floor); } // what is below is looked up twice a second
      const does = thrown(a.p.vehicle, v, a.on, wet); if (!does) continue;
      let due = (a.owes || 0) + does.rate * dt * (far > 70 ? 0.4 : 1); const c = Math.cos(a.yaw), s = -Math.sin(a.yaw), back = -a.long * 0.33, half = a.wide * 0.40;
      for (; due >= 1; due--) {
        const r = Math.random(), side = (Math.random() < 0.5 ? -1 : 1) * half, f = does.kind === 2 ? -a.long * 0.48 : Math.random() < 0.35 ? a.long * 0.28 : back, up = does.kind === 1 ? 1.1 + 0.9 * r : 0.5 + 0.5 * r, drag = does.kind === 1 ? 0.45 : 0.22;
        this.put(a.x + c * f - s * side, a.floor + 0.12, a.z + s * f + c * side, c * v * drag - s * side * (0.5 + r) * 1.2, up, s * v * drag + c * side * (0.5 + r) * 1.2, does.kind === 0 ? 1.4 + 1.2 * r : 0.55 + 0.45 * r, does.size * (0.8 + 0.5 * r), does.kind);
      }
      a.owes = due;
    }
    if (this.changed) for (const b of [this.at, this.go, this.born]) b.needsUpdate = true;
  }
}
