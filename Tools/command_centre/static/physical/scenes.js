// SPDX-License-Identifier: Apache-2.0
// Scenes are plain data: solid boxes, seats, vehicles, people and the paths they use. The training yard needs no simulation core and no
// asset build; `cityScene` turns the simulation's map into the same kind of data. `look` names a material and only matters to viewers.
const block = (look, x, z, hx, hz, top, height = top, more = {}) => ({ look, x, y: top - height / 2, z, hx, hy: height / 2, hz, ...more });
const FOLK = ['civilian_a', 'civilian_b', 'civilian_c', 'civilian_d', 'government_official', 'construction_worker'];

function bench(solids, seats, x, z, yaw) {
  const fx = Math.cos(yaw), fz = -Math.sin(yaw);
  solids.push({ look: 'wood', x, y: 0.42, z, hx: 0.22, hy: 0.04, hz: 0.9, yaw }, { look: 'metal', x: x - fx * 0.02, y: 0.19, z: z - fz * 0.02, hx: 0.16, hy: 0.19, hz: 0.7, yaw }, { look: 'wood', x: x - fx * 0.27, y: 0.68, z: z - fz * 0.27, hx: 0.03, hy: 0.24, hz: 0.9, yaw });
  for (const s of [-0.45, 0.45]) seats.push({ x: x + fx * 0.04 - fz * s, y: 0, z: z + fz * 0.04 + fx * s, yaw });
}

/** Training yard: a square to walk in, a ring, a course, a medical post and a road around it all. */
export function yard({ people = 16, player = true } = {}) {
  const solids = [block('ground', 0, 0, 60, 45, 0, 1)], seats = [];
  // road and boundary
  for (const s of [-1, 1]) solids.push(block('road', 0, s * 30, 44, 4, 0.02, 0.04), block('road', s * 40, 0, 4, 26, 0.02, 0.04), block('wall', 0, s * 40, 52, 0.3, 1.2), block('wall', s * 52, 0, 0.3, 40, 1.2));
  // stepped square: uneven ground for feet
  for (let i = 0; i < 3; i++) solids.push(block('paving', 0, 0, 5.4 - i * 1.1, 5.4 - i * 1.1, 0.15 * (i + 1), 0.15));
  solids.push({ look: 'paving', x: 9.6, y: 0.12, z: 4, hx: 2.6, hy: 0.3, hz: 2, tilt: 0.17 }, { look: 'paving', x: 14.65, y: 0.12, z: 4, hx: 2.6, hy: 0.3, hz: 2, tilt: -0.17 });
  bench(solids, seats, -8, 6.5, Math.PI / 2); bench(solids, seats, 8, 9, Math.PI / 2); bench(solids, seats, -8, -6.5, -Math.PI / 2); bench(solids, seats, 8, -6.5, -Math.PI / 2); bench(solids, seats, 20, 4, Math.PI); bench(solids, seats, -13, 14, 0);
  // ring
  solids.push(block('mat', -22, 13, 4, 4, 0.08));
  // medical post: open on the side that faces the square
  solids.push(block('mat', 26, 12, 3.5, 3, 0.06), block('white', 26, 15.1, 3.6, 0.1, 2.5), block('white', 29.6, 12, 0.1, 3.1, 2.5), block('white', 26, 12, 3.8, 3.3, 2.65, 0.12), block('white', 22.6, 9.1, 0.1, 0.1, 2.5));
  // obstacle course, from left to right along z = -18
  const z = -18, course = [{ x: -30, z, gait: 'run' }];
  for (const x of [-26, -21]) { solids.push(block('stripe', x, z, 0.12, 1.6, 0.5)); course.push({ x: x - 1.5, z, gait: 'run', at: 'jump' }, { x: x + 1.6, z, gait: 'run' }); }
  solids.push(block('stripe', -14, z, 1.6, 1.6, 1.62, 0.3), block('metal', -14, z - 1.7, 1.6, 0.1, 1.62), block('metal', -14, z + 1.7, 1.6, 0.1, 1.62)); course.push({ x: -16.4, z, gait: 'run' }, { x: -11.4, z, crouch: true }, { x: -9, z, gait: 'run', at: 'dodge' }, { x: -4, z, gait: 'run' });
  for (let i = 0; i < 6; i++) solids.push(block('paving', -2 + i * 0.4, z, 0.2, 1.6, 0.2 * (i + 1)));
  solids.push(block('paving', 2.2, z, 2, 1.6, 1.2)); const slope = Math.atan2(1.2, 5); solids.push({ look: 'paving', x: 6.62, y: 0.503, z, hx: 2.62, hy: 0.1, hz: 1.6, tilt: -slope }); course.push({ x: 2, z, gait: 'run' }, { x: 10, z, gait: 'sprint' }, { x: 18, z, gait: 'sprint' });
  for (let i = 0; i < 9; i++) solids.push(block('paving', 19.2 + i * 0.4, z, 0.2, 1.6, 0.2 * (i + 1)));
  solids.push(block('stripe', 24, z, 1.4, 1.6, 1.8)); course.push({ x: 23.6, z, gait: 'run' }, { x: 28, z, gait: 'run', at: 'dodge' }, { x: 29, z: -13.6, gait: 'walk' }, { x: -29, z: -13.6, gait: 'run' });
  // a pen with a gate
  solids.push(block('wall', -30, 0, 0.15, 3, 1.4), block('wall', -27, 3, 3.15, 0.15, 1.4), block('wall', -27, -3, 3.15, 0.15, 1.4), block('wall', -24, 2, 0.15, 1.15, 1.4), block('wall', -24, -2, 0.15, 1.15, 1.4));
  const switches = [{ x: -23.6, z: 1.5, gate: { ...block('stripe', -24, 0, 0.08, 0.84, 1.2), look: 'gate' } }], crates = [];
  for (let i = 0; i < 6; i++) crates.push({ x: 15 + (i % 3) * 0.95, y: 0.4 + Math.floor(i / 3) * 0.82, z: -5, half: 0.4, mass: 28 });
  const circuit = [[-30, 30], [0, 30], [30, 30], [38.5, 24], [40, 0], [38.5, -24], [30, -30], [0, -30], [-30, -30], [-38.5, -24], [-40, 0], [-38.5, 24]].map(([x, z]) => ({ x, z }));
  const points = [[-16, 2], [-10, -2], [-6, 10], [0, 0], [0, 10], [6, -10], [12, 4], [12, 12], [18, 0], [20, -8], [-14, -9], [3, -2], [-2, 3], [18, 14], [-10, 18], [4, 18], [30, 2], [-18, 6]].map(([x, z]) => ({ x, z }));
  const vehicles = [{ model: 'patrol_car', x: -12, z: 24.2, yaw: 0 }, { model: 'sedan', x: 12, z: 24.2, yaw: 0 }, { model: 'suv', x: 34.4, z: -8, yaw: Math.PI / 2 }];
  const cast = [
    { model: 'municipal_officer', role: 'spar', pair: 1, x: -23.5, z: 13, yaw: 0 }, { model: 'firefighter', role: 'spar', pair: 1, x: -20.5, z: 13, yaw: Math.PI },
    { model: 'paramedic', role: 'medic', x: 25, z: 9.5, yaw: Math.PI / 2 }, { model: 'civilian_a', role: 'drive', x: 9, z: 21, yaw: 0 }, { model: 'provincial_officer', role: 'course', x: -31, z: -16, yaw: 0 },
  ];
  for (let i = cast.length; i < people; i++) { const p = points[i % points.length], a = i * 2.4, r = 0.8 + 0.5 * Math.floor(i / points.length); cast.push({ model: FOLK[i % FOLK.length], role: 'stroll', x: p.x + Math.cos(a) * r, y: 0.5, z: p.z + Math.sin(a) * r, yaw: a % 6 }); }
  cast.length = Math.min(cast.length, people);
  if (player) cast.push({ model: 'investigative_agent', role: 'player', x: -14, z: 7, yaw: 0 });
  return { name: 'Training yard', solids, seats, switches, stations: [{ x: 26, z: 12, r: 3.2 }], crates, vehicles, people: cast, circuit, points, course, ring: { x: -22, z: 13, r: 3.4 } };
}

/** The part of the simulated city around a point. Ground is flat, as in the observer, at the height of its road surface. */
export function cityScene(map, { x, z, reach = 320, height = 0.1, extra = [] }) {
  const solids = [{ look: 'ground', x, y: height - 1, z, hx: reach + 200, hy: 1, hz: reach + 200 }];
  for (const b of map.buildings) if (Math.abs(b.x - x) < reach && Math.abs(b.y - z) < reach) solids.push({ look: 'building', building: b.id, x: b.x, y: height + b.floors * 1.8, z: b.y, hx: b.w / 2, hy: b.floors * 1.8, hz: b.d / 2 });
  return { name: map.name, solids: [...solids, ...extra], seats: [], switches: [], stations: [], crates: [], vehicles: [], people: [], circuit: [], points: [], course: [], ring: null };
}
