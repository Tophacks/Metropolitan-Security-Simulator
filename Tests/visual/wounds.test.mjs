// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { Aftermath, blood, boneOf, clutching, fallOf, jolt, pierces, placeOf, recoil, recover, setBlood, struck } from '../../Tools/command_centre/static/wounds.js';
import { heard, shotOf } from '../../Tools/command_centre/static/sounds.js';
import { Encounters } from '../../Tools/command_centre/static/encounter.js';

const m = (more = {}) => ({ t: 100, contact: 1, kind: 'force', who: 10, target: 5, x: 0, y: 0, tx: 8, ty: 0, effect: true, tool: 'service_pistol', ...more });
const BONES = [['pelvis', 0.95, 0], ['spine_01', 1.05, 0], ['spine_02', 1.25, 0], ['neck_01', 1.5, 0], ...['l', 'r'].flatMap(s => [['upperarm_' + s, 1.4, 0.2], ['lowerarm_' + s, 1.15, 0.22], ['thigh_' + s, 0.9, 0.1], ['calf_' + s, 0.5, 0.1]])];
/** Somebody made of bones and one box as the body. */
function person(x = 8, z = 0) {
  const object = new T.Group(), bones = {}, parent = { spine_01: 'pelvis', spine_02: 'spine_01', neck_01: 'spine_02', upperarm_l: 'spine_02', upperarm_r: 'spine_02', lowerarm_l: 'upperarm_l', lowerarm_r: 'upperarm_r', thigh_l: 'pelvis', thigh_r: 'pelvis', calf_l: 'thigh_l', calf_r: 'thigh_r' };
  for (const [n, y, s] of BONES) { const b = new T.Bone(), p = BONES.find(o => o[0] === parent[n]); b.name = n; bones[n] = b; const side = n.endsWith('_l') ? -s : s; b.position.set(0, y - (p ? p[1] : 0), side - (p ? (parent[n].endsWith('_l') ? -p[2] : p[2]) : 0)); (p ? bones[parent[n]] : object).add(b); }
  object.position.set(x, 0, z); new T.Group().add(object); object.updateMatrixWorld(true);
  return { object, x, z, act: { collapse: {}, drop_back: {}, stagger: {}, fall: {} }, p: { health: 0.4 } };
}

test('only projectiles break the skin', () => {
  assert.ok(pierces(m())); assert.ok(pierces(m({ tool: 'patrol_rifle' }))); assert.ok(pierces(m({ kind: 'attack', tool: 'distant' })));
  for (const tool of ['less_lethal_launcher', 'conducted_energy_device', 'baton', 'irritant_spray', 'none']) assert.ok(!pierces(m({ tool })), tool);
  assert.ok(!pierces(m({ kind: 'attack', tool: 'near' })));
});

test('the place of a wound belongs to the moment, and never lies under a vest', () => {
  const seen = new Set();
  for (let t = 0; t < 400; t++) { const a = placeOf(m({ t })); assert.deepEqual(a, placeOf(m({ t }))); seen.add(a.name); assert.ok(!['chest', 'side'].includes(placeOf(m({ t }), true).name)); assert.match(boneOf(a), /^(spine_0[12]|(upperarm|lowerarm|thigh)_[lr])$/); }
  assert.equal(seen.size, 6);
});

test('a fall answers the direction of the hit', () => {
  const front = { x: -1, z: 0, hard: true }, behind = { x: 1, z: 0, hard: true };
  assert.equal(fallOf(front, 0, 1)[0], 'drop_back'); assert.equal(fallOf(behind, 0, 1)[0], 'collapse'); assert.equal(fallOf(null, 0, 1)[0], 'collapse'); assert.equal(fallOf({ ...front, hard: false }, 0, 1)[0], 'collapse');
  assert.equal(fallOf({ x: 0, z: 1, hard: true }, Math.PI / 2, 1)[0], 'drop_back'); // whoever is turned a quarter to the left looks along -z
  const { clips, bones } = JSON.parse(readFileSync(new URL('../../Tools/command_centre/static/physical/clips.json', import.meta.url)));
  for (const h of [front, behind]) { const [clip, , after] = fallOf(h, 0, 1), last = [clips[clip].rotation].flat(9).slice(-4 * bones), first = [clips[after].rotation].flat(9).slice(0, 4 * bones); const same = Array.from({ length: bones }, (_, b) => Math.abs([0, 1, 2, 3].reduce((n, k) => n + last[4 * b + k] * first[4 * b + k], 0))); assert.ok(Math.min(...same) > 0.9999, `${clip} ends as ${after} begins`); }
});

test('the body gives way along the shot, comes back, and leaves the bones as the clip had them', () => {
  const a = person(), bones = {}; a.object.traverse(o => { if (o.isBone) bones[o.name] = o; }); const at = () => { a.object.updateMatrixWorld(true); return new T.Vector3().setFromMatrixPosition(bones.neck_01.matrixWorld); }, still = at();
  struck(a, { x: 1, z: 0 }, { name: 'thigh', side: 'l' }, true); recoil(a, 0.05);
  assert.ok(at().x > still.x + 0.02, 'away from where it came'); recover(a); assert.ok(at().distanceTo(still) < 1e-6);
  for (let i = 0; i < 12; i++) { recoil(a, 0.05); recover(a); } assert.equal(a.hit, null); assert.ok(at().distanceTo(still) < 1e-6);
  assert.equal(jolt(0), 0); assert.equal(jolt(9), 0);
});

test('the free hand goes to the wound, the other arm to an arm', () => {
  for (const name of ['shoulder', 'arm', 'forearm', 'chest', 'side']) for (const side of ['l', 'r']) assert.notEqual(clutching({ name, side })[0], side);
  assert.equal(clutching({ name: 'thigh', side: 'l' })[0], 'l');
});

test('blood can be switched off, and nothing else goes with it', () => {
  const scene = new T.Scene(), marks = new Aftermath({ scene, ground: () => 0 }), a = person(); assert.equal(blood(), true);
  marks.wound(a, m(), { x: 1, z: 0 }, { name: 'arm', side: 'l' }, { x: 8, z: 0 }); for (let i = 0; i < 20; i++) marks.frame(0.05);
  assert.equal(marks.floor.mesh.count, 6); assert.equal(marks.worn.size, 1); const [stain] = marks.worn; assert.equal(stain.parent.name, 'upperarm_l');
  setBlood(false); marks.show(); assert.equal(marks.floor.mesh.visible, false); assert.equal(stain.visible, false); assert.equal(marks.holes.mesh.visible, true); assert.equal(marks.brass.mesh.visible, true);
  marks.wound(a, m({ t: 101 }), { x: 1, z: 0 }, { name: 'arm', side: 'l' }, { x: 8, z: 0 }); assert.ok([...marks.worn].every(o => !o.visible));
  setBlood(true); marks.show(); assert.ok([...marks.worn].every(o => o.visible)); assert.equal(marks.floor.mesh.visible, true);
});

test('the stain below somebody who lies there grows with the injury and then stops', () => {
  const marks = new Aftermath({ scene: new T.Scene(), ground: () => 0 }), size = health => { const a = person(); a.low = true; a.hurtAt = { name: 'side', side: 'l' }; for (let i = 0; i < 2000; i++) marks.bleed(health, a, { health }, 0.1); return marks.pools.find(o => o.key === health).size; };
  const light = size(0.7), grave = size(0.1); assert.ok(light < grave && grave < 0.8, `${light} ${grave}`);
  const a = person(); a.low = true; marks.bleed('x', a, { health: 0.1 }, 1); assert.ok(!marks.pools.some(o => o.key === 'x')); // down, but not from a projectile
});

test('a shot leaves a hole in what it meets, and the number of marks has an end', () => {
  const wall = new T.Mesh(new T.BoxGeometry(1, 4, 20), new T.MeshBasicMaterial()); wall.position.set(10, 2, 0); wall.updateMatrixWorld(true);
  const marks = new Aftermath({ scene: new T.Scene(), ground: () => 0, solids: () => [wall] }), h = marks.hole(new T.Vector3(6, 1.2, 0), new T.Vector3(1, 0, 0), 6);
  assert.ok(Math.abs(h.point.x - 9.5) < 1e-6); assert.ok(h.normal.x < -0.99); assert.equal(marks.hole(new T.Vector3(6, 1.2, 0), new T.Vector3(-1, 0, 0), 6), null);
  for (let i = 0; i < 400; i++) marks.hole(new T.Vector3(6, 1 + (i % 9) / 9, 0), new T.Vector3(1, 0, 0), 6); assert.equal(marks.holes.mesh.count, 160);
});

test('a spent case falls to the ground, rings once and lies still', () => {
  const heard = [], marks = new Aftermath({ scene: new T.Scene(), ground: () => 0, sound: s => heard.push(s) }); marks.eject(new T.Vector3(0, 1.4, 0), new T.Vector3(1, 0, 0), 7);
  for (let i = 0; i < 100; i++) marks.frame(0.05); assert.equal(marks.cases.length, 0); assert.deepEqual(heard, ['case']); const at = new T.Matrix4(); marks.brass.mesh.getMatrixAt(0, at); assert.ok(at.elements[13] < 0.02 && at.elements[14] > 0.3); // to the right
});

test('the picture of a hit follows the record: no wound without one', () => {
  const said = [], scene = new T.Scene(), actors = new Map([['p:10', person(0)], ['p:5', person(8)]]), e = new Encounters({ scene, actors, ground: () => 0, sound: s => said.push(s) }), victim = actors.get('p:5');
  e.receive([], 99); e.receive([m({ effect: false })], 101); e.frame(101, 0.01); assert.equal(victim.hurtAt, undefined); assert.equal(e.marks.worn.size, 0); assert.ok(!said.includes('flesh'));
  e.receive([m({ t: 102, tool: 'less_lethal_launcher' })], 103); e.frame(103, 0.01); assert.ok(victim.hit); assert.equal(e.marks.worn.size, 0);
  e.receive([m({ t: 104 })], 105); e.frame(105, 0.01); assert.ok(victim.hurtAt); assert.equal(e.marks.worn.size, 1); assert.ok(said.includes('flesh'));
  e.receive([m({ t: 106, kind: 'fall', who: 5, target: 10, tool: null })], 107); e.frame(107, 0.01); assert.ok(['collapse', 'drop_back'].includes(victim.once.clip)); assert.ok(['lie', 'lie_hurt'].includes(victim.lies));
  e.receive([], 1); assert.equal(e.marks.worn.size, 0); // another save
});

test('every issued firearm has a sound of its own kind, and distance dulls and delays it', () => {
  for (const [tool, kind] of [['service_pistol', 'service_pistol'], ['precision_rifle', 'precision_rifle'], ['tactical_carbine', 'tactical_carbine'], ['shotgun', 'shotgun'], ['less_lethal_launcher', 'less_lethal_launcher'], ['distant', 'service_pistol'], ['baton', null], ['case', null]]) assert.equal(shotOf(tool), kind, tool);
  const near = heard(5), far = heard(300); assert.ok(far.level < near.level && far.top < near.top); assert.ok(Math.abs(far.late - 0.875) < 0.01);
});

test('somebody falls once: they stand until the second of the fall and do not get up for a later moment', () => {
  const a = person(), e = new Encounters({ scene: new T.Scene(), actors: new Map([['p:5', a]]), ground: () => 0, sound() {} }), fall = m({ t: 104, kind: 'fall', who: 5, target: 10, tool: null });
  e.receive([], 99); e.receive([fall], 105); e.frame(103, 0.01); assert.equal(e.lying(5, a, false), false);
  assert.equal(e.lying(5, a, true), false); assert.equal(a.once, undefined); // the reading is ahead of the picture
  e.frame(104.1, 0.01); assert.equal(e.lying(5, a, true), true); const { once } = a; assert.equal(once.why, 'fall');
  e.receive([fall, m({ t: 105 })], 106); e.frame(105.1, 0.01); assert.equal(a.once, once); a.once = null; assert.equal(e.lying(5, a, true), true); assert.equal(a.once, null);
  const slow = person(); e.actors.set('p:8', slow); e.receive([m({ t: 106, kind: 'fall', who: 8, tool: null })], 107); e.frame(106.1, 0.01);
  assert.equal(e.lying(8, slow, false), true); e.frame(112, 0.01); assert.equal(e.lying(8, slow, false), false); // gets up when nothing says that they lie
  const early = person(); assert.equal(e.lying(6, early, true), true); assert.equal(early.once, undefined); // lay there when they came into view
  const silent = person(); e.lying(7, silent, false); assert.equal(e.lying(7, silent, true), true); assert.equal(silent.once.why, 'fall');
});
