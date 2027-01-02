// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { ACTS, Encounters, actOf, hold, once, words } from '../../Tools/command_centre/static/encounter.js';

const CLIPS = [...new Set(Object.values(ACTS).flatMap(a => [a.who, a.hit, a.miss]).filter(Boolean).map(c => c[0]))];
const figure = (x, z) => { const object = new T.Group(); object.position.set(x, 0, z); return { object, act: Object.fromEntries(CLIPS.map(c => [c, {}])) }; };
const moment = (more = {}) => ({ t: 100, contact: 1, kind: 'attack', who: 5, target: 10, x: 0, y: 0, tx: 8, ty: 0, effect: false, tool: 'distant', ...more });
function stage() {
  const said = [], heard = [], scene = new T.Scene(), actors = new Map([['p:5', figure(0, 0)], ['p:10', figure(8, 0)]]);
  return { said, heard, scene, actors, e: new Encounters({ scene, actors, ground: () => 0, sound: tool => heard.push(tool), onWords: (m, text) => said.push(text) }) };
}

test('a moment is played once, at its own second, and nothing is played without one', () => {
  const { e, actors, said, scene } = stage(), bare = scene.children.length;
  e.receive([], 99); e.frame(99, 0.1);
  assert.equal(scene.children.length, bare); assert.equal(actors.get('p:5').once, undefined);
  e.receive([moment()], 101); e.frame(99.5, 0.1);
  assert.equal(said.length, 0); // the picture is not there yet
  e.frame(100.1, 0.01);
  assert.equal(actors.get('p:5').once.clip, 'aim'); assert.equal(actors.get('p:10').once.clip, 'crouch');
  assert.ok(scene.children.length > bare); assert.deepEqual(said, ['The person fires, nobody is hit']);
  e.receive([moment()], 102); e.frame(102, 0.1); assert.equal(said.length, 1);
  for (let i = 0; i < 40; i++) e.frame(103, 0.1);
  assert.equal(scene.children.length, bare); // light and dust are gone
});

test('the picture shows whether the core says that it reached the other', () => {
  const { e, actors, heard } = stage();
  e.receive([], 99);
  e.receive([moment({ kind: 'force', who: 10, target: 5, tool: 'conducted_energy_device', effect: true })], 101); e.frame(101, 0.01);
  assert.equal(actors.get('p:10').once.clip, 'present'); assert.equal(actors.get('p:5').once.clip, 'stagger'); assert.deepEqual(heard, ['conducted_energy_device']);
  e.receive([moment({ t: 102, tool: 'near' })], 103); e.frame(103, 0.01);
  assert.equal(actors.get('p:5').once.clip, 'strike'); assert.equal(actors.get('p:10').once.clip, 'dodge');
});

test('another save starts afresh, and what is long past is told but not acted', () => {
  const { e, actors, said } = stage();
  e.receive([moment({ t: 50 })], 100); assert.equal(said.length, 1); assert.equal(actors.get('p:5').once, undefined);
  e.receive([moment({ t: 20 })], 21); e.frame(21, 0.01); assert.equal(said.length, 2); assert.equal(actors.get('p:5').once.clip, 'aim');
});

test('a movement ends after its time', () => {
  const a = { once: { clip: 'strike', left: 0.6, fresh: true }, playing: 'strike' };
  assert.equal(once(a, 0.3), 'strike'); assert.equal(a.playing, null); once(a, 0.4); assert.equal(once(a, 0.1), null);
});

test('objects appear in the hand and disappear from it', () => {
  const object = new T.Group(), hand = new T.Object3D(); hand.name = 'hand_r'; object.add(hand);
  const a = { object };
  hold(a, { holds: 'bar' }); assert.equal(hand.children.length, 1);
  hold(a, { holds: 'phone' }); assert.equal(hand.children.length, 1);
  hold(a, {}); assert.equal(hand.children.length, 0);
  hold(a, { doing: 'held' }); assert.equal(hand.children[0].geometry.type, 'TorusGeometry');
});

test('every kind of moment that the core knows has words, and every clip exists in the rig', () => {
  const list = readFileSync(new URL('../../Simulation/World/Society.h', import.meta.url), 'utf8').match(/kMomentNames\[\]\s*=\s*\{([^}]*)\}/)[1].match(/\w+/g);
  assert.ok(list.length >= 17);
  for (const kind of list) { const m = moment({ kind }); assert.notEqual(words(m), kind); assert.ok(actOf(m)); }
  const known = new Set(Object.keys(JSON.parse(readFileSync(new URL('../../Tools/command_centre/static/physical/clips.json', import.meta.url), 'utf8')).clips ?? {}));
  if (known.size) for (const c of CLIPS) assert.ok(known.has(c), c);
});

test('a miss answers with what stands there, and all of it is cleared away', () => {
  const colours = {};
  for (const what of ['metal', 'wall', 'ground']) {
    const { scene, actors } = stage(), asked = [], e = new Encounters({ scene, actors, ground: () => 0, surface: (x, z) => { asked.push([x, z]); return what; } }), bare = scene.children.length;
    e.receive([], 99); e.receive([moment()], 101); e.frame(100.1, 0.001);
    assert.equal(asked.length, 1); colours[what] = scene.children.at(-1).material.color.getHex();
    const chips = e.effects.filter(f => f.v), high = chips.map(f => f.o.position.y); assert.ok(chips.length >= 4);
    for (let i = 0; i < 40; i++) e.frame(103, 0.1);
    assert.equal(scene.children.length, bare); assert.ok(high.every(Number.isFinite));
  }
  assert.equal(new Set(Object.values(colours)).size, 3);
});

test('drones and robots are drawn where the core says, between two readings, and go when it no longer lists them', async () => {
  const { Devices } = await import('../../Tools/command_centre/static/devices.js');
  const scene = new T.Scene(), camera = new T.PerspectiveCamera(), loaded = [], d = new Devices({ scene, ground: x => x / 10, detail: () => 1, model: async (id, lod) => { loaded.push([id, lod]); return { scene: new T.Group() }; } });
  const one = (x, more = {}) => new Map([[3, { id: 3, kind: 'observation_drone', asset: 'drone_a', x, y: 0, z: 12, h: 0, ...more }]]);
  d.show(one(0), one(10), 0.5, camera, 0); await new Promise(r => setTimeout(r));
  const { group } = d.shown.get(3); assert.equal(group.position.x, 5); assert.ok(Math.abs(group.position.y - 12.5) < 0.1); assert.deepEqual(loaded, [['drone_a', 1], ['drone_a', 2]]);
  d.show(one(0), one(10), 0.5, camera, 1); assert.equal(group.children.filter(m => m.visible).length, 1); assert.equal(group.children.find(m => m.visible).userData.far, false);
  d.show(one(500), one(500), 1, camera, 2); assert.equal(group.children.find(m => m.visible).userData.far, true);
  d.show(one(0), one(0, { building: 7 }), 1, camera, 3); assert.equal(d.shown.size, 0); assert.equal(scene.children.length, 0);
});

test('one pose passes into the next, and somebody kneels down slowly', async () => {
  const { settle, CHANGE, wounded, KNEEL } = await import('../../Tools/command_centre/static/pose.js');
  const object = new T.Group(), arm = new T.Bone(); arm.name = 'upperarm_r'; object.add(arm); const a = { object, sunk: 0 }, turn = v => arm.quaternion.setFromEuler(new T.Euler(v, 0, 0)), at = () => 2 * Math.acos(Math.min(1, Math.abs(arm.quaternion.w)));
  turn(0); settle(a, 'idle', 0.05);
  let last = 0, steps = 0; do { turn(1.5); settle(a, 'raised', 0.05, 'kneel'); assert.ok(at() - last < 0.35 && at() >= last - 1e-6, 'no jump'); last = at(); steps++; } while (last < 1.499 && steps < 50);
  assert.ok(Math.abs(steps * 0.05 - CHANGE.slow) < 0.11, `${steps} steps`); assert.equal(KNEEL.length, 5);
  assert.ok(wounded({ health: 0.5, doing: 'guard' }) && !wounded({ health: 0.9 }) && !wounded({ health: 0.3, doing: 'lie' }));
});
