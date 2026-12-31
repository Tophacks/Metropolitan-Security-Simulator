// SPDX-License-Identifier: Apache-2.0
// Inside a building: rooms, furniture and doors from the plan that the simulation works out, and the people whom it says are there.
// It has a scene of its own, so that the walls of the city need not be opened. Plan (p, q) maps to scene (x, z), a floor at a time.
import * as T from './vendor/three.min.js';
import { Encounters, once } from './encounter.js';
import { release } from './grip.js';

const FLOOR = { hall: 0x8e8a80, stairs: 0x77756f, reception: 0x9a9486, briefing: 0x6f7c8a, equipment: 0x7b7f82, office: 0x8a8f96, investigation: 0x7d8794, dispatch: 0x59646f, garage: 0x5d5e60, staff: 0x9b8b72, custody: 0x85888a, interview: 0x84888d, command: 0x8b7a63, living: 0xa08a6a, kitchen: 0xb0aa9c, bedroom: 0x9a8f86, sales: 0xa9a69d, store: 0x77756e, workshop: 0x67686a, classroom: 0xa3987f, ward: 0xa7b3b3, treatment: 0xb3bfbf, meeting: 0x8a7f70 };
const NAME = { equipment: 'Equipment room', investigation: 'Investigations', dispatch: 'Dispatch', staff: 'Staff room', custody: 'Custody', interview: 'Interview room', command: 'Command', briefing: 'Briefing room', meeting: 'Meeting room', sales: 'Shop floor' };
const paint = (color, roughness = 0.85, more = {}) => new T.MeshStandardMaterial({ color, roughness, ...more });
const M = { wall: paint(0xd9d6cd), trim: paint(0x4c5157), wood: paint(0x9b7650, 0.7), dark: paint(0x2c3036, 0.6), metal: paint(0x7c848c, 0.45, { metalness: 0.5 }), cloth: paint(0x4b5d74), white: paint(0xe6e8e8), screen: new T.MeshStandardMaterial({ color: 0x0d1a26, emissive: 0x4d90c0, emissiveIntensity: 0.9 }), lamp: new T.MeshStandardMaterial({ color: 0xffffff, emissive: 0xfff4de, emissiveIntensity: 1.4 }), door: paint(0x6d5238, 0.7), bars: paint(0x50565c, 0.4, { metalness: 0.7 }) };
const BOX = new T.BoxGeometry(1, 1, 1);
/** Furniture as boxes: material, size along the look of its user, height and width, then their place: ahead, up, to the right. */
const THINGS = {
  desk: (w, d) => [['wood', d, 0.04, w, 0, 0.74, 0], ['trim', 0.04, 0.72, w * 0.9, d * 0.35, 0.36, 0], ['dark', 0.03, 0.34, 0.56, 0.12, 1.02, 0], ['screen', 0.01, 0.3, 0.52, 0.1, 1.02, 0], ['dark', 0.14, 0.02, 0.42, -0.18, 0.77, 0], ...chair(-0.75)],
  console: (w, d) => [['trim', d, 0.06, w, 0, 0.74, 0], ['trim', 0.06, 0.72, w, d * 0.35, 0.36, 0], ...[-0.5, 0, 0.5].flatMap(s => [['dark', 0.03, 0.34, 0.5, 0.16, 1.04, s], ['screen', 0.01, 0.3, 0.46, 0.14, 1.04, s]]), ...chair(-0.75)],
  chair: () => chair(0),
  lectern: (w, d) => [['wood', d, 1.1, w, 0, 0.55, 0], ['screen', 0.03, 1.4, 2.4, -1.15, 1.6, 0]],
  locker: (w, d) => [['metal', d, 1.95, w * 0.96, 0, 0.975, 0], ['trim', 0.02, 1.8, 0.02, -d / 2, 0.975, 0], ['dark', 0.04, 0.12, 0.03, -d / 2, 1.0, 0.1]],
  workbench: (w, d) => [['wood', d, 0.06, w, 0, 0.88, 0], ['metal', d * 0.9, 0.85, 0.08, 0, 0.43, w * 0.44], ['metal', d * 0.9, 0.85, 0.08, 0, 0.43, -w * 0.44], ['cloth', 0.3, 0.22, 0.5, 0, 1.02, 0.4], ['trim', 0.03, 0.9, w, d * 0.48, 1.5, 0]],
  table: (w, d) => [['wood', d, 0.05, w, 0, 0.74, 0], ['trim', 0.1, 0.72, 0.1, 0, 0.36, w * 0.35], ['trim', 0.1, 0.72, 0.1, 0, 0.36, -w * 0.35], ...chair(-0.75), ...chair(0.75, -1)],
  bunk: (w, d) => [['metal', d, 0.3, w, 0, 0.25, 0], ['cloth', d * 0.96, 0.1, w * 0.92, 0, 0.44, 0], ['wall', 2.4, 1.25, 0.08, 0, 0.62, 1.1], ['metal', 0.4, 0.42, 0.4, -d / 2 - 0.35, 0.21, 0.8]],
  bed: (w, d) => [['wood', d, 0.3, w, 0, 0.25, 0], ['white', d * 0.96, 0.18, w * 0.94, 0, 0.48, 0], ['cloth', d * 0.6, 0.05, w * 0.98, -d * 0.15, 0.59, 0]],
  sofa: (w, d) => [['cloth', d, 0.42, w, 0, 0.21, 0], ['cloth', 0.2, 0.5, w, -d / 2, 0.6, 0]],
  shelf: (w, d) => [['metal', d, 0.04, w, 0, 0.2, 0], ['metal', d, 0.04, w, 0, 0.8, 0], ['metal', d, 0.04, w, 0, 1.4, 0], ['trim', d, 1.7, 0.04, 0, 0.85, w / 2], ['trim', d, 1.7, 0.04, 0, 0.85, -w / 2], ['wood', d * 0.7, 0.3, w * 0.8, 0, 0.97, 0], ['cloth', d * 0.7, 0.25, w * 0.6, 0, 1.55, 0]],
  crate: (w, d) => [['wood', d, 0.8, w, 0, 0.4, 0], ['wood', d * 0.7, 0.5, w * 0.6, 0, 1.05, 0.1]],
  counter: (w, d) => [['wood', d, 1.05, w, 0, 0.52, 0], ['white', d + 0.1, 0.05, w + 0.1, 0, 1.07, 0]],
};
function chair(at, way = 1) { return [['cloth', 0.46, 0.08, 0.46, at, 0.45, 0], ['trim', 0.06, 0.42, 0.06, at, 0.22, 0], ['cloth', 0.06, 0.46, 0.44, at - 0.22 * way, 0.72, 0]]; }
/** What people inside are doing, as clips. The pose of the furniture wins: somebody at a desk sits. */
const CLIP = { listen: 'idle', brief: 'talk', equip: 'work', radio: 'radio', search: 'work', prepare: 'work', meet: 'talk', guard: 'guard', sweep: 'ready', struggle: 'shove', handcuff: 'work', escort: 'walk', cover: 'aim', overwatch: 'aim', defend: 'aim', shelter: 'crouch', ready: 'ready', lead: 'shield', column: 'ready', treat: 'treat', hurt: 'hurt', talk: 'talk', carry: 'work', shove: 'shove', lie: 'lie', investigate: 'work', record: 'work' };
const WORDS = { sweep: 'going from room to room', struggle: 'in a struggle', cover: 'beside the door, ready', overwatch: 'covering a colleague', defend: 'facing a threat', shelter: 'sheltering', ready: 'ready', lead: 'leading the team', column: 'moving with the team', treat: 'giving first aid', hurt: 'hurt', talk: 'talking', approach: 'closing in', carry: 'carrying a patient', surrender: 'giving up', threaten: 'threatening', hold: 'holding something', stand: 'standing', handcuff: 'putting handcuffs on somebody', escort: 'leading somebody out', wait: 'waiting', listen: 'at a briefing', brief: 'giving a briefing', equip: 'collecting equipment', record: 'writing reports', radio: 'in dispatch', rest: 'on a break', investigate: 'working on a case', study: 'in training', held: 'in a cell', lie: 'in bed', guard: 'on guard', search: 'searching the home', prepare: 'preparing a vehicle', arrive: 'arriving', meet: 'talking with colleagues' };

const TAKES_PART = new Set(['cover', 'overwatch', 'defend', 'ready', 'lead', 'column', 'approach', 'treat', 'hurt', 'surrender', 'threaten', 'hold', 'escort', 'held', 'handcuff', 'struggle', 'carry', 'lie']);

export class InteriorView {
  /** `tools` are the observer's own: figure(id, p) makes a person, play(a, clip) animates one, modelOf(p) names the model. */
  constructor(tools) {
    this.tools = tools; this.scene = new T.Scene(); this.scene.background = new T.Color(0x1b2026);
    this.solid = new T.Group(); this.live = new T.Group(); this.scene.add(this.solid, this.live);
    this.sky = new T.HemisphereLight(0xf2f5fa, 0x8d877c, 2.1); this.sun = new T.DirectionalLight(0xfff3df, 1.6);
    this.sun.position.set(12, 30, 9); this.sun.castShadow = true; this.sun.shadow.mapSize.set(2048, 2048); this.sun.shadow.bias = -0.0005;
    Object.assign(this.sun.shadow.camera, { left: -45, right: 45, top: 45, bottom: -45, near: 1, far: 90 });
    this.scene.add(this.sky, this.sun, this.sun.target);
    this.people = new Map(); this.pending = new Set(); this.doors = []; this.floor = 0; this.view = 'overview'; this.data = null; this.key = ''; this.pick = 0;
    this.fights = new Encounters({ scene: this.scene, actors: { get: k => this.people.get(+k.slice(2)) }, ground: () => 0, surface: () => 'wall', sound: tools.sound, onWords: tools.onWords });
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
  clear() { for (const a of this.people.values()) this.live.remove(a.object); this.people.clear(); }
  set(floor, view) { this.floor = floor; this.view = view; if (this.data) { this.key = ''; this.clear(); this.receive(this.data); } }
  build() {
    const d = this.data, low = this.view === 'overview', high = low ? 1.25 : 2.8, parts = new Map();
    for (const o of this.solid.children) { o.geometry !== BOX && o.geometry?.dispose(); o.material?.map?.dispose(); o.dispose?.(); }
    this.solid.clear(); this.doors = [];
    const put = (mat, x, y, z, sx, sy, sz, yaw = 0) => { if (sx <= 0.01 || sz <= 0.01) return; if (!parts.has(mat)) parts.set(mat, []); parts.get(mat).push(new T.Matrix4().compose(new T.Vector3(x, y, z), new T.Quaternion().setFromAxisAngle(new T.Vector3(0, 1, 0), yaw), new T.Vector3(sx, sy, sz))); };
    const wall = (p0, q0, p1, q1, mat = 'wall', h = high) => put(mat, (p0 + p1) / 2, h / 2, (q0 + q1) / 2, Math.abs(p1 - p0) + 0.12, h, Math.abs(q1 - q0) + 0.12);
    const door = (p, q, along) => { // it opens for whoever comes near
      const hinge = new T.Group(), leaf = new T.Mesh(BOX, M.door), tall = Math.min(high, 2.05); leaf.scale.set(1.0, tall, 0.05); leaf.position.set(0.5, tall / 2, 0); leaf.castShadow = true;
      hinge.add(leaf); hinge.position.set(p - (along ? 0.5 : 0), 0, q - (along ? 0 : 0.5)); hinge.rotation.y = along ? 0 : -Math.PI / 2; this.solid.add(hinge); this.doors.push({ hinge, p, q, shut: hinge.rotation.y, open: 0 });
    };
    const L = d.length, D = d.depth, f = this.floor, gap = 0.55;
    put('trim', L / 2, -0.12, D / 2, L + 0.5, 0.2, D + 0.5); for (const q of d.aisles) put('tile', L / 2, -0.01, q, L - 0.3, 0.02, d.aisle_width);
    // Outer walls, with the main door on the ground floor.
    if (f === 0) { wall(0, 0, d.entry - 0.9, 0); wall(d.entry + 0.9, 0, L, 0); door(d.entry - 0.4, 0, true); } else wall(0, 0, L, 0);
    wall(0, D, L, D); wall(0, 0, 0, D); wall(L, 0, L, D);
    for (const r of d.rooms) {
      if (r.floor !== f) continue;
      const name = `floor_${r.kind}`; M[name] ||= paint(FLOOR[r.kind] || 0x8a8f96, 0.9);
      put(name, (r.p0 + r.p1) / 2, 0, (r.q0 + r.q1) / 2, r.p1 - r.p0, 0.03, r.q1 - r.q0);
      const open = r.kind === 'hall' || r.kind === 'stairs', cell = r.kind === 'custody';
      if (r.p0 > 0.4) wall(r.p0, r.q0, r.p0, r.q1);
      if (r.p1 < L - 0.4) wall(r.p1, r.q0, r.p1, r.q1);
      if (!open && !cell) { wall(r.p0, r.door_q, r.door_p - gap, r.door_q); wall(r.door_p + gap, r.door_q, r.p1, r.door_q); door(r.door_p, r.door_q, true); }
      if (cell) for (let p = r.p0 + 0.1; p < r.p1; p += 0.16) if (Math.abs(p - r.door_p) > gap) put('bars', p, high / 2, r.door_q, 0.035, high, 0.035);
      if (r.kind === 'stairs') for (let n = 0; n < 9; n++) put('trim', (r.p0 + r.p1) / 2, 0.09 * (n + 1), r.q0 + 1.3 + n * 0.28, 1.6, 0.18 * (n + 1), 0.28);
      for (const i of r.items) for (const [mat, sx, sy, sz, ahead, up, right] of (THINGS[i.kind] || (() => []))(i.w, i.d)) {
        const c = Math.cos(i.h), s = Math.sin(i.h);
        put(mat, i.p + ahead * c - right * s, up, i.q + ahead * s + right * c, sx, sy, sz, -i.h);
      }
      if (!low) put('lamp', (r.p0 + r.p1) / 2, high - 0.03, (r.q0 + r.q1) / 2, Math.min(1.4, (r.p1 - r.p0) / 2), 0.03, 0.3);
      if (!open && low) this.solid.add(label(NAME[r.kind] || r.kind[0].toUpperCase() + r.kind.slice(1), (r.p0 + r.p1) / 2, (r.q0 + r.q1) / 2, r.p1 - r.p0));
    }
    if (!low) put('white', L / 2, high + 0.05, D / 2, L, 0.06, D);
    M.tile ||= paint(0xa8a59b, 0.8);
    for (const [mat, list] of parts) { const m = new T.InstancedMesh(BOX, M[mat], list.length); list.forEach((x, n) => m.setMatrixAt(n, x)); m.castShadow = mat !== 'white' || low; m.receiveShadow = true; this.solid.add(m); }
    this.sun.position.set(L / 2 + 12, 30, D / 2 + 9); this.sun.target.position.set(L / 2, 0, D / 2); this.sun.castShadow = low;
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
      if (a && a.id !== look) { this.live.remove(a.object); this.people.delete(p.key); a = null; } // changed into or out of uniform
      if (!a) {
        if (!this.pending.has(p.key)) { this.pending.add(p.key); this.tools.figure(look, q).then(v => { if (this.data?.people.some(o => o.key === p.key)) { this.people.set(p.key, v); this.live.add(v.object); } }).catch(() => {}).finally(() => this.pending.delete(p.key)); }
        continue;
      }
      const b = old.get(p.key), same = b && b.floor === p.floor && Math.hypot(b.p - p.p, b.q - p.q) < 6, x = same ? b.p + (p.p - b.p) * t : p.p, z = same ? b.q + (p.q - b.q) * t : p.q;
      const pace = same && speed > 0 ? Math.hypot(p.p - b.p, p.q - b.q) / 0.42 : 0, walks = p.moving && pace > 0.05, sits = !p.moving && p.pose === 'sit', lies = !p.moving && p.pose === 'lie';
      a.object.position.set(x, lies ? 0.6 : sits ? 0.03 : 0, z); a.object.rotation.y = -p.h; a.x = x; a.z = z; a.p = p;
      this.tools.dress?.(a, q);
      this.tools.play(a, once(a, dt * (speed ? 1 : 0)) || (lies ? 'lie' : sits ? 'sit' : walks ? 'walk' : CLIP[p.act] === 'walk' ? 'idle' : CLIP[p.act] || 'idle'));
      a.v = walks ? 1.3 : 0; release(a); a.unbent?.forEach(([b, q]) => b.quaternion.copy(q)); a.unbent = null;
      a.mixer.update(Math.min(dt, 0.1) * (speed ? 1 : 0)); this.tools.pose?.(a, { ...q, doing: p.act }, dt);
    }
    this.fights.frame(this.before ? this.before.now + (d.now - this.before.now) * t : d.now, dt);
    for (const [k, a] of this.people) if (!seen.has(k)) { this.live.remove(a.object); this.people.delete(k); }
    for (const o of this.doors) {
      const near = [...this.people.values()].some(a => Math.hypot(a.x - o.p, a.z - o.q) < 1.3); o.open += ((near ? 1 : 0) - o.open) * Math.min(1, dt * 6);
      o.hinge.rotation.y = o.shut + 1.45 * o.open;
    }
  }
  /** Overview from above, a camera in the corridor, or behind somebody's shoulder. */
  steer(camera, yaw, pitch) {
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
