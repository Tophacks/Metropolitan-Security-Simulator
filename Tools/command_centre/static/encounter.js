// SPDX-License-Identifier: Apache-2.0
// Encounters between officers and residents as the core records them, second by second. Every movement, effect and line of text made here
// answers one recorded moment; without a moment nothing happens. Marks and wounds are in wounds.js.
import * as T from './vendor/three.min.js';
import { words } from './encounter-words.js';
import { stow } from './grip.js';
import { Aftermath, fallOf, pierces, placeOf, struck } from './wounds.js';
import { shotOf } from './sounds.js';
export { words };

/** Clips for the one who acts and for the other, [clip, seconds]. `hit` and `miss` tell whether it reached them. */
export const ACTS = {
  call: { who: ['talk', 2.2] },
  attack_near: { who: ['strike', 0.6], hit: ['stagger', 0.6], miss: ['dodge', 0.7] },
  attack_distant: { who: ['aim', 1.4], hit: ['stagger', 0.6], miss: ['crouch', 1.6] },
  force_distant: { who: ['aim', 1.8], hit: ['stagger', 0.5], miss: ['dodge', 0.7] },
  force_device: { who: ['present', 1.8], hit: ['stagger', 0.6], miss: ['dodge', 0.7] },
  force_near: { who: ['strike', 0.6], hit: ['stagger', 0.6], miss: ['dodge', 0.7] },
  fall: { who: ['fall', 1.2] },
  grapple: { who: ['shove', 0.7], hit: ['stagger', 0.6], miss: ['shove', 0.7] },
  restrained: { who: ['work', 1.8] },
  cover: { who: ['crouch_walk', 1.3] },
  ask_help: { who: ['radio', 3] },
  team_here: { who: ['radio', 2] },
  team_moves: { who: ['shield', 2] },
  aid: { who: ['treat', 2] },
  draw: { who: ['ready', 1.2] },
  holster: { who: ['work', 0.8] },
  reload: { who: ['work', 3] },
  wounded: { who: ['stagger', 0.9] },
  order: { who: ['radio', 1.6] },
  meet: {},
};
/** Which entry of ACTS a moment belongs to. */
export function actOf(m) {
  if (m.kind === 'attack') return 'attack_' + (m.tool === 'distant' ? 'distant' : 'near');
  if (m.kind === 'force') return 'force_' + (/(pistol|rifle|carbine|shotgun|launcher)/.test(m.tool) ? 'distant' : /(device|spray)/.test(m.tool) ? 'device' : 'near');
  return m.kind;
}
let round = null;
/** A disc that fades toward its edge. */
function soft() {
  if (round) return round;
  const n = 32, d = new Uint8Array(n * n * 4).fill(255);
  for (let i = 0; i < n * n; i++) d[4 * i + 3] = 255 * Math.max(0, 1 - Math.hypot(i % n - 15.5, Math.floor(i / n) - 15.5) / 15.5) ** 1.5;
  round = new T.DataTexture(d, n, n); round.needsUpdate = true;
  return round;
}
const CHIP = new T.BoxGeometry(0.03, 0.03, 0.03);
const idOf = m => [m.t, m.contact, m.kind, m.who, m.target].join(':');

export class Encounters {
  /** `sound(tool, at)` makes a noise, `ground(x, z)` gives the height, `actors` holds the figures by "p:" + key. */
  constructor({ scene, actors, ground, sound = () => {}, onWords = () => {}, surface = () => 'ground', solids, inside = false }) {
    Object.assign(this, { scene, actors, ground, sound, onWords, surface, inside, waiting: [], done: new Set(), played: [], effects: [], pendingSounds: [], now: null, scale: 1 /* effects are drawn larger for a camera far above */ });
    this.marks = new Aftermath({ scene, ground, solids, sound: (tool, at) => this.sound(tool, at, inside) });
    this.flashLight = new T.PointLight(0xffd9a0, 0, 14); scene.add(this.flashLight);
  }
  /** Moments of a new reading. Each is played once, when the picture reaches its second. */
  receive(list, now) {
    if (this.now !== null && now < this.now) { // another save or a replay seek
      this.waiting = []; this.done.clear(); this.played = []; this.marks.clear();
      for (const f of this.effects) this.removeEffect(f);
      this.effects = []; this.pendingSounds = []; this.flashLight.intensity = 0;
      this.now = null; this.view = null;
    }
    const first = this.now === null; this.now = now;
    for (const m of list || []) {
      const id = idOf(m);
      if (this.done.has(id)) continue;
      this.done.add(id);
      if (first && now - m.t > 5) { this.tell(m); continue; }
      this.waiting.push(m);
    }
    if (this.done.size > 4000) this.done = new Set([...this.done].slice(-2000));
  }
  tell(m) { this.played.push(m); if (this.played.length > 60) this.played.shift(); this.onWords(m, words(m)); }
  figure(key) { return this.actors.get('p:' + key); }
  act(key, clip, why) { const a = clip && this.figure(key); if (a?.act?.[clip[0]] && !a.down && !(a.toppled && a.once)) a.once = { clip: clip[0], left: clip[1], fresh: true, why }; }
  play(m) {
    const act = ACTS[actOf(m)];
    if (act) { this.act(m.who, act.who, m.kind); this.act(m.target, m.effect ? act.hit : act.miss); }
    const kind = actOf(m), shooter = this.figure(m.who), victim = this.figure(m.target), a = shooter?.object.position, b = victim?.object.position;
    const from = new T.Vector3(a?.x ?? m.x, (a?.y ?? this.ground(m.x, m.y)) + 1.4, a?.z ?? m.y), to = new T.Vector3(b?.x ?? m.tx, (b?.y ?? this.ground(m.tx, m.ty)) + 1.2, b?.z ?? m.ty);
    if (kind.endsWith('_distant') || kind === 'force_device') {
      const way = to.clone().sub(from).normalize(); from.addScaledVector(way, 0.6);
      if (!m.effect) { to.set(m.tx, this.ground(m.tx, m.ty) + 0.9, m.ty); if (from.distanceTo(to) < 1) to.addScaledVector(way, 4); } // where the core says that it ended: a vehicle, a wall, the ground far behind
      way.copy(to).sub(from).normalize();
      const device = kind === 'force_device', shot = shotOf(m.tool) || 'service_pistol', colour = device ? 0x9fd0ff : 0xfff0c0;
      this.streak(from, to, colour, device ? 0.7 : 0.09, device);
      this.puff(from, colour, 0.12 * this.scale, device ? 2 : 6, 0.18);
      if (!device) this.puff(from, 0xb9b6ae, 0.09 * this.scale, 5, 0.9, 0.4); // what hangs in the air afterwards
      if (!device) { this.flashLight.position.copy(from); this.flashLight.intensity = 60 * this.scale; this.marks.eject(from.clone().addScaledVector(way, -0.35), way, m.t + m.who); }
      if (m.effect && victim) this.hit(m, victim, way, pierces(m), to);
      if (m.effect || device) this.puff(to, 0xe8e4da, 0.08, 4, 0.45, 0.3); else this.strike(to, way);
      this.sound(device ? /spray/.test(m.tool) ? 'irritant_spray' : 'conducted_energy_device' : shot, from, this.inside);
    } else if (act?.hit && kind !== 'grapple') { this.puff(to, 0xe8e4da, 0.1, 3, 0.35); this.sound('baton', to, this.inside); if (m.effect && victim) this.hit(m, victim, to.clone().sub(from).normalize(), false, to); }
    if (kind === 'reload') this.sound('reload', from, this.inside); else if (kind === 'draw' || kind === 'holster') this.sound('holster', from, this.inside);
    if (m.kind === 'fall') {
      if (shooter && !shooter.down) this.topple(shooter, m.who, m.t);
      const g = a || new T.Vector3(m.x, this.ground(m.x, m.y), m.y); this.puff(new T.Vector3(g.x, g.y + 0.1, g.z), 0xb8a98c, 0.3, 3, 0.9, 0.2); this.pendingSounds.push({ wait: 0.8, at: g.clone() });
    }
    if (m.kind === 'board') { const p = this.figure(m.who); if (p) p.boarding = { x: m.tx, z: m.ty }; }
    this.tell(m);
  }
  /** Somebody goes down. */
  topple(a, who, t) {
    const [clip, long, lies] = fallOf(a.lastHit && Math.abs(t - a.lastHit.when) < 20 ? a.lastHit : null, a.object.rotation.y, who);
    a.lies = lies; a.toppled = true; a.until = t + long + 4; a.once = { clip: a.act?.[clip] ? clip : 'fall', left: long, fresh: true, why: 'fall' };
  }
  /**
   * Whether somebody of whom the core says that they lie is shown lying. The state comes with a reading, the fall with its own second: until that second
   * they stand. Whoever is found lying without a recorded fall goes down first, unless they lay there when they came into view.
   * After a fall they stay down for a moment, whatever the reading says; the one that says that they lie may be on its way.
   */
  lying(who, a, lies) {
    if (!lies && a.toppled && this.view < a.until && !(a.v > 0.25)) return true;
    if (!lies) { a.down = false; a.upright = true; return false; }
    if (a.down) return true;
    if (this.waiting.some(m => m.kind === 'fall' && m.who === who && m.t - this.view < 5)) return false;
    if (a.upright && !a.toppled) this.topple(a, who, this.view ?? 0);
    return a.down = true;
  }
  /** Somebody is reached: the body gives way, and a projectile leaves a wound. */
  hit(m, a, way, hard, at) {
    const p = a.p, vest = !!(p?.officer || p?.uniform), place = placeOf(m, vest); struck(a, way, place, hard); a.lastHit = { x: way.x, z: way.z, hard, when: m.t };
    if (hard) { this.marks.wound(a, m, way, place, a.object.position); this.sound('flesh', at, this.inside); }
  }
  mesh(geo, colour, opacity) { const o = new T.Mesh(geo, new T.MeshBasicMaterial({ color: colour, transparent: true, opacity, depthWrite: false })); this.scene.add(o); return o; }
  puff(at, colour, size, grow, life, rise = 0) {
    const o = new T.Sprite(new T.SpriteMaterial({ map: soft(), color: colour, transparent: true, opacity: 0.8, depthWrite: false }));
    o.position.copy(at); this.scene.add(o); this.effects.push({ o, t: 0, life, grow, rise, size: size * 3 });
  }
  /** What a miss does to what stands there: sparks from metal, dust and chips from a wall, soil or a grey puff from the ground. */
  strike(at, way) {
    const what = this.surface(at.x, at.z), metal = what === 'metal', wall = what === 'wall', n = metal ? 7 : wall ? 6 : 4;
    if (!metal) { const h = this.marks.hole(at.clone().addScaledVector(way, -2.5), way, 6); if (h) { at = h.point; way = h.normal.clone().negate(); } }
    this.sound(metal ? 'metal' : wall ? 'wall' : 'ground', at, this.inside);
    this.puff(at, metal ? 0xffd9a0 : wall ? 0xc9bfae : 0x8f8674, metal ? 0.07 : 0.13, metal ? 3 : 6, metal ? 0.18 : 1.1, metal ? 0 : 0.45);
    for (let i = 0; i < n; i++) { // thrown back toward where it came from, and down
      const o = this.mesh(CHIP, metal ? 0xffc46a : wall ? 0xa99c88 : 0x6f6656, 0.95), turn = i * 2.4;
      o.position.copy(at); o.scale.setScalar((metal ? 0.6 : 1) * this.scale);
      const v = way.clone().multiplyScalar(-1.2).add(new T.Vector3(Math.cos(turn) * 1.3, 1.4 + 0.5 * (i % 3), Math.sin(turn) * 1.3));
      this.effects.push({ o, t: 0, life: metal ? 0.35 : 0.8, grow: 0, rise: 0, v, shared: true });
    }
  }
  streak(from, to, colour, life, crooked) {
    const n = crooked ? 9 : 1;
    for (let i = 0; i < n; i++) {
      const p = from.clone().lerp(to, i / n), q = from.clone().lerp(to, (i + 1) / n), off = k => 0.09 * Math.sin(k * 2.4);
      if (crooked) { p.y += off(i); q.y += off(i + 1); }
      const o = this.mesh(new T.CylinderGeometry(0.014 * this.scale, 0.014 * this.scale, p.distanceTo(q), 5), colour, 0.95);
      o.position.copy(p).add(q).multiplyScalar(0.5); o.quaternion.setFromUnitVectors(new T.Vector3(0, 1, 0), q.clone().sub(p).normalize());
      this.effects.push({ o, t: 0, life, grow: 0, rise: 0 });
    }
  }
  removeEffect(f) {
    this.scene.remove(f.o); if (!f.size && !f.shared) f.o.geometry.dispose(); f.o.material.dispose();
  }
  /** `view` is the simulated second the picture shows. */
  frame(view, dt) {
    if (view !== null) {
      this.view = view; this.waiting.sort((a, b) => a.t - b.t);
      while (this.waiting.length && this.waiting[0].t <= view) { const m = this.waiting.shift(); view - m.t < 20 ? this.play(m) : this.tell(m); }
    }
    for (let i = this.pendingSounds.length - 1; i >= 0; i--) {
      const s = this.pendingSounds[i]; if ((s.wait -= dt) > 0) continue;
      this.sound('body', s.at, this.inside); this.pendingSounds.splice(i, 1);
    }
    this.marks.frame(dt);
    this.flashLight.intensity = Math.max(0, this.flashLight.intensity - dt * 600);
    for (let i = this.effects.length - 1; i >= 0; i--) {
      const f = this.effects[i]; f.t += dt; const u = f.t / f.life;
      if (u >= 1) { this.removeEffect(f); this.effects.splice(i, 1); continue; }
      if (f.size) f.o.scale.setScalar(f.size * (1 + f.grow * u));
      if (f.v) { f.v.y -= 9.8 * dt; f.o.position.addScaledVector(f.v, dt); }
      f.o.material.opacity = (f.size ? 0.6 : 0.9) * (1 - u); f.o.position.y += f.rise * dt;
    }
  }
}
/** The clip that a moment asks for at present, if any. */
export function once(a, dt) {
  if (!a.once) return null;
  if (a.once.fresh) { a.once.fresh = false; a.playing = null; } // the same movement again starts from its beginning
  a.once.left -= dt;
  const clip = a.once.clip;
  if (a.once.left <= 0) a.once = null;
  return clip;
}

let load = null;
/** Where real models of what people hold come from: id -> promise of a scene. Without it, plain shapes are shown. */
export function modelsFrom(f) { load = f; }
const HELD = { phone: [[0.02, 0.14, 0.07], 0x16191d], bar: [[0.03, 0.46, 0.03], 0x4a4f55], sidearm: [[0.17, 0.05, 0.03], 0x24272b] };
/** What somebody has in the hand, as a camera would see it, and handcuffs behind the back. */
export function hold(a, p, clip = a.once?.clip) {
  stow(a, p, clip);
  const kind = p.doing === 'held' ? 'cuffs' : p.holds;
  if (a.holdsKind === kind) return;
  a.holds?.removeFromParent(); a.holds = null; a.holdsKind = kind;
  const hand = kind && a.object.getObjectByName('hand_r');
  if (!hand) return;
  const metal = new T.MeshStandardMaterial({ color: kind === 'cuffs' ? 0xc8cdd2 : HELD[kind]?.[1] ?? 0x333333, roughness: 0.4, metalness: 0.6 });
  a.holds = new T.Mesh(kind === 'cuffs' ? new T.TorusGeometry(0.045, 0.01, 6, 16) : new T.BoxGeometry(...(HELD[kind]?.[0] || HELD.phone[0])), metal);
  hand.updateWorldMatrix(true, false);
  const s = hand.getWorldScale(new T.Vector3()).x || 1; a.holds.scale.setScalar(1 / s); a.holds.position.y = 0.09 / s; a.holds.castShadow = true;
  hand.add(a.holds);
  const socket = kind === 'sidearm' && load && a.object.getObjectByName('SOCKET_hand_r');
  if (socket) load('sidearm_corvane_s9').then(o => { if (a.holdsKind !== kind) return; a.holds.removeFromParent(); a.holds = o; socket.add(o); }).catch(() => {});
}
