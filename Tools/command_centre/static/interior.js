// SPDX-License-Identifier: Apache-2.0
// Inside a building: rooms, furniture and doors from the plan that the simulation works out, and the people whom it says are there.
// It has a scene of its own, so that the walls of the city need not be opened. Plan (p, q) maps to scene (x, z), a floor at a time.
import * as T from './vendor/three.min.js';
import { recover } from './wounds.js';
import { Encounters, once } from './encounter.js';
import { release } from './grip.js';
import { Ceiling, M, THINGS, floorKind, surface } from './rooms.js';

const FLOOR = { hall: 0x8e8a80, stairs: 0x77756f, reception: 0x9a9486, briefing: 0x6f7c8a, equipment: 0x7b7f82, office: 0x8a8f96, investigation: 0x7d8794, dispatch: 0x59646f, garage: 0x5d5e60, staff: 0x9b8b72, custody: 0x85888a, interview: 0x84888d, command: 0x8b7a63, living: 0xa08a6a, kitchen: 0xb0aa9c, bedroom: 0x9a8f86, sales: 0xa9a69d, store: 0x77756e, workshop: 0x67686a, classroom: 0xa3987f, ward: 0xa7b3b3, treatment: 0xb3bfbf, meeting: 0x8a7f70 };
const NAME = { equipment: 'Equipment room', investigation: 'Investigations', dispatch: 'Dispatch', staff: 'Staff room', custody: 'Custody', interview: 'Interview room', command: 'Command', briefing: 'Briefing room', meeting: 'Meeting room', sales: 'Shop floor' };
const BOX = new T.BoxGeometry(1, 1, 1);
/** What people inside are doing, as clips. The pose of the furniture wins: somebody at a desk sits. */
const CLIP = { listen: 'idle', brief: 'talk', equip: 'work', radio: 'radio', search: 'work', prepare: 'work', meet: 'talk', guard: 'guard', sweep: 'ready', struggle: 'shove', handcuff: 'work', escort: 'walk', cover: 'aim', overwatch: 'aim', defend: 'aim', shelter: 'crouch', ready: 'ready', lead: 'shield', column: 'ready', treat: 'treat', drag: 'ready', hurt: 'hurt', talk: 'talk', carry: 'work', shove: 'shove', lie: 'lie', investigate: 'work', record: 'work' };
const WORDS = { sweep: 'going from room to room', struggle: 'in a struggle', cover: 'beside the door, ready', overwatch: 'covering a colleague', defend: 'facing a threat', shelter: 'sheltering', ready: 'ready', lead: 'leading the team', column: 'moving with the team', treat: 'giving first aid', drag: 'pulling somebody to safety', hurt: 'hurt', talk: 'talking', approach: 'closing in', carry: 'carrying a patient', surrender: 'giving up', threaten: 'threatening', hold: 'holding something', stand: 'standing', handcuff: 'putting handcuffs on somebody', escort: 'leading somebody out', wait: 'waiting', listen: 'at a briefing', brief: 'giving a briefing', equip: 'collecting equipment', record: 'writing reports', radio: 'in dispatch', rest: 'on a break', investigate: 'working on a case', study: 'in training', held: 'in a cell', lie: 'in bed', guard: 'on guard', search: 'searching the home', prepare: 'preparing a vehicle', arrive: 'arriving', meet: 'talking with colleagues' };

const NOWHERE = { x: 0, z: 0 };
const TAKES_PART = new Set(['cover', 'overwatch', 'defend', 'ready', 'lead', 'column', 'approach', 'treat', 'drag', 'hurt', 'surrender', 'threaten', 'hold', 'escort', 'held', 'handcuff', 'struggle', 'carry', 'lie']);

export class InteriorView {
  /** `tools` are the observer's own: figure(id, p) makes a person, play(a, clip) animates one, modelOf(p) names the model. */
  constructor(tools) {
    this.tools = tools; this.bodies = tools.bodies?.(() => ({ boxes: this.boxes || [] })); this.scene = new T.Scene(); this.scene.background = new T.Color(0x1b2026);
    this.solid = new T.Group(); this.live = new T.Group(); this.scene.add(this.solid, this.live);
    this.sky = new T.HemisphereLight(0xf2f5fa, 0x8d877c, 2.1); this.sun = new T.DirectionalLight(0xfff3df, 1.6);
    this.sun.position.set(12, 30, 9); this.sun.castShadow = true; this.sun.shadow.mapSize.set(2048, 2048); this.sun.shadow.bias = -0.0005;
    Object.assign(this.sun.shadow.camera, { left: -45, right: 45, top: 45, bottom: -45, near: 1, far: 90 });
    this.scene.add(this.sky, this.sun, this.sun.target);
    this.lights = new Ceiling(this.scene); this.dark = 0; this.people = new Map(); this.pending = new Set(); this.doors = []; this.floor = 0; this.view = 'overview'; this.data = null; this.key = ''; this.pick = 0;
    this.fights = new Encounters({ scene: this.scene, actors: { get: k => this.people.get(+k.slice(2)) }, ground: () => 0, surface: () => 'wall', inside: true, solids: () => [this.solid], sound: tools.sound, onWords: tools.onWords });
  }
  /** A new reading of the simulation. */
  receive(d, span = 420) {
    this.span = span;
    if (!this.data || this.data.building !== d.building) { this.floor = 0; this.clear(); this.pick = 0; }
    this.before = this.data?.building === d.building && this.data.now < d.now ? this.data : null;
    this.data = d; this.at = performance.now(); this.floor = Math.min(this.floor, d.floors - 1);
    this.fights.receive(d.moments, d.now);
    const key = `${d.building}:${this.floor}:${this.view === 'overview'}`;
    if (key !== this.key) { this.key = key; this.build(); }
  }
  clear() { this.fights.marks.clear(); for (const a of this.people.values()) this.leave(a); this.people.clear(); }
  leave(a) { this.live.remove(a.object); this.bodies?.drop(a); }
  /** Where somebody on the stairs is: on the flight that is drawn here, or below this floor, where nobody can see them. */
  stairs(p) {
    if (!p.climb || !this.flights?.length) return null; if (p.climb < 0) return { hidden: true };
    const f = this.flights.reduce((b, o) => (Math.hypot(o.p - p.p, o.q - p.q) < Math.hypot(b.p - p.p, b.q - p.q) ? o : b)), u = Math.min(1, p.climb / 0.5); return { x: f.p, z: f.q + u * f.long, y: u * f.high, flight: f };
  }
  /** Height of what one stands on. */
  ground(x, z) { for (const f of this.flights || []) if (Math.abs(x - f.p) < 0.8 && z > f.q && z < f.q + f.long) return 0.18 * (1 + Math.floor((z - f.q) / 0.28)); return 0; }
  set(floor, view) { this.floor = floor; this.view = view; if (this.data) { this.key = ''; this.clear(); this.receive(this.data); } }
  build() {
    const d = this.data, low = this.view === 'overview', high = low ? 1.25 : 2.8, parts = new Map();
    for (const o of this.solid.children) { o.geometry !== BOX && o.geometry?.dispose(); o.isSprite && o.material.map?.dispose(); o.dispose?.(); }
    this.solid.clear(); this.doors = []; this.lights.at = []; this.boxes = [{ x: d.length / 2, y: -1, z: d.depth / 2, hx: d.length, hy: 1.015, hz: d.depth, tilt: 1e-9 }]; this.flights = []; this.bodies?.reset();
    const put = (mat, x, y, z, sx, sy, sz, yaw = 0) => { if (sx <= 0.01 || sz <= 0.01) return; if (!parts.has(mat)) parts.set(mat, []); if (sy > 0.12 && y + sy / 2 > 0.15 && y - sy / 2 < 1.6) this.boxes.push({ x, y, z, hx: sx / 2, hy: sy / 2, hz: sz / 2, yaw }); parts.get(mat).push(new T.Matrix4().compose(new T.Vector3(x, y, z), new T.Quaternion().setFromAxisAngle(new T.Vector3(0, 1, 0), yaw), new T.Vector3(sx, sy, sz))); };
    const wall = (p0, q0, p1, q1, mat = 'wall', h = high) => put(mat, (p0 + p1) / 2, h / 2, (q0 + q1) / 2, Math.abs(p1 - p0) + 0.12, h, Math.abs(q1 - q0) + 0.12);
    const door = (p, q, along) => { // it opens for whoever comes near
      const hinge = new T.Group(), leaf = new T.Mesh(BOX, M.door), tall = Math.min(high, 2.05); leaf.scale.set(1.0, tall, 0.05); leaf.position.set(0.5, tall / 2, 0); leaf.castShadow = true;
      for (const s of [-1, 1]) { const grip = new T.Mesh(BOX, M.metal); grip.scale.set(0.13, 0.025, 0.03); grip.position.set(0.9, Math.min(1.02, tall - 0.1), s * 0.06); hinge.add(grip); }
      for (const s of [-0.55, 0.55]) put('trim', p + (along ? s : 0), tall / 2, q + (along ? 0 : s), along ? 0.08 : 0.18, tall, along ? 0.18 : 0.08); if (!low) { put('trim', p, 2.09, q, along ? 1.18 : 0.18, 0.08, along ? 0.18 : 1.18); put('wall', p, (2.13 + high) / 2, q, along ? 1.12 : 0.12, high - 2.13, along ? 0.12 : 1.12); }
      hinge.add(leaf); hinge.position.set(p - (along ? 0.5 : 0), 0, q - (along ? 0 : 0.5)); hinge.rotation.y = along ? 0 : -Math.PI / 2; this.solid.add(hinge); this.doors.push({ hinge, p, q, shut: hinge.rotation.y, open: 0 });
    };
    const L = d.length, D = d.depth, f = this.floor, gap = 0.55;
    put('trim', L / 2, -0.12, D / 2, L + 0.5, 0.2, D + 0.5); for (const q of d.aisles) put('tile', L / 2, -0.01, q, L - 0.3, 0.02, d.aisle_width);
    // Outer walls, with the main door on the ground floor.
    if (f === 0) { wall(0, 0, d.entry - 0.9, 0); wall(d.entry + 0.9, 0, L, 0); door(d.entry - 0.4, 0, true); } else wall(0, 0, L, 0);
    wall(0, D, L, D); wall(0, 0, 0, D); wall(L, 0, L, D);
    for (const r of d.rooms) {
      if (r.floor !== f) continue;
      const name = `floor_${r.kind}`; M[name] ||= surface(floorKind(r.kind), FLOOR[r.kind] || 0x8a8f96, 0.9, {}, 0.001);
      put(name, (r.p0 + r.p1) / 2, 0, (r.q0 + r.q1) / 2, r.p1 - r.p0, 0.03, r.q1 - r.q0);
      const open = r.kind === 'hall' || r.kind === 'stairs', cell = r.kind === 'custody';
      if (r.p0 > 0.4) wall(r.p0, r.q0, r.p0, r.q1);
      if (r.p1 < L - 0.4) wall(r.p1, r.q0, r.p1, r.q1);
      if (!open && !cell) { wall(r.p0, r.door_q, r.door_p - gap, r.door_q); wall(r.door_p + gap, r.door_q, r.p1, r.door_q); door(r.door_p, r.door_q, true); }
      if (cell) for (let p = r.p0 + 0.1; p < r.p1; p += 0.16) if (Math.abs(p - r.door_p) > gap) put('bars', p, high / 2, r.door_q, 0.035, high, 0.035);
      if (r.kind === 'stairs') this.flights.push({ p: (r.p0 + r.p1) / 2, q: r.q0 + 1.3 - 0.14, long: 9 * 0.28, high: 9 * 0.18, steps: 9 });
      if (r.kind === 'stairs') for (let n = 0; n < 9; n++) put('trim', (r.p0 + r.p1) / 2, 0.09 * (n + 1), r.q0 + 1.3 + n * 0.28, 1.6, 0.18 * (n + 1), 0.28);
      for (const i of r.items) for (const [mat, sx, sy, sz, ahead, up, right] of (THINGS[i.kind] || (() => []))(i.w, i.d)) {
        const c = Math.cos(i.h), s = Math.sin(i.h);
        put(mat, i.p + ahead * c - right * s, up, i.q + ahead * s + right * c, sx, sy, sz, -i.h);
      }
      if (!low) {
        const wide = r.p1 - r.p0, deep = r.q1 - r.q0, n = Math.max(1, Math.round(wide / 3.6)), k = Math.max(1, Math.round(deep / 3.6));
        for (let i = 0; i < n; i++) for (let j = 0; j < k; j++) { const x = r.p0 + wide * (i + 0.5) / n, z = r.q0 + deep * (j + 0.5) / k; put('trim', x, high - 0.01, z, 1.24, 0.03, 0.34); put('lamp', x, high - 0.025, z, 1.16, 0.02, 0.26); this.lights.at.push([x, high, z]); }
        // Windows in the outer walls, in frames.
        for (const [z, side] of [[0, 1], [D, -1]]) if (!cell && !open && Math.abs((side > 0 ? r.q0 : r.q1) - z) < 0.4) for (let i = 0; i < Math.floor(wide / 2.2); i++) {
          const x = r.p0 + wide * (i + 0.5) / Math.floor(wide / 2.2); if (f === 0 && side > 0 && Math.abs(x - d.entry) < 2) continue;
          put('glow', x, 1.62, z + side * 0.064, 1.3, 1.15, 0.014); for (const [dx, dy, w, h] of [[0, 0.6, 1.42, 0.06], [0, -0.6, 1.42, 0.06], [0.68, 0, 0.06, 1.2], [-0.68, 0, 0.06, 1.2], [0, 0, 0.04, 1.2]]) put('slab', x + dx, 1.62 + dy, z + side * 0.075, w, h, 0.04); put('slab', x, 1.0, z + side * 0.13, 1.5, 0.03, 0.18);
        }
      }
      if (!open && low) this.solid.add(label(NAME[r.kind] || r.kind[0].toUpperCase() + r.kind.slice(1), (r.p0 + r.p1) / 2, (r.q0 + r.q1) / 2, r.p1 - r.p0));
    }
    if (!low) { put('white', L / 2, high + 0.05, D / 2, L, 0.06, D); for (const q of d.aisles) for (let p = 2; p < L - 1; p += 3.6) { put('trim', p, high - 0.01, q, 1.24, 0.03, 0.34); put('lamp', p, high - 0.025, q, 1.16, 0.02, 0.26); this.lights.at.push([p, high, q]); } }
    M.tile ||= surface('tiles', 0xb3aa98, 0.4, {}, 0.001);
    for (const [mat, list] of parts) { const m = new T.InstancedMesh(BOX, M[mat], list.length); list.forEach((x, n) => m.setMatrixAt(n, x)); m.castShadow = mat !== 'white' || low; m.receiveShadow = true; this.solid.add(m); }
    this.sun.position.set(L / 2 + 12, 30, D / 2 + 9); this.sun.target.position.set(L / 2, 0, D / 2); this.sun.castShadow = low; this.closed = !low;
  }
  /** Everybody on this floor moves between the last two readings. */
  frame(dt, speed) {
    const d = this.data; if (!d) return;
    const old = new Map((this.before?.people || []).map(p => [p.key, p])), t = Math.min(1, (performance.now() - this.at) / this.span), seen = new Set();
    for (const p of d.people) {
      if (p.floor !== this.floor) continue;
      seen.add(p.key);
      const q = { ...p, person: true, officer: p.agency !== undefined, id: p.id ?? p.key >> 2 }, look = this.tools.modelOf(q);
      let a = this.people.get(p.key);
      if (a && a.id !== look) { this.leave(a); this.people.delete(p.key); a = null; } // changed into or out of uniform
      if (!a) {
        if (!this.pending.has(p.key)) { this.pending.add(p.key); this.tools.figure(look, q).then(v => { if (this.data?.people.some(o => o.key === p.key)) { this.people.set(p.key, v); this.live.add(v.object); } }).catch(() => {}).finally(() => this.pending.delete(p.key)); }
        continue;
      }
      const b = old.get(p.key), same = b && b.floor === p.floor && Math.hypot(b.p - p.p, b.q - p.q) < 6, on = this.stairs(p), was = same && on ? this.stairs(b) || { x: b.p, y: 0, z: b.q } : null;
      let x = same ? b.p + (p.p - b.p) * t : p.p, z = same ? b.q + (p.q - b.q) * t : p.q, y = 0, head = -p.h;
      if (on?.hidden) { a.object.visible = false; a.x = x; a.z = z; a.p = p; continue; } a.object.visible = true;
      if (on) { const from = was?.hidden || !was ? on : was; x = from.x + (on.x - from.x) * t; z = from.z + (on.z - from.z) * t; y = this.ground(x, z); if (Math.abs(on.z - from.z) > 0.01) head = on.z > from.z ? -Math.PI / 2 : Math.PI / 2; }
      const gone = Math.hypot(x - (a.x ?? x), z - (a.z ?? z)), fast = dt > 0 && gone < 3 ? gone / dt : 0; a.v = speed > 0 ? (a.v || 0) * 0.85 + fast * 0.15 : 0;
      const walks = p.moving && (a.v > 0.15 || !!on), sits = !p.moving && p.pose === 'sit', lies = !p.moving && p.pose === 'lie', fallen = this.fights.lying(p.key, a, !lies && p.act === 'lie');
      a.yaw = a.yaw === undefined || gone > 3 ? head : a.yaw + Math.atan2(Math.sin(head - a.yaw), Math.cos(head - a.yaw)) * Math.min(1, dt * 8);
      a.floor = a.floor === undefined || gone > 3 ? y : a.floor + (y - a.floor) * Math.min(1, dt * 9); // from step to step
      const stands = !sits && !lies && !on && !a.fell && !fallen, aside = this.bodies?.clear(a, x, 0, z, dt, stands && !walks) || NOWHERE; // through a doorway they know their way
      a.object.position.set(x + aside.x, lies ? 0.6 : sits ? 0.03 : a.floor, z + aside.z); a.object.rotation.y = a.fell?.face ?? a.yaw; a.gx = (x - (a.x ?? x)) / (dt || 1); a.gz = (z - (a.z ?? z)) / (dt || 1); a.x = x; a.z = z; a.p = p;
      this.tools.dress?.(a, q); const now = once(a, dt * (speed ? 1 : 0)), time = dt * (speed ? 1 : 0);
      this.bodies?.expect(a);
      this.tools.play(a, now || (lies ? 'lie' : fallen && a.act[a.lies] ? a.lies : sits ? 'sit' : walks ? a.v > 2.6 ? 'run' : 'walk' : CLIP[p.act] === 'walk' || p.act === 'lie' && !fallen ? 'idle' : CLIP[p.act] || 'idle'));
      this.bodies?.take(a); if (this.tools.undress) this.tools.undress(a); else { release(a); recover(a); a.unbent?.forEach(([b, q]) => b.quaternion.copy(q)); a.unbent = null; }
      if (this.bodies?.drive(a, fallen || (!!now && a.once?.why === 'fall'), time)) { a.low = fallen; this.fights.marks.bleed(p.key, a, p, speed ? dt : 0); this.tools.detail?.(a, this.eye ? Math.hypot(x - this.eye.x, this.eye.y, z - this.eye.z) : 99); continue; }
      const pace = a.playing === 'walk' ? a.v / (this.tools.speed?.walk || a.v || 1) : a.playing === 'run' ? a.v / (this.tools.speed?.run || a.v || 1) : 1; // the feet keep time with the ground
      a.mixer.update(Math.min(dt, 0.1) * (speed ? 1 : 0) * Math.max(0.5, Math.min(2, pace || 1)));
      const upright = !sits && !lies && !fallen && !now && p.act !== 'hurt', plant = upright && a.act?.walk ? this.tools.feet?.(a, p, time, (u, w) => this.ground(u, w)) : null;
      this.tools.pose?.(a, { ...q, doing: p.act }, dt); plant?.(); if (!upright) a.feet = null; a.low = fallen || p.act === 'hurt'; if (!a.low && !a.once) { a.lies = null; a.toppled = false; } this.fights.marks.bleed(p.key, a, p, speed ? dt : 0); this.tools.detail?.(a, this.eye ? Math.hypot(x - this.eye.x, this.eye.y, z - this.eye.z) : 99);
    }
    this.bodies?.frame(speed ? dt * Math.min(speed, 2) : 0, { x: d.length / 2, z: d.depth / 2 });
    this.fights.frame(this.before ? this.before.now + (d.now - this.before.now) * t : d.now, dt);
    for (const [k, a] of this.people) if (!seen.has(k)) { this.leave(a); this.people.delete(k); }
    for (const o of this.doors) {
      const near = [...this.people.values()].some(a => Math.hypot(a.x - o.p, a.z - o.q) < 1.3); o.open += ((near ? 1 : 0) - o.open) * Math.min(1, dt * 6);
      o.hinge.rotation.y = o.shut + 1.45 * o.open;
    }
  }
  /** Overview from above, a camera in the corridor, or behind somebody's shoulder. */
  steer(camera, yaw, pitch) { this.place(camera, yaw, pitch); this.light(camera); this.lights.frame(camera); }
  /** Closed rooms are lit by their ceiling and by what comes through the windows; from above, by a light that shows the plan. */
  light(camera) {
    this.eye = (this.eye || new T.Vector3()).copy(camera.position);
    const image = !!this.scene.environment, dark = this.dark;
    this.sun.intensity = this.closed ? 0 : image ? 2.0 : 1.6; this.sky.intensity = this.closed ? (image ? 0.28 : 1.5) : image ? 0.7 : 2.1; this.scene.environmentIntensity = this.closed ? 0.62 : 1;
    M.glow.emissiveIntensity = 0.06 + 1.9 * (1 - dark); M.glow.emissive.setHex(dark > 0.5 ? 0x5c6f96 : 0xa9cdf0); this.lights.group.visible = !!this.closed;
  }
  place(camera, yaw, pitch) {
    const d = this.data; if (!d) return;
    const cx = d.length / 2, cz = d.depth / 2;
    if (this.view === 'follow') {
      const all = [...this.people.values()].filter(x => x.p), a = all.find(x => x.p.key === this.followed) || all.sort((x, y) => (y.p.moving || 0) - (x.p.moving || 0) || x.p.key - y.p.key)[this.pick % (all.length || 1)];
      if (a) { this.followed = a.p.key; 
        // The camera stays in the room or corridor where they are, on the side that leaves the most distance.
        const room = d.rooms.find(o => o.floor === this.floor && a.x >= o.p0 && a.x <= o.p1 && a.z >= o.q0 && a.z <= o.q1), m = d.aisles.reduce((x, q) => Math.abs(q - a.z) < Math.abs(x - a.z) ? q : x), half = d.aisle_width / 2;
        const [p0, q0, p1, q1] = room ? [room.p0, room.q0, room.p1, room.q1] : [0, m - half, d.length, m + half];
        const place = s => [Math.max(p0 + 0.35, Math.min(p1 - 0.35, a.x + Math.cos(s) * 3)), Math.max(q0 + 0.35, Math.min(q1 - 0.35, a.z + Math.sin(s) * 3))], far = ([x, z]) => Math.hypot(x - a.x, z - a.z);
        const [x, z] = [0, 1, -1, 2, -2, 3, -3, 4].map(n => place(yaw + n * Math.PI / 4)).reduce((b, c) => far(c) > far(b) + 0.4 ? c : b);
        camera.position.set(x, 2.1 - pitch * 0.4, z); camera.lookAt(a.x, 1.05, a.z); return;
      }
    }
    if (this.view === 'corridor') { const m = d.aisles[(this.pick >> 1) % d.aisles.length], left = this.pick % 2 === 0; camera.position.set(left ? 0.5 : d.length - 0.5, 2.45, m); const s = (left ? 0 : Math.PI) + (yaw - 0.6) * 0.5; camera.lookAt(camera.position.x + Math.cos(s) * 5, 1.4 + pitch, m + Math.sin(s) * 5); return; }
    const r = Math.max(d.length * 0.62, d.depth) + 4, tilt = Math.max(0.5, Math.min(1.45, 0.9 - (pitch + 0.5) * 0.5));
    camera.position.set(cx + Math.cos(yaw + 0.97) * Math.cos(tilt) * r, Math.sin(tilt) * r, cz + Math.sin(yaw + 0.97) * Math.cos(tilt) * r); camera.lookAt(cx, 0, cz);
  }
  /** Over low walls, so that everybody who takes part is in the picture: `keys` and whoever stands by with them. */
  frameAll(camera, keys, yaw, pitch, dt, high) {
    this.light(camera);
    const own = keys.map(k => this.people.get(k)).filter(a => a?.p);
    if (!own.length) return this.steer(camera, yaw, pitch);
    const all = [...this.people.values()].filter(a => a.p && (own.includes(a) || TAKES_PART.has(a.p.act)) && Math.hypot(a.x - own[0].x, a.z - own[0].z) < 12), xs = all.map(a => a.x), zs = all.map(a => a.z);
    const x = (Math.min(...xs) + Math.max(...xs)) / 2, z = (Math.min(...zs) + Math.max(...zs)) / 2, wide = Math.max(2.2, Math.hypot(Math.max(...xs) - Math.min(...xs), Math.max(...zs) - Math.min(...zs)) / 2 + 1), r = wide * (high ? 2.6 : 2.15), tilt = high ? 1.15 : 0.72 - pitch * 0.3, s = yaw + 0.4;
    const want = new T.Vector3(x + Math.cos(s) * Math.cos(tilt) * r, Math.sin(tilt) * r + 0.9, z + Math.sin(s) * Math.cos(tilt) * r), at = new T.Vector3(x, 0.8, z), near = this.centre && this.centre.distanceTo(at) < 15 && camera.position.distanceTo(want) < 25;
    if (near) { camera.position.lerp(want, Math.min(1, dt * 2)); this.centre.lerp(at, Math.min(1, dt * 2)); } else { camera.position.copy(want); this.centre = at; }
    camera.lookAt(this.centre);
  }
  next() { this.pick++; this.followed = undefined; }
  /** In words, who is here and what they are doing. */
  text() {
    const d = this.data; if (!d) return '';
    if (d.private) return 'A home. Who is in it is private.';
    const a = this.view === 'follow' && this.people.get(this.followed)?.p;
    if (a) return `${a.name || (a.act === 'held' ? 'A detained person' : 'A resident')}, ${a.moving ? 'walking' : WORDS[a.act]}`;
    const count = new Map(); for (const p of d.people) if (p.agency !== undefined || p.act === 'held' || p.act === 'lie') count.set(p.act, (count.get(p.act) || 0) + 1);
    return [...count].sort((x, y) => y[1] - x[1]).slice(0, 5).map(([k, n]) => `${n} ${WORDS[k]}`).join(', ') || `${d.people.length} people inside`;
  }
}

function label(text, x, z, width) {
  const c = document.createElement('canvas'), g = c.getContext('2d'); c.width = 512; c.height = 96;
  g.font = '600 52px system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle'; g.lineWidth = 9; g.strokeStyle = 'rgba(20,24,29,.85)'; g.strokeText(text, 256, 48); g.fillStyle = '#fff'; g.fillText(text, 256, 48);
  const s = new T.Sprite(new T.SpriteMaterial({ map: new T.CanvasTexture(c), depthTest: false, transparent: true })), w = Math.min(4.6, Math.max(2.6, width * 0.95)); s.scale.set(w, w * 96 / 512, 1); s.position.set(x, 1.9, z); s.renderOrder = 5; return s;
}
