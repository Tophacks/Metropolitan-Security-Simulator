// SPDX-License-Identifier: Apache-2.0
// What crews put up and use at an emergency: cones, barriers, tape, markers, lamps, hoses with their water, open vehicle doors, sirens,
// and a child who is being looked for. Everything shown is in the snapshot of the simulation; only its picture and sound are made here.
import * as T from './vendor/three.min.js';

const CONE = 0, BARRIER = 1, TAPE = 2, MARKER = 3, LAMP = 4, HOSE = 5, DROPS = 260, JETS = 4;
const paint = (colour, more = {}) => new T.MeshStandardMaterial({ color: colour, roughness: 0.75, ...more });

/** Points of a hose on the ground: from the engine to the crew, with the bends of something laid by hand. Equal ends give equal bends. */
export function hosePath(x, z, toX, toZ, count = 14) {
  const dx = toX - x, dz = toZ - z, long = Math.hypot(dx, dz) || 1, phase = (x * 7.3 + z * 3.1) % 6.28, wide = Math.min(1.1, long * 0.08);
  return Array.from({ length: count + 1 }, (_, i) => {
    const t = i / count, away = Math.sin(t * Math.PI) * wide * Math.sin(phase + t * long * 0.45);
    return [x + dx * t - dz / long * away, z + dz * t + dx / long * away];
  });
}
/** How a body leans on its springs: forward when it brakes, outward in a bend. Metres per second squared in, radians out. */
export const lean = (along, across, heavy) => [Math.max(-0.045, Math.min(0.045, -along * 0.006)) * (heavy ? 1.3 : 1), Math.max(-0.06, Math.min(0.06, across * 0.009)) * (heavy ? 1.4 : 1)];

export class EmergencyView {
  /** `ground(x, z)` gives the height; `flat(id, lod)` the parts of a model. */
  constructor({ scene, ground, flat, camera, hot }) {
    Object.assign(this, { ground, flat, camera, hot, key: '', jets: [], sirens: new Map(), children: new Map() });
    this.root = new T.Group(); this.kids = new T.Group(); scene.add(this.root, this.kids);
    this.orange = paint(0xe8551c); this.white = paint(0xf1f1ec, { emissive: 0x666660, emissiveIntensity: 0.25 }); this.dark = paint(0x2b2d30); this.yellow = paint(0xf2c61f);
    const canvas = document.createElement('canvas'); canvas.width = 64; canvas.height = 16;
    const c = canvas.getContext('2d'); c.fillStyle = '#f3cf1d'; c.fillRect(0, 0, 64, 16); c.fillStyle = '#17181a';
    c.beginPath(); c.moveTo(0, 16); c.lineTo(16, 0); c.lineTo(34, 0); c.lineTo(18, 16); c.fill();
    this.stripes = new T.CanvasTexture(canvas); this.stripes.wrapS = T.RepeatWrapping; this.stripes.colorSpace = T.SRGBColorSpace;
    this.tape = new T.MeshStandardMaterial({ map: this.stripes, side: T.DoubleSide, roughness: 0.6, emissive: 0x332b05 });
    this.hose = paint(0xc9b38a);
    this.lights = [0, 1].map(() => { const l = new T.PointLight(0xfff1d0, 0, 45, 1.6); scene.add(l); return l; });
    const drops = new T.BufferGeometry(); drops.setAttribute('position', new T.BufferAttribute(new Float32Array(DROPS * JETS * 3), 3));
    this.water = new T.Points(drops, new T.PointsMaterial({ color: 0xdcecf5, size: 0.17, transparent: true, opacity: 0.65, depthWrite: false }));
    this.water.frustumCulled = false; drops.setDrawRange(0, 0); scene.add(this.water);
    this.time = 0;
  }
  many(geometry, material, places) {
    if (!places.length) return;
    const m = new T.InstancedMesh(geometry, material, places.length);
    places.forEach((p, i) => m.setMatrixAt(i, p)); m.castShadow = m.receiveShadow = true; m.userData.own = true; this.root.add(m);
  }
  place(x, y, z, yaw = 0, s = 1) { return new T.Matrix4().compose(new T.Vector3(x, y, z), new T.Quaternion().setFromAxisAngle(new T.Vector3(0, 1, 0), yaw), new T.Vector3(s, s, s)); }

  receive(scenes = [], children = []) {
    this.show(children);
    const key = JSON.stringify(scenes);
    if (key === this.key) return;
    this.key = key;
    for (const o of [...this.root.children]) { this.root.remove(o); if (o.userData.own) o.geometry.dispose(); }
    let about; const up = (x, z) => this.ground(x, z, about), cones = [], posts = [], markers = [], lamps = [], barriers = [];
    this.jets = []; let marks = 0;
    for (const s of scenes) for (const [kind, x, z, toX, toZ, heading, used] of s.items) {
      about = s.z;
      if (kind === CONE) cones.push(this.place(x, up(x, z), z));
      else if (kind === BARRIER) barriers.push(this.place(x, up(x, z), z, -heading + Math.PI / 2));
      else if (kind === MARKER) markers.push(this.place(x, up(x, z), z, ++marks));
      else if (kind === LAMP) lamps.push([x, up(x, z), z]);
      else if (kind === TAPE) this.ribbon(x, z, toX, toZ, posts, up);
      else if (kind === HOSE) {
        const far = Math.hypot(toX - x, toZ - z) > 32 && s.cx !== undefined, flat = far ? [...hosePath(x, z, s.cx, s.cy, 9).slice(0, -1), ...hosePath(s.cx, s.cy, toX, toZ, 9)] : hosePath(x, z, toX, toZ);
        // It lies on the ground and rises only over the last step at either end.
        const short = (p, q) => { const d = Math.hypot(q[0] - p[0], q[1] - p[1]) || 1, k = Math.min(0.4, 1.1 / d); return [p[0] + (q[0] - p[0]) * k, p[1] + (q[1] - p[1]) * k]; };
        flat.splice(1, 0, short(flat[0], flat[1])); flat.splice(-1, 0, short(flat.at(-1), flat.at(-2)));
        const path = flat.map(([a, b], i, all) => new T.Vector3(a, up(a, b) + (i === 0 ? 0.8 : i === all.length - 1 ? 1.05 : 0.06), b));
        const line = new T.Mesh(new T.TubeGeometry(new T.CatmullRomCurve3(path, false, 'centripetal'), 90, 0.045, 6), this.hose); line.userData.own = true; line.castShadow = true; this.root.add(line);
        if (used && this.jets.length < JETS) this.jets.push({ from: path.at(-1), to: new T.Vector3(s.x, up(s.x, s.y) + 3.5, s.y) });
      }
    }
    this.many(new T.ConeGeometry(0.15, 0.62, 14).translate(0, 0.34, 0), this.orange, cones);
    this.many(new T.CylinderGeometry(0.085, 0.112, 0.15, 14).translate(0, 0.36, 0), this.white, cones);
    this.many(new T.BoxGeometry(0.38, 0.04, 0.38).translate(0, 0.02, 0), this.dark, cones);
    this.many(new T.CylinderGeometry(0.025, 0.025, 1.1, 8).translate(0, 0.55, 0), this.dark, posts);
    this.many(new T.CylinderGeometry(0.16, 0.18, 0.05, 12).translate(0, 0.025, 0), this.dark, posts);
    this.many(new T.ConeGeometry(0.16, 0.26, 4).translate(0, 0.13, 0), this.yellow, markers);
    this.many(new T.CylinderGeometry(0.03, 0.03, 3.2, 8).translate(0, 1.6, 0), this.dark, lamps.map(p => this.place(...p)));
    this.many(new T.BoxGeometry(0.7, 0.3, 0.12).translate(0, 3.25, 0), new T.MeshStandardMaterial({ color: 0xffffff, emissive: 0xfff3d6, emissiveIntensity: 4 }), lamps.map(p => this.place(...p)));
    this.lights.forEach((l, i) => { l.intensity = lamps[i] ? 260 : 0; if (lamps[i]) l.position.set(lamps[i][0], lamps[i][1] + 3.2, lamps[i][2]); });
    if (barriers.length) this.flat('barrier', 1).then(parts => { if (this.key === key) for (const [g, m] of parts) this.many(g, m, barriers); }).catch(() => {});
  }
  /** Tape between posts not more than six metres apart, following the ground and sagging a little. */
  ribbon(x, z, toX, toZ, posts, up) {
    const long = Math.hypot(toX - x, toZ - z), n = Math.max(1, Math.ceil(long / 6)), step = 4, place = [], uv = [], index = [];
    for (let i = 0; i <= n; i++) { const a = x + (toX - x) * i / n, b = z + (toZ - z) * i / n; posts.push(this.place(a, up(a, b), b)); }
    const high = Array.from({ length: n + 1 }, (_, i) => up(x + (toX - x) * i / n, z + (toZ - z) * i / n));
    for (let i = 0; i <= n * step; i++) {
      const t = i / (n * step), k = Math.min(n - 1, Math.floor(i / step)), u = i / step - k, y = high[k] + (high[k + 1] - high[k]) * u + 0.98 - 0.12 * Math.sin(u * Math.PI);
      for (const h of [0, 0.075]) { place.push(x + (toX - x) * t, y + h, z + (toZ - z) * t); uv.push(t * long / 0.3, h ? 1 : 0); }
      if (i) { const q = 2 * i; index.push(q - 2, q - 1, q, q, q - 1, q + 1); }
    }
    const g = new T.BufferGeometry(); g.setAttribute('position', new T.Float32BufferAttribute(place, 3)); g.setAttribute('uv', new T.Float32BufferAttribute(uv, 2)); g.setIndex(index); g.computeVertexNormals();
    const m = new T.Mesh(g, this.tape); m.userData.own = true; this.root.add(m);
  }
  /** A small figure of plain shapes: the characters of the game are adults, and a scaled adult would not look like a child. */
  show(children) {
    const seen = new Set();
    for (const c of children) {
      seen.add(c.incident);
      let k = this.children.get(c.incident);
      if (!k) {
        k = new T.Group(); const skin = paint(0xb98a69), coat = paint(0xd8a02a), trousers = paint(0x34507a), hair = paint(0x33241b);
        const add = (g, m, x, y, z) => { const o = new T.Mesh(g, m); o.position.set(x, y, z); o.castShadow = true; k.add(o); return o; };
        add(new T.CapsuleGeometry(0.13, 0.24, 4, 10), coat, 0, 0.66, 0); add(new T.SphereGeometry(0.115, 16, 12), skin, 0, 1.03, 0); add(new T.SphereGeometry(0.122, 16, 10, 0, 6.3, 0, 1.5), hair, -0.012, 1.05, 0);
        k.legs = [-1, 1].map(s => add(new T.CapsuleGeometry(0.05, 0.34, 4, 8).translate(0, -0.2, 0), trousers, 0, 0.46, s * 0.07));
        k.arms = [-1, 1].map(s => add(new T.CapsuleGeometry(0.038, 0.26, 4, 8).translate(0, -0.15, 0), coat, 0, 0.84, s * 0.165));
        this.kids.add(k); this.children.set(c.incident, k); k.position.set(c.x, this.ground(c.x, c.y), c.y);
      }
      k.want = c;
    }
    for (const [id, k] of this.children) if (!seen.has(id)) { this.kids.remove(k); this.children.delete(id); }
  }
  frame(dt, speed) {
    this.time += speed ? dt : 0;
    for (const k of this.children.values()) {
      const dx = k.want.x - k.position.x, dz = k.want.y - k.position.z, far = Math.hypot(dx, dz), go = far > 20 ? 1 : Math.min(1, dt * 2);
      k.position.x += dx * go; k.position.z += dz * go; k.position.y = this.ground(k.position.x, k.position.z); k.rotation.y = -k.want.h;
      const swing = far > 0.1 ? 0.55 * Math.sin(this.time * 9) : 0; k.legs.forEach((l, i) => { l.rotation.z = i ? swing : -swing; }); k.arms.forEach((l, i) => { l.rotation.z = i ? -swing : swing; });
    }
    // Each drop flies along the same arc again and again; its number says where on it.
    const p = this.water.geometry.attributes.position; let n = 0;
    const hot = this.hot ? this.hot() : [];
    for (const jet of this.jets) {
      const { from } = jet, near = hot.reduce((b, s) => { const d = Math.hypot(s.x - from.x, s.z - from.z); return d < 30 && (!b || d < b.d) ? { d, s } : b; }, null);
      if (near) jet.to.lerp(new T.Vector3(near.s.x, near.s.y, near.s.z), Math.min(1, dt)); // at what burns nearest to them
      const { to } = jet;
      const reach = Math.min(1, 26 / from.distanceTo(to));
      for (let i = 0; i < DROPS; i++, n++) {
        const t = (i / DROPS + this.time * 0.9) % 1, wide = 0.05 + 0.9 * t * t, a = i * 2.4, r = wide * ((i * 0.618) % 1);
        p.setXYZ(n, from.x + (to.x - from.x) * t * reach + Math.cos(a) * r, from.y + 0.15 + (to.y - from.y) * t + 5 * t * (1 - t) + Math.sin(a) * r * 0.7, from.z + (to.z - from.z) * t * reach + Math.sin(a * 1.7) * r);
      }
    }
    p.needsUpdate = true; this.water.geometry.setDrawRange(0, n);
  }
  /** Doors that the simulation says are open: a panel swung out beside each, or two at the back. */
  doors(a, places, dt) {
    a.leaf ||= new Map();
    const open = new Set((places || []).map(([seat]) => seat));
    for (const [seat, x, z] of places || []) if (!a.leaf.has(seat)) {
      const rear = Math.abs(x) > a.shape.x / 2, high = Math.min(1.7, a.shape.y * 0.55), low = 0.35 + (a.shape.y > 2.2 ? 0.25 : 0), g = new T.Group(), side = Math.sign(z) || 1;
      let colour = 0xb9bcc0; a.object.traverse(o => { if (o.userData.paint !== undefined && !a.tint) { a.tint = true; colour = o.userData.paint; } if (o.isMesh && /M_(white|graphite|navy|deep_red|silver|teal|wine|black)/.test(o.material.name) && !a.tint) { a.tint = true; colour = o.material.color.getHex(); } });
      const m = a.coat ||= paint(colour, { roughness: 0.4 }), wide = rear ? a.shape.z * 0.45 : 1.02;
      const panel = new T.Mesh(new T.BoxGeometry(wide, high * 0.6, 0.06), m), glass = new T.Mesh(new T.BoxGeometry(wide * 0.8, high * 0.34, 0.03), this.dark);
      panel.position.set(-wide / 2, low + high * 0.3, 0); glass.position.set(-wide / 2, low + high * 0.77, 0); panel.castShadow = true; g.add(panel, glass);
      if (rear) { g.position.set(-a.shape.x / 2, 0, side * a.shape.z * 0.48); g.userData = { shut: -side * Math.PI / 2, wide: side * 0.35 }; } // hinged at the outer edge
      else { g.position.set(x + 0.55, 0, side * (a.shape.z / 2 - 0.03)); g.userData = { shut: 0, wide: side * 1.1 }; }
      g.userData.t = 0; a.object.add(g); a.leaf.set(seat, g);
    }
    for (const [seat, g] of a.leaf) {
      g.userData.t = Math.max(0, Math.min(1, g.userData.t + (open.has(seat) ? dt : -dt) * 2.5));
      const { t, shut, wide } = g.userData; g.rotation.y = shut + (wide - shut) * t * t * (3 - 2 * t);
      if (t === 0 && !open.has(seat)) { a.object.remove(g); g.traverse(o => o.geometry?.dispose()); a.leaf.delete(seat); }
    }
  }
  /** Two alternating tones, quieter with distance. The nearest three vehicles only. */
  siren(audio, wailing) {
    const near = audio ? wailing.map(a => [this.camera.position.distanceTo(a.object.position), a]).filter(([d]) => d < 350).sort((p, q) => p[0] - q[0]).slice(0, 3) : [], keep = new Set(near.map(([, a]) => a));
    for (const [a, s] of this.sirens) if (!keep.has(a) || s.audio !== audio) { try { s.o.stop(); } catch { /* its context is closed */ } this.sirens.delete(a); }
    for (const [d, a] of near) {
      let s = this.sirens.get(a);
      if (!s) { const o = audio.createOscillator(), v = audio.createGain(); o.type = 'triangle'; v.gain.value = 0; o.connect(v).connect(audio.destination); o.start(); this.sirens.set(a, s = { audio, o, v }); }
      s.v.gain.setTargetAtTime(0.16 * 12 / (12 + d), audio.currentTime, 0.1); s.o.frequency.setTargetAtTime((audio.currentTime * 1.4 + (a.p.id % 5) / 5) % 2 < 1 ? 620 : 830, audio.currentTime, 0.03);
    }
  }
}
