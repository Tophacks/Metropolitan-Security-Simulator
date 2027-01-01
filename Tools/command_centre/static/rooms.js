// SPDX-License-Identifier: Apache-2.0
// Surfaces and furniture of rooms. Everything indoors is made of boxes, and the shader gives them what a box lacks: rounded edges that catch the light,
// and a surface in real size, such as tiles, planks, carpet or plaster with a skirting board. No pictures are loaded and no triangles are added.
import * as T from './vendor/three.min.js';
import { NOISE } from './atmosphere.js';

/** What a surface does to `c` (colour), `r` (roughness) and `tilt` (bump) at the place `w` in the building, in metres; `n` is where it faces. */
const SURFACE = {
  tiles: `vec2 t = w.xz / 0.6, f = fract(t), i = floor(t); float e = min(min(f.x, 1.0 - f.x), min(f.y, 1.0 - f.y)) * 0.6, joint = smoothstep(0.006, 0.002, e);
    c *= 0.93 + 0.12 * hash21(i) + 0.10 * (fbm2(w.xz * 3.1 + hash21(i) * 9.0) - 0.5); c = mix(c, c * 0.52, joint); r = mix(0.24 + 0.16 * fbm2(w.xz * 1.3), 0.9, joint); tilt = (vec2(hash21(i + 3.0), hash21(i + 7.0)) - 0.5) * 0.012;`,
  planks: `vec2 q = vec2(w.x / 0.14, 0.0); float row = floor(q.x), z = w.z / 1.5 + hash21(vec2(row, 1.0)), fx = fract(q.x), fz = fract(z); vec2 i = vec2(row, floor(z)); float e = min(min(fx, 1.0 - fx) * 0.14, min(fz, 1.0 - fz) * 1.5);
    float grain = fbm2(vec2(w.x * 60.0, w.z * 3.0) + hash21(i) * 40.0); c *= (0.78 + 0.36 * hash21(i)) * (0.82 + 0.36 * grain); float joint = smoothstep(0.004, 0.0015, e); c = mix(c, c * 0.35, joint); r = 0.34 + 0.22 * grain + 0.3 * joint;`,
  carpet: `vec2 t = w.xz / 0.5, i = floor(t); float way = mod(i.x + i.y, 2.0), pile = value2(mix(w.xz, w.zx, way) * vec2(420.0, 150.0)); c *= 0.80 + 0.30 * pile + 0.05 * way + 0.12 * (fbm2(w.xz * 0.9) - 0.5); r = 0.97;`,
  concrete: `float n1 = fbm2(w.xz * 0.8), n2 = fbm2(w.xz * 7.0); c *= 0.80 + 0.26 * n1 + 0.16 * n2; c *= 1.0 - 0.35 * smoothstep(0.66, 0.80, fbm2(w.xz * 0.55 + 31.0)); r = 0.62 + 0.25 * n2;`,
  plaster: `vec2 u = abs(n.x) > 0.5 ? w.zy : w.xy; c *= 0.96 + 0.08 * fbm2(u * 1.7); r = 0.82; tilt = (vec2(value2(u * 90.0), value2(u * 90.0 + 5.0)) - 0.5) * 0.05;
    if (abs(n.y) < 0.5) { c = mix(c * vec3(0.60, 0.66, 0.70), c, smoothstep(1.048, 1.052, w.y)); float rail = smoothstep(0.03, 0.026, abs(w.y - 1.05)); c = mix(c, vec3(0.30, 0.26, 0.21), rail); if (w.y < 0.12) { c = vec3(0.13, 0.135, 0.14); r = 0.45; } c *= 1.0 - 0.10 * smoothstep(0.5, 0.0, w.y) * fbm2(u * 4.0); }`,
  ceiling: `vec2 f = fract(w.xz / vec2(1.2, 0.6)); float e = min(min(f.x, 1.0 - f.x) * 1.2, min(f.y, 1.0 - f.y) * 0.6); c *= 0.94 + 0.08 * value2(w.xz * 130.0); c = mix(c, c * 0.62, smoothstep(0.014, 0.010, e)); r = 0.95;`,
  wood: `vec3 q = l; vec2 u = s.x > s.z ? q.zx : q.xz; if (abs(ln.y) < 0.5) u = vec2(q.y, s.x > s.z ? q.x : q.z); float grain = fbm2(u * vec2(46.0, 2.6) + w.y * 3.0), band = fbm2(u * vec2(9.0, 0.8)); c *= 0.70 + 0.34 * grain + 0.26 * band; r = 0.36 + 0.24 * grain;`,
  metal: `float a = fbm2(vec2(l.x + l.z, l.y) * vec2(7.0, 7.0)); c *= 0.90 + 0.18 * a; r = 0.36 + 0.22 * a;`,
  cloth: `vec2 u = abs(ln.y) > 0.5 ? l.xz : vec2(l.x + l.z, l.y); float t = value2(u * vec2(520.0, 520.0)); c *= 0.78 + 0.34 * t + 0.14 * (fbm2(u * 5.0) - 0.5); r = 0.95;`,
  plain: '',
};
const cache = new Map();
/** Material for boxes. `round` is the radius of the edges in metres. */
export function surface(kind, color, roughness = 0.7, more = {}, round = 0.008) {
  const m = new T.MeshStandardMaterial({ color, roughness, ...more });
  m.onBeforeCompile = s => {
    s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vW, vL, vS, vN, vF;').replace('#include <project_vertex>', `#include <project_vertex>
      { mat4 o = modelMatrix;
      #ifdef USE_INSTANCING
        o = modelMatrix * instanceMatrix;
      #endif
      vS = vec3(length(o[0].xyz), length(o[1].xyz), length(o[2].xyz)); vL = position * vS; vN = normal; vW = (o * vec4(position, 1.0)).xyz; vF = normalize(mat3(o) * (normal / max(vS * vS, vec3(1e-6)))); }`);
    s.fragmentShader = s.fragmentShader.replace('#include <common>', `#include <common>\nvarying vec3 vW, vL, vS, vN, vF;\n${NOISE}\nfloat roomRough; vec2 roomTilt; vec3 roomBend;`)
      .replace('#include <color_fragment>', `#include <color_fragment>
      { vec3 w = vW, l = vL, s = vS, n = vF, ln = vN, c = diffuseColor.rgb; float r = roughness; vec2 tilt = vec2(0.0); ${SURFACE[kind]}
        float round_ = min(${round.toFixed(4)}, 0.4 * min(s.x, min(s.y, s.z))); vec3 in_ = max(abs(l) - (s * 0.5 - round_), 0.0) / max(round_, 1e-4) * (1.0 - abs(ln)); roomBend = sign(l) * in_ * smoothstep(9.0, 3.0, length(vViewPosition));
        diffuseColor.rgb = c * (1.0 + 0.10 * clamp(dot(in_, in_), 0.0, 1.0)); roomRough = r; roomTilt = tilt; }`)
      .replace('#include <roughnessmap_fragment>', 'float roughnessFactor = clamp(roomRough, 0.05, 1.0);')
      .replace('#include <normal_fragment_maps>', `#include <normal_fragment_maps>
      { vec3 across = normalize(cross(abs(normal.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), normal)); normal = normalize(normal + across * roomTilt.x + cross(normal, across) * roomTilt.y);
        vec3 dx = dFdx(-vViewPosition), dy = dFdy(-vViewPosition), lx = dFdx(vL), ly = dFdy(vL); // the bend is known in the axes of the box: carry it over with the two derivatives on the face
        float d = dot(lx, lx) * dot(ly, ly) - dot(lx, ly) * dot(lx, ly); if (d > 1e-20) { float a = dot(roomBend, lx), b = dot(roomBend, ly); normal = normalize(normal + 0.75 * (dx * (a * dot(ly, ly) - b * dot(lx, ly)) + dy * (b * dot(lx, lx) - a * dot(lx, ly))) / d); } }`);
  };
  m.customProgramCacheKey = () => `room ${kind} ${round}`; return m;
}

const FLOORS = { carpet: ['briefing', 'office', 'investigation', 'dispatch', 'command', 'meeting', 'interview'], planks: ['staff', 'living', 'bedroom', 'classroom'], concrete: ['garage', 'store', 'workshop', 'equipment'] };
export const floorKind = room => Object.keys(FLOORS).find(k => FLOORS[k].includes(room)) || 'tiles';

export const M = {
  wall: surface('plaster', 0xdcd7cb, 0.85), trim: surface('plain', 0x3b4046, 0.5), wood: surface('wood', 0x8a6846, 0.5), dark: surface('plain', 0x191c20, 0.42), metal: surface('metal', 0x8b939b, 0.45, { metalness: 0.65 }),
  cloth: surface('cloth', 0x3c4c63, 0.95, {}, 0.03), white: surface('ceiling', 0xe4e4df, 0.9), linen: surface('cloth', 0xe8e8e4, 0.9, {}, 0.04), screen: new T.MeshStandardMaterial({ color: 0x0d1a26, roughness: 0.2, emissive: 0x4d90c0, emissiveIntensity: 0.9 }),
  lamp: new T.MeshStandardMaterial({ color: 0xffffff, emissive: 0xffeccb, emissiveIntensity: 2.6 }), door: surface('wood', 0x5c4430, 0.6), bars: surface('metal', 0x50565c, 0.4, { metalness: 0.75 }), paper: surface('plain', 0xe9e6dc, 0.9, {}, 0.001),
  mug: surface('plain', 0x9a3b2c, 0.35, {}, 0.02), leaf: surface('cloth', 0x3d6a35, 0.8, {}, 0.03), glow: new T.MeshStandardMaterial({ color: 0x222831, roughness: 0.15, emissive: 0xcfe2f2, emissiveIntensity: 1 }), slab: surface('plain', 0xd6d3ca, 0.28),
};
/** Furniture as boxes: material, size along the look of its user, height and width, then their place: ahead, up, to the right. */
export const THINGS = {
  desk: (w, d) => [['wood', d, 0.035, w, 0, 0.742, 0], ['trim', 0.03, 0.44, w * 0.88, d * 0.36, 0.50, 0], ...[-1, 1].flatMap(s => [['metal', d * 0.86, 0.04, 0.05, 0, 0.02, s * w * 0.45], ['metal', 0.05, 0.70, 0.05, 0.05, 0.37, s * w * 0.45]]),
    ['metal', d * 0.72, 0.56, 0.40, -0.02, 0.30, w * 0.26], ...[0.13, 0.31, 0.49].map(y => ['trim', 0.012, 0.012, 0.16, -0.02 - d * 0.365, y, w * 0.26]),
    ['dark', 0.025, 0.33, 0.57, 0.14, 1.03, 0], ['screen', 0.006, 0.30, 0.535, 0.125, 1.03, 0], ['dark', 0.03, 0.16, 0.05, 0.17, 0.83, 0], ['dark', 0.18, 0.012, 0.24, 0.14, 0.765, 0], ['dark', 0.14, 0.018, 0.42, -0.18, 0.769, 0], ['dark', 0.10, 0.025, 0.06, -0.18, 0.772, 0.30],
    ['paper', 0.297, 0.012, 0.21, -0.08, 0.766, -w * 0.33], ['mug', 0.075, 0.095, 0.075, 0.10, 0.807, w * 0.38], ...chair(-0.75)],
  console: (w, d) => [['wood', d, 0.05, w, 0, 0.74, 0], ['trim', 0.05, 0.71, w * 0.98, d * 0.38, 0.36, 0], ['trim', d * 0.8, 0.71, 0.05, 0, 0.36, w * 0.47], ['trim', d * 0.8, 0.71, 0.05, 0, 0.36, -w * 0.47], ['dark', 0.14, 0.018, 0.42, -0.18, 0.775, 0], ['paper', 0.297, 0.012, 0.21, -0.12, 0.772, 0.48],
    ...[-0.56, 0, 0.56].flatMap(s => [['dark', 0.025, 0.33, 0.54, 0.16, 1.05, s], ['screen', 0.006, 0.30, 0.505, 0.145, 1.05, s], ['dark', 0.05, 0.16, 0.05, 0.19, 0.84, s]]), ...chair(-0.75)],
  chair: () => chair(0),
  lectern: (w, d) => [['wood', d, 0.05, w * 1.1, 0, 1.10, 0], ['wood', d * 0.7, 1.08, w * 0.8, 0, 0.54, 0], ['trim', d, 0.05, w, 0, 0.025, 0], ['paper', 0.297, 0.01, 0.21, 0, 1.13, 0], ['trim', 0.03, 1.48, 2.48, -1.17, 1.6, 0], ['screen', 0.012, 1.4, 2.4, -1.148, 1.6, 0]],
  locker: (w, d) => [['metal', d, 1.92, w * 0.97, 0, 1.0, 0], ['trim', d * 0.9, 0.08, w * 0.9, 0, 0.04, 0], ['trim', 0.006, 1.80, 0.008, -d / 2 - 0.001, 1.0, 0], ...[1.62, 1.68, 1.74].flatMap(y => [-0.24, 0.24].map(s => ['dark', 0.006, 0.014, w * 0.24, -d / 2 - 0.001, y, s * w])), ['dark', 0.03, 0.10, 0.02, -d / 2 - 0.01, 1.02, 0.05], ['dark', 0.03, 0.10, 0.02, -d / 2 - 0.01, 1.02, -0.05]],
  workbench: (w, d) => [['wood', d, 0.06, w, 0, 0.88, 0], ...[-0.44, 0.44].flatMap(s => [['metal', 0.06, 0.85, 0.06, -d * 0.4, 0.43, w * s], ['metal', 0.06, 0.85, 0.06, d * 0.4, 0.43, w * s], ['metal', d * 0.8, 0.05, 0.05, 0, 0.18, w * s]]), ['metal', d * 0.8, 0.03, w * 0.9, 0, 0.22, 0], ['trim', 0.26, 0.20, 0.46, 0.08, 1.01, w * 0.24], ['metal', 0.03, 0.03, 0.16, 0.08, 1.125, w * 0.24], ['cloth', 0.32, 0.10, 0.5, -0.02, 0.96, -w * 0.2], ['trim', 0.025, 0.8, w, d * 0.48, 1.5, 0], ...[-0.3, -0.1, 0.1, 0.3].map(s => ['metal', 0.02, 0.26, 0.035, d * 0.46, 1.55, s * w])],
  table: (w, d) => [['wood', d, 0.04, w, 0, 0.745, 0], ['trim', d * 0.6, 0.03, 0.5, 0, 0.015, w * 0.3], ['trim', 0.09, 0.71, 0.09, 0, 0.37, w * 0.3], ['trim', d * 0.6, 0.03, 0.5, 0, 0.015, -w * 0.3], ['trim', 0.09, 0.71, 0.09, 0, 0.37, -w * 0.3], ['paper', 0.297, 0.01, 0.21, -0.12, 0.77, 0.1], ['mug', 0.075, 0.095, 0.075, 0.12, 0.812, -0.28], ...chair(-0.75), ...chair(0.75, -1)],
  bunk: (w, d) => [['metal', d, 0.05, w, 0, 0.40, 0], ['metal', d, 0.38, 0.05, 0, 0.2, w * 0.46], ['cloth', d * 0.96, 0.10, w * 0.92, 0, 0.47, 0], ['linen', 0.32, 0.09, w * 0.7, -d * 0.38, 0.555, 0], ['wall', 2.4, 1.25, 0.08, 0, 0.62, 1.1], ['metal', 0.42, 0.40, 0.38, -d / 2 - 0.35, 0.20, 0.8], ['metal', 0.14, 0.36, 0.38, -d / 2 - 0.16, 0.58, 0.8]],
  bed: (w, d) => [['wood', d, 0.22, w, 0, 0.22, 0], ['wood', 0.05, 0.62, w, -d / 2, 0.55, 0], ['linen', d * 0.96, 0.20, w * 0.95, 0, 0.43, 0], ['cloth', d * 0.64, 0.07, w * 0.99, d * 0.15, 0.545, 0], ...(w > 1.2 ? [-0.24, 0.24] : [0]).map(s => ['linen', 0.40, 0.12, w > 1.2 ? w * 0.42 : w * 0.7, -d * 0.36, 0.585, s * w])],
  sofa: (w, d) => [['cloth', d, 0.26, w, 0, 0.19, 0], ...[-0.22, 0.22].flatMap(s => [['cloth', d * 0.72, 0.16, w * 0.42, d * 0.10, 0.40, s * w], ['cloth', 0.17, 0.42, w * 0.42, -d * 0.24, 0.66, s * w]]), ['cloth', 0.18, 0.72, w, -d * 0.42, 0.43, 0], ['cloth', d, 0.52, 0.16, 0, 0.32, w * 0.48], ['cloth', d, 0.52, 0.16, 0, 0.32, -w * 0.48]],
  shelf: (w, d) => [...[0.12, 0.62, 1.12, 1.62].map(y => ['metal', d, 0.03, w, 0, y, 0]), ...[-0.49, 0.49].flatMap(s => [['metal', 0.04, 1.8, 0.04, -d * 0.46, 0.9, s * w], ['metal', 0.04, 1.8, 0.04, d * 0.46, 0.9, s * w]]), ...[[0.24, -0.28, 0.27], [0.20, 0.10, 0.31], [0.75, -0.10, 0.36], [0.75, 0.30, 0.24], [1.24, -0.32, 0.22], [1.24, 0.12, 0.40]].map(([y, s, k], i) => [['wood', 'trim', 'paper'][i % 3], d * 0.72, 0.21, w * k, 0, y, s * w])],
  crate: (w, d) => [['wood', d, 0.62, w, 0, 0.45, 0], ...[-0.4, 0, 0.4].map(s => ['wood', d, 0.12, 0.09, 0, 0.06, s * w]), ['wood', d * 0.7, 0.45, w * 0.6, 0, 0.99, 0.1], ['paper', 0.004, 0.10, 0.15, -d / 2 - 0.002, 0.55, 0.1]],
  counter: (w, d) => [['wood', d * 0.9, 1.0, w * 0.98, 0, 0.55, 0], ['trim', d * 0.8, 0.10, w * 0.94, 0, 0.05, 0], ['slab', d + 0.08, 0.045, w + 0.08, 0, 1.07, 0], ['dark', 0.025, 0.30, 0.48, -0.05, 1.28, w * 0.22], ['paper', 0.297, 0.03, 0.21, 0, 1.11, -w * 0.2]],
};
function chair(at, way = 1) {
  return [['cloth', 0.47, 0.085, 0.47, at, 0.455, 0], ['cloth', 0.065, 0.46, 0.43, at - 0.235 * way, 0.80, 0], ['trim', 0.03, 0.34, 0.07, at - 0.265 * way, 0.58, 0], ['trim', 0.05, 0.33, 0.05, at, 0.25, 0], ['trim', 0.54, 0.035, 0.05, at, 0.065, 0], ['trim', 0.05, 0.035, 0.54, at, 0.066, 0],
    ...[-1, 1].flatMap(s => [['trim', 0.26, 0.03, 0.05, at, 0.68, s * 0.27], ['trim', 0.04, 0.22, 0.03, at, 0.57, s * 0.27]])];
}
/** Lights that move to the ceiling panels nearest to the viewer. */
export class Ceiling {
  constructor(scene) { this.group = new T.Group(); this.at = []; scene.add(this.group); }
  set(n) { while (this.group.children.length < n) this.group.add(new T.PointLight(0xffe3bd, 0, 11, 1.6)); while (this.group.children.length > n) this.group.remove(this.group.children.at(-1)); }
  frame(camera) {
    const near = this.at.map(p => [Math.hypot(p[0] - camera.position.x, p[2] - camera.position.z), p]).sort((a, b) => a[0] - b[0]);
    this.group.children.forEach((l, i) => { const p = near[i]?.[1]; l.intensity = p ? 3.6 : 0; if (p) l.position.set(p[0], p[1] - 0.35, p[2]); });
  }
}
