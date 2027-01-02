// SPDX-License-Identifier: Apache-2.0
// Recorded movements that the player has brought along (Tools/command_centre/clips.py, Documentation/ANIMATION.md). They take the
// place of the movements of the same name in every model of a person; the game keeps its own for everything else. Nothing here
// reaches the simulation.

/** One model's movement with the recorded turns in it. `stand`: where its hips are at rest. Bones that were not recorded keep their own, over the new length. */
export function dress(clip, own, stand) {
  const Clip = clip.constructor, frames = own.lift.length, times = Float32Array.from({ length: frames }, (_, i) => own.seconds * i / (frames - 1));
  const stretch = own.seconds / (clip.duration || own.seconds);
  const tracks = clip.tracks.map(t => {
    const [, bone, what] = /^(.*)\.(\w+)$/.exec(t.name) || [], Track = t.constructor;
    if (what === 'quaternion' && own.bones[bone]) return new Track(t.name, times, Float32Array.from(own.bones[bone]));
    if (what === 'position' && bone === 'pelvis') { // where the hips are at rest, and how far they rise and sink
      const rest = stand || [0, 1, 2].map(k => t.values[k]), up = rest.reduce((a, v, k) => Math.abs(v) > Math.abs(rest[a]) ? k : a, 0);
      const values = new Float32Array(3 * frames);
      for (let i = 0; i < frames; i++) for (let k = 0; k < 3; k++) values[3 * i + k] = rest[k] + (k === up ? own.lift[i] : 0);
      return new Track(t.name, times, values);
    }
    return new Track(t.name, Float32Array.from(t.times, v => v * stretch), Float32Array.from(t.values));
  });
  return new Clip(clip.name, own.seconds, tracks);
}
/** What the server has, or nothing. A file that makes no sense is left aside as a whole. */
export function checked(data) {
  if (data?.version !== 1 || typeof data.clips !== 'object') return null;
  const clips = Object.entries(data.clips).filter(([, c]) => c.seconds > 0 && c.lift?.length > 1 && c.lift.every(Number.isFinite) && Object.values(c.bones || {}).every(b => b.length === 4 * c.lift.length && b.every(Number.isFinite)));
  return clips.length ? new Map(clips) : null;
}
export class Clips {
  /** `speed`: how fast the game's own walk and run get along; a recording brings its own. */
  constructor(speed) { this.speed = speed; this.ready = fetch('/clips.json').then(r => r.ok ? r.json() : null).then(checked).catch(() => null).then(own => { this.own = own; for (const k of ['walk', 'run']) if (own?.get(k)?.speed > 0.4) speed[k] = own.get(k).speed; return own; }); }
  async wear(g) { const own = await this.ready; if (!own) return g; const stand = g.scene.getObjectByName('pelvis')?.position.toArray(); g.animations = g.animations.map(c => own.has(c.name) ? dress(c, own.get(c.name), stand) : c); return g; }
}
