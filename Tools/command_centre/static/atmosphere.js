// SPDX-License-Identifier: Apache-2.0
// Light, weather and the finish of the picture. It reads the hour and the weather of the simulation and changes nothing in it.
//   Atmosphere  one sky for everything: the dome that is seen, the image that lights and is mirrored in every surface, the sun, the haze, rain and snow
//   Lamps       real light from the street lamps nearest to the viewer; the others only glow
//   Finish      ambient occlusion, glow and grading after the scene has been drawn
import * as T from './vendor/three.min.js';

/** What each preset spends. `lamps` are lights that shine on people and walls, `env` is the size of the sky image, `ao` the samples of the occlusion. */
export const LIGHT = {
  low: { env: 0, lamps: 0, ao: 0, glow: false, drops: 0, span: 190 },
  medium: { env: 64, lamps: 4, ao: 0, glow: false, drops: 1500, span: 120 },
  high: { env: 128, lamps: 6, ao: 10, glow: true, drops: 4000, span: 110 },
  ultra: { env: 256, lamps: 10, ao: 16, glow: true, drops: 7000, span: 110 },
};
const GREY = { clear: 0, heat: 0.05, rain: 0.75, storm: 0.95, snow: 0.8 };
const step = T.MathUtils.smoothstep, mix = T.MathUtils.lerp;

export const NOISE = `
float hash21(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
float value2(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f); return mix(mix(hash21(i), hash21(i + vec2(1, 0)), f.x), mix(hash21(i + vec2(0, 1)), hash21(i + vec2(1, 1)), f.x), f.y); }
float fbm2(vec2 p) { float a = 0.5, s = 0.0; for (int i = 0; i < 4; i++) { s += a * value2(p); p = p * 2.03 + 17.1; a *= 0.5; } return s / 0.9375; }`;

const SKY = `
uniform vec3 toSun; uniform float day, up, grey, drift;
${NOISE}
vec3 heaven(vec3 d) {
  float h = max(d.y, 0.0), mu = max(dot(d, toSun), 0.0), low = smoothstep(0.42, 0.0, abs(up)) * smoothstep(-0.22, 0.02, up);
  vec3 zenith = mix(vec3(0.007, 0.011, 0.024), vec3(0.12, 0.27, 0.60), day), rim = mix(vec3(0.034, 0.033, 0.040), vec3(0.62, 0.75, 0.88), day);
  rim = mix(rim, vec3(1.05, 0.52, 0.24), low * (0.18 + 0.72 * mu * mu * mu)); zenith = mix(zenith, vec3(0.16, 0.17, 0.30), low * 0.5);
  vec3 c = mix(rim, zenith, pow(h, 0.48));
  c += vec3(1.0, 0.86, 0.66) * (0.34 * pow(mu, 9.0) + 0.9 * pow(mu, 90.0)) * smoothstep(-0.08, 0.1, up) * (1.0 - grey) * 0.6;
  vec2 q = d.xz / (h + 0.16) * 1.15 + drift; float n = fbm2(q), cover = mix(0.56, 0.18, grey), a = smoothstep(cover, cover + 0.26, n) * smoothstep(0.015, 0.16, h);
  float thick = smoothstep(cover + 0.05, cover + 0.45, n + 0.18 * (value2(q * 3.1 + toSun.xz) - 0.5));
  vec3 lit = mix(vec3(0.030, 0.031, 0.036), mix(vec3(0.98, 0.98, 0.97), vec3(1.05, 0.62, 0.40), low * 0.8), day), shade = mix(vec3(0.018, 0.019, 0.024), vec3(0.46, 0.50, 0.56), day);
  c = mix(c, mix(lit, shade, thick * (0.55 + 0.45 * grey)) * mix(1.0, 0.62, grey), a * 0.92);
  c = mix(c, mix(vec3(0.036, 0.036, 0.042), vec3(0.50, 0.54, 0.58), day) * (0.78 + 0.32 * h), smoothstep(0.3, 1.0, grey) * 0.75);
  return c;
}`;

/** The dome stands around the camera and is drawn behind everything else. `image` leaves out what must not be mirrored twice. */
function dome(uniforms, image) {
  const m = new T.ShaderMaterial({ side: T.BackSide, depthWrite: false, depthTest: false, uniforms: image ? { ...uniforms, floor_: { value: new T.Color() } } : uniforms,
    vertexShader: 'varying vec3 vD; void main() { vD = position; vec4 p = projectionMatrix * vec4(mat3(modelViewMatrix) * position, 1.0); gl_Position = p.xyww; }',
    fragmentShader: `varying vec3 vD; ${image ? 'uniform vec3 floor_;' : ''} ${SKY}
      void main() { vec3 d = normalize(vD), c = heaven(d);
        ${image ? 'c = mix(c, floor_, smoothstep(0.01, -0.06, d.y));' : `float mu = dot(d, toSun);
        c += (1.0 - grey) * smoothstep(-0.05, 0.02, up) * vec3(9.0, 7.4, 5.4) * smoothstep(0.99990, 0.99997, mu);
        if (day < 0.5) { vec3 g = d * 190.0; vec3 i = floor(g); float s = fract(sin(dot(i, vec3(12.9898, 78.233, 37.719))) * 43758.5453); c += step(0.9975, s) * smoothstep(0.5, 0.1, length(fract(g) - 0.5)) * (0.5 - day) * (1.0 - grey) * smoothstep(0.05, 0.4, d.y) * 0.9; }`}
        gl_FragColor = vec4(c, 1.0);
        #include <tonemapping_fragment>
        #include <colorspace_fragment>
      }` });
  const mesh = new T.Mesh(new T.SphereGeometry(1, 32, 24), m); mesh.frustumCulled = false; mesh.renderOrder = -1000; return mesh;
}

export class Atmosphere {
  constructor(renderer, scene, sun, sky) {
    Object.assign(this, { renderer, scene, sun, sky }); this.key = ''; this.at = 0;
    this.uniforms = { toSun: { value: new T.Vector3(0, 1, 0) }, day: { value: 1 }, up: { value: 1 }, grey: { value: 0 }, drift: { value: 0 } };
    this.dome = dome(this.uniforms, false); scene.add(this.dome);
    this.stage = new T.Scene(); this.inner = dome(this.uniforms, true); this.stage.add(this.inner);
    this.wet = 0; this.weather = null; this.brightness = 1;
    this.falling = null;
  }
  set(quality) { this.q = LIGHT[quality]; this.key = ''; this.falling?.geometry.dispose(); if (this.falling) this.scene.remove(this.falling); this.falling = null; if (!this.q.env) { this.scene.environment = null; this.image?.dispose(); this.image = null; } }
  /** `where` is the ground point that the shadows belong to, `high` whether they are seen from the air. */
  update({ hour, weather, where, high, camera, dt }) {
    const u = this.uniforms, a = (hour - 6) / 12 * Math.PI, up = Math.sin(a), day = step(up, -0.12, 0.35), grey = GREY[weather] || 0, { sun, sky, scene, q } = this;
    const dir = new T.Vector3(-Math.cos(a) * 0.8, Math.max(0.16, Math.abs(up)), 0.55).normalize();
    if (up > 0) u.toSun.value.copy(dir); else u.toSun.value.set(-Math.cos(a) * 0.8, up, 0.55).normalize();
    Object.assign(u.day, { value: day }); u.up.value = up; u.grey.value = grey; u.drift.value = hour * 0.35;
    // The shadow map moves in whole texels, or the edges of the shadows would crawl.
    const span = high ? 190 : q.span, c = sun.shadow.camera; if (c.right !== span) { c.left = c.bottom = -span; c.right = c.top = span; c.updateProjectionMatrix(); }
    const grid = span * 2 / sun.shadow.mapSize.x * 8; sun.target.position.set(Math.round(where.x / grid) * grid, where.y, Math.round(where.z / grid) * grid);
    sun.position.copy(sun.target.position).addScaledVector(dir, 700);
    const low = step(up, 0.5, 0); // a low sun is weaker and warmer
    if (up > 0) sun.color.setRGB(1, mix(0.94, 0.62, low), mix(0.84, 0.34, low)); else sun.color.setRGB(0.42, 0.54, 0.86);
    const image = q.env > 0; sun.intensity = up > 0 ? (image ? 5.4 : 3.4) * day * mix(1, 0.55, low) * (1 - 0.93 * grey) : (image ? 0.28 : 0.9) * (1 - 0.6 * grey);
    sky.intensity = image ? 0.34 - 0.12 * day : 1.1 + 0.8 * day; this.brightness = 0.25 + 0.5 * (1.1 + 0.8 * day);
    const haze = this.haze ||= new T.Color(); haze.setRGB(mix(0.030, 0.47, day), mix(0.031, 0.56, day), mix(0.040, 0.65, day)).lerp(new T.Color().setRGB(mix(0.030, 0.40, day), mix(0.030, 0.435, day), mix(0.036, 0.47, day)), grey);
    if (up > -0.15 && up < 0.35) haze.lerp(new T.Color().setRGB(0.62, 0.40, 0.29), 0.4 * step(up, 0.35, 0.05) * step(up, -0.15, 0.05) * (1 - grey));
    scene.fog.color.copy(haze); scene.fog.near = mix(260, 40, grey); scene.fog.far = mix(3600, 1100, grey);
    this.renderer.toneMappingExposure = image ? mix(2.1, 1.12, day) + 0.30 * grey * day : 1.05 + 0.3 * (1 - day) + 0.25 * grey;
    this.dome.position.copy(camera.position);
    // Streets take time to get wet and longer to dry.
    const rain = weather === 'rain' || weather === 'storm'; if (this.weather === null) this.wet = +rain; this.weather = weather;
    this.wet = T.MathUtils.clamp(this.wet + (rain ? dt / 8 : -dt / 45), 0, 1);
    if (image) this.reflect(hour, weather, day, grey, up);
    this.fall(weather, camera, day);
  }
  /** The image of the sky is made again when the light has changed enough to be seen. */
  reflect(hour, weather, day, grey, up) {
    const key = `${Math.round(hour * 5)} ${weather}`; if (key === this.key || (this.image && performance.now() - this.at < 1500)) return;
    this.key = key; this.at = performance.now();
    const f = 0.10 + 0.16 * day * Math.max(0.2, up) * (1 - 0.6 * grey); this.inner.material.uniforms.floor_.value.setRGB(f * 1.02 * mix(0.35, 1, day), f * mix(0.35, 1, day), f * 0.93 * mix(0.38, 1, day));
    this.maker ||= new T.PMREMGenerator(this.renderer);
    const next = this.maker.fromScene(this.stage, 0, 0.1, 10, { size: this.q.env }), old = this.image;
    this.image = next; this.scene.environment = next.texture; this.scene.environmentIntensity = 1; old?.dispose();
  }
  /** Rain and snow live in a box around the viewer; the shader wraps every drop back into it. */
  fall(weather, camera) {
    const kind = weather === 'rain' || weather === 'storm' ? 'rain' : weather === 'snow' ? 'snow' : null;
    if (this.falling?.userData.kind !== (kind || undefined) || (this.falling && !kind)) { if (this.falling) { this.scene.remove(this.falling); this.falling.geometry.dispose(); this.falling.material.dispose(); this.falling = null; } if (kind && this.q.drops) this.falling = shower(kind, this.q.drops), this.scene.add(this.falling); }
    const f = this.falling; if (!f) return;
    f.material.uniforms.eye.value.copy(camera.position); f.material.uniforms.time.value = performance.now() / 1000; f.material.uniforms.light.value = 0.10 + 0.55 * this.uniforms.day.value; f.material.uniforms.hard.value = weather === 'storm' ? 1 : 0.55;
  }
}

function shower(kind, n) {
  const g = new T.BufferGeometry(), rain = kind === 'rain', p = new Float32Array(n * (rain ? 6 : 3)), e = new Float32Array(n * (rain ? 2 : 1));
  let s = 1; const r = () => (s = s * 16807 % 2147483647) / 2147483647;
  for (let i = 0; i < n; i++) { const q = [r(), r(), r()]; if (rain) { p.set(q, i * 6); p.set(q, i * 6 + 3); e[i * 2 + 1] = 1; } else { p.set(q, i * 3); e[i] = r(); } }
  g.setAttribute('position', new T.BufferAttribute(p, 3)); g.setAttribute('end', new T.BufferAttribute(e, 1));
  const m = new T.ShaderMaterial({ transparent: true, depthWrite: false, uniforms: { eye: { value: new T.Vector3() }, time: { value: 0 }, light: { value: 1 }, hard: { value: 1 } },
    vertexShader: `attribute float end; uniform vec3 eye; uniform float time, hard; varying float vA; const vec3 box = vec3(26.0, 14.0, 26.0);
      void main() { vec3 q = position * box; ${rain ? 'float v = 8.0 + 3.0 * position.x; q.y -= time * v; q.x += time * 1.2;' : 'q.y -= time * (0.9 + 0.5 * position.x); q.x += 0.4 * sin(time * 0.7 + position.z * 30.0); q.z += 0.4 * cos(time * 0.6 + position.x * 30.0);'}
        q = mod(q - eye + box * 0.5, box) - box * 0.5; ${rain ? 'q += end * vec3(-0.045, 0.30 + 0.20 * hard, 0.0);' : ''}
        vec4 e = viewMatrix * vec4(q + eye, 1.0); gl_Position = projectionMatrix * e; float d = length(q); vA = smoothstep(0.7, 2.0, d) * smoothstep(13.0, 6.0, d)${rain ? ' * (0.25 + 0.75 * end) * (0.4 + 0.6 * hard)' : ''}; ${rain ? '' : 'gl_PointSize = clamp(26.0 / -e.z, 1.5, 7.0);'} }`,
    fragmentShader: `uniform float light; varying float vA; void main() { ${rain ? '' : 'if (length(gl_PointCoord - 0.5) > 0.5) discard;'} gl_FragColor = vec4(vec3(${rain ? '0.80, 0.86, 0.95' : '1.0'}) * light, vA * ${rain ? '0.30' : '0.85'});
      #include <tonemapping_fragment>
      #include <colorspace_fragment>
      }` });
  const o = rain ? new T.LineSegments(g, m) : new T.Points(g, m); o.frustumCulled = false; o.renderOrder = 900; o.userData.kind = kind; return o;
}

/** A fixed number of lights moves to the lamps nearest to the viewer. They are away by day, when their light would not be seen. */
export class Lamps {
  constructor(scene) { this.scene = scene; this.lights = []; this.group = new T.Group(); this.at = new T.Vector3(1e9, 0, 0); }
  set(quality) { this.group.clear(); this.lights = Array.from({ length: LIGHT[quality].lamps }, () => { const l = new T.PointLight(0xffcf94, 0, 30, 1.8); this.group.add(l); return l; }); this.at.x = 1e9; this.on = false; this.scene.remove(this.group); }
  /** `find(x, z, n)` gives the places of the n nearest lamps as [x, y, z], `wash` those of beacons as [x, y, z, colour]. */
  update(camera, dark, find, wash = []) {
    const on = dark > 0.02 && this.lights.length > 0; if (on !== this.on) { this.on = on; if (on) this.scene.add(this.group); else this.scene.remove(this.group); }
    if (!on) return;
    if (this.at.distanceTo(camera.position) > 5 || !this.places?.length) { this.at.copy(camera.position); const d = camera.getWorldDirection(new T.Vector3()); this.places = find(camera.position.x + d.x * 14, camera.position.z + d.z * 14, this.lights.length); }
    this.lights.forEach((l, i) => { const p = this.places[i]; if (p) l.position.set(p[0], p[1] - 0.35, p[2]); const far = p ? Math.hypot(p[0] - camera.position.x, p[2] - camera.position.z) : 1e9; l.intensity = p ? 95 * dark * (1 - step(far, 55, 85)) : 0; l.color.setHex(0xffcf94); });
    // The beacons of the nearest vehicles take the lights that are furthest away.
    wash.slice(0, this.lights.length >> 2).forEach(([x, y, z, c], i) => { const l = this.lights[this.lights.length - 1 - i]; l.position.set(x, y, z); l.color.setRGB(...c); l.intensity = 14 * dark; });
  }
}

/** A still room for the inside of buildings: ceiling panels and a window side, so that things indoors have something to mirror. */
export function indoorImage(renderer) {
  const s = new T.Scene(), box = (w, h, d, x, y, z, c, side) => { const m = new T.Mesh(new T.BoxGeometry(w, h, d), new T.MeshBasicMaterial({ color: new T.Color(...c), side: side || T.FrontSide })); m.position.set(x, y, z); s.add(m); };
  box(14, 5, 12, 0, 1.2, 0, [0.30, 0.285, 0.265], T.BackSide); box(13, 0.05, 11, 0, -1.2, 0, [0.16, 0.15, 0.14]);
  for (const x of [-4, 0, 4]) for (const z of [-3, 0, 3]) box(1.4, 0.05, 0.7, x, 3.6, z, [5.2, 4.8, 4.2]);
  for (const z of [-3.4, 0, 3.4]) box(0.05, 2, 2.2, 6.9, 1.3, z, [1.6, 1.9, 2.3]);
  const g = new T.PMREMGenerator(renderer), t = g.fromScene(s, 0.03, 0.1, 30); g.dispose(); s.traverse(o => { o.geometry?.dispose(); o.material?.dispose(); }); return t.texture;
}

const QUAD = 'varying vec2 vUv; void main() { vUv = uv; gl_Position = vec4(position.xy, 0.0, 1.0); }';
export class Finish {
  constructor(renderer) {
    this.renderer = renderer; this.camera = new T.OrthographicCamera(-1, 1, 1, -1, 0, 1); this.scene = new T.Scene(); this.quad = new T.Mesh(new T.PlaneGeometry(2, 2)); this.quad.frustumCulled = false; this.scene.add(this.quad); this.size = new T.Vector2();
  }
  set(quality) { this.q = LIGHT[quality]; this.free(); }
  free() { for (const t of this.targets || []) { t.depthTexture?.dispose(); t.dispose(); } for (const m of [this.occlusion, this.bright, this.blur, this.end]) m?.dispose(); this.targets = null; }
  make(w, h) {
    this.free(); const half = [Math.max(1, w >> 1), Math.max(1, h >> 1)], quarter = [Math.max(1, w >> 2), Math.max(1, h >> 2)], linear = { minFilter: T.LinearFilter, magFilter: T.LinearFilter, depthBuffer: false };
    const main = new T.WebGLRenderTarget(w, h, { type: T.HalfFloatType, samples: 4 }); main.depthTexture = new T.DepthTexture(w, h);
    const ao = new T.WebGLRenderTarget(...half, linear), a = new T.WebGLRenderTarget(...quarter, { ...linear, type: T.HalfFloatType }), b = a.clone();
    this.targets = [main, ao, a, b]; this.w = w; this.h = h;
    const raw = (fragmentShader, uniforms, more = {}) => new T.ShaderMaterial({ vertexShader: QUAD, fragmentShader, uniforms, depthTest: false, depthWrite: false, toneMapped: false, ...more });
    // How open every point is to the sky around it, from the depth alone. Far surfaces are left out: there it would only be noise.
    this.occlusion = raw(`varying vec2 vUv; uniform sampler2D depth; uniform mat4 back; uniform vec2 texel; uniform float reach, scale, flat_;
      vec3 at(vec2 u) { vec4 p = back * vec4(vec3(u, texture2D(depth, u).r) * 2.0 - 1.0, 1.0); return p.xyz / p.w; }
      void main() { vec3 p = at(vUv); if (-p.z > 160.0) { gl_FragColor = vec4(1.0); return; }
        vec3 l = p - at(vUv - vec2(texel.x, 0)), r = at(vUv + vec2(texel.x, 0)) - p, d = p - at(vUv - vec2(0, texel.y)), u = at(vUv + vec2(0, texel.y)) - p;
        vec3 n = normalize(cross(abs(l.z) < abs(r.z) ? l : r, abs(d.z) < abs(u.z) ? d : u));
        float turn = 6.2832 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))), size = clamp(reach * scale / mix(-p.z, 1.0, flat_), 3.0 * texel.x, 0.12), s = 0.0; float limit = max(reach, 0.02 * -p.z);
        for (int i = 0; i < SAMPLES; i++) { float k = (float(i) + 0.6) / float(SAMPLES), a = turn + float(i) * 2.39996; vec3 v = at(vUv + vec2(cos(a), sin(a) * texel.y / texel.x) * size * sqrt(k)) - p; float len = length(v); s += max(0.0, dot(n, v) / max(len, 1e-4) - 0.10 - 0.0009 * -p.z) * smoothstep(limit * 1.6, limit * 0.3, len); }
        gl_FragColor = vec4(vec3(clamp(1.0 - 1.9 * s / float(SAMPLES), 0.0, 1.0)), 1.0); }`, { depth: { value: main.depthTexture }, back: { value: new T.Matrix4() }, texel: { value: new T.Vector2(1 / half[0], 1 / half[1]) }, reach: { value: 0.75 }, scale: { value: 1 }, flat_: { value: 0 } }, { defines: { SAMPLES: this.q.ao } });
    // What outshines white, averaged over whole blocks first: single bright pixels would otherwise leave a grid behind and flicker.
    this.bright = raw(`varying vec2 vUv; uniform sampler2D map; uniform vec2 texel; uniform float least;
      void main() { vec3 s = vec3(0.0); float w = 0.0; for (int x = 0; x < 4; x++) for (int y = 0; y < 4; y++) { vec3 c = min(texture2D(map, vUv + (vec2(x, y) - 1.5) * texel).rgb, vec3(24.0)); float m = max(c.r, max(c.g, c.b)), k = 1.0 / (1.0 + m); s += c * max(0.0, m - least) / max(m, 1e-4) * k; w += k; } gl_FragColor = vec4(s / w, 1.0); }`, { map: { value: main.texture }, texel: { value: new T.Vector2(1 / w, 1 / h) }, least: { value: 1 } });
    this.blur = raw(`varying vec2 vUv; uniform sampler2D map; uniform vec2 way;
      void main() { vec3 c = texture2D(map, vUv).rgb; float sum = 1.0; for (int i = 1; i < 7; i++) { float f = float(i), w = exp(-0.085 * f * f); c += (texture2D(map, vUv + way * f).rgb + texture2D(map, vUv - way * f).rgb) * w; sum += 2.0 * w; } gl_FragColor = vec4(c / sum, 1.0); }`, { map: { value: null }, way: { value: new T.Vector2() } });
    this.end = raw(`varying vec2 vUv; uniform sampler2D map, open, glow, depth; uniform vec2 texel; uniform float bloom, near, far, flat_;
      float eye(vec2 u) { float z = texture2D(depth, u).r * 2.0 - 1.0; if (flat_ > 0.5) return near + (z * 0.5 + 0.5) * (far - near); return 2.0 * near * far / (far + near - z * (far - near)); }
      void main() { vec3 c = texture2D(map, vUv).rgb; float z = eye(vUv), s = 0.0, w = 0.0;
        for (int x = -1; x <= 2; x++) for (int y = -1; y <= 2; y++) { vec2 u = vUv + (vec2(x, y) - 0.5) * texel; float k = exp(-abs(eye(u) - z) * 9.0 / max(1.0, z * 0.35)) + 1e-4; s += texture2D(open, u).r * k; w += k; }
        float o = s / w, light = dot(c, vec3(0.2126, 0.7152, 0.0722)); c *= mix(o, 1.0, smoothstep(0.5, 2.5, light) * 0.75);
        c += texture2D(glow, vUv).rgb * bloom;
        vec2 e = vUv - 0.5; c *= 1.0 - 0.34 * dot(e, e);
        gl_FragColor = vec4(c, 1.0);
        #include <tonemapping_fragment>
        gl_FragColor.rgb = mix(vec3(dot(gl_FragColor.rgb, vec3(0.2126, 0.7152, 0.0722))), gl_FragColor.rgb, 1.06);
        #include <colorspace_fragment>
        gl_FragColor.rgb += (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5) / 255.0; }`,
      { map: { value: main.texture }, open: { value: ao.texture }, glow: { value: a.texture }, depth: { value: main.depthTexture }, texel: { value: new T.Vector2(1 / half[0], 1 / half[1]) }, bloom: { value: 0.35 }, near: { value: 0.3 }, far: { value: 6000 }, flat_: { value: 0 } }, { toneMapped: true });
  }
  pass(material, target) { this.quad.material = material; this.renderer.setRenderTarget(target); this.renderer.render(this.scene, this.camera); }
  render(scene, camera, dark = 0) {
    const r = this.renderer;
    if (!this.q.ao) { r.render(scene, camera); this.info = { ...r.info.render }; return; }
    r.getDrawingBufferSize(this.size); if (!this.targets || this.size.x !== this.w || this.size.y !== this.h) this.make(this.size.x, this.size.y);
    const [main, ao, a, b] = this.targets, tone = r.toneMapping, shade = r.shadowMap.needsUpdate;
    r.setRenderTarget(main); r.render(scene, camera); this.info = { ...r.info.render }; r.shadowMap.needsUpdate = false;
    const o = this.occlusion.uniforms, flat = camera.isOrthographicCamera ? 1 : 0; o.flat_.value = flat; o.back.value.copy(camera.projectionMatrixInverse); o.scale.value = 0.5 * camera.projectionMatrix.elements[0]; this.pass(this.occlusion, ao);
    this.bright.uniforms.least.value = mix(1.6, 0.9, dark); this.pass(this.bright, a);
    const g = this.blur.uniforms; for (const k of [1, 2.2]) { g.map.value = a.texture; g.way.value.set(k / a.width, 0); this.pass(this.blur, b); g.map.value = b.texture; g.way.value.set(0, k / a.height); this.pass(this.blur, a); }
    const e = this.end.uniforms; e.flat_.value = flat; e.near.value = camera.near; e.far.value = camera.far; e.bloom.value = mix(0.25, 0.75, dark); r.toneMapping = tone; this.pass(this.end, null);
    if (shade) r.shadowMap.needsUpdate = false;
  }
}
