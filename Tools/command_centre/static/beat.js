// SPDX-License-Identifier: Apache-2.0
// The clock of the picture. The simulation reports whole seconds, at uneven moments. Following each report at once would make everything
// that moves run fast and slow once a second, so the clock runs on by itself and is only led gently to where it belongs.
const LEAD = 0.08; // so much faster or slower it may run to catch up
export class Beat {
  constructor() { this.reset(); }
  reset() { this.now = null; this.since = 0; this.gap = 0; }
  /** The next time to show: `lag` simulated seconds behind what has been reported on average. */
  next(at, now, lag, dt, speed) {
    if (now !== this.now) { if (this.now !== null && speed) this.gap += (Math.min(2, this.since) - this.gap) * (this.gap ? 0.2 : 1); this.now = now; this.since = 0; } else this.since += dt;
    const goal = now - lag + (Math.min(this.since, this.gap) - this.gap / 2) * speed, off = goal - at - dt * speed;
    if (!speed || Math.abs(off) > Math.max(1, 1.5 * lag)) return at + dt * speed + off * Math.min(1, dt * 1.5); // after a jump or a stall it has to hurry
    const most = LEAD * dt * speed; return at + dt * speed + Math.max(-most, Math.min(most, off * dt));
  }
}
