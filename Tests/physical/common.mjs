// SPDX-License-Identifier: Apache-2.0
import { readFileSync } from 'node:fs';
import { loadPhysics, TICK } from '../../Tools/command_centre/static/physical/physics.js';
import { World } from '../../Tools/command_centre/static/physical/world.js';
import { Library } from '../../Tools/command_centre/static/physical/pose.js';

export { TICK };
export const root = new URL('../../', import.meta.url), J = await loadPhysics();
export const clips = JSON.parse(readFileSync(new URL('Tools/command_centre/static/physical/clips.json', root))), library = new Library(clips);
export const flat = { look: 'ground', x: 0, y: -0.5, z: 0, hx: 100, hy: 0.5, hz: 100 };
/** A flat, empty scene with whatever a test adds to it. */
export const scene = (more = {}) => ({ name: 'test', seats: [], switches: [], stations: [], crates: [], vehicles: [], people: [], circuit: [], points: [], course: [], ring: null, ...more, solids: [flat, ...(more.solids || [])] });
export const world = (more, seed = 1) => new World(J, scene(more), seed);
export const person = (w, x = 0, z = 0, yaw = 0, more = {}) => w.characters.get(w.join({ model: 'civilian_a', x, y: 0.02, z, yaw, ...more }));
/** Run for some seconds while holding one intent. Presses are only made in the first tick. Returns every event. */
export function run(w, seconds, intents = {}, each = () => {}) {
  const events = [], n = Math.round(seconds / TICK), press = ['jump', 'dodge', 'strike', 'shove', 'pulse', 'interact', 'use'];
  for (let k = 0; k < n; k++) {
    for (const [id, i] of Object.entries(intents)) w.control(+id, k ? Object.fromEntries(Object.entries(i).filter(([key]) => !press.includes(key))) : i);
    w.tick(); events.push(...w.events); if (each(k) === true) break;
  }
  return events;
}
