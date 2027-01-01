// SPDX-License-Identifier: Apache-2.0
// Draws a physical world with Three.js. It is given frames, keeps the last two and blends between them, and owns everything that is only for
// show: poses, foot placement, ragdoll limbs, effects. It holds no reference to the world, so it cannot change what happens.
import * as T from '../vendor/three.min.js';
import { Animator } from './pose.js';
import { LocalPhysics } from './ragdoll.js';
import { TIMES, angle } from './character.js';
import { MOVES } from './combat.js';
import { SPECS } from './vehicles.js';

const DURATION = { ...TIMES, ...Object.fromEntries(Object.entries(MOVES).map(([k, m]) => [k, m.ticks])) };
const LOOK = { ground: [0x71786a, 0.98], road: [0x3a3c40, 0.95], wall: [0x8d8b84, 0.9], paving: [0xa9a69c, 0.9], wood: [0x8a6440, 0.8], metal: [0x5b6167, 0.5], mat: [0x2f6d8c, 0.85], white: [0xe6e8e6, 0.7], stripe: [0xd9862b, 0.7], gate: [0xc23b32, 0.6], building: [0x9b958a, 0.9] };
const COAT = { municipal_officer: 0x1f3b63, provincial_officer: 0x4a5a3a, firefighter: 0x8c2f22, paramedic: 0x2d6a68, investigative_agent: 0x26292d, construction_worker: 0xd9862b, government_official: 0x3b3f4a, civilian_a: 0x5e1a26, civilian_b: 0x3f6d8c, civilian_c: 0x8c5a22, civilian_d: 0x5a4a7a };
const lerp = (a, b, u) => a + (b - a) * u, material = ([color, roughness]) => new T.MeshStandardMaterial({ color, roughness });

export class PhysicalView {
  /** @param load (id, lod) => Promise of a glTF, or null to draw plain stand-ins @param statics draw the solids of the scene as well */
  constructor({ J, scene, library, data, load = null, statics = true, detail = 1, limit = 12 }) {
    this.root = new T.Group(); scene.add(this.root); this.library = library; this.load = load; this.detail = detail; this.figures = new Map(); this.cars = new Map(); this.effects = []; this.templates = new Map();
    this.local = new LocalPhysics(J, data.solids, limit); this.a = this.b = null; this.gates = []; this.count = 0; this.cost = { pose: 0 };
    if (statics) this.solids(data);
    this.box = new T.InstancedMesh(new T.BoxGeometry(1, 1, 1), material(LOOK.wood), Math.max(1, data.crates.length)); this.box.castShadow = this.box.receiveShadow = true; this.box.frustumCulled = false; this.box.count = 0; this.crates = data.crates; this.root.add(this.box);
  }
  solids(data) {
    const cube = new T.BoxGeometry(1, 1, 1), m = new T.Matrix4(), place = s => m.compose(new T.Vector3(s.x, s.y, s.z), new T.Quaternion().setFromEuler(new T.Euler(0, s.yaw || 0, s.tilt || 0, 'YXZ')), new T.Vector3(s.hx * 2, s.hy * 2, s.hz * 2));
    for (const [look, list] of Map.groupBy(data.solids, s => s.look)) { const mesh = new T.InstancedMesh(cube, material(LOOK[look]), list.length); list.forEach((s, i) => mesh.setMatrixAt(i, place(s))); mesh.castShadow = look !== 'ground' && look !== 'road'; mesh.receiveShadow = true; mesh.computeBoundingSphere(); this.root.add(mesh); }
    for (const s of data.switches) { const g = new T.Mesh(cube, material(LOOK.gate)); place(s.gate).decompose(g.position, g.quaternion, g.scale); g.castShadow = true; g.userData.y = g.position.y; this.root.add(g); this.gates.push(g); const post = new T.Mesh(new T.CylinderGeometry(0.05, 0.05, 1.1), material(LOOK.metal)); post.position.set(s.x, 0.55, s.z); this.root.add(post); }
  }

  /** Accept the next frame of the simulation. */
  push(frame) {
    this.a = this.b || frame; this.b = frame; this.before = new Map(this.a.people.map(p => [p.id, p])); this.wheels = new Map(this.a.vehicles.map(v => [v.id, v]));
    for (const e of frame.events) if (e.type === 'hurt') { const p = frame.people.find(p => p.id === e.id); if (p) this.flash(p.x, p.y + (e.zone === 'legs' ? 0.5 : e.zone === 'head' ? 1.6 : 1.2), p.z, e.guarded ? 0x9fd4ff : 0xffb347, 0.25 + e.amount / 60); }
    for (const p of frame.people) if (p.action === 'pulse' && p.actionT === MOVES.pulse.hit) this.beam(p);
  }
  flash(x, y, z, color, size) { const m = new T.Mesh(new T.IcosahedronGeometry(1, 1), new T.MeshBasicMaterial({ color, transparent: true, opacity: 0.6, depthWrite: false })); m.position.set(x, y, z); this.root.add(m); this.effects.push({ m, t: 0, life: 0.22, size }); }
  beam(p) { const reach = MOVES.pulse.reach, m = new T.Mesh(new T.CylinderGeometry(0.35, 0.04, reach, 10, 1, true), new T.MeshBasicMaterial({ color: 0x7fe3ff, transparent: true, opacity: 0.35, side: T.DoubleSide, depthWrite: false })); const x = Math.cos(p.yaw), z = -Math.sin(p.yaw); m.position.set(p.x + x * reach / 2, p.y + 1.35, p.z + z * reach / 2); m.quaternion.setFromUnitVectors(new T.Vector3(0, 1, 0), new T.Vector3(x, 0, z)); this.root.add(m); this.effects.push({ m, t: 0, life: 0.18, size: 0 }); }

  /** Draw the moment between the last two frames. alpha runs from 0 to 1. */
  draw(alpha, dt, camera) {
    if (!this.b) return; const t0 = performance.now(), seen = new Set(), order = []; this.local.advance(dt); this.count++;
    for (const p of this.b.people) { const q = this.before.get(p.id) || p, jump = Math.hypot(p.x - q.x, p.z - q.z) > 1.5 ? 1 : alpha; order.push([p, lerp(q.x, p.x, jump), lerp(q.y, p.y, jump), lerp(q.z, p.z, jump), q.yaw + angle(p.yaw - q.yaw) * jump]); }
    for (const o of order) o.d = Math.hypot(o[1] - camera.position.x, o[2] - camera.position.y, o[3] - camera.position.z); order.sort((a, b) => a.d - b.d);
    order.forEach((o, rank) => {
      const [p, x, y, z, yaw] = o; seen.add(p.id); let f = this.figures.get(p.id); if (!f) this.figures.set(p.id, f = { ready: false, bar: null, late: 0, turn: 0, doll: null, knocks: p.knocks, x, y, z, yaw }), this.figure(p.model, f);
      f.x = x; f.y = y; f.z = z; f.yaw = yaw; if (!f.ready) return;
      // Distant people are posed less often; they still move every frame.
      f.late += dt; const every = o.d < 22 ? 1 : o.d < 45 ? 2 : 4; this.pose(f, p, alpha, (this.count + p.id) % every === 0 || f.doll ? f.late : 0, rank < 28 && o.d < 32); if (f.posed) f.late = 0;
      this.health(f, p, camera, o.d);
    });
    for (const [id, f] of this.figures) if (!seen.has(id)) { if (f.object) this.root.remove(f.object); f.doll?.free(); if (f.bar) this.root.remove(f.bar); f.gone = true; this.figures.delete(id); }
    this.drive(alpha);
    if (this.box.count !== this.b.crates.length) this.box.count = this.b.crates.length;
    this.b.crates.forEach((c, i) => { const s = this.crates[i].half * 2, a = this.a.crates[i] || c; this.box.setMatrixAt(i, new T.Matrix4().compose(new T.Vector3(lerp(a[0], c[0], alpha), lerp(a[1], c[1], alpha), lerp(a[2], c[2], alpha)), new T.Quaternion(a[3], a[4], a[5], a[6]).slerp(new T.Quaternion(c[3], c[4], c[5], c[6]), alpha), new T.Vector3(s, s, s))); }); this.box.instanceMatrix.needsUpdate = true;
    this.gates.forEach((g, i) => { const to = this.b.gates[i] ? g.userData.y - g.scale.y - 0.05 : g.userData.y; g.position.y += (to - g.position.y) * Math.min(1, dt * 6); });
    this.effects = this.effects.filter(e => { e.t += dt; const u = e.t / e.life; if (u >= 1) { this.root.remove(e.m); e.m.geometry.dispose(); e.m.material.dispose(); return false; } if (e.size) e.m.scale.setScalar(e.size * (0.3 + u)); e.m.material.opacity = 0.6 * (1 - u); return true; });
    this.cost.pose = performance.now() - t0;
  }
  pose(f, p, alpha, dt, feet) {
    const { anim } = f; f.posed = false; let yaw = f.yaw;
    if (p.mode === 'down') {
      if (!f.doll && f.knocks !== p.knocks) { f.knocks = p.knocks; f.doll = this.local.add(anim.body, { x: f.x, y: f.y, z: f.z, yaw: f.yaw }, p.push); }
      if (f.doll) { Object.assign(f.doll.target, { x: f.x, y: f.y, z: f.z }); f.doll.read(anim.out, f); anim.body.solve(anim.out); anim.key = 'down'; f.posed = true; }
    } else if (f.doll) {
      const l = f.doll.lying(); f.turn = angle(l.yaw - f.yaw); f.clip = l.clip; f.doll.read(anim.out, { ...f, yaw: f.yaw + f.turn }); anim.take(anim.out, 0.45); anim.key = p.mode; f.doll.free(); f.doll = null;
    } else if (p.mode !== 'rise') f.knocks = p.knocks, f.turn = 0;
    if (p.mode === 'rise') { const u = Math.min(1, p.modeT / TIMES.rise); yaw += f.turn * (1 - u * u * (3 - 2 * u)); }
    if (!f.doll && dt > 0) {
      const c = Math.cos(yaw), s = Math.sin(yaw), ground = (x, z) => { const g = this.local.surface(f.x + x * c + z * s, f.y, f.z - x * s + z * c); return g ? [g[0] - f.y, g[1] * c - g[3] * s, g[2], g[1] * s + g[3] * c] : [0, 0, 1, 0]; };
      anim.update({ ...p, modeT: p.modeT - 1 + alpha, actionT: p.actionT - 1 + alpha, landed: p.landed - 1 + alpha }, dt, DURATION, feet ? ground : null, f.clip); f.posed = true;
    }
    f.object.position.set(f.x, f.y, f.z); f.object.rotation.y = yaw; if (f.posed) apply(f, anim.out);
  }
  health(f, p, camera, d) {
    if (p.hp >= 90 || d > 30) { if (f.bar) f.bar.visible = false; return; }
    if (!f.bar) { f.bar = new T.Group(); const mesh = (c, w, o) => { const m = new T.Mesh(new T.PlaneGeometry(w, 0.05), new T.MeshBasicMaterial({ color: c, transparent: true, opacity: o, depthWrite: false })); f.bar.add(m); return m; }; mesh(0x101614, 0.54, 0.6); f.fill = mesh(0xffffff, 0.5, 0.95); f.fill.position.z = 0.001; this.root.add(f.bar); }
    const u = Math.max(0.02, p.hp / 100); f.bar.visible = true; f.fill.scale.x = u; f.fill.position.x = -0.25 * (1 - u); f.fill.material.color.setHex(p.hp <= 0 ? 0xd0443c : p.hp < 60 ? 0xe9a13b : 0x8fd3bb); f.bar.position.set(f.x, f.y + (p.mode === 'down' ? 0.8 : 2.05), f.z); f.bar.quaternion.copy(camera.quaternion);
  }
  drive(alpha) {
    const seen = new Set();
    for (const v of this.b.vehicles) {
      seen.add(v.id); const u = this.wheels.get(v.id) || v; let c = this.cars.get(v.id); if (!c) this.cars.set(v.id, c = { wheels: [] }), this.car(v.model, c); if (!c.object) continue;
      c.object.position.set(lerp(u.x, v.x, alpha), lerp(u.y, v.y, alpha), lerp(u.z, v.z, alpha)); c.object.quaternion.set(u.qx, u.qy, u.qz, u.qw).slerp(c.q.set(v.qx, v.qy, v.qz, v.qw), alpha);
      c.wheels.forEach((w, i) => { w.position.y = SPECS[v.model].radius + 0.3 - v.drop[i]; w.rotation.set(0, i < 2 ? v.steer : 0, -v.spin[i], 'YXZ'); });
    }
    for (const [id, c] of this.cars) if (!seen.has(id)) { if (c.object) this.root.remove(c.object); c.gone = true; this.cars.delete(id); }
  }

  // --- models ---------------------------------------------------------------------------------------------------------------------------
  template(key, make) { if (!this.templates.has(key)) this.templates.set(key, make()); return this.templates.get(key); }
  async figure(model, f) {
    const s = await this.template('p:' + model, async () => { const g = this.load && await this.load(model, this.detail).catch(() => null), object = g ? g.scene : mannequin(this.library, COAT[model] || 0x666666); return { ...prepare(object, this.library), actualModel: !!g }; }); if (f.gone) return;
    f.object = T.cloneSkinned(s.object); f.object.traverse(o => { if (o.isMesh) o.castShadow = true, o.frustumCulled = false; }); f.rig = s; f.actualModel = s.actualModel; f.bones = this.library.names.map(n => f.object.getObjectByName(n)); f.anim = new Animator(this.library, s.scale); this.root.add(f.object); f.ready = true;
  }
  async car(model, c) {
    const g = this.load && await this.load(model, this.detail).catch(() => null), object = g ? g.scene.clone() : cart(SPECS[model]); if (c.gone) return;
    c.q = new T.Quaternion(); c.wheels = ['fl', 'fr', 'rl', 'rr'].map(n => object.getObjectByName('wheel_' + n)); object.traverse(o => { if (o.isMesh) o.castShadow = o.receiveShadow = true; }); c.object = object; this.root.add(object);
  }
  free() { this.root.removeFromParent(); this.local.free(); this.root.traverse(o => { if (o.isInstancedMesh) o.dispose(); }); }
}

/** Remember how each bone rests, so that poses in character space can be turned into the bone's own axes. */
export function prepare(object, library) {
  object.updateMatrixWorld(true); const q = new T.Quaternion(), rest = [];
  for (const n of library.names) { const b = object.getObjectByName(n); rest.push({ parent: b.parent.getWorldQuaternion(new T.Quaternion()).invert(), own: b.getWorldQuaternion(q).clone(), position: b.position.clone() }); }
  const hip = object.getObjectByName('pelvis').getWorldPosition(new T.Vector3()).y; return { object, rest, scale: hip / library.head[library.at.pelvis][1] };
}
const turnBy = new T.Quaternion(), shift = new T.Vector3();
export function apply(f, pose) {
  const { rest, scale } = f.rig, n = f.bones.length;
  for (let i = 0; i < n; i++) f.bones[i].quaternion.copy(rest[i].parent).multiply(turnBy.set(pose[i * 4], pose[i * 4 + 1], pose[i * 4 + 2], pose[i * 4 + 3])).multiply(rest[i].own);
  const k = f.anim.lib.at.pelvis; f.bones[k].position.copy(rest[k].position).add(shift.set(pose[n * 4], pose[n * 4 + 1], pose[n * 4 + 2]).multiplyScalar(scale).applyQuaternion(rest[k].parent));
}

/** Stand-in person for a checkout without built assets: a rigid piece per bone, skinned to the same skeleton as the real models. */
function mannequin(library, coat) {
  const bones = library.names.map((n, i) => { const b = new T.Bone(), h = library.head[i], p = library.parent[i]; b.name = n; b.position.set(...(p < 0 ? h : h.map((x, k) => x - library.head[p][k]))); return b; }); library.parent.forEach((p, i) => { if (p >= 0) bones[p].add(bones[i]); });
  const pos = [], nor = [], col = [], idx = [], weight = [], thick = { pelvis: 0.12, spine_01: 0.12, spine_02: 0.125, spine_03: 0.13, neck_01: 0.05, head: 0.1, clavicle: 0.055, upperarm: 0.05, lowerarm: 0.042, hand: 0.04, thigh: 0.075, calf: 0.055, foot: 0.05, ball: 0.04 }, tone = new T.Color();
  library.names.forEach((n, i) => {
    if (n === 'root') return; const a = new T.Vector3(...library.head[i]), d = new T.Vector3(...library.tail[i]).sub(a), r = thick[n.replace(/_[lr]$/, '')], g = new T.CapsuleGeometry(r, Math.max(0.01, d.length() - r * (n === 'head' ? 1.4 : 0.6)), 3, 8).toNonIndexed();
    g.applyMatrix4(new T.Matrix4().compose(a.clone().addScaledVector(d, 0.5), new T.Quaternion().setFromUnitVectors(new T.Vector3(0, 1, 0), d.clone().normalize()), new T.Vector3(1, 1, 1))); pos.push(...g.attributes.position.array); nor.push(...g.attributes.normal.array);
    tone.setHex(/head|neck|hand/.test(n) ? 0xc79a78 : /thigh|calf|pelvis/.test(n) ? 0x2c3038 : /foot|ball/.test(n) ? 0x17181a : coat); for (let k = g.attributes.position.count; k--;) col.push(tone.r, tone.g, tone.b), idx.push(i, 0, 0, 0), weight.push(1, 0, 0, 0);
  });
  const g = new T.BufferGeometry(); g.setAttribute('position', new T.Float32BufferAttribute(pos, 3)); g.setAttribute('normal', new T.Float32BufferAttribute(nor, 3)); g.setAttribute('color', new T.Float32BufferAttribute(col, 3)); g.setAttribute('skinIndex', new T.Uint16BufferAttribute(idx, 4)); g.setAttribute('skinWeight', new T.Float32BufferAttribute(weight, 4));
  const m = new T.SkinnedMesh(g, new T.MeshStandardMaterial({ vertexColors: true, roughness: 0.8 })), o = new T.Group(); o.add(bones[0], m); o.updateMatrixWorld(true); m.bind(new T.Skeleton(bones)); return o;
}
function cart(spec) {
  const o = new T.Group(), paint = material([0x6d7f8c, 0.4]), dark = material([0x202327, 0.6]), box = (m, x, y, l, h, w) => { const b = new T.Mesh(new T.BoxGeometry(l, h, w), m); b.position.set(x, y, 0); o.add(b); };
  const mid = spec.clear + 0.62; box(paint, 0, (spec.clear + mid) / 2, spec.length, mid - spec.clear, spec.width); box(paint, -0.2, spec.height - 0.03, spec.length * 0.4, 0.06, spec.width * 0.86); for (const x of [-1.15, 0.8]) box(dark, x, (mid + spec.height) / 2, 0.08, spec.height - mid, spec.width * 0.84);
  spec.wheels.forEach(([x, z], i) => { const w = new T.Group(), t = new T.Mesh(new T.CylinderGeometry(spec.radius, spec.radius, 0.2, 14), dark); t.rotation.x = Math.PI / 2; w.name = 'wheel_' + ['fl', 'fr', 'rl', 'rr'][i]; w.position.set(x, spec.radius, z); w.add(t); o.add(w); }); return o;
}
