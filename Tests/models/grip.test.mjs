// SPDX-License-Identifier: Apache-2.0
// How weapons are held, on the skeleton of the exported characters: both hands lie on the weapon, and it points where the body faces.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { HOLDS, armed, astride, basis, grip, measure, release, stepAside, stow, wayOf } from '../../Tools/command_centre/static/grip.js';

/** The bones, sockets and clips of an exported file, without its surface: that needs no picture. */
function skeleton(name) {
  const file = readFileSync(new URL(`../../CityAssets/Exports/character/${name}_LOD0.glb`, import.meta.url)), n = file.readUInt32LE(12), j = JSON.parse(file.subarray(20, 20 + n)), data = file.subarray(28 + n);
  const read = i => { const a = j.accessors[i], v = j.bufferViews[a.bufferView], size = { SCALAR: 1, VEC3: 3, VEC4: 4 }[a.type], from = data.byteOffset + (v.byteOffset || 0) + (a.byteOffset || 0); assert.equal(a.componentType, 5126); return new Float32Array(data.buffer.slice(from, from + 4 * size * a.count)); };
  const joints = new Set(j.skins.flatMap(s => s.joints)), nodes = j.nodes.map((d, i) => { const o = joints.has(i) ? new T.Bone() : new T.Object3D(); o.name = d.name || ''; if (d.translation) o.position.fromArray(d.translation); if (d.rotation) o.quaternion.fromArray(d.rotation); if (d.scale) o.scale.fromArray(d.scale); return o; });
  j.nodes.forEach((d, i) => d.children?.forEach(c => nodes[i].add(nodes[c])));
  const object = new T.Group(); j.scenes[0].nodes.forEach(i => object.add(nodes[i]));
  const clips = j.animations.map(a => new T.AnimationClip(a.name, -1, a.channels.filter(c => c.target.path !== 'scale').map(c => { const s = a.samplers[c.sampler], turn = c.target.path === 'rotation'; return new (turn ? T.QuaternionKeyframeTrack : T.VectorKeyframeTrack)(`${nodes[c.target.node].name}.${turn ? 'quaternion' : 'position'}`, read(s.input), read(s.output)); })));
  const mixer = new T.AnimationMixer(object);
  return { object, mixer, act: Object.fromEntries(clips.map(c => [c.name, mixer.clipAction(c)])), worn: new Map(), v: 0 };
}
const LENGTH = { service_pistol: [-0.044, 0.148], tactical_carbine: [-0.24, 0.334], patrol_rifle: [-0.29, 0.564], shotgun: [-0.342, 0.644], less_lethal_launcher: [-0.30, 0.404] };
function carry(a, category) {
  const [back, front] = LENGTH[category], holder = new T.Group(), shape = new T.Mesh(new T.BoxGeometry(front - back, 0.05, 0.04)); shape.position.x = (front + back) / 2; shape.updateMatrixWorld();
  holder.userData = { category, socket: category === 'service_pistol' ? 'hip_r' : 'hand_r' }; if (category !== 'service_pistol') measure(holder, shape);
  a.worn.set(category, holder); a.object.getObjectByName('SOCKET_' + holder.userData.socket).add(holder); return holder;
}
function show(a, p, clip, seconds = 1) {
  for (let t = 0; t < seconds; t += 0.05) {
    const now = a.once?.clip ?? (clip === 'aim' ? 'aim' : undefined); stow(a, p, now); const name = basis(a, clip);
    if (a.playing !== name) { a.act[a.playing]?.stop(); a.act[name].play(); a.playing = name; }
    release(a); a.mixer.update(0.05); a.way = grip(a, p, 0.05, now, false);
  }
  a.object.updateMatrixWorld(true); return a;
}
const where = (a, name) => new T.Vector3().setFromMatrixPosition(a.object.getObjectByName(name).matrixWorld);
const onto = (a, name) => a.weapon.worldToLocal(where(a, name));
const barrel = a => new T.Vector3(1, 0, 0).transformDirection(a.weapon.matrixWorld);
const facing = a => new T.Vector3(1, 0, 0).applyQuaternion(a.object.quaternion);

for (const who of ['municipal_officer', 'response_officer', 'tactical_medic']) test(`${who}: both hands lie on the weapon in every way of holding it`, () => {
  for (const [category, clip, speed] of ['service_pistol', 'tactical_carbine', 'patrol_rifle', 'shotgun', 'less_lethal_launcher'].flatMap(c => [[c, 'aim', 0], [c, 'ready', 0], [c, 'walk', 1.4], [c, 'run', 3.6]])) {
    const a = skeleton(who), says = `${category}, ${clip}`; carry(a, category); a.v = speed; a.object.position.set(40, 3, -7); a.object.rotation.y = 1.1;
    show(a, { officer: true, drawn: 1, weapon: category }, clip);
    const r = onto(a, 'SOCKET_hand_r'), l = onto(a, 'SOCKET_hand_l'), pistol = category === 'service_pistol';
    assert.ok(r.length() < 0.01, `${says}: right hand ${r.length().toFixed(3)} m from the grip`);
    if (pistol) assert.ok(l.length() < 0.07, `${says}: left hand ${l.length().toFixed(3)} m from the grip`);
    else assert.ok(l.x > 0.15 && l.x < LENGTH[category][1] && Math.abs(l.y) < 0.05 && Math.abs(l.z) < 0.05, `${says}: left hand at ${l.toArray().map(x => x.toFixed(3))}`);
    const b = barrel(a), along = b.dot(facing(a)); assert.ok(b.y < 0.02, `${says}: the muzzle points up`); assert.ok(clip === 'aim' ? along > 0.999 : along > 0.5, `${says}: ${along.toFixed(2)} forward`);
    const eye = where(a, 'SOCKET_head').y, height = where(a, 'SOCKET_hand_r').y;
    assert.ok(clip === 'aim' ? eye - height < 0.24 : height < eye - 0.15, `${says}: ${(eye - height).toFixed(2)} m below the eyes`);
    if (!pistol) { const stock = a.weapon.localToWorld(new T.Vector3(LENGTH[category][0], 0, 0)), shoulder = where(a, 'upperarm_r'); assert.ok(stock.distanceTo(shoulder) < 0.14, `${says}: stock ${stock.distanceTo(shoulder).toFixed(2)} m from the shoulder`); }
  }
});
test('arms keep their length, and the clip has its own pose back afterwards', () => {
  const a = skeleton('municipal_officer'), plain = skeleton('municipal_officer'), p = { officer: true, drawn: 1 }; carry(a, 'service_pistol');
  const length = (a, s) => where(a, 'upperarm_' + s).distanceTo(where(a, 'lowerarm_' + s)) + where(a, 'lowerarm_' + s).distanceTo(where(a, 'hand_' + s));
  a.object.updateMatrixWorld(true); const before = ['l', 'r'].map(s => length(a, s)); show(a, p, 'aim'); ['l', 'r'].forEach((s, i) => assert.ok(Math.abs(length(a, s) - before[i]) < 1e-4));
  show(a, { officer: true }, 'walk', 3); show(plain, { officer: true }, 'walk', 3);
  for (const n of ['hand_l', 'hand_r', 'index_03_r', 'head']) assert.ok(where(a, n).distanceTo(where(plain, n)) < 1e-3, n);
});
test('the legs go sideways and backwards while the weapon stays on the target', () => {
  const p = { officer: true, drawn: 1, weapon: 'tactical_carbine' };
  for (const [way, back, turn] of [[0, false, 0], [1, false, 1], [-1.4, false, -1.1], [Math.PI, true, 0], [2.6, true, 2.6 - Math.PI], [-2.6, true, Math.PI - 2.6]]) {
    const o = astride(way); assert.equal(o.back, back, `${way}`); assert.ok(Math.abs(o.turn - turn) < 1e-9, `${way}: ${o.turn}`);
    const a = skeleton('response_officer'); carry(a, 'tactical_carbine'); a.v = 1.4; show(a, p, 'walk');
    const hips = () => where(a, 'thigh_r').sub(where(a, 'thigh_l')).setY(0).normalize(), chest = () => where(a, 'upperarm_r').sub(where(a, 'upperarm_l')).setY(0).normalize();
    release(a); a.object.updateMatrixWorld(true); const h = hips(), c = chest(); stepAside(a, o.turn); a.object.updateMatrixWorld(true);
    const turned = Math.atan2(h.x * hips().z - h.z * hips().x, h.dot(hips())); assert.ok(Math.abs(turned - o.turn) < 0.02, `${way}: hips turn ${turned.toFixed(2)}`);
    assert.ok(chest().dot(c) > 0.99, `${way}: the chest stays`); grip(a, p, 0, undefined, false); a.object.updateMatrixWorld(true);
    assert.ok(barrel(a).dot(facing(a)) > 0.5 && onto(a, 'SOCKET_hand_r').length() < 0.01, `${way}: the weapon stays`);
    release(a); a.object.updateMatrixWorld(true); assert.ok(hips().dot(h) > 0.9999, 'and the clip has its own pose back');
  }
});
test('somebody who comes into view while time stands still holds the weapon already', () => {
  const a = skeleton('municipal_officer'), p = { officer: true, drawn: 1, doing: 'defend' }; carry(a, 'service_pistol'); stow(a, p); a.act.present.play(); a.mixer.update(0);
  assert.equal(grip(a, p, 0, undefined, false), 'aim'); a.object.updateMatrixWorld(true); assert.ok(onto(a, 'SOCKET_hand_l').length() < 0.07);
});
test('one weapon is in the hands, the others hang where they belong', () => {
  const a = skeleton('response_officer'), pistol = carry(a, 'service_pistol'), rifle = carry(a, 'patrol_rifle'), at = o => o.parent.name;
  stow(a, { officer: true, drawn: 1, weapon: 'service_pistol' }); assert.deepEqual([at(pistol), at(rifle)], ['SOCKET_hand_r', 'SOCKET_back']);
  stow(a, { officer: true, drawn: 1, weapon: 'patrol_rifle' }); assert.deepEqual([at(pistol), at(rifle)], ['SOCKET_hip_r', 'SOCKET_hand_r']);
  stow(a, { officer: true, doing: 'handcuff' }); assert.deepEqual([at(pistol), at(rifle)], ['SOCKET_hip_r', 'SOCKET_back']);
  stow(a, { officer: true, doing: 'stand' }); assert.deepEqual([at(pistol), at(rifle)], ['SOCKET_hip_r', 'SOCKET_hand_r']);
});
test('the way of holding follows from what somebody does', () => {
  const a = { inHand: 'pistol', v: 0 }, of = (p, clip, v = 0, duck = false) => wayOf({ drawn: 1, ...p }, { ...a, v }, clip, duck);
  assert.equal(of({ doing: 'defend' }), 'aim'); assert.equal(of({ doing: 'cover' }, undefined, 0, true), 'low'); assert.equal(of({ doing: 'stand' }), 'low');
  assert.equal(of({}, undefined, 1.4), 'walk'); assert.equal(of({}, undefined, 4), 'run'); assert.equal(of({ doing: 'lead' }), 'one'); assert.equal(of({}, 'shove'), null);
  for (const doing of ['lie', 'sit', 'treat', 'handcuff']) assert.equal(of({ doing }), null, doing);
  assert.equal(wayOf({ doing: 'stand' }, { inHand: null, v: 0 }), null); assert.equal(armed({ officer: false, holds: 'phone' }, {}), null);
  for (const kind of Object.values(HOLDS)) for (const w of ['low', 'walk', 'run']) assert.ok(kind[w][3] > 10, 'the muzzle is down while nobody aims');
});
