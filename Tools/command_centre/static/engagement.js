// SPDX-License-Identifier: Apache-2.0
// Draws engagements: encounters in which many people act at once. The simulation moves everybody ten times a second and tells where they
// were, what they do, what they hold and what could be seen or heard; this file only plays that back a moment later. Nothing is made up
// between two readings except the straight line and the blend from one movement to the next.
//
// A body is animated in two halves. The legs follow the ground that the person covers, the upper body what they do with their hands, so that
// somebody can run while reloading or walk backwards with a raised weapon.
import * as T from './vendor/three.min.js';
import { Encounters } from './encounter.js';
import { M, THINGS } from './interior.js';

export const TICKS = 10; // steps of the engine in a second
const FLOOR = 3.4, CUT = 1.25, BOX = new T.BoxGeometry(1, 1, 1), UP = new T.Vector3(0, 1, 0);
export const COLOUR = { officers: 0x4f9dff, opponents: 0xff6b4a, bystanders: 0xe8d9a0 };
const ITEM = { firearm: 'sidearm_aldane_p4', device: 'device_lumenar_arc' };
/** Clips that need the whole body, and how long they are at least. */
const WHOLE = { fall: 1.2, stagger: 0.6, strike: 0.6, shove: 0.7, dodge: 0.7, rise_front: 1.5 };
const wrap = a => ((a + Math.PI) % (2 * Math.PI) + 2 * Math.PI) % (2 * Math.PI) - Math.PI;
const mix = (a, b, t) => a + (b - a) * t;
const UPPER = /^(spine|neck|head|clavicle|upperarm|lowerarm|hand|index|middle|pinky|ring|thumb)/;

/** Where somebody was at a tick, between two of the simulation's steps. `track` is a list of [tick, x, y, height, heading]. */
export function placeAt(track, tick) {
  let i = track.length - 1;
  if (i < 0) return null;
  while (i > 0 && track[i][0] > tick) i--;
  const a = track[i], b = track[Math.min(i + 1, track.length - 1)], t = b[0] > a[0] ? Math.max(0, Math.min(1, (tick - a[0]) / (b[0] - a[0]))) : 0;
  return { x: mix(a[1], b[1], t), y: mix(a[2], b[2], t), z: mix(a[3], b[3], t), h: a[4] + wrap(b[4] - a[4]) * t };
}
/** Which movements show a state of the simulation: for the legs, by how fast and which way they go, and for the upper body. */
export function movement(p, speed) {
  if (p.down) return { legs: p.state === 'injured' ? 'hurt' : 'lie', torso: null };
  const moves = speed > 0.22;
  const legs = moves ? (p.crouched ? 'crouch_walk' : speed > 2.3 ? 'run' : p.health < 0.6 ? 'limp' : 'walk') : p.state === 'aid' || p.crouched ? 'crouch' : 'idle';
  let torso = null; // as the legs
  if (p.restrained || p.yielded) torso = p.restrained ? 'held' : 'hands';
  else if (p.state === 'reload') torso = 'reload';
  else if (p.changing) torso = 'draw';
  else if (p.state === 'aid') torso = 'treat';
  else if (p.state === 'apprehend' && !moves) torso = 'work';
  else if (p.state === 'escort') torso = 'escort';
  else if (p.tool !== 'none') torso = p.raised > 0.5 ? 'aim' : 'low';
  else if (p.state === 'communicate') torso = 'talk';
  return { legs, torso };
}

export class EngagementView {
  /** `tools` are the observer's own: figure, play, model, detail, point, limbs, ground, height, buildings, sound, open(ids). */
  constructor(tools) {
    this.tools = tools; this.scene = tools.scene; this.root = new T.Group(); this.scene.add(this.root); this.facing = new T.Object3D();
    this.fx = new Encounters({ scene: this.scene, actors: new Map(), ground: tools.ground });
    this.all = new Map(); this.keys = new Set(); this.log = []; this.past = []; this.focus = null; this.chosen = null; this.floorWish = null; this.rings = true; this.near = false; this.opened = '';
    this.words = document.createElement('div'); this.words.id = 'spoken'; this.words.setAttribute('aria-hidden', 'true'); document.body.append(this.words); this.said = [];
  }
  clear() { for (const id of [...this.all.keys()]) this.forget(id); this.keys.clear(); this.bases = null; this.log = []; this.focus = this.chosen = null; this.tools.open([]); this.opened = ''; }
  forget(id) {
    const e = this.all.get(id); if (!e) return;
    for (const a of e.people.values()) if (a.body) { this.root.remove(a.body.object); this.dispose(a); }
    this.shut(e); this.all.delete(id);
  }
  dispose(a) { a.body.mixer.stopAllAction(); a.ring?.geometry.dispose(); a.ring?.material.dispose(); a.body = null; }

  /** A new reading: everything the simulation tells about the engagements near the camera. */
  receive(list, past) {
    if (past) this.past = past;
    for (const d of list) if (d) this.take(d);
    const live = new Set(list.map(d => d?.id));
    for (const [id, e] of this.all) if (!live.has(id) && !e.data.over) { e.data = { ...e.data, over: true }; e.ended = performance.now(); } // out of sight, or over between two readings
    if (this.focus === null || !this.all.has(this.focus)) this.focus = this.all.size ? Math.max(...this.all.keys()) : null;
    this.keys = new Set([...this.all.values()].filter(e => !e.data.over).flatMap(e => [...e.people.values()].filter(a => a.p.key !== undefined && !a.p.gone).map(a => 'p:' + a.p.key)));
  }
  take(d) {
    let e = this.all.get(d.id);
    if (e && d.tick < e.data.tick) { this.forget(d.id); e = null; } // another save
    if (!e) this.all.set(d.id, e = { id: d.id, data: d, people: new Map(), view: null, cues: [], heard: new Set(), solids: null, houses: new Map() });
    if (d.levels) { e.levels = d.levels; e.solids = d.solids; e.stairs = d.stairs; e.houses.forEach(h => { h.key = ''; }); }
    if (d.over && !d.actors) e.ended ||= performance.now();
    e.data = { ...e.data, ...d };
    for (const p of d.actors || []) {
      let a = e.people.get(p.id);
      if (!a) e.people.set(p.id, a = { track: [], states: [], p, speed: 0 });
      a.states.push([d.tick, p]); if (a.states.length > 40) a.states.shift();
      const n = (p.trail?.length || 0) / 4;
      for (let i = 0; i < n; i++) { const t = d.tick - n + 1 + i; if (!a.track.length || t > a.track.at(-1)[0]) a.track.push([t, ...p.trail.slice(4 * i, 4 * i + 4)]); }
      if (a.track.length > 400) a.track.splice(0, a.track.length - 400);
    }
    for (const c of d.cues || []) {
      const k = [c.t, c.kind, c.who, c.target, c.x, c.tx].join();
      if (e.heard.has(k)) continue;
      e.heard.add(k); e.cues.push(c);
    }
    e.cues.sort((a, b) => a.t - b.t);
  }
  /** Seconds of the engagement that the picture has not shown yet. */
  waiting(id = this.focus) { const e = this.all.get(id); return e ? (e.data.tick - (e.view ?? e.data.tick - TICKS)) / TICKS : 0; }

  // --- houses -----------------------------------------------------------------------------------------------------------------------------
  houseOf(e, p) {
    for (const id of e.data.houses || []) { const b = this.tools.buildings[id], c = Math.cos(b.h || 0), s = Math.sin(b.h || 0), dx = p.x - b.x, dy = p.y - b.y; if (Math.abs(dx * c + dy * s) < b.w / 2 + 0.2 && Math.abs(dy * c - dx * s) < b.d / 2 + 0.2) return id; }
    return -1;
  }
  /** Height of the ground floor of a house: level, and nowhere below the street that the map lays through it. */
  base(id) {
    this.bases ||= new Map(); if (this.bases.has(id)) return this.bases.get(id);
    const b = this.tools.buildings[id], z = b.z ?? 0.1, c = Math.cos(b.h || 0), s = Math.sin(b.h || 0); let top = z;
    for (let i = -4; i <= 4; i++) for (let k = -4; k <= 4; k++) { const u = b.w * i / 8.4, v = b.d * k / 8.4, y = this.tools.ground(b.x + u * c - v * s, b.y + u * s + v * c); if (y < z + 0.9) top = Math.max(top, y); }
    top += 0.05; this.bases.set(id, top); return top;
  }
  /** Height of the floor somebody stands on. Rooms are level, streets are not. */
  height(e, p) { const b = this.houseOf(e, p); return (b >= 0 ? this.base(b) : this.tools.ground(p.x, p.y)) + p.z; }
  shut(e) { for (const h of e.houses.values()) if (h.group) this.drop(h.group); e.houses.clear(); }
  drop(group) { this.root.remove(group); group.traverse(o => { if (o.isInstancedMesh) o.dispose(); }); }
  /** A house is cut open while somebody is inside. The floor that is looked at has low walls, or whole ones for a camera within. */
  cut(e) {
    for (const id of e.data.houses || []) {
      const h = e.houses.get(id) || {}; e.houses.set(id, h);
      const inside = [...e.people.values()].filter(a => a.house === id && !a.p.gone), one = this.chosen !== null && e.id === this.focus ? e.people.get(this.chosen) : null;
      if (inside.length) h.until = performance.now() + 4000;
      const open = !e.data.over && h.until > performance.now() || (e.data.over && e.id === this.focus && h.key);
      const floors = [...new Set((e.levels || []).filter(l => l.building === id).map(l => l.floor)), 0], at = a => Math.max(0, Math.round((a.z || 0) / FLOOR));
      const floor = this.floorWish !== null ? Math.min(this.floorWish, Math.max(...floors)) : one?.house === id ? at(one) : inside.length ? Math.min(...inside.map(at)) : h.floor ?? 0;
      h.floor = floor;
      const key = open ? floor + ':' + (this.near && one?.house === id) : '';
      if (key === h.key) continue;
      h.key = key; if (h.group) { this.drop(h.group); h.group = null; }
      if (open && e.solids) { h.group = this.build(e, id, floor, this.near && one?.house === id); this.root.add(h.group); }
    }
    const opened = [...this.all.values()].flatMap(x => [...x.houses].filter(([, h]) => h.group).map(([id]) => id)), key = opened.join();
    if (key !== this.opened) { this.opened = key; this.tools.open(opened); }
  }
  build(e, id, floor, whole) {
    const b = this.tools.buildings[id], base = this.base(id), parts = new Map(), group = new T.Group(), c = Math.cos(b.h || 0), s = Math.sin(b.h || 0);
    const put = (mat, x, y, z, sx, sy, sz, yaw) => { if (!parts.has(mat)) parts.set(mat, []); parts.get(mat).push(new T.Matrix4().compose(new T.Vector3(x, y, z), new T.Quaternion().setFromAxisAngle(UP, yaw), new T.Vector3(sx, sy, sz))); };
    const floorOf = l => l === 0 ? 0 : e.levels[l].floor, mine = (l, x, y) => l === 0 ? this.houseOf(e, { x, y }) === id : e.levels[l]?.building === id;
    const steps = e.stairs.filter(t => mine(Math.max(t.from, t.to)));
    for (const o of e.solids) {
      const f = floorOf(o.level); if (f > floor || !mine(o.level, o.x, o.y)) continue;
      const y = base + f * FLOOR, cc = Math.cos(o.h), ss = Math.sin(o.h);
      if (o.kind === 'wall') { const high = f < floor || whole ? FLOOR - 0.12 : CUT; put('wall', o.x, y + high / 2, o.y, 2 * o.hx, high, 2 * o.hy, -o.h); if (f === floor && !whole) put('trim', o.x, y + high + 0.02, o.y, 2 * o.hx + 0.02, 0.05, 2 * o.hy + 0.02, -o.h); }
      else if (o.kind === 'furniture') for (const [mat, sx, sy, sz, ahead, up, right] of (THINGS[o.item] || ((w, d) => [['wood', d, o.t, w, 0, o.t / 2, 0]]))(2 * o.hy, 2 * o.hx)) put(mat, o.x + ahead * cc - right * ss, y + up, o.y + ahead * ss + right * cc, sx, sy, sz, -o.h);
    }
    for (const t of steps) {
      const f = floorOf(t.from); if (f > floor) continue;
      const n = 16, dx = t.x1 - t.x0, dy = t.y1 - t.y0, l = Math.hypot(dx, dy), yaw = -Math.atan2(dy, dx);
      for (let i = 0; i < n; i++) { const u = (i + 0.5) / n, high = FLOOR * (i + 1) / n; put('step', t.x0 + dx * u, base + f * FLOOR + high - 0.09, t.y0 + dy * u, l / n + 0.02, 0.18, 1.25, yaw); }
    }
    // Floors, with an opening above every flight of steps.
    for (let f = 0; f <= floor; f++) {
      const holes = f ? steps.filter(t => floorOf(t.from) === f - 1).map(t => { const u = (x, y) => (x - b.x) * c + (y - b.y) * s, v = (x, y) => (y - b.y) * c - (x - b.x) * s, us = [u(t.x0, t.y0), u(t.x1, t.y1)], vs = [v(t.x0, t.y0), v(t.x1, t.y1)], w = Math.abs(us[0] - us[1]) > Math.abs(vs[0] - vs[1]) ? [0, 0.7] : [0.7, 0]; return [Math.min(...us) - w[0], Math.max(...us) + w[0], Math.min(...vs) - w[1], Math.max(...vs) + w[1]]; }) : [];
      const us = [-b.w / 2, b.w / 2, ...holes.flatMap(h => [h[0], h[1]])].sort((x, y) => x - y), vs = [-b.d / 2, b.d / 2, ...holes.flatMap(h => [h[2], h[3]])].sort((x, y) => x - y);
      for (let i = 0; i + 1 < us.length; i++) for (let k = 0; k + 1 < vs.length; k++) {
        const w = us[i + 1] - us[i], d = vs[k + 1] - vs[k], u = (us[i] + us[i + 1]) / 2, v = (vs[k] + vs[k + 1]) / 2;
        if (w < 0.02 || d < 0.02 || holes.some(h => u > h[0] && u < h[1] && v > h[2] && v < h[3])) continue;
        put(f ? 'boards' : 'tile', b.x + u * c - v * s, base + f * FLOOR - (f ? 0.06 : 0.3), b.y + u * s + v * c, w, f ? 0.12 : 0.6, d, -(b.h || 0));
      }
    }
    M.boards ||= new T.MeshStandardMaterial({ color: 0x8d7a60, roughness: 0.85 }); M.tile ||= new T.MeshStandardMaterial({ color: 0xa8a59b, roughness: 0.8 }); M.step ||= new T.MeshStandardMaterial({ color: 0x6b6e70, roughness: 0.8 });
    for (const [mat, list] of parts) { const m = new T.InstancedMesh(BOX, M[mat], list.length); list.forEach((x, i) => m.setMatrixAt(i, x)); m.castShadow = m.receiveShadow = true; m.frustumCulled = false; group.add(m); }
    return group;
  }

  // --- people -----------------------------------------------------------------------------------------------------------------------------
  /** Their body, with every movement cut into legs and upper body. */
  async embody(e, a) {
    a.waits = true;
    try {
      const q = { ...a.p, person: true, officer: a.p.side === 'officers', id: a.p.key >= 0 ? Math.floor(a.p.key / 4) : a.p.id }, body = await this.tools.figure(this.tools.modelOf(q), q);
      if (!this.all.has(e.id)) return;
      body.halves = {};
      for (const [name, act] of Object.entries(body.act)) { const clip = act.getClip(), part = up => body.mixer.clipAction(new T.AnimationClip(name + (up ? '^' : '_'), clip.duration, clip.tracks.filter(t => UPPER.test(t.name.split('.')[0]) === up))); body.halves[name] = [part(false), part(true)]; }
      body.bones = {}; body.object.traverse(o => { if (o.isBone) body.bones[o.name] = o; });
      a.ring = new T.Mesh(new T.RingGeometry(0.34, 0.42, 28), new T.MeshBasicMaterial({ color: COLOUR[a.p.side], transparent: true, opacity: 0.75, depthWrite: false })); a.ring.rotation.x = -Math.PI / 2; a.ring.position.y = 0.03; body.object.add(a.ring);
      a.body = body; a.now = [null, null]; this.root.add(body.object);
    } catch { /* tried again */ } finally { a.waits = false; }
  }
  /** Change one half of the body to a movement. */
  half(a, k, name) {
    const act = a.body.halves[name]?.[k]; if (!act || a.now[k] === name) return;
    const other = a.body.halves[a.now[1 - k]]?.[1 - k];
    act.reset().play(); if (a.now[1 - k] === name && other) act.time = other.time; // both halves of one step go together
    if (a.now[k]) act.crossFadeFrom(a.body.halves[a.now[k]][k], WHOLE[name] ? 0.1 : 0.22);
    a.now[k] = name;
  }
  /** What they have in the hand, and on the hip when it is put away. */
  carry(a, p) {
    const has = { firearm: p.firearm, device: p.charges !== undefined && p.side === 'officers' };
    for (const kind of ['firearm', 'device']) {
      const place = !has[kind] ? '' : p.tool === kind && !p.down && !p.restrained && !p.yielded ? 'hand' : p.side === 'officers' ? 'hip' : ''; a.items ||= {};
      const o = a.items[kind] ||= { place: '', object: null };
      if (o.place === place) continue;
      o.place = place; if (o.object) o.object.removeFromParent();
      if (!place) continue;
      const socket = a.body.object.getObjectByName('SOCKET_' + (place === 'hand' ? 'hand_r' : kind === 'firearm' ? 'hip_r' : 'hip_l'));
      if (o.object) socket?.add(o.object); else this.tools.model(ITEM[kind], 0).then(g => { o.object = g.scene.clone(); o.object.traverse(m => { if (m.isMesh) m.castShadow = true; }); if (o.place) a.body?.object.getObjectByName('SOCKET_' + (o.place === 'hand' ? 'hand_r' : kind === 'firearm' ? 'hip_r' : 'hip_l'))?.add(o.object); }).catch(() => { o.place = ''; });
    }
  }
  /** Arms that no recorded movement has, pointing where the person looks and not where the hips do: a weapon at eye level or lowered, a new magazine, hands up, hands behind the back. */
  arms(a, p, want, view) {
    const body = { object: this.facing, bones: a.body.bones, v: a.speed }, point = (b, c, x, y, z) => this.tools.point(body, b, c, x, y, z); this.facing.rotation.y = -a.h; this.facing.updateMatrixWorld(true);
    if (want === 'hands' || want === 'held' || want === 'escort') { this.tools.limbs(body, { doing: want === 'hands' ? 'surrender' : want, id: 1 }); return; }
    if (!['aim', 'low', 'reload', 'draw'].includes(want)) return;
    const r = a.raise, up = (x, y) => mix(x, y, r);
    if (want === 'draw') { point('upperarm_r', 'lowerarm_r', -0.25, -1, 0.3); point('lowerarm_r', 'hand_r', 0.35, -0.9, -0.1); return; }
    point('upperarm_r', 'lowerarm_r', up(0.35, 0.86), up(-0.95, -0.34), up(0.12, 0.0)); point('lowerarm_r', 'hand_r', up(0.72, 0.98), up(-0.62, 0.2), up(-0.4, -0.3)); point('hand_r', 'middle_01_r', 1, up(-0.55, 0), up(-0.05, 0));
    if (want === 'reload') { const u = 0.5 - 0.5 * Math.cos(view * 0.42); point('upperarm_l', 'lowerarm_l', mix(0.5, -0.1, u), -0.9, -0.25); point('lowerarm_l', 'hand_l', mix(0.8, 0.45, u), mix(0.2, -0.85, u), mix(0.5, 0.1, u)); return; }
    point('upperarm_l', 'lowerarm_l', up(0.45, 0.82), up(-0.85, -0.42), up(0.1, 0.3)); point('lowerarm_l', 'hand_l', up(0.7, 0.95), up(-0.45, 0.22), up(0.55, 0.36));
  }
  twist(bone, angle) { if (!bone || Math.abs(angle) < 0.01) return; bone.updateWorldMatrix(true, false); const q = bone.getWorldQuaternion(new T.Quaternion()).premultiply(new T.Quaternion().setFromAxisAngle(UP, angle)); bone.quaternion.copy(bone.parent.getWorldQuaternion(new T.Quaternion()).invert().multiply(q)); }

  person(e, a, dt, moved, camera) {
    const view = e.view, at = placeAt(a.track, view); if (!at) return;
    let p = a.states[0][1]; for (const [t, q] of a.states) { p = q; if (t >= view) break; }
    const past = placeAt(a.track, view - 3), step = Math.hypot(at.x - past.x, at.y - past.y); a.p = p; a.speed = step / Math.max(0.1, Math.min(3, view - a.track[0][0]) / TICKS); // over the last three steps
    const way = step > 0.03 ? Math.atan2(at.y - past.y, at.x - past.x) : null;
    a.x = at.x; a.y = at.y; a.z = at.z; a.h = at.h; a.house = this.houseOf(e, at);
    const wish = this.height(e, at); a.up = a.up === undefined || Math.abs(wish - a.up) > 1.5 ? wish : mix(a.up, wish, Math.min(1, dt * 14));
    const from = Math.hypot(at.x - camera.position.x, a.up - camera.position.y, at.y - camera.position.z);
    a.from = from;
    if (p.gone && view >= (a.track.at(-1)?.[0] ?? 0)) { if (a.body) { this.root.remove(a.body.object); this.dispose(a); a.items = null; } return; }
    if (!a.body) { if (!a.waits) this.embody(e, a); return; }
    const b = a.body, h = a.house >= 0 ? e.houses.get(a.house) : null;
    b.object.visible = !(h?.group && a.z > (h.floor + 0.55) * FLOOR);
    a.raise = mix(a.raise ?? 0, p.raised, Math.min(1, dt * 9));
    const { legs, torso } = movement(p, a.speed);
    if (a.low && !p.down) a.once = { clip: 'rise_front', left: WHOLE.rise_front }; a.low = p.down;
    if (a.once && (a.once.left -= moved / TICKS) <= 0) a.once = null;
    // Somebody who looks one way and goes another turns the hips, and steps backwards when they have to.
    let lean = 0, back = 1;
    if (way !== null && a.speed > 0.3 && !p.down) { lean = wrap(way - at.h); if (Math.abs(lean) > 1.9) { back = -1; lean = wrap(lean + Math.PI); } lean = Math.max(-1.1, Math.min(1.1, lean)); }
    a.lean = mix(a.lean ?? 0, lean, Math.min(1, dt * 7));
    const full = a.once?.clip, down = full || legs, up = full || (torso && b.halves[torso] ? torso : p.crouched && torso ? 'crouch' : torso === 'low' || torso === 'aim' || torso === 'draw' ? 'ready' : legs);
    if (a.once && !a.once.begun) { a.once.begun = true; a.now = [null, null]; b.mixer.stopAllAction(); }
    this.half(a, 0, down); this.half(a, 1, up === 'aim' || up === 'ready' ? 'ready' : up);
    const pace = { walk: 1.35, limp: 0.9, run: 3.4, crouch_walk: 0.9 }[down];
    for (const k of [0, 1]) { const x = b.halves[a.now[k]]?.[k]; if (x) x.timeScale = pace && a.now[k] === down ? back * Math.max(0.5, Math.min(2.2, a.speed / pace)) : 1; }
    b.object.position.set(at.x, a.up, at.y); b.object.rotation.y = -(at.h + a.lean);
    b.mixer.update(moved / TICKS); this.carry(a, p);
    if (!full && !p.down) { this.twist(b.bones.spine_01, a.lean); b.object.rotation.y = -(at.h + a.lean); b.object.updateMatrixWorld(true); this.arms(a, p, torso, view); }
    if (a.kick > 0) { a.kick = Math.max(0, a.kick - dt * 6); const o = a.items?.[p.tool]?.object; if (o) o.rotation.z = a.kick * 0.35; }
    a.ring.visible = this.rings && !this.near; a.ring.material.opacity = p.down ? 0.3 : a === this.one() ? 1 : 0.6; a.ring.scale.setScalar(a === this.one() ? 1.35 : 1);
    this.tools.detail(b, from);
  }
  one() { return this.chosen === null ? null : this.all.get(this.focus)?.people.get(this.chosen) || null; }

  // --- what can be seen and heard ---------------------------------------------------------------------------------------------------------
  cue(e, c) {
    const a = e.people.get(c.who), b = e.people.get(c.target), act = (x, clip) => { if (x?.body && !x.p.down && x.body.halves[clip]) x.once = { clip, left: WHOLE[clip] }; };
    const spot = (x, y, z, up) => new T.Vector3(x, this.height(e, { x, y, z }) + up, y), hidden = a?.body && !a.body.object.visible;
    this.log.push({ e: e.id, ...c }); if (this.log.length > 400) this.log.shift();
    const say = SAY[c.kind]; if (say && a && !hidden) this.said.push({ a, text: typeof say === 'function' ? say(c, a.p) : say, left: 2.2, kind: c.kind });
    if (c.kind === 'fire' || c.kind === 'device') {
      if (a) a.kick = 1;
      const from = this.muzzle(a) || spot(c.x, c.y, c.z, 1.4), low = b?.p.crouched || b?.p.down, to = spot(c.tx, c.ty, c.tz, c.effect ? (low ? 0.6 : 1.15) : 0.5 + 1.4 * ((c.t * 7 % 10) / 10)), device = c.kind === 'device', colour = device ? 0x9fd0ff : 0xffe2ae;
      if (hidden) return;
      if (!c.effect) to.add(to.clone().sub(from).setY(0).normalize().multiplyScalar(1.5));
      this.fx.streak(from, to, colour, device ? 0.6 : 0.13, device); this.fx.puff(from, colour, 0.1, device ? 2 : 5, 0.12); if (!device) this.fx.puff(from, 0xb9bcc0, 0.08, 5, 0.9, 0.3);
      if (!device) { this.fx.flashLight.position.copy(from); this.fx.flashLight.intensity = 45; }
      if (!c.effect) this.fx.puff(to, 0xb8a98c, 0.1, 5, 0.7, 0.4);
      this.tools.sound(device ? 'conducted_energy_device' : 'service_pistol', from);
    } else if (c.kind === 'hit') { const x = b || a; act(x, 'stagger'); if (x?.body?.object.visible) this.fx.puff(new T.Vector3(x.x, x.up + 1.15, x.y), 0xe8e4da, 0.12, 4, 0.5, 0.3); }
    else if (c.kind === 'fall') { act(a, 'fall'); if (!hidden) this.fx.puff(spot(c.x, c.y, c.z, 0.1), 0xb8a98c, 0.3, 3, 0.9, 0.2); }
    else if (c.kind === 'grapple') { act(a, 'shove'); act(b, 'stagger'); this.tools.sound('baton', spot(c.x, c.y, c.z, 1)); }
  }
  muzzle(a) { const o = a?.items?.[a.p.tool]; if (o?.place !== 'hand' || !o.object?.parent) return null; o.object.updateWorldMatrix(true, false); const v = new T.Vector3().setFromMatrixPosition(o.object.matrixWorld), h = a.h; return v.add(new T.Vector3(Math.cos(h) * 0.16, 0.05, Math.sin(h) * 0.16)); }

  /** `rate` is how fast the picture runs: 1 is real time. */
  frame(dt, rate, camera) {
    for (const e of this.all.values()) {
      const last = e.data.tick; e.view ??= Math.max(0, last - TICKS);
      let next = Math.min(last, e.view + dt * TICKS * rate);
      if (last - next > 8 * TICKS && !this.tools.stepped()) next = last - 1.2 * TICKS; // the clock runs faster than one can watch
      else if (last - next > 2.5 * TICKS && !this.tools.stepped()) next += dt * 5;
      const moved = Math.max(0, next - e.view); e.view = next;
      while (e.cues.length && e.cues[0].t <= e.view) { const c = e.cues.shift(); if (e.view - c.t < 3 * TICKS) this.cue(e, c); else this.log.push({ e: e.id, ...c }); }
      for (const a of e.people.values()) this.person(e, a, dt * Math.max(rate, 0.001), moved, camera);
      this.cut(e);
      if (e.ended && e.id !== this.focus && performance.now() - e.ended > 5000) this.forget(e.id);
    }
    this.fx.frame(null, dt * rate); this.speak(dt * rate, camera);
  }
  speak(dt, camera) {
    const v = new T.Vector3(); let html = this.said.length ? null : '';
    this.said = this.said.filter(s => (s.left -= dt) > 0 && s.a.body);
    if (html === '' && !this.words.childElementCount) return;
    const shown = new Map(); for (const s of this.said) shown.set(s.a, s); // one line each
    this.words.replaceChildren(...[...shown.values()].filter(s => s.a.from < 45).map(s => {
      v.set(s.a.x, s.a.up + (s.a.p.crouched ? 1.5 : 2.05), s.a.y).project(camera); if (v.z > 1 || Math.abs(v.x) > 1 || Math.abs(v.y) > 1) return null;
      const o = document.createElement('span'); o.textContent = s.text; o.className = s.a.p.side; o.style.cssText = `left:${(v.x + 1) * 50}%;top:${(1 - v.y) * 50}%;opacity:${Math.min(1, s.left * 2)}`; return o;
    }).filter(Boolean));
  }

  // --- cameras ----------------------------------------------------------------------------------------------------------------------------
  /** Around everybody who still matters, or behind one of them. */
  steer(camera, dt, yaw, pitch, zoom) {
    const e = this.all.get(this.focus); if (!e) return false;
    const one = this.one(), want = new T.Vector3(), aim = new T.Vector3();
    if (one?.up !== undefined && !one.p.gone) {
      const inside = one.house >= 0, s = one.h + Math.PI + 0.45 + (yaw - 0.6), r = (inside ? 2.6 : 3.6) * zoom, high = (inside ? 3.1 : 2.3) - pitch * 1.2 - 0.6;
      want.set(one.x + Math.cos(s) * r, one.up + high * Math.max(0.7, zoom), one.y + Math.sin(s) * r); aim.set(one.x + Math.cos(one.h) * 0.6, one.up + (one.p.down ? 0.3 : 1.15), one.y + Math.sin(one.h) * 0.6);
    } else {
      const all = [...e.people.values()].filter(a => a.up !== undefined && !a.p.gone), main = all.filter(a => a.p.side !== 'bystanders' && !a.p.restrained); const list = main.length ? main : all; if (!list.length) return false;
      const mid = k => { const v = list.map(a => a[k]).sort((x, y) => x - y); return v[v.length >> 1]; }, x = mid('x'), y = mid('y'), u = mid('up');
      const wide = list.map(a => Math.hypot(a.x - x, a.y - y)).sort((p, q) => p - q)[Math.floor(list.length * 0.7)] || 0, r = Math.max(8, Math.min(30, 6 + wide * 0.85)) * zoom, tilt = Math.max(0.2, Math.min(1.4, (e.houses.size && [...e.houses.values()].some(h => h.group) ? 0.95 : 0.62) - (pitch + 0.5) * 0.8));
      this.frameR = mix(this.frameR ?? r, r, Math.min(1, dt * 0.8)); const q = this.frameR;
      want.set(x + Math.cos(yaw) * Math.cos(tilt) * q, u + Math.sin(tilt) * q, y + Math.sin(yaw) * Math.cos(tilt) * q); aim.set(x, u + 0.8, y);
    }
    const jump = camera.position.distanceTo(want) > 90, k = jump ? 1 : Math.min(1, dt * 3.2);
    camera.position.lerp(want, k); this.look = jump || !this.look ? aim.clone() : this.look.lerp(aim, Math.min(1, dt * 4)); camera.lookAt(this.look);
    return true;
  }
  /** Follow the next person, or nobody. */
  next(step = 1) { const e = this.all.get(this.focus), ids = e ? [...e.people.values()].filter(a => !a.p.gone).map(a => a.p.id) : []; if (!ids.length) return; const i = this.chosen === null ? (step > 0 ? 0 : ids.length - 1) : ids.indexOf(this.chosen) + step; this.chosen = ids[i] ?? null; }
}

const ORDER = { move: 'Move up', hold: 'Hold here', observe: 'Watch them', search: 'Look around', contain: 'Keep them in', communicate: 'Let me talk', respond: 'Heads down', pursue: 'After them', regroup: 'To me', withdraw: 'Back, back', assist: 'Help them', resume_duties: 'We are done here' };
const pick = (list, c) => list[(c.t + 3 * c.who) % list.length];
/** Words for what is said. The simulation tells who speaks and why; the sentence is the picture's. */
const SAY = {
  call: (c, p) => p.side === 'officers' ? pick(['Stop! Police!', 'Put it down!', 'Let me see your hands!', 'Nobody has to get hurt!'], c) : pick(['Stay back!', 'Leave us alone!', 'Get away!'], c),
  report: (c, p) => p.side === 'officers' ? pick(['Over there!', 'I see one!', 'Look out!'], c) : pick(['They are here!', 'There!'], c),
  order: c => (ORDER[c.note] || '…') + '!', give_up: c => pick(['I give up!', 'Don’t shoot!', 'All right, all right!'], c), reload: 'Reloading!', aid: 'Stay with me.', restrained: 'You are under arrest.',
};
