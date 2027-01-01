// SPDX-License-Identifier: Apache-2.0
// How a vehicle of the city stands on its wheels. The core says where it is and where it points; from that alone this works out how the body
// dips, rolls and bounces on its springs, and how far each wheel reaches down to the road. It is the spring that the training yard gives its
// vehicles and that Physics/VehicleDynamics.h uses for crashes, and it only changes the picture.

/** Wheelbase and track in metres, height of the centre of mass, springs in Hz, and the radius of a wheel. The first, third and fourth follow
 * `vehicleSpec` in Simulation/Institutions/Fleet.h; a test compares them. */
export const CHASSIS = {
  patrol_car: [2.95, 1.6, 0.55, 1.6], suv: [2.95, 1.64, 0.72, 1.4], fire_engine: [5.2, 2.1, 1.45, 1.0], city_bus: [6.1, 2.1, 1.25, 0.9], recovery_truck: [4.6, 2.0, 1.2, 1.1], armoured_response: [3.9, 2.0, 1.25, 1.1], ambulance: [3.8, 1.8, 0.95, 1.2],
  rescue_truck: [4.6, 2.1, 1.35, 1.0], command_vehicle: [3.9, 1.8, 1.0, 1.2], armoured_rescue: [3.9, 2.1, 1.3, 1.1], support_van: [3.8, 1.8, 0.95, 1.3], forensic_van: [3.8, 1.8, 0.9, 1.3], delivery_van: [3.8, 1.8, 0.9, 1.3], private_suv: [2.75, 1.64, 0.72, 1.4], hatchback: [2.6, 1.55, 0.54, 1.7], other: [2.75, 1.6, 0.55, 1.6],
};
/** As in the yard: share of critical damping, and metres by which a spring gives in or reaches out. */
export const DAMPING = 0.6, TRAVEL = 0.12;
const STEP = 1 / 60, clamp = (v, m) => Math.max(-m, Math.min(m, v)), turnOf = d => Math.atan2(Math.sin(d), Math.cos(d));

/** `pitch` lifts the nose and `roll` leans the body to its right, like rotations about z and x of an object that faces x.
 * @returns the state of a body at rest on wheels at [[x, z], ...], in the frame of the vehicle (x ahead, z to its right). */
export function chassis(kind, wheels) {
  const [base, track, high, spring] = CHASSIS[kind] || CHASSIS.other, xs = wheels.map(w => w[0]), zs = wheels.map(w => Math.abs(w[1]));
  const long = wheels.length ? Math.max(...xs) - Math.min(...xs) : base, wide = wheels.length ? 2 * Math.max(...zs) : track;
  return { w: 2 * Math.PI * spring, high, long: long > 1 ? long : base, wide: wide > 0.8 ? wide : track, wheels, middle: wheels.length ? (Math.max(...xs) + Math.min(...xs)) / 2 : 0, v: 0, yaw: null, ax: 0, az: 0, heave: 0, pitch: 0, roll: 0, dh: 0, dp: 0, dr: 0, drop: wheels.map(() => 0), steer: 0, owed: 0 };
}
/** Lean at which the springs hold a body against a steady push: `a` along or across it, `span` between the wheels. */
export const held = (a, high, span, w) => 4 * a * high / (span * span * w * w);
/**
 * Lets `dt` simulated seconds pass. `go` is the speed along the vehicle, `yaw` where it points, `bumps` how much higher than the plane through
 * all of them the road is under each wheel, `given` [pitch, roll] from the core while it throws the
 * vehicle about; there a dive and a lean to the left are positive.
 */
export function ride(c, dt, go, yaw, bumps = null, given = null) {
  if (c.yaw !== null && !(dt > 0)) return c; // time stands still, and so does everything
  if (c.yaw === null || dt <= 0 || dt > 0.5) { c.v = go; c.yaw = yaw; if (dt > 0.5 || c.yaw === null) Object.assign(c, { ax: 0, az: 0, heave: 0, pitch: 0, roll: 0, dh: 0, dp: 0, dr: 0 }); if (!(dt > 0)) return c; }
  else { // what is seen is a position, so the push is smoothed a little before the springs feel it
    const k = 1 - Math.exp(-dt * 9), along = clamp((go - c.v) / dt, 11), across = clamp(-go * turnOf(yaw - c.yaw) / dt, 9); c.ax += (along - c.ax) * k; c.az += (across - c.az) * k; c.v = go; c.yaw = yaw;
    if (Math.abs(go) > 0.5) c.steer += (clamp(Math.atan(-c.long * c.az / (go * go)), 0.56) - c.steer) * Math.min(1, dt * 8); // what the front wheels must do for this bend
  }
  const lift = bumps ? bumps.reduce((s, b) => s + b, 0) / (bumps.length || 1) : 0; let front = 0, right = 0;
  if (bumps) c.wheels.forEach(([x, z], i) => { front += bumps[i] * Math.sign(x - c.middle); right += bumps[i] * Math.sign(z); });
  const n = c.wheels.length || 1, pitch = held(c.ax, c.high, c.long, c.w) + front * 2 / n / c.long, roll = -held(c.az, c.high, c.wide, c.w) - right * 2 / n / c.wide;
  for (c.owed = Math.min(0.5, c.owed + dt); c.owed >= STEP; c.owed -= STEP) for (const [q, d, goal] of (given ? [['heave', 'dh', lift]] : [['heave', 'dh', lift], ['pitch', 'dp', pitch], ['roll', 'dr', roll]])) { c[d] += (c.w * c.w * (goal - c[q]) - 2 * DAMPING * c.w * c[d]) * STEP; c[q] += c[d] * STEP; }
  if (given) { const k = Math.min(1, dt * 12); c.pitch += (-given[0] - c.pitch) * k; c.roll += (-given[1] - c.roll) * k; c.dp = c.dr = 0; }
  c.heave = clamp(c.heave, TRAVEL);
  // The road does not move with the body: what the body does at a wheel, the spring there takes back, as far as it goes.
  c.wheels.forEach(([x, z], i) => { c.drop[i] = clamp((bumps?.[i] || 0) - c.heave - Math.sin(c.pitch) * (x - c.middle) + Math.sin(c.roll) * z, TRAVEL); });
  return c;
}
