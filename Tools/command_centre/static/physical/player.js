// SPDX-License-Identifier: Apache-2.0
// Keyboard and mouse for one person, and the camera behind them. Produces an Intent and nothing else.
import { angle } from './character.js';

export const KEYS = [['W A S D', 'move or drive'], ['Shift', 'sprint'], ['Z', 'walk or jog'], ['C', 'crouch'], ['Space', 'jump, or brake'], ['Q', 'dodge'], ['E', 'interact'], ['F or click', 'strike'], ['R', 'shove'], ['G', 'pulse'], ['X or right button', 'guard'], ['Mouse', 'look'], ['V', 'player or spectator']];
const PRESS = { Space: 'jump', KeyQ: 'dodge', KeyE: 'interact', KeyF: 'strike', KeyR: 'shove', KeyG: 'pulse' };

export class Player {
  constructor(canvas) {
    this.canvas = canvas; this.held = new Set(); this.pressed = new Set(); this.yaw = 0; this.pitch = -0.18; this.crouch = false; this.walk = false; this.guard = false; this.active = false; this.drag = false; this.boom = 3.4; this.focus = null; this.off = new AbortController(); const on = (t, n, f) => t.addEventListener(n, f, { signal: this.off.signal });
    on(window, 'keydown', e => { if (!this.active || /INPUT|SELECT|TEXTAREA/.test(e.target.tagName) || e.ctrlKey || e.metaKey) return; if (e.code === 'Space' || e.code.startsWith('Arrow')) e.preventDefault(); if (e.repeat) return; this.held.add(e.code); if (PRESS[e.code]) this.pressed.add(PRESS[e.code]); if (e.code === 'KeyC') this.crouch = !this.crouch; if (e.code === 'KeyZ') this.walk = !this.walk; });
    on(window, 'keyup', e => this.held.delete(e.code)); on(window, 'blur', () => { this.held.clear(); this.guard = false; });
    on(canvas, 'pointerdown', e => { if (!this.active) return; const locked = document.pointerLockElement === canvas; if (e.button === 2) this.guard = true; else if (locked) this.pressed.add('strike'); else { this.drag = true; if (e.isTrusted && e.pointerType === 'mouse') canvas.requestPointerLock?.()?.catch?.(() => {}); } });
    on(window, 'pointerup', e => { if (e.button === 2) this.guard = false; this.drag = false; }); on(canvas, 'contextmenu', e => { if (this.active) e.preventDefault(); });
    on(canvas, 'pointermove', e => { if (this.active && (this.drag || document.pointerLockElement === canvas)) this.yaw = angle(this.yaw - e.movementX * 0.0032), this.pitch = Math.max(-1.1, Math.min(0.6, this.pitch - e.movementY * 0.0026)); });
    on(canvas, 'wheel', e => { if (this.active) this.boom = Math.max(1.6, Math.min(9, this.boom * Math.exp(e.deltaY * 0.001))); }, { passive: true });
  }
  start(yaw) { this.active = true; this.yaw = yaw; this.focus = null; this.crouch = false; this.held.clear(); this.pressed.clear(); }
  stop() { this.active = false; this.guard = false; this.held.clear(); if (document.pointerLockElement === this.canvas) document.exitPointerLock(); }
  /** What the person at the keyboard asks for. Presses are reported once. */
  intent(driving) {
    const h = k => +this.held.has(k), f = Math.min(1, h('KeyW') + h('ArrowUp')) - Math.min(1, h('KeyS') + h('ArrowDown')), r = Math.min(1, h('KeyD') + h('ArrowRight')) - Math.min(1, h('KeyA') + h('ArrowLeft')), n = Math.hypot(f, r) || 1, c = Math.cos(this.yaw), s = Math.sin(this.yaw), p = this.pressed;
    const i = { mx: (c * f + s * r) / n, mz: (-s * f + c * r) / n, gait: h('ShiftLeft') || h('ShiftRight') ? 'sprint' : this.walk ? 'walk' : 'run', crouch: this.crouch, guard: this.guard || !!h('KeyX'), face: null };
    for (const k of ['jump', 'dodge', 'interact', 'strike', 'shove', 'pulse']) i[k] = p.has(k);
    if (i.jump || i.dodge) this.crouch = i.crouch = false; if (i.guard || i.strike || i.shove || i.pulse) i.face = this.yaw; if (driving) i.throttle = f, i.steer = r, i.brake = h('Space'); p.clear(); return i;
  }
  /** Camera on a boom behind the shoulder; it moves in when a wall is in the way. @param clear distance to static geometry along a ray */
  camera(camera, at, dt, driving, clear, drivingYaw = 0) {
    const height = driving ? 1.7 : at.low ? 0.8 : 1.45, want = [at.x, at.y + height, at.z]; if (!this.focus || Math.hypot(want[0] - this.focus[0], want[2] - this.focus[2]) > 6) this.focus = want; const k = 1 - Math.exp(-dt * 16); this.focus = this.focus.map((x, i) => x + (want[i] - x) * k);
    if (driving && !this.drag && document.pointerLockElement !== this.canvas) this.yaw = angle(this.yaw + angle(drivingYaw - this.yaw) * Math.min(1, dt * 2.5));
    const c = Math.cos(this.pitch), dx = -Math.cos(this.yaw) * c, dy = -Math.sin(this.pitch), dz = Math.sin(this.yaw) * c, side = driving ? 0 : 0.38, [fx, fy, fz] = [this.focus[0] + Math.sin(this.yaw) * side, this.focus[1], this.focus[2] + Math.cos(this.yaw) * side], reach = driving ? this.boom + 3.6 : this.boom, d = Math.max(0.5, Math.min(reach, clear(fx, fy, fz, dx, dy, dz, reach + 0.25) - 0.25));
    camera.position.set(fx + dx * d, Math.max(at.y + 0.25, fy + dy * d), fz + dz * d); camera.lookAt(fx, fy, fz);
  }
  free() { this.stop(); this.off.abort(); }
}
