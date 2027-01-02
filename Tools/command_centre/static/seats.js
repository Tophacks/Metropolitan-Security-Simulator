// SPDX-License-Identifier: Apache-2.0
// Getting into and out of vehicles. The simulation decides who does and when; this draws the second in between: beside the open door, then down
// onto the seat, or the other way round. Places are worked out from the vehicle as it stands.
const smooth = u => { u = Math.max(0, Math.min(1, u)); return u * u * (3 - 2 * u); }, mix = (a, b, t) => a + (b - a) * t;
const bend = (a, b, t) => a + (((b - a + Math.PI) % (2 * Math.PI) + 2 * Math.PI) % (2 * Math.PI) - Math.PI) * t;
export const TIME = { in: 1.5, out: 1.3 };

/** The seat of `car` {x, z, yaw, wide, floor, heavy} that is nearest to a place, and where one stands before it. */
export function seatOf(car, x, z) {
  const c = Math.cos(car.yaw), s = -Math.sin(car.yaw), dx = x - car.x, dz = z - car.z, f = dx * c + dz * s, side = -dx * s + dz * c < 0 ? -1 : 1;
  const ahead = car.heavy ? car.long * 0.30 : f > -0.1 ? 0.30 : -0.58, at = r => [car.x + c * ahead - s * r, car.z + s * ahead + c * r], y = car.heavy ? 0.65 : 0.14;
  return { seat: at(side * Math.min(0.44, car.wide * 0.24)), door: at(side * (car.wide / 2 + 0.32)), yaw: car.yaw, y };
}
/** Where somebody is `t` seconds after starting to get in from (x, z), how high, where they look and which clip they are in. */
export function getIn(way, from, t) {
  const walk = smooth(t / 0.6), down = smooth((t - 0.55) / 0.85);
  return { x: mix(mix(from.x, way.door[0], walk), way.seat[0], down), z: mix(mix(from.z, way.door[1], walk), way.seat[1], down), y: way.y * down, yaw: bend(from.yaw, way.yaw, walk), clip: t < 0.5 ? 'walk' : 'sit', done: t >= TIME.in };
}
/** The way out ends where the simulation has them at that moment. */
export function getOut(way, to, t) {
  const up = smooth(t / 0.75), away = smooth((t - 0.6) / 0.7);
  return { x: mix(mix(way.seat[0], way.door[0], up), to.x, away), z: mix(mix(way.seat[1], way.door[1], up), to.z, away), y: way.y * (1 - up), yaw: bend(way.yaw, to.yaw, away), clip: t < 0.22 ? 'sit' : away > 0.02 && Math.hypot(to.x - way.door[0], to.z - way.door[1]) > 0.35 ? 'walk' : 'idle', done: t >= TIME.out };
}
