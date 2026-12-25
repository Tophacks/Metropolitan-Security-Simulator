// SPDX-License-Identifier: Apache-2.0
// Free-roaming 3D view of the running simulation in WebGL. It only reads state, so watching never changes what happens.
// Simulation (x, y) in metres maps to scene (x, z). Models face +X; building fronts face +Z.
import * as T from './vendor/three.min.js';
import { equipment, UNIFORM } from './equipment.js';

const $ = id => document.getElementById(id);
const get = async url => { const r = await fetch(url); if (!r.ok) throw new Error(url); return r.json(); };
const post = (url, body) => fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
const ROAD = { street: 9, arterial: 15, highway: 24, bridge: 16, tunnel: 14, water: 40 };
const QUALITY = { low: { lod: 2, people: 14, near: 1, shadow: 0, ratio: 1 }, medium: { lod: 1, people: 45, near: 1, shadow: 2048, ratio: 1.5 }, high: { lod: 0, people: 110, near: 0, shadow: 4096, ratio: 2 } };
const CIVIL = ['sedan', 'hatchback', 'suv', 'sedan', 'hatchback'];
const PAINT = [0x9a9da1, 0xd9dadb, 0x26292d, 0x5e1a26, 0x1f3b63, 0x2d6a68, 0x8c5a22];
const FOLK = ['civilian_a', 'civilian_b', 'civilian_c', 'civilian_d', 'government_official', 'suspect'];
const VEHICLE = { patrol_car: 'patrol_car', suv: 'patrol_suv', unmarked_car: 'unmarked_car', armoured_response: 'armoured_response', ambulance: 'ambulance', fire_engine: 'fire_engine', patrol_boat: 'patrol_boat', cutter_vessel: 'cutter_vessel' };
const CREW = { ambulance: 'paramedic', fire_engine: 'firefighter', unmarked_car: 'investigative_agent', suv: 'provincial_officer', patrol_car: 'municipal_officer', armoured_response: 'municipal_officer' };
const MOVER = { 2: 'city_bus', 3: 'delivery_van', 4: 'repair_van', 5: 'cutter_vessel' };

let map, S, category = {}, Q = QUALITY[new URLSearchParams(location.search).get('detail')] || QUALITY.medium;
const renderer = new T.WebGLRenderer({ canvas: $('view'), antialias: true });
renderer.toneMapping = T.ACESFilmicToneMapping;
renderer.shadowMap.type = T.PCFShadowMap;
const scene = new T.Scene(), camera = new T.PerspectiveCamera(55, 1, 0.3, 6000);
scene.fog = new T.Fog(0xb4c4d0, 500, 2600);
const sun = new T.DirectionalLight(0xfff0dc, 3), sky = new T.HemisphereLight(0xbfd4e6, 0x6f6a5e, 1.4);
scene.add(sun, sun.target, sky);
const city = new T.Group(), live = new T.Group(), works = new T.Group();
scene.add(city, live, works);

// --- models ---------------------------------------------------------------------------------------------------------------------------
const loader = new T.GLTFLoader(), models = new Map();
const model = (id, lod) => {
  const k = id + lod;
  if (!models.has(k)) models.set(k, loader.loadAsync(`/assets/${category[id]}/${id}_LOD${lod}.glb`));
  return models.get(k);
};
/** Flatten a model into (geometry, material) pairs so that many copies draw in one call each. */
async function flat(id, lod) {
  const { scene: s } = await model(id, lod), out = [];
  s.updateMatrixWorld(true);
  s.traverse(o => { if (o.isMesh) out.push([o.geometry.clone().applyMatrix4(o.matrixWorld), o.material]); });
  return out;
}
async function instances(parent, id, lod, matrices, tint) {
  for (const [geo, mat] of await flat(id, lod)) {
    const m = new T.InstancedMesh(geo, mat, matrices.length);
    matrices.forEach((x, i) => { m.setMatrixAt(i, x); if (tint) m.setColorAt(i, tint(i)); });
    m.castShadow = m.receiveShadow = true;
    parent.add(m);
  }
}
const matrix = (x, y, z, yaw = 0, sx = 1, sy = sx, sz = sx) => new T.Matrix4().compose(new T.Vector3(x, y, z), new T.Quaternion().setFromAxisAngle(new T.Vector3(0, 1, 0), yaw), new T.Vector3(sx, sy, sz));

// --- city -----------------------------------------------------------------------------------------------------------------------------
const SIZE = {};
let buildingMeshes = [];
async function construct() {
  city.clear(); buildingMeshes = [];
  const box = new T.BoxGeometry(1, 1, 1), flatBoxes = (list, colour, rough = 0.95) => {
    if (!list.length) return;
    const m = new T.InstancedMesh(box, new T.MeshStandardMaterial({ color: colour, roughness: rough }), list.length);
    list.forEach((x, i) => m.setMatrixAt(i, x)); m.receiveShadow = true; city.add(m);
  };
  const ground = new T.Mesh(new T.PlaneGeometry(12000, 12000), new T.MeshStandardMaterial({ color: 0x5f6d55, roughness: 1 }));
  ground.rotation.x = -Math.PI / 2; ground.position.y = -0.25; ground.receiveShadow = true; city.add(ground);
  flatBoxes(map.districts.map(d => matrix(d.x + d.w / 2, -0.06, d.y + d.h / 2, 0, d.w + 20, 0.28, d.h + 20)), 0x8d8c86);
  const roads = [], water = [], lines = [], lamps = [];
  for (const e of map.edges) {
    const dx = e.x2 - e.x1, dz = e.y2 - e.y1, len = Math.hypot(dx, dz), yaw = Math.atan2(-dz, dx), cx = (e.x1 + e.x2) / 2, cz = (e.y1 + e.y2) / 2, w = ROAD[e.kind];
    if (e.kind === 'water') { water.push(matrix(cx, -0.05, cz, yaw, len + 40, 0.1, 200)); continue; }
    roads.push(matrix(cx, 0.0 + (Math.abs(dx) > Math.abs(dz) ? 0 : 0.006), cz, yaw, len + w, 0.2, w));
    for (let t = 12; t < len - 10; t += 9) lines.push(matrix(e.x1 + dx * t / len, 0.108, e.y1 + dz * t / len, yaw, 3.2, 0.01, 0.16));
    for (const t of [0.25, 0.75]) { const s = t < 0.5 ? 1 : -1; lamps.push(matrix(e.x1 + dx * t - dz / len * (w / 2 + 1.2) * s, 0.08, e.y1 + dz * t + dx / len * (w / 2 + 1.2) * s, yaw + s * Math.PI / 2)); }
  }
  flatBoxes(roads, 0x34363a); flatBoxes(lines, 0xd8d8d2); flatBoxes(water, 0x2d5a6b, 0.2);
  await instances(city, 'street_light', 2, lamps);

  const groups = Map.groupBy(map.buildings, b => b.kind);
  for (const [kind, list] of groups) {
    const { scene: s } = await model(kind, 2), b = new T.Box3().setFromObject(s), size = b.getSize(new T.Vector3());
    SIZE[kind] = size;
    const generic = ['office', 'apartment', 'shop', 'house', 'factory', 'warehouse', 'school'].includes(kind);
    const place = list.map(q => {
      // Fronts look toward the nearest street: lots sit in block corners, so the nearer side wins.
      const front = nearestRoad(q.x, q.y), turned = Math.abs(front[0]) > Math.abs(front[1]);
      const w = turned ? q.d : q.w, d = turned ? q.w : q.d;
      const u = Math.min(w / size.x, d / size.z) * 0.98;
      const yaw = Math.atan2(front[0], front[1]);
      const c = b.getCenter(new T.Vector3());
      const sx = generic ? w / size.x : u, sz = generic ? d / size.z : u, sy = generic ? Math.max(0.35, q.floors * 3.6 / size.y) : u;
      const m = matrix(q.x, 0.1, q.y, yaw, sx, sy, sz);
      return m.multiply(new T.Matrix4().makeTranslation(-c.x, 0, -c.z));
    });
    const shade = i => { const n = (list[i].id * 2654435761 >>> 0) / 2 ** 32; return new T.Color().setHSL(0.08 + 0.05 * n, 0.12, 0.80 + 0.18 * n); };
    const before = city.children.length;
    await instances(city, kind, Q.lod, place, shade);
    buildingMeshes.push({ list, shade, meshes: city.children.slice(before) });
  }
}
function nearestRoad(x, y) {
  let best = 1e9, dir = [0, 1];
  for (const e of map.edges) {
    if (e.kind === 'water') continue;
    const dx = e.x2 - e.x1, dy = e.y2 - e.y1, l = dx * dx + dy * dy, t = Math.max(0, Math.min(1, ((x - e.x1) * dx + (y - e.y1) * dy) / l));
    const vx = e.x1 + dx * t - x, vy = e.y1 + dy * t - y, r = Math.hypot(vx, vy);
    if (r < best) best = r, dir = Math.abs(vx) > Math.abs(vy) ? [Math.sign(vx), 0] : [0, Math.sign(vy)];
  }
  return dir;
}

// --- damage and worksites -------------------------------------------------------------------------------------------------------------
let worksKey = '';
const rubble = new T.InstancedMesh(new T.DodecahedronGeometry(0.5), new T.MeshStandardMaterial({ color: 0x77706a, roughness: 1 }), 600);
rubble.castShadow = true; scene.add(rubble);
async function worksites() {
  const k = JSON.stringify(S.damages.map(d => [d.id, d.stage, d.props])) + JSON.stringify(S.damaged_buildings);
  if (k === worksKey) return;
  worksKey = k;
  const condition = new Map(S.damaged_buildings), dark = new T.Color(0x3a322d);
  for (const g of buildingMeshes) for (const m of g.meshes) { g.list.forEach((b, i) => m.setColorAt(i, condition.has(b.id) ? g.shade(i).lerp(dark, Math.min(0.65, 1.1 - condition.get(b.id) / 100)) : g.shade(i))); m.instanceColor.needsUpdate = true; }
  const place = {}, put = (id, x, z, yaw, y = 0.1) => (place[id] ||= []).push(matrix(x, y, z, yaw));
  const crews = [];
  let stones = 0;
  for (const d of S.damages) {
    const f = d.kind === 'building' ? nearestRoad(d.x, d.y) : [0, 1], b = d.kind === 'building' && map.buildings.find(b => Math.abs(b.x - d.x) < 2 && Math.abs(b.y - d.y) < 2);
    const reach = b ? (f[0] ? b.w : b.d) / 2 : 0, ox = d.x + f[0] * reach, oz = d.y + f[1] * reach, along = [f[1], -f[0]], yaw = Math.atan2(f[0], f[1]);
    const at = (a, o) => [ox + along[0] * a + f[0] * o, oz + along[1] * a + f[1] * o];
    for (const [name, n] of d.props) for (let i = 0; i < Math.min(n, 8); i++) {
      if (name === 'barrier') { const s = i % 2 ? 1 : -1, r = Math.floor(i / 2); put('barrier', ...(b ? at(s * (1.4 + 2.6 * r), 5) : at(s * 4.5, (r - 1) * 2.6)), b ? yaw : yaw + Math.PI / 2); }
      else if (name === 'scaffold') { if (i < 2) put('scaffold', ...at((i - 0.5) * 10.4, 0.6), yaw + Math.PI); }
      else if (name === 'construction_worker') { if (i < 4) crews.push([...at(-2.5 + 1.7 * i, 2.8), yaw + Math.PI / 2 + i]); }
      else put(name, ...at(b ? 9 + 8 * i : 0, b ? 7 : 6 + 7 * i), yaw);
    }
    if (d.stage < 6 && d.severity > 0.15) for (let i = 0; i < 6 + d.severity * 34 && stones < 600; i++) {
      const q = n => ((Math.sin((d.id + 1) * 127.1 + i * 311.7 + n * 74.7) * 43758.5) % 1 + 1) % 1, size = 0.25 + 1.1 * q(3) * d.severity;
      const [x, z] = at((q(1) - 0.5) * 9, b ? 1 + q(2) * 4 : (q(2) - 0.5) * 5);
      rubble.setMatrixAt(stones++, matrix(x, 0.1 + size * 0.2, z, q(4) * 6, size, size * 0.7, size));
    }
  }
  rubble.count = stones; rubble.instanceMatrix.needsUpdate = true; rubble.computeBoundingSphere();
  const fresh = new T.Group();
  for (const [id, list] of Object.entries(place)) await instances(fresh, id, Math.min(1, Q.lod), list);
  works.clear(); works.add(fresh);
  workers = crews;
}
let workers = [];

// --- moving things --------------------------------------------------------------------------------------------------------------------
// Snapshots carry simulation time. The view runs slightly behind the newest one and blends between two, so motion is even.
const snaps = []; let viewTime = null, speed = 0;
function snapshot() {
  if (snaps.length && S.now < snaps.at(-1).now) { snaps.length = 0; viewTime = null; }
  if (snaps.length && S.now === snaps.at(-1).now) return;
  const m = new Map();
  for (const a of S.agents) { if (a[0] === 1 || (a[0] === 0 && a[5] === 2)) continue; m.set(a[0] + ':' + a[3], { x: a[1], z: a[2], kind: a[0], mode: a[5], id: a[3] }); }
  for (const u of S.units) if (u.status !== 'station') m.set('u:' + u.id, { x: u.x, z: u.y, kind: 1, unit: u, id: u.id });
  snaps.push({ now: S.now, m });
  if (snaps.length > 5) snaps.shift();
}
const actors = new Map(); // key -> { object, mixer, heading, ... }
let pending = new Set();

async function make(k, p) {
  let id, person = p.kind === 0 && p.mode === 0;
  if (person) id = FOLK[p.id % FOLK.length];
  else if (p.kind === 0) id = CIVIL[p.id % CIVIL.length];
  else if (p.kind === 1) id = VEHICLE[p.unit.vehicle] || 'patrol_car';
  else id = MOVER[p.kind];
  const a = person ? await figure(id) : await car(id, p);
  a.person = person; a.id = id;
  live.add(a.object);
  return a;
}
async function car(id, p) {
  const g = await model(id, Q.near), object = g.scene.clone(), wheels = [], lights = [];
  object.traverse(o => {
    if (/^wheel_/.test(o.name) && !o.isMesh || (o.isMesh && /^wheel_/.test(o.name) && !/^wheel_/.test(o.parent.name))) wheels.push(o);
    if (o.isMesh) {
      o.castShadow = o.receiveShadow = true;
      if (p.kind === 0 && /M_(silver|teal|wine)/.test(o.material.name)) { o.material = o.material.clone(); o.material.color.setHex(PAINT[p.id % PAINT.length]); }
      if (/beacon_(blue|red)/.test(o.material.name)) { o.material = o.material.clone(); lights.push(o.material); }
    }
  });
  return { object, wheels, lights };
}
async function figure(id) {
  const [g, clips] = await Promise.all([model(id, Q.near), model(id, 0)]);
  const object = T.cloneSkinned(g.scene), mixer = new T.AnimationMixer(object), act = {};
  for (const c of clips.animations) act[c.name] = mixer.clipAction(c);
  object.traverse(o => { if (o.isMesh) { o.castShadow = true; o.frustumCulled = false; } });
  return { object, mixer, act, playing: null };
}
function play(a, name) { if (a.playing === name || !a.act[name]) return; const next = a.act[name].reset().play(); if (a.playing) next.crossFadeFrom(a.act[a.playing], 0.25); a.playing = name; }

function edgeWidth(x, z) { let best = 1e9, w = 9; for (const e of map.edges) { const dx = e.x2 - e.x1, dy = e.y2 - e.y1, t = Math.max(0, Math.min(1, ((x - e.x1) * dx + (z - e.y1) * dy) / (dx * dx + dy * dy))), r = Math.hypot(e.x1 + dx * t - x, e.y1 + dy * t - z); if (r < best) best = r, w = ROAD[e.kind]; } return w; }

function motion(dt) {
  if (snaps.length < 2) { if (!snaps.length) return; viewTime = snaps[0].now; }
  const last = snaps.at(-1), lag = Math.max(1.2, 0.7 * speed);
  if (viewTime === null) viewTime = last.now - lag;
  viewTime += dt * speed;
  viewTime += (last.now - lag - viewTime) * Math.min(1, dt * 1.5);
  if (speed === 0) viewTime = Math.min(last.now, viewTime + dt * 30);
  let i = snaps.length - 1;
  while (i > 0 && snaps[i].now > viewTime) i--;
  const A = snaps[i], B = snaps[Math.min(i + 1, snaps.length - 1)], t = B.now > A.now ? Math.max(0, Math.min(1, (viewTime - A.now) / (B.now - A.now))) : 1;
  const wanted = [];
  for (const [k, b] of B.m) {
    const a = A.m.get(k) || b, x = a.x + (b.x - a.x) * t, z = a.z + (b.z - a.z) * t;
    wanted.push([Math.hypot(x - camera.position.x, z - camera.position.z), k, b, x, z]);
  }
  wanted.sort((p, q) => p[0] - q[0]);
  let people = 0;
  const seen = new Set();
  for (const [, k, p, x, z] of wanted) {
    if (p.kind === 0 && p.mode === 0 && ++people > Q.people && k !== following) continue;
    seen.add(k);
    const a = actors.get(k);
    if (!a) { if (!pending.has(k)) { pending.add(k); make(k, p).then(v => actors.set(k, v)).catch(() => {}).finally(() => pending.delete(k)); } continue; }
    const px = a.x ?? x, pz = a.z ?? z, move = Math.hypot(x - px, z - pz);
    if (move > 0.004 || a.yaw === undefined) {
      const want = move > 0.004 ? Math.atan2(-(z - pz), x - px) : (k.length * 1.57) % 6;
      if (a.yaw === undefined || move > 40) a.yaw = want; else { let d = ((want - a.yaw + Math.PI) % (2 * Math.PI) + 2 * Math.PI) % (2 * Math.PI) - Math.PI; a.yaw += d * Math.min(1, dt * 7); }
      a.width ??= edgeWidth(x, z);
      if (Math.random() < 0.05) a.width = edgeWidth(x, z);
    }
    const v = dt > 0 ? move / dt : 0; a.v = (a.v || 0) * 0.9 + v * 0.1;
    // Keep right: people on the pavement, vehicles in their lane.
    const side = a.person ? a.width / 2 + 1.5 + (p.id % 5) * 0.45 : p.kind === 5 || p.unit?.vehicle === 'cutter_vessel' || p.unit?.vehicle === 'patrol_boat' ? 0 : a.width * (a.v < 0.3 && p.kind === 1 ? 0.36 : 0.24);
    a.object.position.set(x + Math.sin(a.yaw) * side, 0.1, z + Math.cos(a.yaw) * side);
    a.object.rotation.y = a.yaw; a.x = x; a.z = z; a.p = p;
    if (a.mixer) { play(a, a.v > 2.6 ? 'run' : a.v > 0.25 ? 'walk' : 'idle'); a.mixer.update(Math.min(dt, 0.1) * (a.playing === 'walk' ? Math.min(2, Math.max(0.6, a.v / 1.35)) : 1)); }
    if (a.wheels) for (const w of a.wheels) w.rotation.z -= Math.min(move, 1) / 0.36;
    if (a.lights) { const on = p.unit && (p.unit.status === 'responding' || p.unit.status === 'on_scene'); a.lights.forEach((m, n) => { m.emissiveIntensity = on ? ((performance.now() / 180 | 0) % 2 === n % 2 ? 9 : 0.2) : 0.15; }); }
  }
  for (const [k, a] of actors) if (!seen.has(k) && !k.startsWith('s:')) { live.remove(a.object); actors.delete(k); }
  standing(dt);
}
/** Crews on foot at scenes and worksites: they have no movement of their own in the simulation, so they are staged around the spot. */
function standing(dt) {
  const list = [], places = new Map();
  for (const u of S.units) if (u.status === 'on_scene' && Math.hypot(u.x - camera.position.x, u.y - camera.position.z) < 280) {
    const spot = `${Math.round(u.x / 20)}:${Math.round(u.y / 20)}`, n = places.get(spot) || 0, officers = gear.crew(u.id);
    places.set(spot, n + 1);
    officers.forEach((o, i) => {
      const clip = gear.stance(o, officers, i), kneel = clip === 'treat' || clip === 'hurt', id = category[UNIFORM[o.uniform]] ? UNIFORM[o.uniform] : CREW[u.vehicle] || 'municipal_officer';
      list.push([`s:${u.id}:${o.id}:${id}`, id, u.x + 5 + (kneel ? 0.85 : 1.6) * i, u.y + 6 + 2.4 * n, kneel ? (i ? Math.PI : 0) : /ready|aim|present|shield/.test(clip) ? -1.2 + 0.3 * i : i ? 2.4 : -0.6, clip, o]);
    });
  }
  workers.forEach(([x, z, yaw], i) => list.push([`s:w${i}`, 'construction_worker', x, z, yaw, i % 3 ? 'work' : 'idle']));
  const seen = new Set();
  for (const [k, id, x, z, yaw, clip, officer] of list) {
    if (Math.hypot(x - camera.position.x, z - camera.position.z) > 260) continue;
    seen.add(k);
    const a = actors.get(k);
    if (!a) { if (!pending.has(k)) { pending.add(k); figure(id).then(v => { v.person = true; live.add(v.object); actors.set(k, v); }).catch(() => {}).finally(() => pending.delete(k)); } continue; }
    a.object.position.set(x, 0.1, z); a.object.rotation.y = yaw; if (officer) { a.officer = officer; gear.dress(a, officer, id); } play(a, clip); a.mixer.update(Math.min(dt, 0.1) * (speed ? 1 : 0));
  }
  for (const [k, a] of actors) if (k.startsWith('s:') && !seen.has(k)) { live.remove(a.object); actors.delete(k); }
}

const gear = equipment({ scene, camera, model, get, state: () => S, detail: () => Q.near, speed: () => speed });

// Incident markers: a tall translucent column, red for danger and blue for a lawful assembly.
const markers = new T.Group(); scene.add(markers);
function mark() {
  markers.clear();
  for (const i of S.incidents) { const m = new T.Mesh(new T.CylinderGeometry(1.2, 1.2, 60 + 60 * i.severity, 12, 1, true), new T.MeshBasicMaterial({ color: i.lawful ? 0x338ced : 0xe0443f, transparent: true, opacity: 0.35, side: T.DoubleSide, depthWrite: false })); m.position.set(i.x, 30, i.y); markers.add(m); }
}

// --- light and weather ----------------------------------------------------------------------------------------------------------------
function daylight() {
  const hour = S.now / 3600 % 24, up = Math.sin((hour - 6) / 12 * Math.PI), day = T.MathUtils.smoothstep(up, -0.12, 0.35), grey = { clear: 0, heat: 0, rain: 0.6, storm: 0.85, snow: 0.6 }[S.weather] || 0;
  const a = (hour - 6) / 12 * Math.PI, dir = new T.Vector3(-Math.cos(a) * 0.8, Math.max(0.16, Math.abs(up)), 0.55).normalize();
  sun.target.position.set(camera.position.x, 0, camera.position.z);
  sun.position.copy(sun.target.position).addScaledVector(dir, 700);
  sun.intensity = up > 0 ? 3.4 * day * (1 - 0.75 * grey) : 0.35; sun.color.set(up > 0 ? (up < 0.35 ? 0xffc48a : 0xfff2df) : 0x8fa6d8);
  sky.intensity = 0.55 + 1.35 * day;
  const c = new T.Color(0x0d1624).lerp(new T.Color(0xa9c3d8).lerp(new T.Color(0x8b949b), grey), day);
  scene.background = c; scene.fog.color.copy(c); scene.fog.near = 500 * (1 - 0.7 * grey); scene.fog.far = 2800 * (1 - 0.6 * grey);
  renderer.toneMappingExposure = 1.05 + 0.3 * (1 - day) + 0.25 * grey;
}

// --- cameras --------------------------------------------------------------------------------------------------------------------------
const MODES = { free: 'Free', street: 'Street', vehicle: 'Vehicle', person: 'Person', headquarters: 'Headquarters', worksite: 'Worksite', aerial: 'Aerial', officer: 'Officer', commander: 'Commander', incident: 'Incident' };
let mode = 'aerial', followed = null, following = null, pick = 0, yaw = 0.6, pitch = -0.5, spin = 0;
const keys = new Set(), centreOf = () => { const d = map.districts[0]; return [d.x + d.w / 2, d.y + d.h / 2]; };
for (const [k, name] of Object.entries(MODES)) $('cameras').append(Object.assign(document.createElement('button'), { textContent: name, onclick: () => setMode(k) }));
const press = () => [...$('cameras').children].forEach((b, i) => b.setAttribute('aria-pressed', String(Object.keys(MODES)[i] === mode)));
function setMode(m) {
  mode = m; pick = 0; following = null;
  press();
  if (m === 'street') { const e = map.edges.reduce((best, e) => { const f = e => Math.hypot((e.x1 + e.x2) / 2 - camera.position.x, (e.y1 + e.y2) / 2 - camera.position.z); return e.kind !== 'water' && f(e) < f(best) ? e : best; }); camera.position.set((e.x1 + e.x2) / 2, 1.8, (e.y1 + e.y2) / 2 + ROAD[e.kind] / 2 + 1); pitch = 0; }
  if (m === 'free' && camera.position.y < 12) camera.position.y = 12;
  next(0);
}
/** Officers and commanders are followed by person: in the car, on foot at a scene, or at the station they work from. */
let person = null, personAt = 0;
async function track(id) {
  if (id >= 0) person = { id };
  const d = person && await get('/api/detail?kind=officer&id=' + person.id).catch(() => null);
  if (!d || d.error || !person || d.id !== person.id) return;
  Object.assign(person, d); personAt = performance.now();
  if (mode === 'officer' || mode === 'commander') $('target').textContent = `${d.name}, ${d.division_name || S.agencies[d.agency].short}${d.health < 1 ? ', recovering' : ''}`;
}
async function nextPerson() {
  if (mode === 'officer') {
    const units = S.units.filter(u => u.status !== 'station').sort((a, b) => (b.status === 'on_scene') - (a.status === 'on_scene') || a.id - b.id);
    if (!units.length) { person = null; $('target').textContent = 'No officer is out at the moment'; return; }
    const d = await get('/api/detail?kind=crew&id=' + units[(pick >> 1) % units.length].id);
    if (d.officers?.length) track(d.officers[pick % d.officers.length].id);
  } else {
    const all = S.establishment.agencies.flatMap(a => a.divisions), d = await get('/api/detail?kind=division&id=' + all[pick % all.length].id);
    if (d.commander_person >= 0) track(d.commander_person); else $('target').textContent = `${d.name} has no commander`;
  }
}
const incidents = () => [...S.incidents].sort((a, b) => b.units - a.units || b.severity - a.severity);
function next(step = 1) {
  pick += step; let text = '';
  if (mode === 'officer' || mode === 'commander') { nextPerson(); return; }
  if (mode === 'incident') { const i = incidents()[pick % (S.incidents.length || 1)]; followed = i ? i.id : null; text = i ? `${i.type}, ${S.agencies[i.lead].short} leads` : 'No incident is open'; }
  if (mode === 'vehicle' || mode === 'person') {
    const all = [...actors].filter(([k, a]) => (mode === 'person' ? a.person && !k.startsWith('s:') : !a.person)).sort(([a, x], [b, y]) => (mode === 'vehicle' ? +b.startsWith('u') - +a.startsWith('u') : 0) || (y.v || 0) - (x.v || 0));
    if (all.length) { const [k, a] = all[pick % all.length]; following = k; text = a.p?.unit ? a.p.unit.callsign : a.person ? 'Civilian on foot' : a.id.replaceAll('_', ' '); } else text = mode === 'person' ? 'Nobody is out walking right now' : 'No vehicle is moving right now';
  }
  if (mode === 'headquarters') { const a = S.agencies[pick % S.agencies.length]; text = a.name; }
  if (mode === 'worksite') { const d = sites()[pick % sites().length]; text = d ? `${d.label}, ${map.stages[d.stage].replaceAll('_', ' ')}` : 'Nothing is damaged'; }
  $('target').textContent = text;
}
const sites = () => [...S.damages].sort((a, b) => b.props.length - a.props.length || b.severity - a.severity);
$('next').onclick = () => next();
const look = (x, y, z) => { camera.lookAt(x, y, z); };
const look3 = (x, z, angle, r) => { camera.position.set(x + Math.cos(angle) * r, r * 0.3 - pitch * 6, z + Math.sin(angle) * r); look(x, 2.5, z); };
/** An angle near `angle` from which (x, z) can be seen at distance r without standing in a building or looking through one. */
function openAngle(x, z, angle, r) {
  const near = map.buildings.filter(b => Math.abs(b.x - x) < b.w / 2 + r + 2 && Math.abs(b.y - z) < b.d / 2 + r + 2);
  const blocked = s => { for (let t = 0.4; t <= 1.05; t += 0.1) { const px = x + Math.cos(s) * r * t, pz = z + Math.sin(s) * r * t; if (near.some(b => Math.abs(px - b.x) < b.w / 2 + 0.8 && Math.abs(pz - b.y) < b.d / 2 + 0.8)) return true; } return false; };
  for (let i = 0; i < 16; i++) { const s = angle + (i % 2 ? 1 : -1) * Math.ceil(i / 2) * Math.PI / 8; if (!blocked(s)) return s; }
  return null;
}
function steer(dt) {
  if (mode === 'free' || mode === 'street') {
    const v = (keys.has('ShiftLeft') ? 4 : 1) * (mode === 'street' ? 4 : 8 + camera.position.y * 0.8) * dt, f = +(keys.has('KeyW') || keys.has('ArrowUp')) - +(keys.has('KeyS') || keys.has('ArrowDown')), r = +(keys.has('KeyD') || keys.has('ArrowRight')) - +(keys.has('KeyA') || keys.has('ArrowLeft'));
    camera.position.x += (Math.cos(yaw) * f - Math.sin(yaw) * r) * v; camera.position.z += (Math.sin(yaw) * f + Math.cos(yaw) * r) * v;
    if (mode === 'free') camera.position.y = Math.max(1.6, camera.position.y + (+keys.has('KeyE') - +keys.has('KeyQ')) * v); else camera.position.y = 1.85;
    look(camera.position.x + Math.cos(yaw) * Math.cos(pitch), camera.position.y + Math.sin(pitch), camera.position.z + Math.sin(yaw) * Math.cos(pitch));
  } else if (mode === 'aerial') {
    if (!dragging) spin += dt * 0.02;
    const [x, z] = centreOf(), d = map.districts[0], r = Math.max(d.w, d.h) * 0.62;
    camera.position.set(x + Math.cos(yaw + spin) * r, r * 0.42 * (1 - pitch), z + Math.sin(yaw + spin) * r); look(x, 0, z);
  } else if (mode === 'headquarters') {
    const id = S.agencies[pick % S.agencies.length].id, b = map.buildings.filter(b => b.agency === id).sort((p, q) => /headquarters/.test(q.kind) - /headquarters/.test(p.kind))[0];
    if (b) { const f = nearestRoad(b.x, b.y), s = Math.atan2(f[1], f[0]) + 0.5 + (yaw - 0.6), r = Math.max(b.w, b.d) * 1.55; camera.position.set(b.x + Math.cos(s) * r, 17 - pitch * 12, b.y + Math.sin(s) * r); look(b.x, 9, b.y); }
  } else if (mode === 'worksite') {
    const d = sites()[pick % (sites().length || 1)];
    if (d) { const b = d.kind === 'building', f = b ? nearestRoad(d.x, d.y) : [0, 1], s = Math.atan2(f[1], f[0]) + 0.55 + (yaw - 0.6), o = b ? 17 : 0, r = b ? 24 : 15; look3(d.x + f[0] * o, d.y + f[1] * o, s, r); }
  } else if (mode === 'incident') {
    const i = S.incidents.find(i => i.id === followed);
    if (!i) { next(0); return; }
    // Look at the people who answered, if any have arrived; otherwise at the place itself.
    const u = S.units.find(u => u.status === 'on_scene' && Math.hypot(u.x - i.x, u.y - i.y) < 60), x = u ? u.x + 7 : i.x, z = u ? u.y + 7 : i.y, s = openAngle(x, z, yaw + 0.5, 11);
    if (s === null) { camera.position.set(x + 26, 34 - pitch * 12, z + 26); look(x, 1, z); } else look3(x, z, s, 11);
  } else {
    let a = actors.get(following);
    if (mode === 'officer' || mode === 'commander') {
      if (!person || person.x === undefined) return;
      if (performance.now() - personAt > 2500) { personAt = performance.now(); track(-1); }
      a = [...actors.values()].find(v => v.officer?.id === person.id) || (person.unit >= 0 && actors.get('u:' + person.unit));
      if (!a) { look3(person.x, person.y, yaw, 38); return; }
      if (a.officer) { const o = a.object.position, s = yaw + 0.7; /* the side away from the vehicle */ camera.position.lerp(new T.Vector3(o.x + Math.cos(s) * 3.2, 1.75 - pitch * 0.6, o.z + Math.sin(s) * 3.2), Math.min(1, dt * 4)); look(o.x, o.y + 1.1, o.z); return; }
    }
    if (!a) { next(0); return; }
    const o = a.object.position, r = a.person ? 3.6 : 11, s = a.yaw + (yaw - 0.6), want = new T.Vector3(o.x - Math.cos(s) * r, o.y + (a.person ? 2.0 : 4.2) - pitch * 2, o.z + Math.sin(s) * r);
    if (camera.position.distanceTo(want) > 90) camera.position.copy(want); else camera.position.lerp(want, Math.min(1, dt * 5));
    look(o.x, o.y + (a.person ? 1.35 : 1.4), o.z);
  }
}
let dragging = false;
$('view').addEventListener('pointerdown', e => { dragging = true; $('view').setPointerCapture(e.pointerId); });
$('view').addEventListener('pointerup', () => { dragging = false; });
$('view').addEventListener('pointermove', e => { if (dragging) { yaw += e.movementX * 0.005 * (mode === 'free' || mode === 'street' ? -1 : 1); pitch = Math.max(-1.45, Math.min(1, pitch + e.movementY * 0.004)); } });
$('view').addEventListener('wheel', e => { if (mode === 'free') camera.position.y = Math.max(1.6, camera.position.y * Math.exp(e.deltaY * 0.001)); }, { passive: true });
addEventListener('keydown', e => { if (/SELECT|INPUT/.test(e.target.tagName)) return; keys.add(e.code); if (/^Digit[1-9]$/.test(e.code)) setMode(Object.keys(MODES)[+e.code[5] - 1]); if (e.code === 'KeyN') next(); if (e.code.startsWith('Arrow')) e.preventDefault(); });
addEventListener('keyup', e => keys.delete(e.code)); addEventListener('blur', () => keys.clear());

for (const [v, name] of [[0, 'Pause'], [1, 'Real time'], [60, '1×'], [300, '5×'], [1200, '20×'], [6000, '100×']]) $('speeds').append(Object.assign(document.createElement('button'), { textContent: name, value: String(v), onclick: () => post('/api/speed', { speed: v }).then(poll) }));

// --- loop -----------------------------------------------------------------------------------------------------------------------------
function settle() { renderer.setPixelRatio(Math.min(devicePixelRatio, Q.ratio)); renderer.shadowMap.enabled = Q.shadow > 0; sun.castShadow = Q.shadow > 0; if (Q.shadow) { sun.shadow.map?.dispose(); sun.shadow.map = null; sun.shadow.mapSize.set(Q.shadow, Q.shadow); const c = sun.shadow.camera; c.left = c.bottom = -190; c.right = c.top = 190; c.near = 100; c.far = 1300; c.updateProjectionMatrix(); sun.shadow.bias = -0.0006; sun.shadow.normalBias = 0.08; } }
$('quality').onchange = async e => { Q = QUALITY[e.target.value]; settle(); for (const a of actors.values()) live.remove(a.object); actors.clear(); worksKey = ''; await construct(); };
let frames = 0, since = performance.now(), before = performance.now();
function loop(now) {
  requestAnimationFrame(loop);
  const dt = Math.min(0.25, (now - before) / 1000); before = now;
  const w = innerWidth, hh = innerHeight;
  if (camera.aspect !== w / hh || renderer.domElement.width !== Math.floor(w * renderer.getPixelRatio())) { renderer.setSize(w, hh, false); camera.aspect = w / hh; camera.updateProjectionMatrix(); }
  motion(dt); gear.frame(dt); steer(dt); daylight(); renderer.render(scene, camera);
  frames++;
  if (now - since > 1000) { $('stats').textContent = `${Math.round(frames * 1000 / (now - since))} fps, ${(renderer.info.render.triangles / 1e6).toFixed(2)}M triangles, ${renderer.info.render.calls} draws`; frames = 0; since = now; }
}
let polling = false;
async function poll() {
  if (polling) return; polling = true;
  try {
    const r = await get('/api/state'); S = r.state; speed = r.speed; snapshot(); gear.watch(); mark(); $('city').textContent = map.name; $('clock').textContent = `${S.clock}, ${S.weather}`;
    [...$('speeds').children].forEach(b => b.setAttribute('aria-pressed', String(+b.value === speed)));
    await worksites();
  } catch { /* the next poll tries again */ } finally { polling = false; }
}
async function start() {
  for (const e of await get('/api/registry')) category[e.id] = e.category;
  map = await get('/api/map');
  const r = await get('/api/state'); S = r.state; speed = r.speed;
  if (!r.assets) { $('message').textContent = 'The 3D models have not been built yet. Run: python -m CityAssets build'; return; }
  settle(); await construct(); await poll();
  $('message').textContent = ''; setMode('aerial');
  $('sound').onclick = () => { const on = gear.toggleSound(); $('sound').textContent = on ? 'Sound on' : 'Sound off'; $('sound').setAttribute('aria-pressed', String(on)); };
  const [kind, id] = (new URLSearchParams(location.search).get('follow') || '').split(':');
  if (kind === 'officer') { mode = 'officer'; track(+id); }
  if (kind === 'division') { mode = 'commander'; const d = await get('/api/detail?kind=division&id=' + +id); if (d.commander_person >= 0) track(d.commander_person); }
  if (kind === 'incident') { mode = 'incident'; followed = +id; }
  if (kind) press(); setInterval(poll, 400); requestAnimationFrame(loop);
  window.observer = { setMode, next, actors, gear, track, camera, state: () => S, view: (x, y, z, a, b) => { setMode('free'); camera.position.set(x, y, z); yaw = a; pitch = b; } }; // for tests and screenshots
}
$('quality').value = Object.keys(QUALITY).find(k => QUALITY[k] === Q);
start().catch(e => { $('message').textContent = 'The city could not be loaded: ' + e.message; });
