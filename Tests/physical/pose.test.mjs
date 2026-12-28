// SPDX-License-Identifier: Apache-2.0
// The presentation layer: blending, inverse kinematics, foot placement and ragdolls, without a renderer.
import test from 'node:test';
import assert from 'node:assert/strict';
import { J, TICK, clips, flat, library as lib, person, run, world } from './common.mjs';
import { Animator, plantFeet } from '../../Tools/command_centre/static/physical/pose.js';
import { LocalPhysics } from '../../Tools/command_centre/static/physical/ragdoll.js';
import { TIMES } from '../../Tools/command_centre/static/physical/character.js';
import { MOVES } from '../../Tools/command_centre/static/physical/combat.js';

const DURATION = { ...TIMES, ...Object.fromEntries(Object.entries(MOVES).map(([k, m]) => [k, m.ticks])) }, dist = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
const unit = p => { for (let i = 0; i < lib.count; i++) assert.ok(Math.abs(Math.hypot(...p.subarray(i * 4, i * 4 + 4)) - 1) < 1e-3, lib.names[i]); assert.ok([...p].every(Number.isFinite)); };
const clip = (name, t) => { const p = lib.pose(); p.fill(0); lib.add(p, name, t, 1); return lib.normalise(p); }, still = { x: 0, y: 0, z: 0, yaw: 0, vx: 0, vy: 0, vz: 0, mode: 'move', modeT: 0, stance: 'stand', grounded: true, guarding: false, action: null, actionT: 0, landed: 99, impact: 0, limp: 0, vehicle: null, steer: 0 };

test('every state of a character has a clip, and loops close', () => {
  for (const n of ['idle', 'walk', 'run', 'sprint', 'crouch', 'crouch_walk', 'limp', 'jump', 'fall', 'land', 'dodge', 'stagger', 'rise_back', 'rise_front', 'lie', 'sit', 'drive', 'guard', 'strike', 'shove', 'pulse', 'treat', 'talk']) assert.ok(lib.clips[n], n);
  for (const [n, c] of Object.entries(clips.clips)) if (c.loop) { const a = clip(n, 0), b = clip(n, 0.99999); for (let i = 0; i < lib.size; i++) assert.ok(Math.abs(Math.abs(a[i]) - Math.abs(b[i])) < 0.01, n); }
});
test('forward kinematics keeps bone lengths in every clip', () => {
  const b = lib.body(1.03); for (const n of Object.keys(lib.clips)) for (const t of [0.1, 0.5, 0.8]) { b.solve(clip(n, t)); for (let i = 0; i < lib.count; i++) if (lib.parent[i] > 0) assert.ok(Math.abs(dist(b.point(i), b.point(lib.parent[i])) - dist(b.head[i], b.head[lib.parent[i]])) < 1e-4, `${n} ${lib.names[i]}`); }
});
test('two-bone inverse kinematics reaches what is in reach and approaches what is not', () => {
  const b = lib.body(1), p = clip('walk', 0.2), leg = ['thigh_l', 'calf_l', 'foot_l'].map(n => lib.at[n]); b.solve(p); const a = [...b.point(leg[2])], hip = [...b.point(leg[0])], heading = [...b.g.subarray(leg[2] * 4, leg[2] * 4 + 4)];
  const to = [a[0] + 0.08, a[1] + 0.15, a[2] - 0.03]; b.reach(p, ...leg, to); b.solve(p); assert.ok(dist(b.point(leg[2]), to) < 1e-4); unit(p); heading.forEach((x, i) => assert.ok(Math.abs(x - b.g[leg[2] * 4 + i]) < 1e-4, 'the foot keeps its orientation'));
  b.reach(p, ...leg, [hip[0], hip[1] - 5, hip[2]]); b.solve(p); const f = b.point(leg[2]); assert.ok(Math.hypot(f[0] - hip[0], f[2] - hip[2]) < 0.01 && f[1] < 0.2); assert.ok(b.point(leg[1])[0] > -0.05);
});
test('feet stand on uneven ground', () => {
  const b = lib.body(1), memory = {}, ground = (x, z) => [z < 0 ? 0.15 : 0, 0, 1, 0]; b.solve(clip('idle', 0)); const base = ['l', 'r'].map(s => b.point(lib.at['foot_' + s])[1]); let p; for (let k = 0; k < 90; k++) { p = clip('idle', 0); b.solve(p); plantFeet(b, p, ground, memory, TICK); }
  unit(p); assert.ok(Math.abs(b.point(lib.at.foot_l)[1] - base[0] - 0.15) < 0.01 && Math.abs(b.point(lib.at.foot_r)[1] - base[1]) < 0.01);
  const hole = {}; for (let k = 0; k < 90; k++) { p = clip('idle', 0); b.solve(p); plantFeet(b, p, (x, z) => [z < 0 ? -0.2 : 0, 0, 1, 0], hole, TICK); } assert.ok(hole.drop < -0.18, 'the pelvis sinks for the lower foot'); assert.ok(Math.abs(b.point(lib.at.foot_l)[1] - base[0] + 0.2) < 0.015);
});
test('feet that carry weight stay where they are, walking, running and turning', () => {
  const slide = (v, spin, ground) => { const a = new Animator(lib, 1), out = []; let last = null, x = 0, z = 0, yaw = 0; for (let k = 0; k < 300; k++) { yaw += spin * TICK; const vx = v * Math.cos(yaw), vz = -v * Math.sin(yaw), c = Math.cos(yaw), s = Math.sin(yaw); x += vx * TICK; z += vz * TICK; a.update({ ...still, yaw, vx, vz }, TICK, DURATION, ground); const now = ['l', 'r'].map(n => { const p = a.body.point(lib.at['ball_' + n]); return [x + p[0] * c + p[2] * s, p[1], z - p[0] * s + p[2] * c]; }); if (last && k > 60) now.forEach((f, i) => { if (f[1] < 0.035 && last[i][1] < 0.035 && (v < 2.4 || f[1] <= now[1 - i][1])) out.push(Math.hypot(f[0] - last[i][0], f[2] - last[i][2]) / TICK); }); last = now; } assert.ok(out.length > 20, `${out.length} samples at ${v} m/s`); return out.reduce((a, b) => a + b) / out.length; }, level = () => [0, 0, 1, 0];
  for (const [v, spin, limit] of [[1.45, 0, 0.1], [1.45, 0.8, 0.12], [3.6, 0, 0.45]]) { const held = slide(v, spin, level), free = slide(v, spin, null); assert.ok(held < v * limit && held < free * 0.75, `${v} m/s: ${held.toFixed(2)} held, ${free.toFixed(2)} from the clip alone`); }
});
test('poses change without jumps through every state', () => {
  const w = world({ seats: [{ x: 6, y: 0, z: 0, yaw: Math.PI }] }), c = person(w, 0), a = new Animator(lib, 1), b = a.body; let last = null, worst = [0, '']; const step = () => { const p = w.frame().people[0]; a.update(p, TICK, DURATION); unit(a.out); const now = [...Array(lib.count).keys()].map(i => [...b.point(i)]); if (last) now.forEach((q, i) => { const d = dist(q, last[i]) / TICK; if (d > worst[0]) worst = [d, `${lib.names[i]} in ${p.mode} ${p.action} at ${w.now}`]; }); last = now; };
  for (const [s, i] of [[1, {}], [1.5, { mx: 1, gait: 'run' }], [1, { mx: 1, gait: 'run', jump: true }], [1, { mx: -1, gait: 'sprint' }], [1, { dodge: true }], [1, { crouch: true }], [1, { strike: true }], [1, { shove: true, mx: 0.3 }], [1, { pulse: true }], [1, { guard: true }]]) run(w, s, { [c.id]: i }, step);
  c.stagger(1, 0); run(w, 1, {}, step); c.capsule.place(5, 0.02, 0); c.take(); run(w, 3, { [c.id]: { use: 'seat:0' } }, step); assert.equal(c.mode, 'seated'); run(w, 2, { [c.id]: { interact: true } }, step); assert.ok(worst[0] < 22, `${worst[0].toFixed(1)} m/s, ${worst[1]}`); w.free();
});
test('a ragdoll starts in the pose it is given, stays in one piece, comes to rest and hands over to getting up', () => {
  const L = new LocalPhysics(J, [flat]), b = lib.body(1), p = clip('run', 0.3), out = lib.pose(), at = { x: 3, y: 0, z: 2, yaw: 0.7 }; b.solve(p); const before = [...Array(lib.count).keys()].map(i => [...b.point(i)]); const d = L.add(b, at, [3, 1.5, 0]); d.read(out, at); b.solve(out); for (const n of ['pelvis', 'head', 'hand_l', 'foot_r']) assert.ok(dist(b.point(lib.at[n]), before[lib.at[n]]) < 0.08, n);
  let last, move; for (let k = 0; k < 240; k++) { d.target = { x: 3.8, y: 0, z: 2 }; L.advance(TICK + 1e-9); d.read(out, at); unit(out); b.solve(out); const now = [...Array(lib.count).keys()].map(i => [...b.point(i)]); if (last) move = Math.max(...now.map((q, i) => dist(q, last[i]))) / TICK; last = now; assert.ok(now.every(q => q[1] > -0.15), 'above the ground'); }
  assert.ok(move < 0.3, `still moving at ${move}`); assert.ok(last[lib.at.head][1] < 0.5 && last[lib.at.pelvis][1] < 0.4, 'lying'); const { clip: rise, yaw } = d.lying(); assert.match(rise, /^rise_(back|front)$/); assert.ok(Number.isFinite(yaw));
  const a = new Animator(lib, 1); a.take(out, 0.45); a.key = 'rise'; a.update({ ...still, mode: 'rise' }, 1e-4, DURATION, null, rise); assert.ok(dist(a.body.point(lib.at.head), last[lib.at.head]) < 0.02, 'no jump at the start of getting up'); d.free(); assert.equal(L.dolls.size, 0); L.free();
});
test('somebody can fall before being drawn for the first time', () => { // an empty pose once reached the physics library, which then never returned
  const L = new LocalPhysics(J, [flat]), a = new Animator(lib, 1.04), at = { x: 0, y: 0, z: 0, yaw: 3 }; unit(a.out); assert.ok(a.body.point(lib.at.head)[1] > 1.4); const d = L.add(a.body, at, [1, 1, 0]); for (let k = 0; k < 60; k++) L.advance(TICK); d.read(a.out, at); unit(a.out); L.free();
});
test('ragdolls are limited, and further falls use a clip', () => { const L = new LocalPhysics(J, [flat], 2), b = lib.body(1).solve(clip('idle', 0)), add = () => L.add(b, { x: 0, y: 0, z: 0, yaw: 0 }, [0, 0, 0]); assert.ok(add() && add()); assert.equal(add(), null); L.free(); });
test('ragdolls and feet never touch the authoritative world', () => {
  const play = viewer => { const w = world({}, 4), c = person(w), L = viewer ? new LocalPhysics(J, w.scene.solids) : null, a = new Animator(lib, 1); let d; run(w, 1, { [c.id]: { mx: 1, gait: 'run' } }); c.knock(w, 2, 1, 0); for (let k = 0; k < 200; k++) { w.tick(); if (viewer) { const p = w.frame().people[0]; a.update(p, TICK * (0.5 + k % 3), DURATION, () => [0.1, 0, 1, 0]); d ||= L.add(a.body, p, p.push); L.advance(0.03); d.read(a.out, p); } } const h = w.hash(); L?.free(); w.free(); return h; };
  assert.equal(play(true), play(false));
});
