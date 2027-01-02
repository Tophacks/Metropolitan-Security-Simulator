// SPDX-License-Identifier: Apache-2.0
// The authoritative state of one person and the rules that change it. A player and an autonomous character are the same class, driven by
// the same `Intent`: nothing here can tell them apart. No rendering, no wall clock, no input devices.
import { TICK, GRAVITY } from './physics.js';
import * as H from './health.js';
import { begin, advance, harm, POISE } from './combat.js';
import { perform, seatPose } from './interactions.js';

/** What a controller may ask for. Directions are world space; `use` names one interaction, `interact` takes the best one on offer. */
export const NOTHING = Object.freeze({ mx: 0, mz: 0, gait: 'walk', crouch: false, guard: false, face: null, throttle: 0, steer: 0, brake: 0, jump: false, dodge: false, strike: false, shove: false, pulse: false, interact: false, use: null });
export const EDGES = ['jump', 'dodge', 'strike', 'shove', 'pulse', 'interact', 'use']; // happen once per press; the rest are held
const GAITS = { walk: 1.45, run: 3.6, sprint: 6.3 }, CROUCH = 1.1, JUMP = 4.4, ROLL = { ticks: 42, speed: 4.6, from: 5, to: 27, stamina: 18 };
export const TIMES = { enter: 40, exit: 34, rise: 96, treat: 180, talk: 150, stagger: 36, land: 22, dodge: ROLL.ticks };
const number = (x, lo, hi) => (Number.isFinite(x) ? Math.max(lo, Math.min(hi, x)) : 0);
/** Controllers are not trusted: anything out of range is brought back into it. */
export function clean(i = {}) {
  let mx = number(i.mx, -1, 1), mz = number(i.mz, -1, 1); const n = Math.hypot(mx, mz); if (n > 1) mx /= n, mz /= n;
  return { mx, mz, gait: i.gait in GAITS ? i.gait : 'walk', crouch: !!i.crouch, guard: !!i.guard, face: Number.isFinite(i.face) ? i.face : null, throttle: number(i.throttle, -1, 1), steer: number(i.steer, -1, 1), brake: number(i.brake, 0, 1),
    jump: !!i.jump, dodge: !!i.dodge, strike: !!i.strike, shove: !!i.shove, pulse: !!i.pulse, interact: !!i.interact, use: typeof i.use === 'string' ? i.use : null };
}
export const angle = d => { d = (d + Math.PI) % (2 * Math.PI); return (d < 0 ? d + 2 * Math.PI : d) - Math.PI; };
const toward = (a, b, step) => { const d = angle(b - a); return Math.abs(d) <= step ? b : angle(a + Math.sign(d) * step); };
const ease = t => t * t * (3 - 2 * t);

export class Character {
  constructor(world, id, { model, x, y = 0, z, yaw = 0, role = 'player' }) {
    this.id = id; this.model = model; this.role = role; this.home = { x, y, z, yaw };
    this.capsule = world.physics.addCapsule(x, y, z);
    this.x = x; this.y = y; this.z = z; this.yaw = yaw; this.vx = this.vy = this.vz = 0;
    this.mode = 'move'; this.modeT = 0; this.stance = 'stand'; this.guarding = false; this.airborne = 0; this.landed = 99; this.impact = 0; this.jumpWish = this.dodgeWish = 0;
    this.action = null; this.actionT = 0; this.pulseReady = 0; this.stamina = 100; this.winded = false; this.poise = POISE; this.poiseRest = 0;
    this.health = H.healthy(); this.anchor = null; this.goal = null; this.from = null; this.threat = null; this.threatTicks = 0; this.knocks = 0; this.push = [0, 0, 0];
  }
  set(mode) { this.mode = mode; this.modeT = 0; }
  get onFoot() { return this.mode === 'move' || this.mode === 'dodge' || this.mode === 'approach'; }
  untouchable() { return this.mode === 'down' || this.mode === 'rise' || !this.capsule.active || (this.mode === 'dodge' && this.modeT >= ROLL.from && this.modeT <= ROLL.to); }

  step(world, intent) {
    this.modeT++; this.landed++;
    if (this.pulseReady > 0) this.pulseReady--;
    if (this.threatTicks > 0 && --this.threatTicks === 0) this.threat = null;
    if (this.poiseRest > 0) this.poiseRest--; else this.poise = Math.min(POISE, this.poise + 22 * TICK);
    if (H.rest(this.health, TICK, this.mode === 'seated')) world.emit('second_wind', { id: this.id });
    if (!(this.mode === 'move' && intent.gait === 'sprint')) this.stamina = Math.min(100, this.stamina + (this.guarding ? 6 : 15) * TICK);
    if (this.stamina > 25) this.winded = false;
    this[this.mode](world, intent);
    if (this.y < (world.scene.floor ?? -25)) { this.capsule.place(this.home.x, this.home.y + 0.5, this.home.z); this.take(); this.vy = 0; world.emit('returned', { id: this.id }); }
  }
  take() { const c = this.capsule; this.x = c.x; this.y = c.y; this.z = c.z; }

  // --- on foot --------------------------------------------------------------------------------------------------------------------------
  move(world, i) {
    const e = H.effects(this.health), moving = Math.hypot(i.mx, i.mz) > 0.05;
    this.guarding = i.guard && !this.action && this.capsule.grounded;
    if (i.crouch !== (this.stance === 'crouch') && this.capsule.setHeight(i.crouch ? 'crouch' : 'stand')) this.stance = i.crouch ? 'crouch' : 'stand';
    if (i.interact || i.use) { if (perform(world, this, i.use)) return; }
    if (this.stance === 'stand') for (const m of ['strike', 'shove', 'pulse']) if (i[m] && begin(this, m)) break;
    this.dodgeWish = i.dodge ? 10 : Math.max(0, this.dodgeWish - 1); // a press just before landing still counts
    if (this.dodgeWish > 0 && this.capsule.grounded && this.stamina >= ROLL.stamina && !this.action) {
      const a = moving ? Math.atan2(-i.mz, i.mx) : this.yaw; this.stamina -= ROLL.stamina; this.dodgeWish = 0; this.yaw = a; this.guarding = false; this.capsule.setHeight('crouch'); this.set('dodge'); return;
    }
    this.jumpWish = i.jump ? 8 : Math.max(0, this.jumpWish - 1);
    let speed = this.stance === 'crouch' ? CROUCH : GAITS[i.gait];
    if (i.gait === 'sprint' && moving && this.stance === 'stand') { if (!e.sprint || this.winded || this.guarding) speed = GAITS.run; else { this.stamina -= 11 * TICK; if (this.stamina <= 0) this.stamina = 0, this.winded = true; } }
    if (this.guarding || this.action) speed = Math.min(speed, 1.1);
    this.locomote(world, i.mx, i.mz, speed * e.speed, i.face, this.jumpWish > 0 && this.stance === 'stand' && this.stamina >= 6);
    advance(world, this);
  }
  locomote(world, mx, mz, speed, face, jump) {
    const c = this.capsule, k = (c.grounded ? 16 : 3.5) * TICK, wx = mx * speed, wz = mz * speed, dx = wx - this.vx, dz = wz - this.vz, d = Math.hypot(dx, dz);
    if (d > k) this.vx += dx / d * k, this.vz += dz / d * k; else this.vx = wx, this.vz = wz;
    if (c.grounded) { this.vy = 0; this.airborne = 0; } else { this.vy -= GRAVITY * TICK; this.airborne++; }
    if (jump && this.airborne < 7) { this.vy = JUMP; this.airborne = 7; this.jumpWish = 0; this.stamina -= 6; world.emit('jump', { id: this.id }); }
    const want = face ?? (Math.hypot(mx, mz) > 0.05 ? Math.atan2(-mz, mx) : null);
    if (want !== null) this.yaw = toward(this.yaw, want, (c.grounded ? 11 : 3) * TICK);
    this.fly(world);
  }
  /** Hand the velocity to the collision body and deal with walls and landings. */
  fly(world) {
    const c = this.capsule, falling = this.vy, was = c.grounded;
    c.move(this.vx, this.vy, this.vz); this.take();
    // Walls take away speed, so that running into one looks and feels like stopping. Slopes and glancing contacts are left alone.
    const v = Math.hypot(this.vx, this.vz); if (v > 0.5 && (c.vx * this.vx + c.vz * this.vz) / v < 0.6 * v) this.vx = c.vx, this.vz = c.vz;
    if (this.vy > 0 && c.vy < 0.2 * this.vy) this.vy = Math.min(0, c.vy);
    if (c.grounded && !was && falling < -1) {
      this.landed = 0; this.impact = -falling; const s = H.severity(7.2, 9, -falling);
      if (s > 0) harm(world, this, { amount: 100 * s, zone: 'legs', cause: 'fall', floor: s > 0.18, dx: Math.cos(this.yaw), dz: -Math.sin(this.yaw), push: 1 });
    }
  }
  dodge(world) {
    const t = this.modeT / ROLL.ticks, v = ROLL.speed * (1 - 0.55 * t * t);
    this.vx = Math.cos(this.yaw) * v; this.vz = -Math.sin(this.yaw) * v; this.vy = this.capsule.grounded ? 0 : this.vy - GRAVITY * TICK; this.fly(world);
    if (this.mode === 'dodge' && this.modeT >= ROLL.ticks) { this.stance = this.capsule.setHeight('stand') ? 'stand' : 'crouch'; this.set('move'); }
  }

  // --- being hit ------------------------------------------------------------------------------------------------------------------------
  stagger(x, z) { if (this.mode === 'move' || this.mode === 'treat' || this.mode === 'talk' || this.mode === 'approach') { this.action = null; this.guarding = false; this.release(); this.vx += x; this.vz += z; this.set('reel'); } }
  reel(world) { this.vx *= 0.93; this.vz *= 0.93; this.vy = this.capsule.grounded ? 0 : this.vy - GRAVITY * TICK; this.fly(world); if (this.mode === 'reel' && this.modeT >= TIMES.stagger) this.set('move'); }
  /** Lose footing. Limbs are left to the viewer's own ragdoll; here a low capsule slides until it comes to rest. */
  knock(world, x, y, z) {
    if (!this.capsule.active) return; // held by a seat
    this.release(); this.action = null; this.guarding = false; this.vx = this.vx * 0.5 + x; this.vy = Math.max(this.vy, y); this.vz = this.vz * 0.5 + z; this.push = [this.vx, this.vy, this.vz]; this.knocks++;
    this.capsule.setHeight('low'); this.stance = 'crouch'; this.set('down'); world.emit('down', { id: this.id, out: H.down(this.health) });
  }
  down(world) {
    const slide = this.capsule.grounded ? 0.94 : 0.995; this.vx *= slide; this.vz *= slide; this.vy = this.capsule.grounded && this.vy <= 0 ? 0 : this.vy - GRAVITY * TICK; this.fly(world);
    if (this.mode === 'down' && !H.down(this.health) && this.modeT > 100 && this.capsule.grounded && Math.hypot(this.vx, this.vz) < 0.3) { this.vx = this.vz = 0; this.poise = POISE; this.set('rise'); world.emit('rise', { id: this.id }); }
  }
  rise() {
    this.vx = this.vz = 0; this.capsule.move(0, this.capsule.grounded ? 0 : -2, 0); this.take();
    if (this.modeT >= TIMES.rise) { this.stance = this.capsule.setHeight('stand') ? 'stand' : this.capsule.setHeight('crouch') ? 'crouch' : this.stance; this.set('move'); }
  }

  // --- interactions: walk up, take the place, stay, leave --------------------------------------------------------------------------------
  /** goal: {x, z, yaw, then(world)} */
  approach(world, i) {
    const g = this.goal, dx = g.x - this.x, dz = g.z - this.z, d = Math.hypot(dx, dz);
    if ((this.modeT > 15 && Math.hypot(i.mx, i.mz) > 0.5 && this.role === 'player') || this.modeT > 200) { this.release(); this.set('move'); return; }
    if (d < 0.14) { this.vx = this.vz = 0; this.yaw = toward(this.yaw, g.yaw, 9 * TICK); this.locomote(world, 0, 0, 0, null, false); if (Math.abs(angle(this.yaw - g.yaw)) < 0.15) { const then = g.then; this.goal = null; then(); } } else this.locomote(world, dx / d, dz / d, Math.min(d > 1.2 ? 2.6 : 1.45, d * 6), null, false);
  }
  /** Give up any claim on a seat, vehicle or patient. */
  release() { const a = this.anchor; this.goal = null; if (a && a.claim === this.id) a.claim = null; this.anchor = null; }
  sit(anchor) { this.anchor = anchor; this.from = { x: this.x, y: this.y, z: this.z, yaw: this.yaw }; this.vx = this.vy = this.vz = 0; this.stance = 'stand'; this.capsule.setActive(false); this.set('enter'); }
  follow(world, t) {
    const s = seatPose(world, this.anchor), f = this.from, k = ease(t);
    this.x = f.x + (s.x - f.x) * k; this.y = f.y + (s.y - f.y) * k; this.z = f.z + (s.z - f.z) * k; this.yaw = angle(f.yaw + angle(s.yaw - f.yaw) * k); this.vx = s.vx; this.vy = 0; this.vz = s.vz;
  }
  enter(world) { this.follow(world, this.modeT / TIMES.enter); if (this.modeT >= TIMES.enter) { this.set('seated'); world.emit('seated', { id: this.id, in: this.anchor.key }); } }
  seated(world, i) {
    this.follow(world, 1);
    const v = this.anchor.vehicle; if (v) v.controls = { throttle: i.throttle, steer: i.steer, brake: i.brake };
    if (this.modeT > 20 && (i.interact || i.use === 'leave' || H.down(this.health)) && !(v && v.speed > 2.5)) this.leave(world);
  }
  leave(world) {
    const spot = world.exitFor(this); if (!spot) return world.emit('blocked', { id: this.id });
    if (this.anchor.vehicle) this.anchor.vehicle.controls = { throttle: 0, steer: 0, brake: 1 };
    this.from = { x: this.x, y: this.y, z: this.z, yaw: this.yaw }; this.release(); this.goal = spot; this.set('exit');
  }
  exit(world) {
    const k = ease(this.modeT / TIMES.exit), f = this.from, g = this.goal; this.x = f.x + (g.x - f.x) * k; this.y = f.y + (g.y - f.y) * k; this.z = f.z + (g.z - f.z) * k; this.yaw = angle(f.yaw + angle(g.yaw - f.yaw) * k);
    if (this.modeT < TIMES.exit) return;
    this.capsule.setActive(true); this.capsule.place(g.x, g.y, g.z); this.take(); this.vx = this.vy = this.vz = 0; this.goal = this.from = null; this.set('move'); world.emit('left', { id: this.id });
    if (H.down(this.health)) this.knock(world, 0, 0, 0);
  }
  treat(world, i) {
    const p = this.anchor?.patient;
    this.capsule.move(0, this.capsule.grounded ? 0 : -2, 0); this.take();
    if (!p || p.mode !== 'down' || Math.hypot(p.x - this.x, p.z - this.z) > 2.2 || (this.modeT > 15 && Math.hypot(i.mx, i.mz) > 0.5 && this.role === 'player')) { this.release(); this.set('move'); return; }
    if (this.modeT >= TIMES.treat) { H.firstAid(p.health); world.emit('treated', { id: p.id, by: this.id }); this.release(); this.set('move'); }
  }
  talk(world, i) {
    const o = world.characters.get(this.goal?.with); this.capsule.move(0, this.capsule.grounded ? 0 : -2, 0); this.take();
    if (o) this.yaw = toward(this.yaw, Math.atan2(-(o.z - this.z), o.x - this.x), 6 * TICK);
    if (this.modeT >= TIMES.talk || (this.modeT > 15 && Math.hypot(i.mx, i.mz) > 0.5)) { this.goal = null; this.set('move'); }
  }

  /** Everything that decides the future, as plain data. */
  state() {
    const { id, x, y, z, yaw, vx, vy, vz, mode, modeT, stance, action, actionT, stamina, poise, health, airborne, pulseReady, winded, threat, knocks } = this;
    return [id, x, y, z, yaw, vx, vy, vz, mode, modeT, stance, action, actionT, stamina, poise, health.hp, ...H.ZONES.map(k => health.injury[k]), health.stable, airborne, pulseReady, winded, threat, knocks, this.anchor?.key ?? null];
  }
}
