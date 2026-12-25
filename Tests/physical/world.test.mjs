// SPDX-License-Identifier: Apache-2.0
// The authoritative layer: movement, contact, moves, injuries, interactions and vehicles. Run with `node --test "Tests/physical/*.test.mjs"`.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { J, TICK, person, root, run, world } from './common.mjs';
import { World } from '../../Tools/command_centre/static/physical/world.js';
import { yard, cityScene } from '../../Tools/command_centre/static/physical/scenes.js';
import { clean, NOTHING } from '../../Tools/command_centre/static/physical/character.js';
import { SPECS } from '../../Tools/command_centre/static/physical/vehicles.js';
import * as H from '../../Tools/command_centre/static/physical/health.js';

const speed = c => Math.hypot(c.vx, c.vz), near = (a, b, e, text) => assert.ok(Math.abs(a - b) <= e, `${text || 'value'}: ${a} is not within ${e} of ${b}`);

test('walking, running, sprinting and crouching have their own speed', () => {
  const w = world(), c = person(w, -40);
  for (const [i, v] of [[{ gait: 'walk' }, 1.45], [{ gait: 'run' }, 3.6], [{ gait: 'sprint' }, 6.3], [{ gait: 'run', crouch: true }, 1.1]]) { run(w, 1.5, { [c.id]: { mx: 1, ...i } }); near(speed(c), v, 0.02, JSON.stringify(i)); near(c.capsule.vx, v, 0.05, 'collision body'); }
  run(w, 0.5, { [c.id]: {} }); near(speed(c), 0, 1e-6); assert.equal(c.stance, 'stand'); near(c.y, 0, 0.03); w.free();
});
test('sprinting tires, and a tired person only runs', () => {
  const w = world(), c = person(w, -90); run(w, 9.5, { [c.id]: { mx: 1, gait: 'sprint' } }); assert.ok(c.winded); near(speed(c), 3.6, 0.05); run(w, 3, { [c.id]: {} }); assert.ok(!c.winded); w.free();
});
test('gravity, ground detection and landing', () => {
  const w = world(), c = person(w, 0, 0, 0, { y: 1.5 }); run(w, 0.3); assert.ok(!c.capsule.grounded); near(c.vy, -9.81 * 0.3, 0.2); run(w, 1); assert.ok(c.capsule.grounded); near(c.y, 0, 0.03); assert.equal(c.health.hp, 100); w.free();
});
test('a jump clears a bar, and holding still does not', () => {
  const w = world(), c = person(w); let top = 0; const e = run(w, 1.5, { [c.id]: { jump: true } }, () => { top = Math.max(top, c.y); }); near(top, 0.98, 0.08); assert.equal(e.filter(e => e.type === 'jump').length, 1); assert.ok(c.capsule.grounded); w.free();
});
test('a jump or roll asked for just before landing still happens', () => {
  for (const press of ['jump', 'dodge']) { const w = world(), c = person(w, 0, 0, 0, { y: 0.5 }); while (c.y > 0.12) w.tick(); assert.ok(!c.capsule.grounded); const e = run(w, 0.3, { [c.id]: { [press]: true } }); assert.ok(press === 'jump' ? e.some(e => e.type === 'jump') : c.mode === 'dodge', press); w.free(); }
});
test('steps are climbed, walls stop and steep slopes are too steep', () => {
  const w = world({ solids: [{ x: 5, y: 0.075, z: 0, hx: 2, hy: 0.075, hz: 3 }, { x: 6, y: 0.15, z: 0, hx: 1, hy: 0.15, hz: 3 }, { x: 12, y: 1, z: 0, hx: 0.2, hy: 1, hz: 3 }, { x: 4, y: 0, z: 20, hx: 4, hy: 0.1, hz: 3, tilt: 1.1 }] }), c = person(w), d = person(w, 0, 20); let top = 0;
  run(w, 10, { [c.id]: { mx: 1 }, [d.id]: { mx: 1 } }, () => { top = Math.max(top, c.y); }); near(top, 0.3, 0.03, 'height of the steps'); near(c.x, 12 - 0.2 - 0.28, 0.06, 'wall'); assert.ok(d.y < 0.6, `climbed to ${d.y}`); w.free();
});
test('a low passage needs a crouch, and nobody stands up inside it', () => {
  const w = world({ solids: [{ x: 4, y: 1.55, z: 0, hx: 1.5, hy: 0.2, hz: 3 }] }), c = person(w); run(w, 3, { [c.id]: { mx: 1 } }); assert.ok(c.x < 2.6);
  run(w, 2.2, { [c.id]: { mx: 1, crouch: true } }); assert.ok(c.x > 3 && c.x < 5, `at ${c.x}`); run(w, 0.5, { [c.id]: {} }); assert.equal(c.stance, 'crouch'); run(w, 4, { [c.id]: { mx: 1 } }); assert.equal(c.stance, 'stand'); assert.ok(c.x > 5.5); w.free();
});
test('people do not walk through each other', () => {
  const w = world(), a = person(w, -2), b = person(w, 2, 0, Math.PI); run(w, 4, { [a.id]: { mx: 1 }, [b.id]: { mx: -1 } }, () => { assert.ok(Math.hypot(a.x - b.x, a.z - b.z) > 0.5); }); w.free();
});
test('a long fall hurts, knocks down and is survived', () => {
  const w = world(), c = person(w, 0, 0, 0, { y: 6 }), e = run(w, 6); assert.ok(e.some(e => e.type === 'hurt' && e.cause === 'fall') && e.some(e => e.type === 'down')); assert.ok(c.health.hp > 0 && c.health.hp < 90 && c.health.injury.legs > 0.1); assert.equal(c.mode, 'move');
  run(w, 1, { [c.id]: { mx: 1 } }); assert.ok(speed(c) < 1.45 * 0.99, 'an injured leg slows down'); assert.ok(w.frame().people[0].limp > 0); w.free();
});
test('a person who leaves the ground for good is brought back', () => {
  const w = world(), c = person(w, 99.5); run(w, 1, { [c.id]: { mx: 1, gait: 'run' } }); assert.ok(c.y < 0); const e = run(w, 6, { [c.id]: {} }); assert.ok(e.some(e => e.type === 'returned')); assert.ok(c.y > -1); w.free();
});

test('moves need reach, direction and a clear line; a guard and a roll protect', () => {
  const fight = (move, x, { yaw = 0, victim = {}, wait = 0, solids = [] } = {}) => { const w = world({ solids }), a = person(w, 0, 0, yaw), b = person(w, x, 0, Math.PI); run(w, 0.4, { [b.id]: { guard: victim.guard } }); if (wait) run(w, wait, { [a.id]: { [move]: true } }); const e = run(w, 1, { [a.id]: { [move]: !wait }, [b.id]: victim }); const out = { e: e.filter(e => e.type === 'hurt'), hp: b.health.hp, mode: b.mode, down: e.some(e => e.type === 'down'), x: b.x }; w.free(); return out; };
  const hit = fight('strike', 1.1); assert.equal(hit.e.length, 1); assert.ok(hit.hp < 100 && hit.hp > 80); assert.equal(fight('strike', 2.2).e.length, 0, 'out of reach'); assert.equal(fight('strike', 1.1, { yaw: Math.PI }).e.length, 0, 'behind');
  const held = fight('strike', 1.1, { victim: { guard: true } }); assert.ok(held.e[0].guarded); assert.ok(100 - held.hp < (100 - hit.hp) * 0.35);
  assert.equal(fight('strike', 1.1, { wait: 0.1, victim: { dodge: true, mz: 1 } }).e.length, 0, 'rolled away'); assert.ok(fight('shove', 1.1).x > 1.4);
  assert.ok(fight('pulse', 6).mode !== 'down' && fight('pulse', 6).e.length === 1); assert.equal(fight('pulse', 6, { solids: [{ x: 3, y: 1, z: 0, hx: 0.1, hy: 1, hz: 1 }] }).e.length, 0, 'behind a wall');
});
test('balance runs out: repeated blows knock down, and nobody is hit on the ground', () => {
  const w = world(), a = person(w), b = person(w, 1.1, 0, Math.PI); let down = 0; for (let k = 0; k < 8 && !down; k++) { b.capsule.place(a.x + 1.1, 0, a.z); b.take(); down = run(w, 0.75, { [a.id]: { shove: true, face: 0 } }).filter(e => e.type === 'down').length; } assert.equal(down, 1);
  const hp = b.health.hp; b.capsule.place(a.x + 0.9, 0.02, a.z); run(w, 0.7, { [a.id]: { strike: true, face: 0 } }); assert.ok(b.health.hp >= hp); run(w, 4); assert.equal(b.mode, 'move'); w.free();
});
test('health: injuries add up, weaken, limit and heal', () => {
  const h = H.healthy(); H.hurt(h, 30, 'legs'); const once = h.injury.legs; H.hurt(h, 30, 'legs'); assert.ok(h.injury.legs > once && h.injury.legs < 1); assert.equal(H.condition(h), 'injured'); assert.ok(H.effects(h).speed < 0.75 && !H.effects(h).sprint && H.cap(h) < 80);
  for (let k = 0; k < 600; k++) H.rest(h, 1); assert.ok(h.hp <= H.cap(h) + 1e-9 && h.hp < 99, 'rest alone does not heal an untreated injury'); H.firstAid(h); let t = 0; while (!H.care(h, 0.1)) assert.ok((t += 0.1) < 60); assert.equal(H.condition(h), 'healthy'); H.hurt(h, NaN, 'legs'); H.hurt(h, 5, 'tail'); assert.equal(h.hp, 100);
  assert.equal(H.severity(6, 60, 5), 0); assert.equal(H.severity(6, 60, 36), 0.5); assert.equal(H.severity(6, 60, 500), 1);
});
test('somebody who is down gets up after first aid, or after a second wind', () => {
  const w = world(), a = person(w), b = person(w, 1.2); H.hurt(b.health, 200, 'torso'); b.knock(w, 0, 0, 0); run(w, 4); assert.equal(b.mode, 'down'); assert.deepEqual(w.offers(a.id).map(o => o.label), ['Give first aid']);
  const e = run(w, 7, { [a.id]: { interact: true } }); assert.ok(e.some(e => e.type === 'treated' && e.by === a.id)); assert.equal(b.mode, 'move'); assert.ok(b.health.hp >= 35 && b.health.stable);
  H.hurt(b.health, 200, 'torso'); b.knock(w, 0, 0, 0); assert.ok(run(w, 44).some(e => e.type === 'second_wind')); assert.equal(b.mode, 'move'); w.free();
});
test('a medical post heals completely', () => {
  const w = world({ stations: [{ x: 0, z: 0, r: 2 }] }), c = person(w); H.hurt(c.health, 60, 'legs'); assert.ok(run(w, 40).some(e => e.type === 'recovered')); assert.equal(H.condition(c.health), 'healthy'); w.free();
});

test('seats: sit from the front, stand up again, one person each', () => {
  const w = world({ seats: [{ x: 0, y: 0, z: 0, yaw: 0 }] }), c = person(w, 1.2, 0.3), d = person(w, 1.2, -0.8), behind = person(w, -1, 0); run(w, 0.1); const seat = id => w.offers(id).some(o => o.label === 'Sit down');
  assert.ok(seat(c.id) && !seat(behind.id), 'the backrest is in the way from behind'); const e = run(w, 3, { [c.id]: { use: 'seat:0' } }); assert.equal(c.mode, 'seated'); assert.ok(e.some(e => e.type === 'seated')); near(c.x, 0, 1e-6); near(c.yaw, 0, 1e-6); assert.ok(!seat(d.id), 'taken');
  run(w, 1.5, { [c.id]: { interact: true } }); assert.equal(c.mode, 'move'); assert.ok(c.capsule.active && Math.hypot(c.x, c.z) > 0.4); assert.equal(w.scene.seats[0].claim, null); w.free();
});
test('vehicles: get in, drive, brake, get out; a moving or walled-in vehicle keeps its driver', () => {
  const w = world({ vehicles: [{ model: 'sedan', x: 0, z: 0, yaw: 0 }] }), v = [...w.vehicles.values()][0], c = person(w, 0, -1.7); run(w, 1); assert.equal(w.offers(c.id)[0].label, 'Drive the sedan'); run(w, 3, { [c.id]: { interact: true } }); assert.equal(c.mode, 'seated'); assert.equal(v.driver, c.id);
  run(w, 4, { [c.id]: { throttle: 1 } }); assert.ok(v.along > 8, `${v.along} m/s`); near(c.x, v.point(...v.spec.driver).x, 1e-3, 'driver moves along'); run(w, 0.2, { [c.id]: { interact: true } }); assert.equal(c.mode, 'seated', 'too fast to get out');
  const yaw = v.yaw; run(w, 1.5, { [c.id]: { throttle: 0.3, steer: 1 } }); assert.ok(v.yaw < yaw - 0.3, 'positive steering turns right'); run(w, 5, { [c.id]: { brake: 1 } }); assert.ok(v.speed < 0.1);
  const walls = [[0, -1.25, 3, 0.1], [0, 1.25, 3, 0.1], [2.85, 0, 0.1, 1.2], [-2.85, 0, 0.1, 1.2]].map(([a, b, hx, hz], i) => { const p = v.point(a, 0, b); w.physics.addSolid({ x: p.x, y: 1, z: p.z, hx, hy: 1, hz, yaw: v.yaw, id: 'w' + i }); return 'w' + i; });
  assert.ok(run(w, 1, { [c.id]: { interact: true } }).some(e => e.type === 'blocked')); assert.equal(c.mode, 'seated'); walls.forEach(k => w.physics.removeSolid(k)); run(w, 1.5, { [c.id]: { interact: true } }); assert.equal(c.mode, 'move'); assert.ok(!w.removeVehicle(99) && w.removeVehicle(v.id)); w.free();
});
test('a crash damages the vehicle, hurts the driver and is reported', () => {
  const w = world({ vehicles: [{ model: 'patrol_car', x: 0, z: 0, yaw: 0 }], solids: [{ x: 45, y: 2, z: 0, hx: 1, hy: 2, hz: 10 }] }), v = [...w.vehicles.values()][0], c = person(w, 0, -1.7); run(w, 0.1); run(w, 3, { [c.id]: { interact: true } }); const crash = run(w, 7, { [c.id]: { throttle: 1 } }).find(e => e.type === 'crash'); assert.equal(crash.driver, c.id); near(crash.x, 44, 1.2); assert.ok(v.damage > 0.1 && c.health.hp < 100); w.free();
});
test('vehicles knock people over, including the traffic of the city', () => {
  const w = world(), c = person(w, 0, 0), safe = person(w, 0, 6); let down = null; for (let k = 0; k < 120; k++) { w.traffic('bus', { x: -15 + k * 0.15, y: 0, z: 0, yaw: 0, length: 12, width: 2.6, height: 3.2 }); w.tick(); down ||= w.events.find(e => e.type === 'down'); } assert.equal(down.id, c.id); assert.equal(safe.health.hp, 100); assert.ok(c.health.hp < 100);
  w.traffic('bus', null); assert.equal(w.movers.size, 0); run(w, 0.1); w.free();
});
test('gates open and close, but not on a person', () => {
  const gate = { x: 2, y: 0.6, z: 0, hx: 0.1, hy: 0.6, hz: 1 }, w = world({ switches: [{ x: 1.5, z: 1.2, gate }], solids: [{ x: 2, y: 1, z: 6, hx: 0.1, hy: 1, hz: 5 }, { x: 2, y: 1, z: -6, hx: 0.1, hy: 1, hz: 5 }] }), a = person(w, 0.8, 0.8), b = person(w, 0, 0);
  run(w, 2, { [b.id]: { mx: 1 } }); assert.ok(b.x < 1.8); run(w, 0.1, { [a.id]: { use: 'gate:0' } }); run(w, 1.35, { [b.id]: { mx: 1 } }, () => b.x > 2); run(w, 0.3, { [b.id]: {} }); assert.ok(run(w, 0.1, { [a.id]: { use: 'gate:0' } }).some(e => e.type === 'blocked')); run(w, 2, { [b.id]: { mx: 1 } }); assert.ok(b.x > 3); run(w, 0.1, { [a.id]: { use: 'gate:0' } }); assert.deepEqual(w.frame().gates, [false]); w.free();
});

test('intents are cleaned: a controller cannot ask for more than the rules allow', () => {
  const i = clean({ mx: 50, mz: 50, gait: 'fly', throttle: NaN, brake: -3, steer: Infinity, face: 'x', use: {} }); near(Math.hypot(i.mx, i.mz), 1, 1e-9); assert.deepEqual([i.gait, i.throttle, i.brake, i.steer, i.face, i.use], ['walk', 0, 0, 0, null, null]); assert.deepEqual(clean(), { ...NOTHING });
  const w = new World(J, yard({ people: 6, player: false }), 1); assert.equal(w.control(1, { mx: 1 }), false, 'nobody else can steer an autonomous character'); w.free();
});
test('an autonomous character and a player with the same intents do the same', () => {
  const act = k => ({ mx: Math.cos(k / 40), mz: Math.sin(k / 40), gait: k % 200 < 100 ? 'run' : 'sprint', jump: k % 90 === 0, dodge: k % 130 === 0, crouch: k % 300 > 250 }), path = npc => {
    const w = world(), c = npc ? w.addCharacter({ model: 'civilian_a', role: 'stand', x: 0, y: 0.02, z: 0 }) : person(w); if (npc) { let k = 0; w.brains.get(c.id).think = () => act(k); w.pre = () => { k = w.now; }; }
    for (let k = 0; k < 600; k += 6) { if (npc) while ((w.now + 1 + c.id) % 6) w.tick(); else while ((w.now + 1 + c.id) % 6) w.tick(); if (npc) w.pre(); else w.control(c.id, act(w.now)); w.tick(); } const s = [c.x, c.y, c.z, c.stamina, c.mode]; w.free(); return s; };
  assert.deepEqual(path(true), path(false));
});
test('the same seed and input give the same world, and a log replays it', () => {
  const build = seed => new World(J, yard({ people: 24, player: false }), seed), a = build(5); const id = a.join({ model: 'civilian_a', x: -14, y: 0.3, z: 7 });
  for (let k = 0; k < 1500; k++) { a.control(id, { mx: Math.cos(k / 90), mz: Math.sin(k / 70), gait: 'run', jump: k % 97 === 0, strike: k % 61 === 0, interact: k % 211 === 0 }); a.tick(); if (k % 50 === 0) a.frame(id); } a.leave(id); for (let k = 0; k < 100; k++) a.tick();
  const b = build(5); b.replay(JSON.parse(JSON.stringify(a.log)), a.now); assert.equal(b.hash(), a.hash()); const c = build(6); c.replay(a.log, a.now); assert.notEqual(c.hash(), a.hash()); for (const w of [a, b, c]) w.free();
});
test('holding a key does not make the log grow', () => { const w = world(), c = person(w, -40); run(w, 5, { [c.id]: { mx: 1 } }); assert.equal(w.log.length, 2); w.free(); });
test('a frame is a copy: changing it changes nothing', () => {
  const w = new World(J, yard({ people: 8, player: false }), 3), h = w.hash(), f = w.frame(); for (const p of f.people) { p.x = 1e9; p.push.length = 0; } for (const v of f.vehicles) v.spin.fill(9), v.x = 0; for (const c of f.crates) c.fill(0); f.gates.fill(true); f.events.length = 0; assert.equal(w.hash(), h); w.free();
});
test('the yard lives: people sit, train, run the course, drive, get hurt and recover', () => {
  const w = new World(J, yard({ people: 16, player: false }), 7), seen = {}, roles = {}; for (let k = 0; k < 60 * 150; k++) { w.tick(); for (const e of w.events) { const n = e.type === 'seated' ? e.in.split(':')[0] : e.type; seen[n] = (seen[n] || 0) + 1; } for (const c of w.characters.values()) { (roles[c.role] ||= new Set()).add(c.mode); assert.ok(Number.isFinite(c.x + c.y + c.z) && Math.abs(c.x) < 53 && Math.abs(c.z) < 41 && c.y > -0.5, `${c.role} at ${c.x} ${c.y} ${c.z}`); } }
  for (const n of ['seat', 'drive', 'left', 'jump', 'hurt', 'down', 'rise', 'recovered']) assert.ok(seen[n] > 0, `${n}: ${JSON.stringify(seen)}`); assert.ok(roles.course.has('dodge') && roles.spar.has('down')); assert.ok(!seen.returned); w.free();
});
test('the medic reaches somebody who is down', () => {
  const w = new World(J, yard({ people: 16, player: false }), 7), c = [...w.characters.values()].find(c => c.role === 'stroll'); run(w, 1); H.hurt(c.health, 200, 'torso'); c.knock(w, 0, 0, 0); const e = run(w, 35), medic = [...w.characters.values()].find(c => c.role === 'medic'); assert.ok(e.some(e => e.type === 'treated' && e.id === c.id && e.by === medic.id)); w.free();
});
test('a resident of the city follows the position the core gives', () => {
  const map = { name: 'x', buildings: [{ id: 4, x: 10, y: 10, w: 8, d: 6, floors: 3 }, { id: 5, x: 900, y: 0, w: 5, d: 5, floors: 1 }] }, s = cityScene(map, { x: 0, z: 0 }); assert.deepEqual(s.solids.filter(b => b.building).map(b => b.building), [4]);
  const w = new World(J, s, 1), c = w.addCharacter({ model: 'civilian_a', role: 'shadow', x: 0, y: 0.12, z: 0, target: { x: 0, z: 0 } }); for (let k = 0; k < 900; k++) { w.brains.get(c.id).memory.target = { x: k * 1.35 * TICK, z: 0 }; w.tick(); } assert.ok(Math.hypot(c.x - 20.2, c.z) < 3.2, `${c.x} ${c.z}`); near(c.y, 0.1, 0.03); w.free();
});
test('vehicle sizes are those of the models', () => {
  const registry = JSON.parse(readFileSync(new URL('CityAssets/registry.json', root)));
  for (const [id, s] of Object.entries(SPECS)) { const [length, , height] = registry.find(a => a.id === id).size_m; near(s.length, length, 0.02, id + ' length'); assert.ok(s.height <= height, id + ' height'); } // the registry includes mirrors and roof lights
});
test('worlds return their memory', () => {
  const cycle = () => { const w = new World(J, yard({ people: 30 }), 1); for (let k = 0; k < 30; k++) w.tick(); w.free(); }; for (let k = 0; k < 5; k++) cycle(); const before = J.HEAPU8.length; for (let k = 0; k < 25; k++) cycle(); assert.equal(J.HEAPU8.length, before);
});
