// SPDX-License-Identifier: Apache-2.0
// Sounds of an encounter, made from noise and tones when they are needed. There are no recordings. A shot is a crack, a body that depends on the
// weapon and the answer of the street or the room; distance takes away level and high tones and lets the sound come late.
const SHOTS = { // how loud, body in Hz, seconds of the body, share of the crack
  service_pistol: [0.95, 330, 0.16, 0.9], patrol_rifle: [1.25, 210, 0.24, 1.3], tactical_carbine: [1.15, 240, 0.21, 1.2], precision_rifle: [1.35, 150, 0.34, 1.35], shotgun: [1.3, 120, 0.34, 0.8], less_lethal_launcher: [0.7, 95, 0.20, 0.25],
};
export const SPEED = 343;
/** Which kind of shot a tool makes, or null. Whatever a resident fires with sounds like a pistol. */
export const shotOf = tool => SHOTS[tool] ? tool : tool === 'distant' ? 'service_pistol' : /(pistol|rifle|carbine|shotgun|launcher)/.exec(tool || '')?.[1] ? Object.keys(SHOTS).find(k => k.includes(/(pistol|rifle|carbine|shotgun|launcher)/.exec(tool)[1])) : null;
/** What distance does: level, the highest tone that is left in Hz, and seconds until it arrives. */
export const heard = d => ({ level: Math.min(1, 9 / (9 + d)), top: Math.max(900, 16000 / (1 + d / 45)), late: d / SPEED });

export class Sounds {
  constructor(context) {
    const a = this.a = context; this.out = a.createDynamicsCompressor(); const gain = a.createGain(); gain.gain.value = 2.2; this.out.threshold.value = -14; this.out.ratio.value = 8; this.out.attack.value = 0.001; this.out.release.value = 0.2;
    this.out.connect(gain).connect(a.destination); this.noise = this.fill(2, () => 1); this.rooms = {};
    // The answer of a street comes back from the houses after a while; that of a room at once, and it is short.
    for (const [name, long, first, fade] of [['street', 1.7, 0.06, 3.2], ['room', 0.55, 0.004, 8]]) {
      const c = a.createConvolver(); c.buffer = this.fill(long, t => (t < first ? 0 : Math.exp(-(t - first) * fade) * (0.55 + 0.45 * Math.cos(t * (name === 'street' ? 21 : 60)) ** 2)), 2); const g = a.createGain(); g.gain.value = name === 'street' ? 0.5 : 0.9; c.connect(g).connect(this.out); this.rooms[name] = c;
    }
  }
  fill(seconds, shape, channels = 1) { const n = Math.ceil(this.a.sampleRate * seconds), b = this.a.createBuffer(channels, n, this.a.sampleRate); for (let c = 0; c < channels; c++) { const x = b.getChannelData(c); for (let i = 0; i < n; i++) x[i] = (Math.random() * 2 - 1) * shape(i / this.a.sampleRate); } return b; }
  /** One place in the picture: returns the makers of noise and tones for it. */
  at(d, pan, inside) {
    const a = this.a, h = heard(d), v = a.createGain(), low = a.createBiquadFilter(), p = a.createStereoPanner(), t0 = a.currentTime + Math.min(1.5, h.late); v.gain.value = h.level; low.type = 'lowpass'; low.frequency.value = h.top; p.pan.value = Math.max(-0.9, Math.min(0.9, pan));
    v.connect(low).connect(p).connect(this.out); const echo = a.createGain(); echo.gain.value = 0; low.connect(echo).connect(this.rooms[inside ? 'room' : 'street']);
    const swell = (t, long, level) => { const g = a.createGain(); g.gain.setValueAtTime(0.0001, t); g.gain.exponentialRampToValueAtTime(level, t + 0.0015); g.gain.exponentialRampToValueAtTime(0.0001, t + long); g.connect(v); return g; };
    return {
      echo: k => { echo.gain.value = k; },
      noise: (start, long, type, hz, q, level) => { const n = a.createBufferSource(), f = a.createBiquadFilter(), t = t0 + start; n.buffer = this.noise; n.loop = true; f.type = type; f.frequency.value = hz; f.Q.value = q; n.connect(f).connect(swell(t, long, level)); n.start(t, Math.random()); n.stop(t + long + 0.02); },
      tone: (start, long, hz, end, level, type = 'sine') => { const o = a.createOscillator(), t = t0 + start; o.type = type; o.frequency.setValueAtTime(hz, t); o.frequency.exponentialRampToValueAtTime(end, t + long); o.connect(swell(t, long, level)); o.start(t); o.stop(t + long + 0.02); },
    };
  }
  play(tool, d, pan, inside = false) {
    const s = this.at(d, pan, inside), shot = shotOf(tool), vary = 0.94 + 0.12 * Math.random();
    if (shot) {
      const [loud, body, long, crack] = SHOTS[shot]; s.echo(0.8);
      s.noise(0, 0.018, 'highpass', 2600 * vary, 0.5, 1.5 * loud * crack); s.noise(0, long, 'lowpass', body * 5 * vary, 0.6, 1.6 * loud); s.tone(0, long * 0.8, body * vary, 42, 1.3 * loud);
      s.noise(0.02, long * 2.2, 'bandpass', body * 2.2, 0.4, 0.5 * loud); if (shot === 'shotgun') { s.noise(0.42, 0.05, 'bandpass', 1500, 2, 0.12); s.noise(0.55, 0.05, 'bandpass', 2100, 2, 0.12); }
      return;
    }
    const make = {
      holster: () => { s.noise(0, 0.07, 'bandpass', 1500, 1.2, 0.25); s.noise(0.05, 0.03, 'bandpass', 3200, 3, 0.12); },
      reload: () => { for (const [t, hz, l] of [[0, 2300, 0.3], [0.9, 1500, 0.35], [1.0, 2900, 0.25], [1.4, 2100, 0.4], [1.47, 3300, 0.3]]) s.noise(t, 0.045, 'bandpass', hz * vary, 4, l); },
      conducted_energy_device: () => { s.noise(0, 0.05, 'highpass', 1800, 0.7, 0.8); for (let i = 0; i < 26; i++) s.noise(0.06 + i * 0.045, 0.014, 'bandpass', 3400, 2, 0.55); },
      irritant_spray: () => s.noise(0, 0.9, 'highpass', 4200, 0.7, 0.35),
      wall: () => { s.noise(0, 0.07, 'bandpass', 900 * vary, 0.5, 2.6); for (let i = 0; i < 5; i++) s.noise(0.08 + 0.07 * i * vary, 0.03, 'bandpass', 2600 + 400 * i, 2, 0.3); },
      metal: () => { s.noise(0, 0.03, 'highpass', 2500, 0.7, 0.7); for (const [hz, l] of [[620, 0.35], [1480, 0.25], [2730, 0.16]]) s.tone(0, 0.35, hz * vary, hz * 0.97 * vary, l); },
      ground: () => { s.noise(0, 0.09, 'lowpass', 700 * vary, 0.7, 2.6); s.noise(0.02, 0.14, 'bandpass', 1900, 0.6, 0.6); },
      flesh: () => { s.noise(0, 0.08, 'lowpass', 420, 0.8, 1.4); s.tone(0, 0.07, 120, 70, 0.6); },
      case: () => { for (const [t, hz] of [[0, 4200], [0.11, 4700], [0.17, 4400]]) { s.tone(t, 0.07, hz * vary, hz * vary, 0.07); } },
      body: () => { s.tone(0, 0.16, 95, 45, 1.0); s.noise(0, 0.14, 'lowpass', 380, 0.7, 0.8); s.noise(0.12, 0.12, 'bandpass', 900, 0.8, 0.12); },
    }[tool];
    if (make) make(); else { s.noise(0, 0.12, 'bandpass', 180, 1, 1.2); s.tone(0, 0.12, 95, 60, 0.7); }
  }
  close() { this.a.close(); }
}
