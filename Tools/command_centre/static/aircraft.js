// SPDX-License-Identifier: Apache-2.0
// Helicopters in the picture. Where one is, how it leans and how fast its rotor turns is what the core says (Physics/FlightDynamics.h);
// here it only gets turning blades, lamps and a sound.
import * as T from './vendor/three.min.js';

export const FLIES = new Set(['police_helicopter', 'rescue_helicopter']);
/** Radians in a second at full speed, as it looks best: a real one only flickers at 60 pictures a second. */
const MAIN = 27, TAIL = 61;

/** Lean between two snapshots of one second, without the jerk of a straight line at each of them. */
export const ease = (a, b, t) => a + (b - a) * t * t * (3 - 2 * t);

/** Finds the rotors of a model and gives the main one the blurred disc of blades that are too fast to see. */
export function rig(object) {
  const main = object.getObjectByName('rotor_main'), tail = object.getObjectByName('rotor_tail');
  let disc = null;
  if (main) {
    const size = new T.Box3().setFromObject(main).getSize(new T.Vector3()), r = Math.max(size.x, size.z) / 2;
    disc = new T.Mesh(new T.CircleGeometry(r, 40).rotateX(-Math.PI / 2), new T.MeshBasicMaterial({ color: 0x1c2024, transparent: true, opacity: 0, depthWrite: false, side: T.DoubleSide }));
    disc.name = 'rotor_disc'; disc.position.copy(main.position); disc.castShadow = false; main.parent.add(disc);
  }
  return { main, tail, disc, angle: 0, spin: 0 };
}

/** One picture: `p` the newer state, `q` the older one, `t` between them, `dt` simulated seconds since the last picture. */
export function pose(a, p, q, t, dt) {
  const f = a.flight, o = a.object, rotor = ease(q?.rotor ?? p.rotor ?? 0, p.rotor ?? 0, t);
  o.rotation.order = 'YZX';
  o.rotation.z = ease(q?.pitch ?? p.pitch ?? 0, p.pitch ?? 0, t);
  o.rotation.x = ease(q?.roll ?? p.roll ?? 0, p.roll ?? 0, t);
  f.spin = rotor; f.angle = (f.angle + dt * rotor * MAIN) % (2 * Math.PI);
  if (f.main) f.main.rotation.y = f.angle;
  if (f.tail) f.tail.rotation.z = (f.angle * TAIL / MAIN) % (2 * Math.PI);
  if (f.disc) { f.disc.material.opacity = 0.13 * Math.max(0, rotor - 0.3) / 0.7; f.disc.visible = rotor > 0.3; }
}

/** How loud a rotor is from `d` metres, 0 to 1, and how much of its high tones is left in Hz. */
export const heard = (d, rotor) => ({ level: rotor * rotor * Math.min(1, 45 / (45 + d)) * Math.max(0, 1 - d / 900), top: Math.max(260, 2600 / (1 + d / 160)) });

/** The sound of the nearest one: noise, cut into pieces by the blades, over a low hum. */
export class Rotors {
  constructor() { this.made = null; }
  frame(audio, flying, eye, on) {
    let best = null, near = 900;
    if (on) for (const a of flying) { const d = a.object.position.distanceTo(eye); if (a.flight.spin > 0.05 && d < near) { near = d; best = a; } }
    if (!this.made) { if (!audio || !best) return; this.made = this.make(audio); }
    const m = this.made, t = m.a.currentTime, h = best ? heard(near, best.flight.spin) : { level: 0, top: 400 };
    m.out.gain.setTargetAtTime(0.35 * h.level, t, 0.15); m.low.frequency.setTargetAtTime(h.top, t, 0.15);
    if (best) m.chop.frequency.setTargetAtTime(4 + 13 * best.flight.spin, t, 0.2);
  }
  make(a) {
    const buffer = a.createBuffer(1, 2 * a.sampleRate, a.sampleRate), data = buffer.getChannelData(0); for (let i = 0; i < data.length; i++) data[i] = Math.random() * 2 - 1;
    const noise = a.createBufferSource(), low = a.createBiquadFilter(), beat = a.createGain(), chop = a.createOscillator(), depth = a.createGain(), hum = a.createOscillator(), soft = a.createGain(), out = a.createGain();
    noise.buffer = buffer; noise.loop = true; low.type = 'lowpass'; beat.gain.value = 0.5; chop.type = 'sawtooth'; chop.frequency.value = 17; depth.gain.value = 0.45; hum.type = 'triangle'; hum.frequency.value = 62; soft.gain.value = 0.25; out.gain.value = 0;
    chop.connect(depth).connect(beat.gain); noise.connect(low).connect(beat).connect(out); hum.connect(soft).connect(out); out.connect(a.destination);
    for (const s of [noise, chop, hum]) s.start();
    return { a, low, chop, out };
  }
}
