// SPDX-License-Identifier: Apache-2.0
// What a hit does to the picture: how a body gives way, a hand that holds the place, stains, holes in walls and spent cases. The core records
// who was hit, from where and how badly. The place on the body is chosen here from that record, always the same one for the same moment, and has
// no influence on the simulation. Stains can be switched off; nothing else depends on them.
import * as T from './vendor/three.min.js';
import { bonesOf } from './pose.js';

const KEY = 'metro.blood';
let stains = true;
try { stains = localStorage.getItem(KEY) !== 'off'; } catch { /* a page without storage shows them */ }
export const blood = () => stains;
export function setBlood(on) { stains = !!on; try { localStorage.setItem(KEY, on ? 'on' : 'off'); } catch { /* lasts until the page is closed */ } }

/** Weapons whose projectiles break the skin. Impact rounds, devices and batons do not. */
export const pierces = m => (m.kind === 'attack' && m.tool === 'distant') || (m.kind === 'force' && /(pistol|rifle|carbine|shotgun)/.test(m.tool));
const mixed = (...v) => { let n = 2166136261; for (const x of v) n = Math.imul(n ^ Math.round(x * 16), 16777619); n ^= n >>> 13; return ((Math.imul(n, 0x5bd1e995) ^ (n >>> 15)) >>> 0) / 4294967296; };
/** name -> [bone, how far along it, half width of the body there, share] */
const PLACES = {
  shoulder: ['upperarm', 0.12, 0.07, 0.2], arm: ['upperarm', 0.6, 0.05, 0.16], forearm: ['lowerarm', 0.4, 0.04, 0.08], chest: ['spine_02', 0.5, 0.13, 0.2], side: ['spine_01', 0.3, 0.13, 0.16], thigh: ['thigh', 0.4, 0.08, 0.2],
};
const COVERED = new Set(['chest', 'side']);
/** Where a moment is shown on the body. Whoever wears a vest is seen to be hurt where it does not reach. */
export function placeOf(m, vest = false) {
  const list = Object.entries(PLACES).filter(([n]) => !(vest && COVERED.has(n))), all = list.reduce((s, [, p]) => s + p[3], 0), side = mixed(m.t, m.who, 3) < 0.5 ? 'l' : 'r';
  let left = mixed(m.t, m.target, m.contact || 0) * all;
  for (const [name, p] of list) if ((left -= p[3]) <= 0) return { name, side };
  return { name: list[0][0], side };
}
export const boneOf = at => /spine/.test(PLACES[at.name][0]) ? PLACES[at.name][0] : `${PLACES[at.name][0]}_${at.side}`;
/** How somebody goes down: thrown back by a hit from the front, otherwise the knees give way. Returns [clip, seconds, how they lie then]. */
export function fallOf(hit, yaw, seed = 0) {
  const front = hit && hit.x * Math.cos(yaw) - hit.z * Math.sin(yaw) < -0.35; // it came toward the face
  return front && hit.hard && seed % 3 !== 0 ? ['drop_back', 1.15, 'lie'] : ['collapse', 1.3, 'lie_hurt'];
}

// --- the body --------------------------------------------------------------------------------------------------------------------------------
const q = new T.Quaternion(), w = new T.Quaternion(), axis = new T.Vector3(), up = new T.Vector3(0, 1, 0);
/** Somebody is hit: `way` is where the projectile was going. */
export function struck(a, way, at, hard) { a.hit = { x: way.x, z: way.z, hard, at, t: 0 }; if (hard) a.hurtAt = at; }
const RECOIL = 0.55;
/** Size of the jolt after `t` seconds: at once there, then a swing back past upright, then still. */
export const jolt = t => (t >= RECOIL ? 0 : Math.min(1, t / 0.05) * Math.exp(-t * 7) * Math.cos(t * 9) * (1 - t / RECOIL));
/** Bends the upper body away from what hit it. Call it before the hands are laid on a weapon, and `recover` before the clips move on. */
export function recoil(a, dt) {
  const h = a.hit; if (!h) return;
  h.t += dt; const k = jolt(h.t) * (h.hard ? 0.34 : 0.16); if (h.t > RECOIL) { a.hit = null; return; }
  axis.set(h.x, 0, h.z).normalize(); axis.crossVectors(up, axis); // the top goes the way of the projectile
  const bones = bonesOf(a), limb = h.at && boneOf(h.at); a.jolted = [];
  for (const [n, s] of [['spine_01', 0.35], ['spine_02', 0.45], ['neck_01', -0.5], [/arm/.test(limb) && limb, 1.6], [/thigh/.test(limb) && limb, -0.9]]) {
    const b = n && bones[n]; if (!b) continue;
    a.jolted.push([b, b.quaternion.clone()]); b.updateWorldMatrix(true, false);
    b.getWorldQuaternion(w).premultiply(q.setFromAxisAngle(axis, k * s)); b.quaternion.copy(b.parent.getWorldQuaternion(q).invert().multiply(w));
  }
}
export function recover(a) { if (a.jolted) { for (const [b, r] of a.jolted) b.quaternion.copy(r); a.jolted = null; } }
/** Directions (forward, up, to the right) for the arm that holds a wound: [side of that arm, upper arm, forearm]. */
export function clutching(at) {
  const other = at.side === 'l' ? 'r' : 'l', own = other === 'l' ? -1 : 1, to = -own;
  if (at.name === 'shoulder') return [other, [0.72, -0.45, 0.1 * own], [0.35, 0.62, 0.95 * to]];
  if (at.name === 'arm' || at.name === 'forearm') return [other, [0.5, -0.85, 0.05 * own], [0.35, 0.05, 1 * to]];
  if (at.name === 'thigh') return [at.side, [0.3, -1, 0.1 * -own], [0.45, -0.9, 0.05 * own]];
  return [other, [0.25, -0.95, 0.4 * own], [0.55, -0.05, 0.9 * to]];
}

// --- marks -----------------------------------------------------------------------------------------------------------------------------------
/** A blot with an uneven edge; `rings` lays a dark centre into it, as in a hole. */
function blot(seed, n, colour, soft = 0.12) {
  const d = new Uint8Array(n * n * 4);
  for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) {
    const u = (x + 0.5) / n * 2 - 1, v = (y + 0.5) / n * 2 - 1, r = Math.hypot(u, v), t = Math.atan2(v, u);
    const edge = 0.70 + 0.10 * Math.sin(3 * t + seed) + 0.07 * Math.sin(5 * t + 2.1 * seed) + 0.05 * Math.sin(11 * t + 3.7 * seed), i = 4 * (y * n + x), [c, a] = colour(r / edge);
    d[i] = c[0]; d[i + 1] = c[1]; d[i + 2] = c[2]; d[i + 3] = 255 * a * Math.min(1, Math.max(0, (edge - r) / soft));
  }
  const m = new T.DataTexture(d, n, n); m.colorSpace = T.SRGBColorSpace; m.magFilter = T.LinearFilter; m.minFilter = T.LinearMipmapLinearFilter; m.generateMipmaps = true; m.needsUpdate = true; return m;
}
const FLAT = new T.PlaneGeometry(1, 1).rotateX(-Math.PI / 2), HIDDEN = new T.Matrix4().makeScale(0, 0, 0);
const lie = (o = {}) => ({ transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -7, polygonOffsetUnits: -7, ...o });
/** A fixed number of marks of one kind in one draw call; the oldest makes room. */
class Marks {
  constructor(scene, geometry, material, most, shadow = false) {
    this.mesh = new T.InstancedMesh(geometry, material, most); this.mesh.count = 0; this.mesh.frustumCulled = false; this.mesh.renderOrder = 7; this.mesh.castShadow = shadow; this.mesh.receiveShadow = true;
    this.next = 0; this.most = most; scene.add(this.mesh);
  }
  add(matrix) { const i = this.next % this.most; this.next++; this.mesh.count = Math.min(this.most, this.next); this.set(i, matrix); return i; }
  set(i, matrix) { this.mesh.setMatrixAt(i, matrix); this.mesh.instanceMatrix.needsUpdate = true; }
  clear() { this.mesh.count = this.next = 0; }
}
const WET = [74, 6, 7], DRY = [38, 4, 5];
const from = new T.Vector3(), to = new T.Vector3(), side = new T.Vector3(), ray = new T.Raycaster(), M = new T.Matrix4(), P = new T.Vector3(), Q = new T.Quaternion(), S = new T.Vector3(), Z = new T.Vector3(0, 0, 1);
let patch = null;

export class Aftermath {
  /** `ground(x, z)` gives the height; `solids()` the objects in which a shot can leave a hole. */
  constructor({ scene, ground, solids = () => [], sound = () => {} }) {
    Object.assign(this, { scene, ground, solids, sound, pools: [], cases: [], drops: [], worn: new Set(), time: 0 });
    this.floor = new Marks(scene, FLAT, new T.MeshStandardMaterial(lie({ map: blot(1.3, 64, r => [WET, 0.93 - 0.15 * r]), roughness: 0.22, metalness: 0 })), 220);
    this.holes = new Marks(scene, new T.PlaneGeometry(1, 1), new T.MeshStandardMaterial(lie({ map: blot(4.2, 32, r => (r < 0.36 ? [[14, 13, 12], 1] : [[170, 163, 150], 0.75 * (1.25 - r)])), roughness: 1 })), 160);
    this.brass = new Marks(scene, new T.CylinderGeometry(0.0055, 0.0055, 0.021, 7), new T.MeshStandardMaterial({ color: 0xc79a45, roughness: 0.3, metalness: 1 }), 160, false);
  }
  clear() { for (const m of [this.floor, this.holes, this.brass]) m.clear(); this.pools = []; this.cases = []; this.drops = []; for (const o of this.worn) this.removeStain(o); }
  removeStain(o) {
    o.removeFromParent(); o.geometry.dispose(); this.worn.delete(o);
    const list = o.userData.wearer?.stains, i = list?.indexOf(o);
    if (i >= 0) list.splice(i, 1);
  }
  /** Stains disappear at once when they are switched off, and come back with the next hit. */
  show() { this.floor.mesh.visible = stains; for (const o of this.worn) o.visible = stains; }
  spot(x, z, size, turn = 0, stretch = 1) { return M.compose(P.set(x, this.ground(x, z) + 0.012, z), Q.setFromAxisAngle(up, turn), S.set(size * stretch, 1, size)); }

  /** A stain on the clothes, laid over the surface where the projectile met it. */
  stain(a, way, at) {
    const bone = bonesOf(a)[boneOf(at)]; if (!bone) return null;
    a.object.updateMatrixWorld(true); const [, along, half] = PLACES[at.name], child = bone.children.find(o => o.isBone);
    from.setFromMatrixPosition(bone.matrixWorld); if (child) from.lerp(to.setFromMatrixPosition(child.matrixWorld), along);
    const dir = to.set(way.x, 0, way.z).normalize().clone(); side.crossVectors(up, dir); const meshes = []; a.object.traverseVisible(o => { if (o.isSkinnedMesh) meshes.push(o); });
    const n = 3, size = 0.055 + 0.02 * mixed(from.x, from.z), points = [], uv = [], index = [], start = from.clone().addScaledVector(dir, -0.6);
    for (let i = 0; i <= n; i++) for (let j = 0; j <= n; j++) {
      const u = i / n * 2 - 1, v = j / n * 2 - 1, o = start.clone().addScaledVector(side, u * size).addScaledVector(up, v * size * 1.25);
      ray.set(o, dir); ray.far = 1.1; const h = ray.intersectObjects(meshes, false)[0]; // the light model is met, whichever is drawn
      points.push(h && Math.abs(h.distance - 0.6) < 0.22 ? h.point.addScaledVector(dir, -0.006) : o.addScaledVector(dir, 0.6 - half)); uv.push(i / n, j / n);
    }
    for (let i = 0; i < n; i++) for (let j = 0; j < n; j++) { const k = i * (n + 1) + j; index.push(k, k + n + 1, k + 1, k + 1, k + n + 1, k + n + 2); }
    const g = new T.BufferGeometry().setFromPoints(points); g.setAttribute('uv', new T.Float32BufferAttribute(uv, 2)); g.setIndex(index); g.computeVertexNormals();
    patch ||= new T.MeshStandardMaterial(lie({ map: blot(2.7, 48, r => [DRY, 0.95 - 0.35 * r], 0.3), roughness: 0.55, side: T.DoubleSide, polygonOffsetFactor: -14, polygonOffsetUnits: -40 }));
    const m = new T.Mesh(g, patch); m.name = 'stain'; m.renderOrder = 8; m.frustumCulled = false; this.scene.add(m); bone.attach(m); m.visible = stains;
    m.userData.wearer = a; this.worn.add(m); (a.stains ||= []).push(m);
    if (a.stains.length > 4) { this.removeStain(a.stains[0]); }
    return m;
  }
  /** Somebody was hit by a projectile. */
  wound(a, m, way, at, body) {
    if (a?.object) this.stain(a, way, at);
    for (let i = 0; i < 6; i++) { // a few drops behind and below
      const r = mixed(m.t, i, 1), far = 0.15 + 0.8 * r * r, off = (mixed(m.t, i, 2) - 0.5) * 0.5;
      this.drops.push({ wait: 0.2 + 0.25 * r, x: body.x + way.x * far - way.z * off, z: body.z + way.z * far + way.x * off, size: 0.018 + 0.05 * mixed(m.t, i, 3), turn: 6 * r, stretch: 1 + r });
    }
  }
  /** While somebody who was wounded lies there, the stain below them grows to a size that depends on how badly they are hurt. */
  bleed(key, a, p, dt) {
    if (!a.low || !a.hurtAt || !(dt > 0)) return;
    let o = this.pools.find(o => o.key === key && Math.hypot(o.x - a.x, o.z - a.z) < 0.8);
    if (!o) {
      const b = bonesOf(a)[boneOf(a.hurtAt)]; b ? P.setFromMatrixPosition(b.matrixWorld) : P.set(a.x, 0, a.z);
      o = { key, x: a.x, z: a.z, px: P.x, pz: P.z, size: 0, turn: 6 * mixed(P.x, P.z), slot: -1 }; this.pools.push(o); if (this.pools.length > 60) this.pools.shift();
    }
    const goal = 0.16 + 0.62 * (1 - (p.health ?? 0.6)); if (o.size > goal - 0.005) return;
    o.size += (goal - o.size) * Math.min(1, dt / 14); const at = this.spot(o.px, o.pz, o.size, o.turn, 1.25);
    if (o.slot < 0) { o.slot = this.floor.add(at); o.turnOf = this.floor.next; } else if (this.floor.next - o.turnOf < this.floor.most) this.floor.set(o.slot, at);
  }
  /** Where a shot met something solid. Returns whether there was anything. */
  hole(start, way, reach) {
    ray.set(start, way); ray.far = reach; const h = ray.intersectObjects(this.solids(), true).find(h => h.face && !h.object.material?.transparent);
    if (!h) return null;
    const n = h.face.normal.clone(); if (h.instanceId !== undefined) { h.object.getMatrixAt(h.instanceId, M); n.transformDirection(M); } n.transformDirection(h.object.matrixWorld); if (n.dot(way) > 0) n.negate();
    this.holes.add(M.compose(P.copy(h.point).addScaledVector(n, 0.006), Q.setFromUnitVectors(Z, n), S.setScalar(0.055 + 0.03 * mixed(h.point.x, h.point.y, h.point.z))));
    return { point: h.point.clone(), normal: n };
  }
  /** A spent case, thrown to the right of the barrel. */
  eject(at, way, seed) {
    const r = mixed(seed, 1), s = mixed(seed, 2), v = new T.Vector3(-way.z, 0, way.x).multiplyScalar(1.5 + r).addScaledVector(way, -0.4 + 0.5 * s); v.y = 1.4 + s;
    this.cases.push({ p: at.clone(), v, turn: new T.Vector3(r - 0.5, s, 0.5 - s).normalize(), a: 0, spin: 18 + 12 * r, slot: -1, hops: 0 });
  }
  frame(dt) {
    this.time += dt;
    for (let i = this.drops.length - 1; i >= 0; i--) { const d = this.drops[i]; if ((d.wait -= dt) > 0) continue; this.floor.add(this.spot(d.x, d.z, d.size, d.turn, d.stretch)); this.drops.splice(i, 1); }
    for (let i = this.cases.length - 1; i >= 0; i--) {
      const c = this.cases[i]; c.v.y -= 9.8 * dt; c.p.addScaledVector(c.v, dt); c.a += c.spin * dt; const low = this.ground(c.p.x, c.p.z) + 0.008;
      if (c.p.y < low) { c.p.y = low; c.v.set(c.v.x * 0.45, -c.v.y * 0.32, c.v.z * 0.45); c.spin *= 0.5; if (!c.hops++) this.sound('case', c.p.clone()); }
      const still = c.hops > 3 || c.v.length() < 0.12 && c.hops > 0; Q.setFromAxisAngle(c.turn, c.a); if (still) Q.setFromAxisAngle(up, c.a).multiply(q.setFromAxisAngle(Z, Math.PI / 2));
      M.compose(c.p, Q, S.setScalar(1)); if (c.slot < 0) c.slot = this.brass.add(M); else this.brass.set(c.slot, M);
      if (still) this.cases.splice(i, 1);
    }
    for (const o of this.worn) if (!o.userData.wearer.object.parent) { this.removeStain(o); } // they have left
  }
}
