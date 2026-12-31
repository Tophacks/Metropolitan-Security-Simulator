// SPDX-License-Identifier: Apache-2.0
// The combat observer: notices dangerous encounters anywhere in the city, says so, and decides which one the camera shows and from where.
// It only chooses among encounters that the simulation reports. The clock is slowed by the server, see `watched` in server.py.
import { BATTLE } from './battle.js';

const GRAVE = 2; // a standoff or two groups face to face; 3 when a weapon is out or they fight
const STAY = 9000, NEAR = 13000, ABOVE = 7000, LINGER = 12000; // milliseconds of real time

export class ActionWatch {
  constructor() { this.on = false; this.known = new Map(); this.current = null; this.since = 0; this.shot = 0; this.over = 0; }
  /** What is new since the last look and what has ended, each once. */
  receive(encounters) {
    const began = [], ended = [], now = new Map((encounters || []).filter(e => e.grave >= GRAVE).map(e => [e.id, e]));
    for (const [id, e] of now) { const was = this.known.get(id); if (!was) began.push(e); this.known.set(id, was && was.grave > e.grave ? { ...e, grave: was.grave } : e); }
    // Somebody who has given up, or whom officers hold by now, is still part of the same encounter.
    const still = new Set((encounters || []).map(e => e.id));
    for (const [id, e] of this.known) if (!still.has(id)) { this.known.delete(id); ended.push(e); }
    return { began, ended };
  }
  /** The encounter to show, or null to leave the picture as it is. Stays with one long enough to follow it, unless a graver one begins. */
  choose(encounters, time) {
    if (!this.on) return null;
    const all = [...(encounters || [])].filter(e => e.grave >= GRAVE || e.id === this.current?.id).sort((a, b) => b.grave - a.grave);
    const same = all.find(e => e.id === this.current?.id);
    if (!same && this.current && !this.over) this.over = time;
    if (!all.length || (!same && this.current && time - this.over < LINGER && all[0].grave < 3)) return null; // what is left behind is worth a look
    if (same && (time - this.since < STAY || all[0].grave <= same.grave)) { this.over = 0; return null; }
    this.current = all[0]; this.since = this.shot = time; this.over = 0;
    return this.current;
  }
  /** The picture changes between close and from above; indoors and on foot it stays. */
  view(mode, time, indoors) {
    if (!this.on || !this.current || this.over || (mode !== 'encounter' && mode !== 'tactical')) return mode;
    if (indoors || this.current.id <= BATTLE) return 'encounter'; // in a large fight the picture stays with the people
    if (time - this.shot < (mode === 'encounter' ? NEAR : ABOVE)) return mode;
    this.shot = time;
    return mode === 'encounter' ? 'tactical' : 'encounter';
  }
  stop() { this.on = false; this.current = null; this.over = 0; }
}

/** One line about an encounter, for the notice. */
export const headline = (e, districts) => `${e.words}${districts[e.district] ? ' in ' + districts[e.district].name : ''}`;

/** Who takes part, one line for each force: how many can go on, what they do, and what it has cost them. */
export const forceLines = forces => (forces || []).map(f => {
  const lost = [f.hurt && `${f.hurt} hurt`, f.left && `${f.left} gone`].filter(Boolean).join(', ');
  return { side: f.side, text: `${f.name}${f.kind === 'person' ? '' : ` (${f.strength})`}: ${f.doing}${lost ? ', ' + lost : ''}` };
});
