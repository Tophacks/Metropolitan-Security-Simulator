// SPDX-License-Identifier: Apache-2.0
// Free-roaming 3D view of the running simulation in WebGL. It only reads state, so watching never changes what happens. "On foot" is the
// exception: it adds a playable character (physical/city.js), and what that character hits or hurts is sent to the simulation as reports.
// Simulation (x, y) in metres maps to scene (x, z). Models face +X; building fronts face +Z.
import * as T from './vendor/three.min.js';
import { Destruction, dent } from './destruction.js';
import { equipment, UNIFORM } from './equipment.js';
import { SignalView, points } from './signals.js';
import { Encounters, hold, once, words as told, modelsFrom } from './encounter.js';
import { basis, grip, release, astride, stepAside } from './grip.js';
import { blood, clutching, recoil, recover, setBlood } from './wounds.js';
import { settle as into, arrive, Pace, KNEEL, wounded, limp } from './pose.js';
import { EmergencyView } from './emergency.js';
import { Bodies } from './bodies.js';
import { chassis, ride } from './chassis.js';
import { Beat } from './beat.js';
import { Occupants } from './occupants.js';
import { InteriorView } from './interior.js';
import { Devices } from './devices.js';
import { Angles } from './tactical.js';
import { ActionWatch, forceLines, headline } from './action.js';
import { KIND, Operations, condition, results } from './operations.js';
import { Command, money } from './command.js';
import { Groups } from './groups.js';
import { Terrain } from './terrain.js';
import { FLIES, Rotors, pose, rig as rotors } from './aircraft.js';
import { BATTLE, fights as takesPart, focusOf, kitOf, lowness } from './battle.js';
import { Town } from './town.js';
import { Atmosphere, Finish, Lamps, indoorImage } from './atmosphere.js';
import { getIn, getOut, seatOf } from './seats.js';
import { casts, lifted, weathers, weld } from './coats.js';
import { rain, soiled, soilOf } from './surfaces.js';
import { compact, outfit, share, dressed, express, giveHead, headOf, stature } from './people.js';
import { SPEED, carry, course, plant } from './gait.js';
import { Clips } from './clips.js';
import { CarLights, lampPlaces } from './carlights.js';
import { Trail } from './trail.js';
import { Litters } from './litter.js';
import { Meadow } from './meadow.js';
import { configureAvatar } from './physical/character-selection.js';
import { REACH, Viewpoint, ease, passage } from './viewpoint.js';
import { Bookmarks, Hud, Spectator, cameraPanel } from './spectator.js';
import { Crowd, POSES } from './crowd.js';
import { Adapt, Sight } from './scale.js';

const $ = id => document.getElementById(id);
const get = async url => { const r = await fetch(url); if (!r.ok) throw new Error(url); return r.json(); };
const post = (url, body) => fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
const ROAD = { street: 9, arterial: 15, highway: 24, bridge: 16, tunnel: 14, water: 40 };
const QUALITY = {
  low: { lod: 2, people: 14, near: 1, close: 0, finest: 0, shadow: 0, ratio: 1, far: 40, crowd: 120, falls: 0, seats: 0 }, medium: { lod: 1, people: 45, near: 1, close: 14, finest: 16, shadow: 2048, ratio: 1.25, far: 55, crowd: 250, falls: 6, seats: 10 },
  high: { lod: 0, people: 110, near: 0, close: 25, finest: 8, shadow: 4096, ratio: 1.5, far: 75, crowd: 400, falls: 12, seats: 18 }, ultra: { lod: 0, people: 160, near: 0, close: 45, finest: 20, shadow: 4096, ratio: 2, far: 110, crowd: 500, falls: 20, seats: 28 },
}; // people: figures with a skeleton of their own at most; finest: how many of them in the finest model; far: metres from which people and moving vehicles are drawn as light models; falls: how many fall with limbs of their own at a time; seats: people shown in vehicles; crowd: how many of the light people
const kept = (key, value) => { try { if (value === undefined) return JSON.parse(localStorage.getItem(key)); localStorage.setItem(key, JSON.stringify(value)); } catch { return null; } };
const picture = { shadow: 'auto', adapt: true }; { const k = kept('metro.picture'); if (['auto', '0', '2048', '4096'].includes(k?.shadow)) picture.shadow = k.shadow; if (typeof k?.adapt === 'boolean') picture.adapt = k.adapt; }
const shadowSize = () => picture.shadow === 'auto' ? Q.shadow : +picture.shadow;
const PAINT = [0x9a9da1, 0xd9dadb, 0x26292d, 0x5e1a26, 0x1f3b63, 0x2d6a68, 0x8c5a22];
const FOLK = [['civilian_a', 'civilian_e'], ['civilian_b', 'civilian_f'], ['civilian_c', 'civilian_h'], ['civilian_d', 'civilian_g']]; // by the build that a person keeps for life; which of the two follows from who they are
const VEHICLE = { patrol_car: 'patrol_car', suv: 'patrol_suv', unmarked_car: 'unmarked_car', armoured_response: 'armoured_response', ambulance: 'ambulance', fire_engine: 'fire_engine', patrol_boat: 'patrol_boat', cutter_vessel: 'cutter_vessel', sedan: 'sedan', hatchback: 'hatchback', private_suv: 'suv', delivery_van: 'delivery_van', city_bus: 'city_bus', recovery_truck: 'tow_truck', cargo_vessel: 'cutter_vessel', command_vehicle: 'command_vehicle', forensic_van: 'forensic_van', rescue_truck: 'rescue_truck', support_van: 'support_van', armoured_rescue: 'armoured_rescue', police_helicopter: 'police_helicopter', rescue_helicopter: 'rescue_helicopter' };
const PRIVATE = new Set(['sedan', 'hatchback', 'private_suv']);
const CREW = { ambulance: 'paramedic', fire_engine: 'firefighter', unmarked_car: 'investigative_agent', suv: 'provincial_officer', patrol_car: 'municipal_officer', armoured_response: 'response_officer', rescue_truck: 'firefighter', forensic_van: 'forensic_officer', command_vehicle: 'municipal_officer', support_van: 'municipal_officer', armoured_rescue: 'response_officer', police_helicopter: 'flight_officer', rescue_helicopter: 'flight_officer' };
const HEAVY = new Set(['fire_engine', 'ambulance', 'armoured_response', 'rescue_truck', 'command_vehicle', 'support_van', 'armoured_rescue']);

let map, S, E = null, category = {}, Q = QUALITY[new URLSearchParams(location.search).get('detail')] || QUALITY.medium;
const renderer = new T.WebGLRenderer({ canvas: $('view'), antialias: true });
renderer.toneMapping = T.ACESFilmicToneMapping;
renderer.shadowMap.type = T.PCFShadowMap; renderer.shadowMap.autoUpdate = false; renderer.info.autoReset = false;
const scene = new T.Scene(), camera = new T.PerspectiveCamera(55, 1, 0.3, 6000);
scene.fog = new T.Fog(0xb4c4d0, 500, 2600);
const sun = new T.DirectionalLight(0xfff0dc, 3), sky = new T.HemisphereLight(0xbfd4e6, 0x6f6a5e, 1.4);
scene.add(sun, sun.target, sky);
const air = new Atmosphere(renderer, scene, sun, sky), lamps = new Lamps(scene), finish = new Finish(renderer);
const city = new T.Group(), live = new T.Group();
scene.add(city, live);

// --- models ---------------------------------------------------------------------------------------------------------------------------
const loader = new T.GLTFLoader(), models = new Map(), clips = new Clips(SPEED);
const model = (id, lod) => {
  const k = id + lod;
  if (!models.has(k)) models.set(k, loader.loadAsync(`/assets/${category[id]}/${id}_LOD${lod}.glb`).then(g => { g.scene.traverse(softHair); if (category[id] === 'character') compact(g.scene); else if (category[id] === 'vehicle') { g.scene.traverse(varnish); weld(g.scene); g.scene.traverse(weathers); } else if (category[id] === 'aircraft') g.scene.traverse(varnish); else if (category[id] === 'equipment') { g.scene.updateMatrixWorld(true); weld(g.scene, true); if (/^armour/.test(id)) g.scene.traverse(o => { if (o.isMesh) o.material = lifted(o.material.clone()); }); } return category[id] === 'character' ? clips.wear(g) : g; }, e => { if (lod >= 2) throw e; return model(id, lod + 1); })); // a missing file costs detail, not the person
  return models.get(k);
};
/** Locks of hair carry the shading of the whole head, so their back must not be lit with a reversed normal. */
const softHair = o => {
  if (!o.isMesh || !o.material.map || !/^M_hair/.test(o.material.name)) return;
  o.material.onBeforeCompile = s => { s.fragmentShader = s.fragmentShader.replace("#include <normal_fragment_begin>", "#include <normal_fragment_begin>\n  normal = normalize(vNormal);"); };
};
/** Paint, glass, chrome and rubber mirror the sky each in their own way. */
const varnish = o => {
  if (!o.isMesh) return; const m = o.material, n = m.name;
  if (/glass/i.test(n)) { m.roughness = 0.06; m.metalness = 0; m.color.multiplyScalar(0.55); m.envMapIntensity = 1.6; }
  else if (/M_(white|silver|teal|wine|graphite|navy|deep_red|black|ochre|orange|red|blue|yellow)\b/.test(n)) { m.roughness = Math.min(m.roughness, 0.3); m.envMapIntensity = 1.25; }
  else if (/M_(alloy|steel|chrome)/.test(n)) { m.roughness = Math.min(m.roughness, 0.32); m.metalness = Math.max(m.metalness, 0.85); }
  else if (/rubber/i.test(n)) m.roughness = 0.88;
};
/** Flatten a model into (geometry, material) pairs so that many copies draw in one call each. */
async function flat(id, lod) {
  const { scene: s } = await model(id, lod), out = [];
  s.updateMatrixWorld(true);
  s.traverse(o => { if (o.isMesh) out.push([o.geometry.clone().applyMatrix4(o.matrixWorld), o.material, `${o.parent.name} ${o.name}`]); });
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
let buildingMeshes = [], signals, town = null;
/** Height of the ground. `about` is the height the simulation gives for something there. Generated cities are flat. */
const ground = (x, z, about) => town ? town.height(x, z, about) : 0;
const qualityName = () => Object.keys(QUALITY).find(k => QUALITY[k] === Q);
const shadeOf = id => { const n = (id * 2654435761 >>> 0) / 2 ** 32; return new T.Color().setHSL(0.08 + 0.05 * n, 0.12, 0.80 + 0.18 * n); };
/** An imported city comes from its asset pack. The simulation's own public buildings stand where the map left room for them. */
async function constructTown() {
  town = await Town.load(map.map, { renderer, map, quality: qualityName(), shade: shadeOf });
  city.add(town.root); $('city').title = town.pack.attribution;
  const base = new T.Mesh(new T.PlaneGeometry(40000, 40000), new T.MeshStandardMaterial({ color: 0x57604a, roughness: 1 }));
  base.rotation.x = -Math.PI / 2; base.position.set(2000, 290, 2000); city.add(base);
  signals = new SignalView(city, map); signals.update(S);
  furniture = []; brokenKey = '';
  for (const asset of new Set(town.pack.props.map(p => p[2]))) {
    const before = city.children.length;
    await instances(city, asset + '_broken', Math.max(1, Q.lod), Array.from({ length: 200 }, () => matrix(0, 0, 0, 0, 0)));
    furniture.push({ asset, meshes: city.children.slice(before) });
  }
  for (const m of furniture.flatMap(f => f.meshes)) m.frustumCulled = false;
  const front = b => { const c = Math.cos(b.h), s = Math.sin(b.h), dx = b.door_x - b.x, dy = b.door_y - b.y, u = (dx * c + dy * s) / b.w, v = (dy * c - dx * s) / b.d; return Math.abs(u) > Math.abs(v) ? [Math.sign(u) * c, Math.sign(u) * s, true] : [-Math.sign(v) * s, Math.sign(v) * c, false]; };
  await placeBuildings(map.buildings.filter(b => !town.pack.buildings[b.id]), front);
}
async function construct() {
  signals?.dispose(); town?.dispose(); town = null; city.clear(); buildingMeshes = [];
  if (map.map) return constructTown();
  const box = new T.BoxGeometry(1, 1, 1), flatBoxes = (list, colour, rough = 0.95) => {
    if (!list.length) return;
    const m = new T.InstancedMesh(box, new T.MeshStandardMaterial({ color: colour, roughness: rough }), list.length);
    list.forEach((x, i) => m.setMatrixAt(i, x)); m.receiveShadow = true; city.add(m);
  };
  const ground = new T.Mesh(new T.PlaneGeometry(12000, 12000), new T.MeshStandardMaterial({ color: 0x5f6d55, roughness: 1 }));
  ground.rotation.x = -Math.PI / 2; ground.position.y = -0.25; ground.receiveShadow = true; city.add(ground);
  flatBoxes(map.districts.map(d => matrix(d.x + d.w / 2, -0.06, d.y + d.h / 2, 0, d.w + 20, 0.28, d.h + 20)), 0x8d8c86);
  const roads = [], water = [], lines = [];
  for (const e of map.edges) {
    const dx = e.x2 - e.x1, dz = e.y2 - e.y1, len = Math.hypot(dx, dz), yaw = Math.atan2(-dz, dx), cx = (e.x1 + e.x2) / 2, cz = (e.y1 + e.y2) / 2, w = ROAD[e.kind];
    if (e.kind === 'water') { water.push(matrix(cx, -0.05, cz, yaw, len + 40, 0.1, 200)); continue; }
    roads.push(matrix(cx, 0.0 + (Math.abs(dx) > Math.abs(dz) ? 0 : 0.006), cz, yaw, len + w, 0.2, w));
    for (let t = 12; t < len - 10; t += 9) lines.push(matrix(e.x1 + dx * t / len, 0.108, e.y1 + dz * t / len, yaw, 3.2, 0.01, 0.16));
  }
  flatBoxes(roads, 0x34363a); flatBoxes(lines, 0xd8d8d2); flatBoxes(water, 0x2d5a6b, 0.2);
  signals = new SignalView(city, map); signals.update(S);
  // Marked parking spaces: a line at each side.
  flatBoxes(map.spaces.flatMap(([x, y, h, kind]) => kind === 0 ? [] : [-1, 1].map(s => matrix(x - Math.sin(h) * s * 1.3, 0.1, y + Math.cos(h) * s * 1.3, -h, 4.8, 0.02, 0.1))), 0xc9c9c3);
  flatBoxes(map.spaces.filter(s => s[3] === 0).map(([x, y, h]) => matrix(x, 0.09, y, -h, 5.6, 0.02, 2.8)), 0x77777a);
  await furnish();
  // Fronts look toward the nearest street: lots sit in block corners, so the nearer side wins.
  await placeBuildings(map.buildings, q => { const f = nearestRoad(q.x, q.y); return [f[0], f[1], Math.abs(f[0]) > Math.abs(f[1])]; });
}
/** The game's own building models. `facing` gives the direction of the front, and whether it lies along the width. */
async function placeBuildings(all, facing) {
  const groups = Map.groupBy(all, b => b.kind);
  for (const [kind, list] of groups) {
    const { scene: s } = await model(kind, 2), b = new T.Box3().setFromObject(s), size = b.getSize(new T.Vector3());
    SIZE[kind] = size;
    const generic = ['office', 'apartment', 'shop', 'house', 'factory', 'warehouse', 'school'].includes(kind);
    const place = list.map(q => {
      const front = facing(q), turned = front[2];
      const w = turned ? q.d : q.w, d = turned ? q.w : q.d;
      const u = Math.min(w / size.x, d / size.z) * 0.98;
      const yaw = Math.atan2(front[0], front[1]);
      const c = b.getCenter(new T.Vector3());
      const sx = generic ? w / size.x : u, sz = generic ? d / size.z : u, sy = generic ? Math.max(0.35, q.floors * 3.6 / size.y) : u;
      const m = matrix(q.x, (q.z ?? 0) + 0.1, q.y, yaw, sx, sy, sz);
      return m.multiply(new T.Matrix4().makeTranslation(-c.x, 0, -c.z));
    });
    const shade = i => shadeOf(list[i].id);
    const before = city.children.length;
    await instances(city, kind, Q.lod, place, shade);
    buildingMeshes.push({ kind, list, shade, place, meshes: city.children.slice(before) });
  }
}
/** Street furniture stands where the simulation says. Each piece has an intact and a broken model, and its damage record decides which shows. */
let furniture = [], brokenKey = '';
async function furnish() {
  furniture = []; brokenKey = '';
  for (const [asset, list] of Map.groupBy(map.props, p => map.prop_slots[p[1]])) for (const id of [asset, asset + '_broken']) {
    const before = city.children.length;
    await instances(city, id, id === 'street_light' ? 2 : Math.max(1, Q.lod), list.map(([, , x, y, heading]) => matrix(x, 0.08, y, -heading)));
    furniture.push({ list, broken: id !== asset, meshes: city.children.slice(before) });
  }
}
function breakFurniture() {
  // A broken piece is replaced when its repair reaches inspection.
  const broken = new Set(S.damages.filter(d => d.kind === 'prop' && d.stage < 6).map(d => d.target + ':' + d.cell)), key = [...broken].join();
  if (key === brokenKey && brokenKey !== '') return;
  brokenKey = key || ' ';
  if (town) {
    const gone = town.pack.props.filter(p => broken.has(p[0] + ':' + p[1]));
    for (const f of furniture) for (const m of f.meshes) { const list = gone.filter(p => p[2] === f.asset).slice(0, 200); m.count = list.length; list.forEach(([, , , , x, y, z, h], i) => m.setMatrixAt(i, matrix(x, y, z, -h))); m.instanceMatrix.needsUpdate = true; }
    town.change({ hidden: new Set(gone.map(p => `p${p[0]}:${p[1]}`)) });
    return;
  }
  for (const f of furniture) for (const m of f.meshes) { f.list.forEach(([e, slot, x, y, heading], i) => m.setMatrixAt(i, broken.has(e + ':' + slot) === f.broken ? matrix(x, 0.08, y, -heading) : matrix(x, 0, y, 0, 0))); m.instanceMatrix.needsUpdate = true; }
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
// The simulation sends the damage around the camera; destruction.js draws it. Nothing about it is stored here.
let burntKey = '', asked = 0;
const destruction = new Destruction(scene, {
  flat: async (id, lod) => typeof id === 'number' ? town.flat(id, lod) : flat(id, lod), instances, lod: () => Q.lod,
  get ground() { return town ? ground : null; },
  standing: id => { const own = town?.standing.get(id); if (own) return { matrix: own.matrix.clone(), kind: own.model, shade: shadeOf(id), heading: map.buildings[id].h }; for (const g of buildingMeshes) { const i = g.list.findIndex(b => b.id === id); if (i >= 0) return { matrix: g.place[i].clone(), kind: g.kind, shade: g.shade(i), heading: g.list[i].h }; } return null; },
});
async function damage() {
  breakFurniture();
  // Fire darkens the whole building a little; all other damage shows only where it is.
  const burnt = new Map(S.damages.filter(d => d.kind === 'building' && d.cause === 'fire').map(d => [d.target, d.severity * (1 - d.progress)])), key = JSON.stringify([...burnt]), dark = new T.Color(0x3a322d);
  if (key !== burntKey) { burntKey = key; for (const g of buildingMeshes) for (const m of g.meshes) { g.list.forEach((b, i) => m.setColorAt(i, burnt.has(b.id) ? g.shade(i).lerp(dark, 0.4 * burnt.get(b.id)) : g.shade(i))); m.instanceColor.needsUpdate = true; } town?.change({ colours: new Map([...burnt].map(([id, v]) => [id, shadeOf(id).lerp(dark, 0.4 * v)])) }); }
  if (performance.now() - asked < 900) return;
  asked = performance.now();
  await destruction.update(...centreOfView(), S.now);
}
/** What the camera looks at matters more than where it is: from the air the two are far apart. */
function centreOfView() {
  if (RIGS.has(mode) && rig.orbits && !within()) return [rig.at.x, rig.at.z];
  const d = camera.getWorldDirection(new T.Vector3()), t = d.y < -0.05 ? Math.min(600, Math.max(0, camera.position.y - ground(camera.position.x, camera.position.z)) / -d.y) : 0;
  return [camera.position.x + d.x * t, camera.position.z + d.z * t];
}

// --- moving things --------------------------------------------------------------------------------------------------------------------
// Snapshots carry simulation time. The view runs slightly behind the newest one and blends between two, so motion is even.
const snaps = [], beat = new Beat(); let viewTime = null, speed = 0, shown = 0; // shown: simulated seconds since the last picture
function snapshot() {
  if (snaps.length && E.now < snaps.at(-1).now) { snaps.length = 0; viewTime = null; }
  const m = new Map(); // a vehicle keeps its key for life, and so does a person
  for (const v of E.vehicles) m.set('v:' + v.id, { ...v, up: v.z, z: v.y, vehicle: v.kind });
  for (const p of E.people) m.set('p:' + p.key, { ...p, up: p.z, z: p.y, person: true, officer: p.agency !== undefined });
  if (snaps.length && E.now === snaps.at(-1).now) snaps.pop(); // the camera moved, the city did not
  snaps.push({ now: E.now, m, d: new Map((E.devices || []).map(q => [q.id, q])) });
  if (snaps.length > 5) snaps.shift();
}
const actors = new Map(); // key -> { object, mixer, heading, ... }
let pending = new Set();

const folk = p => { const l = FOLK[p.build] || FOLK[0]; return l[(p.id * 7 >> 2) & 1]; };
const BUILD = { private_suv: 'pickup', delivery_van: 'box_truck' }; // every third of these has the other body; which one it is stays with the vehicle
const modelOf = p => !p.person ? (p.id % 3 === 0 && BUILD[p.vehicle]) || VEHICLE[p.vehicle] || 'sedan' : !p.uniform ? folk(p) : category[UNIFORM[p.uniform]] ? UNIFORM[p.uniform] : CREW[p.vehicle] || 'municipal_officer';
async function make(k, p) {
  const id = modelOf(p), a = p.person ? await figure(id, p) : await car(id, p);
  a.person = !!p.person; a.id = id; a.p = p;
  if (p.agency !== undefined && speed > 0 && speed <= 60 && snaps.length > 2 && !snaps[0].m.has(k)) { const c = carAt(p.x, p.z, 5); if (c && snaps[0].m.has('v:' + c.p.id)) a.alight = { car: c, t: 0 }; } // who was not there a moment ago and stands beside a vehicle has come out of it
  live.add(a.object);
  return a;
}
/** The standing vehicle nearest to a place. */
function carAt(x, z, reach) { let best = null, d = reach; for (const c of actors.values()) if (c.wheels && c.x !== undefined && (c.v || 0) < 0.6) { const e = Math.hypot(c.x - x, c.z - z); if (e < d) { d = e; best = c; } } return best; }
function alight(a, dt) {
  const s = a.alight; s.way ||= seatOf(s.car, a.x, a.z); s.t += dt; const o = getOut(s.way, { x: a.x, z: a.z, yaw: a.yaw }, s.t);
  a.object.visible = true; a.object.position.set(o.x, a.floor + o.y, o.z); a.object.rotation.y = o.yaw; play(a, o.clip); a.mixer.update(dt); if (o.done) a.alight = null; return true;
}
async function car(id, p) {
  const g = await model(id, Q.near), object = g.scene.clone(), wheels = [], lights = [], lit = [], soil = soiled(object, p);
  object.traverse(o => {
    if (/^wheel_/.test(o.name) && !o.isMesh || (o.isMesh && /^wheel_/.test(o.name) && !/^wheel_/.test(o.parent.name))) wheels.push(o);
    if (o.isMesh) {
      o.castShadow = o.receiveShadow = true;
      if (PRIVATE.has(p.vehicle) && /M_(silver|teal|wine)/.test(o.material.name)) o.material.color.setHex(PAINT[p.id % PAINT.length]);
      if (/beacon_(blue|red)/.test(o.material.name)) { o.material = o.material.clone(); lights.push(o.material); }
      if (/M_(taillamp|headlamp)/.test(o.material.name)) { o.material = o.material.clone(); lit.push([o.material, /tail/.test(o.material.name) ? 'tail' : 'head', o]); }
    }
  });
  const shape = new T.Box3().setFromObject(object).getSize(new T.Vector3());
  for (const w of wheels) if (/^wheel_f/.test(w.name)) w.userData.steers = true;
  object.updateMatrixWorld(true); const places = lampPlaces(lit.map(([, kind, o]) => [o, kind]), object);
  if (p.dents?.length) dent(object, p.dents);
  const rest = wheels.map(w => { const at = object.worldToLocal(w.getWorldPosition(new T.Vector3())), size = new T.Box3().setFromObject(w).getSize(new T.Vector3()); return [at.x, at.z, w.position.y, Math.max(0.2, size.y / 2)]; });
  const near = [...object.children], light = new T.Group(); light.visible = false;
  if (!p.dents?.length) flat(id, 2).then(parts => { for (const [geo, mat] of parts) { let m = mat; if (PRIVATE.has(p.vehicle) && /M_(silver|teal|wine)/.test(m.name)) { m = m.clone(); m.color.setHex(PAINT[p.id % PAINT.length]); } if (/beacon_(blue|red)/.test(m.name)) { m = m.clone(); lights.push(m); } const o = new T.Mesh(geo, m); o.castShadow = o.receiveShadow = true; light.add(o); } object.add(light); light.userData.ready = true; }).catch(() => {});
  if (FLIES.has(p.vehicle)) return { soil, flight: rotors(object), object, lights, lit: [], places, beacons: new Set(lights.map(m => m.name)).size, long: shape.x, wide: 2.4, dents: '' };
  return { soil, chassis: chassis(p.vehicle, rest), rest, near, light, object, wheels, lights, lit, places, beacons: new Set(lights.map(m => m.name)).size, long: shape.x, wide: Math.min(shape.z, 2.6), lampAt: shape.y > 2.2 ? 0.95 : 0.68, shape, heavy: shape.y > 2.2, dents: p.dents?.length ? JSON.stringify(p.dents) : '' };
}
/** Movements that end in another place than they began: they stay in their last pose until the next one takes over. */
const ENDS = ['collapse', 'drop_back', 'rise_front', 'rise_back'];
async function figure(id, p) {
  const who = p?.id ?? 0, face = Q.close && p ? headOf(id, who, k => category[k]) : id;
  const g = await model(id, 2), head = face !== id ? await model(face, 2).catch(() => null) : null;
  const object = T.cloneSkinned(g.scene), mixer = new T.AnimationMixer(object), act = {};
  for (const c of g.animations) act[c.name] = mixer.clipAction(c);
  for (const n of ENDS) if (act[n]) { act[n].setLoop(T.LoopOnce, 1); act[n].clampWhenFinished = true; }
  if (head) giveHead(object, head.scene, bonesIn(object));
  object.traverse(o => { if (o.isMesh) { o.castShadow = casts(o); o.frustumCulled = false; } });
  share(object); if (p) object.scale.setScalar(stature(who));
  const a = { id, face, object, mixer, act, playing: null, near: null, wear: p && !p.uniform && p.clothes !== undefined ? dressed(p) : null };
  wear(a, object);
  return a;
}
const bonesIn = root => { const m = new Map(); root.traverse(o => { if (o.isBone) m.set(o.name, o); }); return m; };
/** Their own clothes: the colours belong to the person and are the same whenever they are seen. */
function wear(a, root) { if (a.wear) root.traverse(o => { if (o.isMesh && o.material.name === 'M_clothes') o.material = a.wear; }); }
/** People close to the camera wear the detailed model, moved by the same bones as the light one. */
function detail(a, distance) {
  let near = distance < Q.close * (a.near?.shown ? 1.2 : 1);
  // In a crowd only the nearest get the finest model; those behind them the middle one, or stay light where the middle one is already the finest.
  const fine = (a.rank || 0) <= Q.finest * (a.near?.shown && a.near.lod === Q.near ? 1.3 : 1), lod = fine || Q.near ? Q.near : 1; if (!fine && Q.near) near = false;
  if (near && a.near && a.near.lod !== lod && a.near.parts.length) { // the other set takes over once it is there
    const other = a.sets[lod]; if (other?.parts.length) { for (const o of a.near.parts) o.visible = false; a.near.shown = false; a.near = other; a.near.shown = false; a.faces = null; } }
  if (near && !a.sets?.[lod]) {
    const set = { shown: false, parts: [], lod }; (a.sets ||= {})[lod] = set; a.near ||= set;
    const light = [], bones = new Map(); let rig;
    a.object.traverse(o => { if (o.isBone) { bones.set(o.name, o); if (!o.parent.isBone) rig = o.parent; } });
    const made = new Set(Object.values(a.sets).flatMap(s => s.parts)); light.push(...rig.children.filter(o => !o.isBone && !made.has(o)));
    Promise.all([model(a.id, lod), a.face !== a.id ? model(a.face, lod).catch(() => null) : null]).then(([g, head]) => {
      const copy = T.cloneSkinned(g.scene), parts = [], small = []; let from;
      if (head) giveHead(copy, head.scene, bonesIn(copy));
      copy.traverse(o => {
        if (o.isBone && !o.parent.isBone) from = o.parent;
        if (o.isMesh) { o.castShadow = casts(o); o.frustumCulled = false; if (/mouth|tooth|tongue|skin_wet|nail/.test(o.material.name)) small.push(o); }
        if (o.isSkinnedMesh) o.skeleton = new o.skeleton.constructor(o.skeleton.bones.map(b => bones.get(b.name)), o.skeleton.boneInverses);
      });
      for (const o of [...from.children]) if (!o.isBone) { o.visible = false; rig.add(o); parts.push(o); }
      parts.forEach(o => wear(a, o)); share(a.object);
      Object.assign(set, { parts, light, small });
    }).catch(() => {});
  }
  if (a.near?.small) { const see = distance < 5; if (a.near.see !== see) { a.near.see = see; for (const o of a.near.small) o.visible = see; } } // what is inside a mouth, and the nails
  if (a.near?.parts.length && a.near.shown !== near) { a.near.shown = near; const worn = o => !a.hidden?.has(o.name); a.near.parts.forEach(o => { o.visible = near && worn(o); }); a.near.light.forEach(o => { o.visible = !near && worn(o); }); }
}
/** Put a tool in the right hand. Its model is built in the frame of the grip bone, so it needs no offset. */
async function equip(a, id) {
  if ((a.tool || null) === (id || null)) return;
  a.tool = id; a.held?.removeFromParent(); a.held = null;
  const bone = id && a.object.getObjectByName('grip_r');
  if (!bone) return;
  const g = await model(id, 1);
  if (a.tool !== id) return;
  a.held = g.scene.clone();
  a.held.traverse(o => { if (o.isMesh) o.castShadow = true; });
  bone.add(a.held);
}
const wrap = v => ((v + Math.PI) % (2 * Math.PI) + 2 * Math.PI) % (2 * Math.PI) - Math.PI;
function play(a, name) {
  if (a.playing === name || !a.act[name]) return;
  const next = a.act[name], old = a.now; next.reset().setEffectiveWeight(1).play();
  if (old && old !== next) next.crossFadeFrom(old, 0.25); // every movement that ends has to fade, or it goes on underneath the others
  a.now = next; a.playing = name;
}

/** What the simulation says two people are doing with each other, as clips. Those with several differ from person to person. */
const DOING = { talk: ['talk'], listen: ['idle'], argue: ['talk'], square: ['ready'], stand: ['idle'], attend: ['idle', 'talk', 'idle'], march: ['idle'], strike: ['strike'], stagger: ['stagger'], shove: ['shove'], work: ['work'], held: ['idle'], escort: ['idle'], lie: ['lie'], sit: ['crouch'], treat: ['treat'], carry: ['work'], drag: ['ready'], shelter: ['crouch'], cover: ['aim'], overwatch: ['aim'], guard: ['guard'], ready: ['ready'], survey: ['guard', 'idle'], examine: ['work', 'crouch'], record: ['idle'], direct: ['idle'], defend: ['aim'], radio: ['radio'], approach: ['idle'], surrender: ['idle'], kneel: ['idle'], threaten: ['idle'], hold: ['idle'], hurt: ['hurt'], place: ['work'], hose: ['ready'], lead: ['shield'], column: ['ready'], operate: ['idle'] };
/** Turn a bone so that its child lies in a direction: forward, up and to the right of the body. */
const aim = { p: new T.Vector3(), c: new T.Vector3(), d: new T.Vector3(), q: new T.Quaternion(), w: new T.Quaternion() };
function point(a, bone, child, x, y, z) {
  const b = a.bones[bone], k = a.bones[child];
  if (!b || !k) return;
  b.updateWorldMatrix(true, true);
  aim.c.setFromMatrixPosition(k.matrixWorld).sub(aim.p.setFromMatrixPosition(b.matrixWorld)).normalize();
  aim.d.set(x, y, z).normalize().applyQuaternion(a.object.getWorldQuaternion(aim.w));
  aim.q.setFromUnitVectors(aim.c, aim.d).multiply(b.getWorldQuaternion(aim.w));
  b.quaternion.copy(b.parent.getWorldQuaternion(aim.w).invert().multiply(aim.q));
}
/** What the arms do whether the person stands or walks: hands held behind the back, a hand on somebody's arm, a placard held up. */
const BOARD = [new T.BoxGeometry(0.03, 0.42, 0.6), [0xf2efe6, 0xf0d96a, 0xd9e6ee].map(c => new T.MeshStandardMaterial({ color: c, roughness: 0.9 })), new T.BoxGeometry(0.03, 0.9, 0.03), new T.MeshStandardMaterial({ color: 0xa58a5c, roughness: 0.9 })];
const NOTES = [new T.BoxGeometry(0.15, 0.015, 0.1), new T.MeshStandardMaterial({ color: 0xf4f1e4, roughness: 0.9 })];
function limbs(a, p) {
  const board = (p.doing === 'attend' || p.doing === 'march') && p.id % 4 === 0;
  if (!board && a.board) { a.object.remove(a.board); a.board = null; }
  const book = !(a.v > 0.25) && (p.doing === 'record' || p.doing === 'operate' || (p.officer && p.doing === 'listen'));
  if (!book && a.book) { a.object.remove(a.book); a.book = null; }
  if (!board && !book && !['held', 'escort', 'surrender', 'kneel', 'threaten', 'hold', 'direct', 'lead', 'column', 'hose', 'carry', 'drag'].includes(p.doing)) return;
  if (!a.bones) { a.bones = {}; a.object.traverse(o => { if (o.isBone) a.bones[o.name] = o; }); }
  if (p.doing === 'held') for (const [s, side] of [['l', -1], ['r', 1]]) { point(a, 'upperarm_' + s, 'lowerarm_' + s, -0.5, -1, side * 0.22); point(a, 'lowerarm_' + s, 'hand_' + s, -0.35, -0.6, side * -0.85); }
  if (p.doing === 'escort') { point(a, 'upperarm_l', 'lowerarm_l', 0.3, -1, -0.3); point(a, 'lowerarm_l', 'hand_l', 0.6, -0.1, -0.8); }
  if (p.doing === 'surrender' || p.doing === 'kneel') for (const [s, side] of [['l', -1], ['r', 1]]) { point(a, 'upperarm_' + s, 'lowerarm_' + s, 0.15, 0.25, side); point(a, 'lowerarm_' + s, 'hand_' + s, 0.1, 1, side * 0.1); }
  if (p.doing === 'lead') { // the shield before the body, also while walking
    point(a, 'upperarm_l', 'lowerarm_l', 0.75, -0.75, -0.1); point(a, 'lowerarm_l', 'hand_l', 0.55, 0.55, 0.6);
    point(a, 'upperarm_r', 'lowerarm_r', 0.35, -1, 0.25); point(a, 'lowerarm_r', 'hand_r', 1, 0.25, -0.25);
  }
  if (p.doing === 'column') { // both hands before the chest, on what they carry
    point(a, 'upperarm_r', 'lowerarm_r', 0.1, -1, 0.35); point(a, 'lowerarm_r', 'hand_r', 0.9, 0.2, -0.4);
    point(a, 'upperarm_l', 'lowerarm_l', 0.6, -0.8, -0.2); point(a, 'lowerarm_l', 'hand_l', 0.8, 0.35, 0.45);
  }
  if (p.doing === 'hose') { // the nozzle at the hip, both hands on it
    point(a, 'upperarm_r', 'lowerarm_r', -0.1, -1, 0.3); point(a, 'lowerarm_r', 'hand_r', 0.9, 0.1, -0.35);
    point(a, 'upperarm_l', 'lowerarm_l', 0.65, -0.75, -0.1); point(a, 'lowerarm_l', 'hand_l', 0.85, 0.2, 0.4);
  }
  if (p.doing === 'carry' && a.bears) for (const [s, side] of [['l', -1], ['r', 1]]) { point(a, 'upperarm_' + s, 'lowerarm_' + s, 0.15 * a.bears, -1, side * 0.1); point(a, 'lowerarm_' + s, 'hand_' + s, 0.35 * a.bears, -1, 0); } // the ends of a stretcher
  else if (p.doing === 'carry') for (const [s, side] of [['l', -1], ['r', 1]]) { point(a, 'upperarm_' + s, 'lowerarm_' + s, 0.25, -1, side * 0.15); point(a, 'lowerarm_' + s, 'hand_' + s, 0.75, -0.55, side * 0.05); }
  if (p.doing === 'drag') for (const [s, side] of [['l', -1], ['r', 1]]) { point(a, 'upperarm_' + s, 'lowerarm_' + s, 0.55, -1, side * 0.18); point(a, 'lowerarm_' + s, 'hand_' + s, 0.6, -1, side * -0.12); } // both hands under the shoulders of whoever lies there
  if (a.inHand === 'long') return; // both hands are on it
  if (p.doing === 'threaten') { point(a, 'upperarm_r', 'lowerarm_r', 0.95, 0.1, 0.3); point(a, 'lowerarm_r', 'hand_r', 1, 0.15, -0.1); }
  if (p.doing === 'hold') { point(a, 'upperarm_r', 'lowerarm_r', 0.2, -1, 0.25); point(a, 'lowerarm_r', 'hand_r', 0.9, -0.3, -0.1); }
  if (p.doing === 'direct' && !(a.v > 0.25)) { // one arm holds the traffic, the other waves it on
    const wave = 0.5 + 0.5 * Math.sin(viewTime * 2.5);
    point(a, 'upperarm_l', 'lowerarm_l', 0.95, 0.12, -0.2); point(a, 'lowerarm_l', 'hand_l', 0.5, 0.95, 0);
    point(a, 'upperarm_r', 'lowerarm_r', 0.1, -0.12, 1); point(a, 'lowerarm_r', 'hand_r', 0.15 + 0.6 * wave, 0.05 + 0.35 * wave, 1 - 0.9 * wave);
  }
  if (book) { // writes down what is said or seen
    const scribble = 0.05 * Math.sin((viewTime + p.id) * 9);
    point(a, 'upperarm_l', 'lowerarm_l', 0.3, -1, -0.12); point(a, 'lowerarm_l', 'hand_l', 0.9, 0.35, 0.35);
    point(a, 'upperarm_r', 'lowerarm_r', 0.25, -1, 0.22); point(a, 'lowerarm_r', 'hand_r', 0.85, 0.45 + scribble, -0.55 + scribble);
    if (!a.book) { a.book = new T.Mesh(NOTES[0], NOTES[1]); a.object.add(a.book); }
    a.bones.hand_l.updateWorldMatrix(true, false);
    a.book.position.copy(a.object.worldToLocal(aim.p.setFromMatrixPosition(a.bones.hand_l.matrixWorld))); a.book.position.x += 0.06; a.book.position.y += 0.04;
    a.book.rotation.z = 0.5;
  }
  if (!board) return;
  point(a, 'upperarm_r', 'lowerarm_r', 0.55, -0.75, 0.25); point(a, 'lowerarm_r', 'hand_r', 0.6, 0.85, -0.15);
  if (!a.board) {
    a.board = new T.Group();
    const sign = new T.Mesh(BOARD[0], BOARD[1][(p.id >> 2) % 3]), stick = new T.Mesh(BOARD[2], BOARD[3]);
    sign.position.y = 0.95; stick.position.y = 0.4; sign.castShadow = true; a.board.add(sign, stick); a.object.add(a.board);
  }
  a.bones.hand_r.updateWorldMatrix(true, false);
  a.board.position.copy(a.object.worldToLocal(aim.p.setFromMatrixPosition(a.bones.hand_r.matrixWorld)));
}
/** Whoever is wounded and has a hand free holds the place. */
function hurting(a, p) {
  if (!a.hurtAt || !wounded(p) || p.drawn || p.holds || p.doing === 'held' || p.doing === 'surrender' || p.doing === 'carry' || p.doing === 'drag') return;
  const [s, high, low] = clutching(a.hurtAt); point(a, 'upperarm_' + s, 'lowerarm_' + s, ...high); point(a, 'lowerarm_' + s, 'hand_' + s, ...low);
}
/** How low somebody goes with a weapon in the hand: thighs forward, shins back (left, then right), the body forward, in radians. */
const LOW = { prowl: [0.4, 0.42, 0.4, 0.42, 0.24], kneel: [1.3, 0.25, 0.3, 1.36, 0.12], duck: [1.45, 0.45, 0.45, 1.5, 0.62], none: [0, 0, 0, 0, 0] };
const LEG = 0.43, bent = { q: new T.Quaternion(), w: new T.Quaternion(), side: new T.Vector3() };
/** Out from behind the cover for some seconds, then down again; not all at the same moment. */
const ducks = p => p.doing === 'cover' && (viewTime + p.id * 2.7) % 9 > 6.2;
function crouch(a, p, dt) {
  const still = p.doing === 'cover' || p.doing === 'overwatch', goal = p.doing === 'kneel' && !(a.v > 0.25) ? KNEEL : wounded(p) ? limp(a, viewTime + p.id) : takesPart(p) ? LOW[lowness(p, a.v)] : p.drawn && a.v > 0.25 && a.v < 3.6 ? LOW.prowl : !still || a.v > 0.25 ? LOW.none : ducks(p) ? LOW.duck : LOW.kneel;
  a.sunk = 0; a.low5 ||= [0, 0, 0, 0, 0]; a.low5 = a.low5.map((v, i) => v + (goal[i] - v) * Math.min(1, dt * 7));
  const [tl, cl, tr, cr, lean] = a.low5;
  if (tl + cl + tr + cr + lean < 0.02) return;
  if (!a.bones) { a.bones = {}; a.object.traverse(o => { if (o.isBone) a.bones[o.name] = o; }); }
  bent.side.set(0, 0, 1).applyQuaternion(a.object.getWorldQuaternion(bent.w));
  a.unbent = [];
  const turn = (bone, angle) => { // on top of what the clip does, about the axis across the body
    const b = a.bones[bone]; if (!b) return;
    a.unbent.push([b, b.quaternion.clone()]);
    b.updateWorldMatrix(true, false); b.getWorldQuaternion(bent.w).premultiply(bent.q.setFromAxisAngle(bent.side, angle));
    b.quaternion.copy(b.parent.getWorldQuaternion(bent.q).invert().multiply(bent.w));
  };
  for (const [s, t, c] of [['l', tl, cl], ['r', tr, cr]]) { turn('thigh_' + s, t); turn('calf_' + s, -t - c); turn('foot_' + s, c); }
  turn('spine_01', -lean); turn('neck_01', 0.8 * lean);
  a.sunk = LEG * Math.min(2 - Math.cos(tl) - Math.cos(cl), 2 - Math.cos(tr) - Math.cos(cr)); a.object.position.y -= a.sunk;
}
/** Soft dark patches where feet and tyres meet the ground: in the shade of a house everything would seem to float without them. */
const patches = (() => {
  const c = Object.assign(document.createElement('canvas'), { width: 64, height: 64 }), g = c.getContext('2d'), f = g.createRadialGradient(32, 32, 0, 32, 32, 32);
  f.addColorStop(0, 'rgba(0,0,0,0.75)'); f.addColorStop(0.55, 'rgba(0,0,0,0.4)'); f.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = f; g.fillRect(0, 0, 64, 64);
  const m = new T.InstancedMesh(new T.PlaneGeometry(1, 1).rotateX(-Math.PI / 2), new T.MeshBasicMaterial({ map: new T.CanvasTexture(c), transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -4, polygonOffsetUnits: -4 }), 600);
  m.count = 0; m.frustumCulled = false; m.renderOrder = 6; scene.add(m); return m; // over the light on the road: a lamp does not shine through the floor of its own vehicle
})();
const patchSize = new T.Vector3(), patchAt = new T.Vector3(), patchTurn = new T.Quaternion(), patchTilt = new T.Euler(0, 0, 0, 'YZX'), patchM = new T.Matrix4();
function contact(all) {
  let n = 0;
  for (const a of all.values()) {
    if (n >= 598 || a.x === undefined || a.p?.on !== undefined || a.p?.airborne || Math.hypot(a.x - camera.position.x, a.z - camera.position.z) > 90) continue;
    const lies = a.person && a.low, big = !a.person && HEAVY.has(a.p?.vehicle);
    patchSize.set(...(a.person ? lies ? [2.1, 1, 1.1] : [0.95, 1, 0.95] : big ? [8.6, 1, 3.5] : [5.9, 1, 2.7]));
    patchTilt.set(0, a.yaw, a.person ? 0 : a.object.rotation.z);
    patches.setMatrixAt(n++, patchM.compose(patchAt.set(a.x, a.floor + 0.03, a.z), patchTurn.setFromEuler(patchTilt), patchSize));
    if (!a.person && a.long) patches.setMatrixAt(n++, patchM.compose(patchAt, patchTurn, patchSize.set(a.long * 1.12, 1, a.wide * 0.98))); // darkest right below
  }
  for (const [p, x, z, h, up] of standing) {
    if (n >= 598 || Math.hypot(x - camera.position.x, z - camera.position.z) > 90) continue;
    patchTilt.set(0, -h, 0); patches.setMatrixAt(n++, patchM.compose(patchAt.set(x, (town ? ground(x, z, up) : 0.1) + 0.03, z), patchTurn.setFromEuler(patchTilt), patchSize.set(...(HEAVY.has(p.vehicle) ? [8.6, 1, 3.5] : [5.9, 1, 2.7]))));
  }
  patches.count = n; patches.instanceMatrix.needsUpdate = true;
}
const pace = new Pace(), hum = new Rotors();
let terrain = null; // what an engagement adds to the ground
/** Shadows of people are drawn where they can be told apart. */
function shade(a, away) { const on = away < (a.shades === false ? 60 : 70); if (a.shades === on || (a.shades === undefined && on)) return; a.shades = on; a.object.traverse(o => { if (o.isMesh) o.castShadow = on; }); }
const back = kept => kept?.forEach(([b, q]) => b.quaternion.copy(q));
const keep = (a, names) => { if (!a.bones) { a.bones = {}; a.object.traverse(o => { if (o.isBone) a.bones[o.name] = o; }); } return names.map(n => a.bones[n]).filter(Boolean).map(b => [b, b.quaternion.clone()]); };
const LEGS = ['thigh_l', 'calf_l', 'foot_l', 'thigh_r', 'calf_r', 'foot_r'], TRUNK = ['spine_01', 'neck_01'];
/** Takes off the bones what the last frame laid on top of the clips, in the reverse order. The clips do not write bones that do not move in them. */
function undress(a) { back(a.planted); release(a); recover(a); back(a.carried); a.planted = a.carried = null; a.unbent?.forEach(([b, q]) => b.quaternion.copy(q)); a.unbent = null; }
/** One step of a person's movement: what they do, what they hold, and how the one passes into the other. */
function move(a, p, dt, away) {
  const officers = p.unit !== undefined && !p.moving ? gear.crew(p.unit) : [], me = officers.findIndex(o => o.id === p.id);
  if (me >= 0) { a.officer = officers[me]; gear.dress(a, a.officer, a.id); }
  const kit = kitOf(p); if (kit) gear.dress(a, kit, a.id);
  let act = DOING[p.doing] && DOING[p.doing][p.id % DOING[p.doing].length];
  if (act === 'aim' && !p.drawn) act = 'ready';
  if (p.drawn && (act === 'aim' ? ducks(p) : ['guard', 'idle', 'talk', 'radio', undefined].includes(act))) act = 'ready';
  if (fights.lying(p.key, a, act === 'lie')) act = 'lie'; else if (act === 'lie') act = 'idle';
  if (act === 'lie' && a.lies && a.act[a.lies]) act = a.lies; else if (act === 'hurt' && a.lies && p.health < 0.4 && a.act[a.lies]) act = a.lies;
  const now = once(a, dt * (speed ? 1 : 0)), low = act === 'lie' || act === 'lie_hurt' || act === 'hurt';
  if ((a.low || a.toppled) && !low && !now) { a.toppled = false; const up = a.lies === 'lie' ? 'rise_back' : 'rise_front'; if (a.act[up]) a.once = { clip: up, left: 1.5, fresh: true }; }
  if (!low && !now) a.lies = null;
  a.low = low;
  const reload = a.once?.why === 'reload'; // the hands do that, the body keeps its stance
  hold(a, p, now); if (away < 60) bodies.expect(a); // once per model
  play(a, now && !reload ? basis(a, now) : low ? act : a.v > 2.6 ? 'run' : a.v > 0.25 ? 'walk' : basis(a, reload ? 'ready' : act || (me >= 0 ? gear.stance(officers[me], officers, me) : 'idle')));
  bodies.take(a); undress(a);
  if (bodies.drive(a, low || (!!now && a.once?.why === 'fall'), dt * (speed ? 1 : 0))) { fights.marks.bleed(p.key, a, p, speed ? dt : 0); detail(a, away); gear.fit(a, away); return; } // the yard's limbs have them
  const heldTool = a.playing === "radio" && p.doing === "radio" && !p.holds ? "tool_radio" :
    a.playing === "work" && a.id === "construction_worker" ? (p.id % 2 ? "tool_pickaxe" : "tool_sledgehammer") : null;
  equip(a, heldTool).catch(() => {});
  a.mixer.update(Math.min(dt, 0.3) * (a.playing === 'walk' ? (a.back ? -1 : 1) * (wounded(p) ? 0.8 : 1) * Math.min(2.2, Math.max(0.5, a.v / SPEED.walk / a.object.scale.x)) : a.playing === 'run' ? Math.min(1.6, Math.max(0.75, a.v / SPEED.run)) : speed ? 1 : 0));
  if (!now) { limbs(a, p); if (!low) hurting(a, p); }
  if (!low && !(now && now !== 'aim')) crouch(a, p, dt); else a.low5 = null, a.sunk = 0;
  if (!low && !now) stepAside(a, a.aside);
  const upright = !low && !now && away < 60 && Q.close; if (upright) { a.carried = keep(a, TRUNK); carry(a, dt * (speed ? 1 : 0)); }
  if (!low) recoil(a, dt * (speed ? 1 : 0));
  const way = low ? null : grip(a, p, dt * (speed ? 1 : 0), now, ducks(p));
  fights.marks.bleed(p.key, a, p, speed ? dt : 0);
  into(a, [a.playing, p.doing, a.inHand, way, a.v > 0.25].join(), dt, p.doing); arrive(a, dt);
  if (upright && away < 35 && speed <= 60) { a.planted = keep(a, LEGS); plant(a, dt * (speed ? 1 : 0), (x, z) => town ? ground(x, z, a.floor) : 0.1); } else a.feet = null;
  detail(a, away); gear.fit(a, away); if (a.near?.shown) express(a, p, viewTime);
}
const devices = new Devices({ scene, model, ground: (x, z) => town ? ground(x, z) : 0.1, detail: () => Q.near });
/** People far away: how they step on is remembered here, because they have no figure of their own. */
const crowd = new Crowd({ scene, model, colours: p => p.uniform || p.clothes === undefined ? null : outfit(p) }), strides = new Map();
let sight = null, looks = 0;
function distant(list, dt) {
  const out = [], here = new Set();
  for (const [k, p, x, z, h, up] of list) {
    here.add(k); let s = strides.get(k); if (!s) strides.set(k, s = { x, z, v: 0, phase: (p.id * 0.37) % 1 });
    const gone = Math.hypot(x - s.x, z - s.z); if (dt > 0) s.v = s.v * 0.85 + (gone > 40 ? 0 : gone / dt) * 0.15; s.x = x; s.z = z;
    const walks = s.v > 0.25 && speed > 0, run = s.v > 2.6 && speed <= 60; if (walks) s.phase += Math.min(gone / (run ? 2.6 : 1.4), 0.2);
    const y = town ? ground(x, z, up) : 0.1; if (!pace.sees(x, y + 1, z, 2) || hides(s, x, y, z)) continue;
    const does = DOING[p.doing] && DOING[p.doing][p.id % DOING[p.doing].length]; out.push({ key: k, id: modelOf(p), p, x, y, z, yaw: -h, clip: /^lie/.test(does) ? 'lie' : run ? 'run' : walks ? 'walk' : does in POSES ? does : 'idle', phase: walks ? s.phase : 0, scale: stature(p.id) });
  }
  for (const k of strides.keys()) if (!here.has(k)) strides.delete(k);
  crowd.draw(out);
}
/** Whether a house hides it. Asked again every tenth picture; without perspective the eye is no point, and nothing is left out. */
function hides(a, x, y, z, half = 0.6, high = 1.9) { if (rig.set.flat || !sight) return a.behind = false; if ((looks + (a.nth ??= looks++)) % 10 === 0 || a.behind === undefined) a.behind = sight.hidden(camera.position, x, y + high, z, half); return a.behind; }
const a_ = k => actors.get(k);
/** Takes a figure or a vehicle away, with what only it had on the graphics card. */
function drop(a) { bodies.drop(a); live.remove(a.object); a.mixer?.stopAllAction(); a.mixer?.uncacheRoot(a.object); const own = new Set(); a.object.traverse(o => { if (o.isSkinnedMesh) own.add(o.skeleton); }); own.forEach(s => s.dispose()); }
function motion(dt) {
  if (snaps.length < 2) { if (!snaps.length) return; viewTime = snaps[0].now; }
  const last = snaps.at(-1), lag = Math.max(1.2, 0.7 * speed);
  if (viewTime === null) { viewTime = last.now - lag; beat.reset(); }
  const from = viewTime; viewTime = beat.next(viewTime, last.now, lag, dt, speed);
  if (speed === 0) viewTime = Math.min(last.now, viewTime + dt * 30);
  shown = Math.max(0, viewTime - from);
  let i = snaps.length - 1;
  while (i > 0 && snaps[i].now > viewTime) i--;
  const A = snaps[i], B = snaps[Math.min(i + 1, snaps.length - 1)], t = B.now > A.now ? Math.max(0, Math.min(1, (viewTime - A.now) / (B.now - A.now))) : 1;
  devices.show(A.d, B.d, t, camera, viewTime);
  if (town) (terrain ||= new Terrain(scene, (x, z) => ground(x, z))).update(viewTime);
  const wanted = [];
  for (const [k, b] of B.m) {
    const a = A.m.get(k) || b, o = i ? snaps[i - 1].m.get(k) : null, n = snaps[i + 2]?.m.get(k), way = f => course(o && { v: o[f], t: snaps[i - 1].now }, { v: a[f], t: A.now }, { v: b[f], t: B.now }, n && { v: n[f], t: snaps[i + 2].now }, t), x = way('x'), z = way('z');
    const turn = ((b.h - a.h + Math.PI) % (2 * Math.PI) + 2 * Math.PI) % (2 * Math.PI) - Math.PI;
    const first = b.drawn || b.holds ? 0.1 : 1; // in a crowd those are drawn before the bystanders
    wanted.push([Math.hypot(x - camera.position.x, z - camera.position.z) * first, k, b, x, z, a.h + turn * t, town || b.airborne ? a.up + (b.up - a.up) * t : 0, a]);
  }
  litters.begin(wanted.filter(q => q[2].person && (q[2].doing === 'lie' || q[2].doing === 'carry')).map(q => [q[1], q[2].doing, q[3], q[4]]), dt);
  wanted.sort((p, q) => p[0] - q[0]);
  let people = 0, rank = 0;
  const seen = new Set(), still = [], away = []; pace.begin(lens()); looks++;
  for (const [far, k, p, x, z, h, up, was] of wanted) {
    if (p.person && k !== following && !spectator?.picked.has(k)) { // whoever fights or carries something stays a whole figure as long as there is room
      const plain = !p.drawn && !p.holds && p.side === undefined, d = Math.hypot(x - camera.position.x, z - camera.position.z, camera.position.y - up);
      if (++people > Q.people || plain && !a_(k)?.boarding && d > Q.far + (actors.has(k) ? 8 : 0) && crowd.ready(modelOf(p))) { if (away.length < Q.crowd) away.push([k, p, x, z, h, up]); continue; }
    }
    // Far away a standing vehicle is one of many copies; it becomes a model of its own when it moves or comes close.
    if (!p.person && !p.moving && !p.dents && !(p.rotor > 0) && k !== following && Math.hypot(far, camera.position.y - up) > (p.status === 'responding' || p.status === 'on_scene' || p.doors?.length ? 110 : Math.max(30, Q.close * 2.4)) + (actors.has(k) ? 12 : 0)) { still.push([p, x, z, h, up]); continue; }
    seen.add(k);
    const a = actors.get(k);
    if (!a) { if (!p.person) still.push([p, x, z, h, up]); if (!pending.has(k)) { pending.add(k); make(k, p).then(v => actors.set(k, v)).catch(() => {}).finally(() => pending.delete(k)); } continue; }
    const dents = p.dents?.length ? JSON.stringify(p.dents) : '';
    if (dents !== (a.dents || '') || a.id !== modelOf(p)) { drop(a); actors.delete(k); continue; } // rebuilt with its new shape or uniform
    const gone = Math.hypot(x - (a.x ?? x), z - (a.z ?? z)), yaw = -h;
    if (a.yaw === undefined || gone > 40) a.yaw = yaw; else { const d = ((yaw - a.yaw + Math.PI) % (2 * Math.PI) + 2 * Math.PI) % (2 * Math.PI) - Math.PI; a.yaw += d * Math.min(1, dt * 7); }
    const v = dt > 0 ? gone / dt : 0; a.v = (a.v || 0) * 0.9 + v * 0.1;
    const floor = town ? ground(x, z, up) : 0.1;
    a.object.position.set(x, floor + (p.on !== undefined ? 1 : 0) + litters.lift(k), z); if (p.doing === 'carry') a.bears = litters.side(k, h); // the simulation knows the lane, the pavement and the parking space
    a.object.rotation.y = a.fell?.face ?? a.yaw; a.floor = floor;
    if (a.person && far < 60 && mode !== 'foot') { const s = bodies.clear(a, x, floor, z, dt, !a.fell && !a.low); a.object.position.x += s.x; a.object.position.z += s.z; }
    if (a.flight) { if (p.airborne || a.p?.airborne) a.object.position.y = a.floor = up; pose(a, p, was, t, speed ? shown : 0); } // in the air the height is its own
    if (a.wheels) { // the slope of the road, and the body on its springs; a crash throws it about as the core says
      const cos = Math.cos(a.yaw), sin = -Math.sin(a.yaw), under = (u, w) => ground(x + cos * u - sin * w, z + sin * u + cos * w, up); let slope = 0, bumps = null; a.object.rotation.order = 'YZX';
      if (town) { slope = Math.atan2(under(1.6, 0) - under(-1.6, 0), 3.2); if (far < 40 && a.rest.length) bumps = a.rest.map(([u, w]) => Math.max(-0.12, Math.min(0.12, under(u, w) - floor - Math.tan(slope) * u))); }
      const way = ((x - (a.x ?? x)) * cos + (z - (a.z ?? z)) * sin) * (gone > 40 ? 0 : 1), sim = speed ? shown : 0, c = ride(a.chassis, sim, sim > 0 ? way / sim : 0, a.yaw, bumps, p.roll !== undefined ? [p.pitch, p.roll] : null);
      a.went = way; a.object.rotation.z = slope + c.pitch; a.object.rotation.x = c.roll; a.object.position.y += c.heave;
      crews.doors(a, p.doors, dt); a.soil.set(...soilOf(p));
    }
    if (a.mixer) { // which way they go, against where they look
      const sharp = Math.min(1, dt * 6), dx = dt > 0 ? (x - (a.x ?? x)) / dt : 0, dz = dt > 0 ? (z - (a.z ?? z)) / dt : 0;
      a.gx = (a.gx || 0) + (dx - (a.gx || 0)) * sharp; a.gz = (a.gz || 0) + (dz - (a.gz || 0)) * sharp;
      const off = p.drawn && a.v > 0.25 && Math.hypot(a.gx, a.gz) > 0.2 ? astride(wrap(Math.atan2(a.gz, a.gx) + a.yaw)) : { back: false, turn: 0 };
      a.aside = (a.aside || 0) + (off.turn - (a.aside || 0)) * sharp; a.back = off.back;
    }
    a.x = x; a.z = z; a.p = p;
    if (a.alight && a.mixer && alight(a, dt)) continue; // not before the model is there
    if (a.mixer) {
      const away_ = Math.hypot(x - camera.position.x, camera.position.y - floor, z - camera.position.z), inView = pace.sees(x, floor + 1, z, 5) && !(away_ > 35 && hides(a, x, floor, z)), step = pace.step(a, inView, away_, dt, k === following || !!a.fell?.doll);
      a.object.visible = inView; shade(a, away_); if (inView) a.rank = ++rank;
      if (!step) { if (!inView && a.once && (a.once.left -= dt * (speed ? 1 : 0)) <= 0) a.once = null; a.object.position.y -= a.sunk || 0; continue; }
      move(a, p, step, away_);
    }
    if (a.wheels) { // from far away the light model is enough, and behind a house none
      const d = Math.hypot(x - camera.position.x, camera.position.y - floor, z - camera.position.z), far_ = !!a.light.userData.ready && d > Q.far * (a.light.visible ? 0.92 : 1);
      if (a.light.visible !== far_) { a.light.visible = far_; a.near.forEach(o => { o.visible = !far_; }); }
      a.object.visible = !(d > 35 && hides(a, x, floor, z, 2.4, 3.4));
    }
    if (a.wheels && !a.light.visible) a.wheels.forEach((w, i) => { w.rotation.order = 'YXZ'; w.rotation.z -= a.went / a.rest[i][3]; w.position.y = a.rest[i][2] + a.chassis.drop[i]; if (w.userData.steers) w.rotation.y = a.chassis.steer; });
    if (a.lights) { const on = p.status === 'responding' || p.status === 'on_scene'; a.lights.forEach((m, n) => { m.emissiveIntensity = on ? ((performance.now() / 180 | 0) % 2 === n % 2 ? 9 : 0.2) : 0.15; }); }
  }
  for (const [k, a] of actors) if (!seen.has(k)) {
    if (a.boarding && !a.boarding.over && dt > 0) { // the last steps into the vehicle that the core has put them in
      const b = a.boarding; if (!b.way) { const c = carAt(b.x, b.z, 2.5); if (c) { b.way = seatOf(c, a.x, a.z); b.from = { x: a.x, z: a.z, yaw: a.yaw }; b.t = 0; } else b.over = true; }
      if (b.way) { b.t += dt; const s = getIn(b.way, b.from, b.t); a.object.visible = true; a.object.position.set(s.x, a.floor + s.y, s.z); a.object.rotation.y = s.yaw; play(a, s.clip); a.mixer.update(dt); b.over = s.done; if (!s.done) continue; }
    }
    drop(a); actors.delete(k);
  }
  litters.frame(actors); park(still); distant(away, dt);
  const [lx, lz] = centreOfView(), high = camera.position.y - ground(camera.position.x, camera.position.z), low_ = high < 14, at = { x: low_ ? camera.position.x : lx, z: low_ ? camera.position.z : lz };
  bodies.frame(speed ? dt * Math.min(speed, 2) : 0, mode !== 'foot' && !within() && high < 110 && Math.hypot(at.x - camera.position.x, at.z - camera.position.z) < 130 ? at : null);
  riders.frame(within() ? [] : [...actors].filter(([, a]) => a.wheels && a.p?.aboard && !a.light.visible && a.x !== undefined && a.object.visible).map(([k, a]) => [Math.hypot(a.x - camera.position.x, camera.position.y - a.floor, a.z - camera.position.z), k, a]).filter(r => r[0] < 32).sort((p, q) => p[0] - q[0]), speed ? dt : 0);
}
/** What the yard's physics may bump into here: the ground, houses and lamps of a generated city, or what stands in an imported one. */
async function surroundings(x, z, reach) {
  if (town) return town.solids(x, z, reach);
  const boxes = [{ x, y: -0.9, z, hx: reach * 2, hy: 1, hz: reach * 2, tilt: 1e-9 }];
  for (const b of map.buildings) if (Math.hypot(b.x - x, b.y - z) < reach + Math.hypot(b.w, b.d) / 2) boxes.push({ x: b.x, y: 0.1 + b.floors * 1.8, z: b.y, hx: b.w / 2, hy: b.floors * 1.8, hz: b.d / 2, yaw: -(b.h || 0) });
  for (const [, slot, px, py] of map.props) if (map.prop_slots[slot] === 'street_light' && Math.hypot(px - x, py - z) < reach) boxes.push({ x: px, y: 2, z: py, hx: 0.12, hy: 2, hz: 0.12 });
  return { ground: [], boxes };
}
const bodies = new Bodies({ model, solids: surroundings, limit: () => speed > 8 || mode === 'foot' ? 0 : Q.falls ?? 0, cars: function* () { for (const [key, a] of actors) if (a.wheels && a.x !== undefined && (a.v || 0) < 0.3 && a.p.on === undefined) yield { key, x: a.x, y: a.floor, z: a.z, yaw: a.yaw, length: a.shape.x, width: a.wide, height: a.shape.y, heavy: a.heavy, open: !!a.p.doors?.length }; } });
const riders = new Occupants({ bodies, modelOf, drop, figure: async (id, p) => { const a = await figure(id, p); a.id = id; return a; }, limit: () => Q.seats ?? 0 });
/** Standing vehicles that nobody looks at closely, drawn as copies of one light model per kind. */
const parked = new T.Group(), stock = new Map(); scene.add(parked);
let parkedKey = '';
let standing = []; // the vehicles that are drawn as copies
function park(list) {
  standing = list;
  const key = list.map(([p, x, z]) => `${p.id}:${x.toFixed(1)}:${z.toFixed(1)}`).join();
  if (key === parkedKey) return;
  parkedKey = key;
  const groups = Map.groupBy(list, ([p]) => modelOf(p));
  for (const [id, meshes] of stock) if (Array.isArray(meshes) && !groups.has(id)) for (const [m] of meshes) m.count = 0;
  for (const [id, cars] of groups) {
    const meshes = stock.get(id);
    if (!meshes) {
      stock.set(id, 'loading');
      flat(id, 2).then(parts => { stock.set(id, parts.map(([geo, mat]) => { const m = new T.InstancedMesh(geo, mat, 2000); m.count = 0; m.frustumCulled = false; m.castShadow = m.receiveShadow = true; const paint = /M_(silver|teal|wine)/.test(mat.name); if (paint) { m.material = mat.clone(); m.material.color.set(0xffffff); } parked.add(m); return [m, paint]; })); parkedKey = ''; }).catch(() => stock.delete(id));
      continue;
    }
    if (!Array.isArray(meshes)) continue;
    const colour = new T.Color();
    for (const [m, paint] of meshes) {
      m.count = Math.min(2000, cars.length);
      for (let i = 0; i < m.count; i++) { const [p, x, z, h, up] = cars[i]; m.setMatrixAt(i, matrix(x, town ? ground(x, z, up) : 0.1, z, -h)); if (paint) m.setColorAt(i, colour.setHex(PRIVATE.has(p.vehicle) ? PAINT[p.id % PAINT.length] : 0xd9dadb)); }
      m.instanceMatrix.needsUpdate = true; if (m.instanceColor) m.instanceColor.needsUpdate = true;
    }
  }
}

const gear = equipment({ ground: (x, z) => town ? ground(x, z) : 0.1, scene, camera, model, get, figure: id => actors.get('p:' + (4 * id + 2)), state: () => S, detail: () => Q.near, speed: () => speed });

modelsFrom(id => model(id, Q.near).then(g => { const m = g.scene.clone(); m.traverse(o => { if (o.isMesh) o.castShadow = casts(o); }); return m; }));
const angles = new Angles(scene), carlights = new CarLights(scene), trail = new Trail(scene, qualityName()), litters = new Litters(scene), meadow = new Meadow(scene, qualityName());
const crews = new EmergencyView({ scene, camera, ground: (x, z, about) => town ? ground(x, z, about) : 0.1, flat, hot: () => destruction.hot || [] });
/** What stands where a shot ended: a vehicle, the wall of a house, or nothing but the ground. */
function surface(x, z) {
  for (const a of actors.values()) if (!a.person && a.x !== undefined && Math.hypot(a.x - x, a.z - z) < 3) return 'metal';
  return map.buildings.some(b => { const c = Math.cos(b.h || 0), s = Math.sin(b.h || 0), dx = x - b.x, dz = z - b.y; return Math.abs(dx * c + dz * s) < b.w / 2 + 1 && Math.abs(dz * c - dx * s) < b.d / 2 + 1; }) ? 'wall' : 'ground';
}
const fights = new Encounters({ surface, scene, actors, ground: (x, z) => town ? ground(x, z) : 0.1, sound: (...v) => gear.sound(...v), solids: () => [town ? town.root : city], onWords: history });
/** The course of the encounter in words, newest last. */
function history() {
  const list = $('history'), own = [...fights.played, ...(indoor.data?.building === fight?.building ? indoor.fights.played : [])].filter(m => m.contact === fight?.id).filter((m, i, l) => l.findIndex(o => o.t === m.t && o.kind === m.kind && o.who === m.who) === i).sort((a, b) => a.t - b.t).slice(-9);
  list.replaceChildren(...own.map(m => Object.assign(document.createElement('li'), { textContent: `${clock(m.t)}  ${told(m)}` })));
}
const clock = t => [t / 3600 % 24, t / 60 % 60, t % 60].map(v => String(Math.floor(v)).padStart(2, '0')).join(':');

// Incident markers: a tall translucent column, red for danger and blue for a lawful assembly.
const markers = new T.Group(); scene.add(markers);
function mark() {
  markers.clear();
  for (const i of S.incidents) { const m = new T.Mesh(new T.CylinderGeometry(1.2, 1.2, 60 + 60 * i.severity, 12, 1, true), new T.MeshBasicMaterial({ color: i.lawful ? 0x338ced : 0xe0443f, transparent: true, opacity: 0.35, side: T.DoubleSide, depthWrite: false })); m.position.set(i.x, ground(i.x, i.y) + 30, i.y);
    m.onBeforeRender = () => { m.material.opacity = 0.35 * T.MathUtils.smoothstep(Math.hypot(camera.position.x - i.x, camera.position.z - i.y), 120, 260); }; // whoever stands there sees the place itself
    markers.add(m); }
}

// --- light and weather ----------------------------------------------------------------------------------------------------------------
let lampsOf = null; // the street lamps of a generated city; an imported one knows its own
function nearLamps(x, z, n) {
  if (town) return town.lamps(x, z, n);
  lampsOf ||= map.props.filter(p => map.prop_slots[p[1]] === 'street_light').map(p => [p[2], 7.2, p[3]]);
  return lampsOf.map(p => [(p[0] - x) ** 2 + (p[2] - z) ** 2, p]).sort((a, b) => a[0] - b[0]).slice(0, n).map(p => p[1]);
}
let dusk = 0;
function daylight(dt = 0) {
  const hour = S.now / 3600 % 24, up = Math.sin((hour - 6) / 12 * Math.PI); dusk = 1 - T.MathUtils.smoothstep(up, -0.1, 0.12);
  const [cx, cz] = town ? centreOfView() : [camera.position.x, camera.position.z], high = town ? camera.position.y - ground(cx, cz) : camera.position.y;
  // From the ground the shadows belong around the viewer, from the air around what is looked at.
  const aerial = high > 40, sx = aerial ? cx : camera.position.x, sz = aerial ? cz : camera.position.z;
  air.update({ hour, weather: S.weather, where: new T.Vector3(sx, town ? ground(sx, sz) : 0, sz), high: aerial, camera, dt });
  town?.night(dusk); town?.wet(air.wet); rain.value = air.wet; air.dark = dusk; lamps.update(camera, dusk, nearLamps, carlights.wash);
}

// --- cameras --------------------------------------------------------------------------------------------------------------------------
const VIEWS = { strategic: 'Strategic', tactical: 'Tactical', street: 'Street', follow: 'Follow', free: 'Free', cinematic: 'Cinematic' }; // Digit1 to Digit6
const MODES = { vehicle: 'Vehicle', person: 'Person', headquarters: 'Headquarters', worksite: 'Worksite', aerial: 'Aerial', foot: 'On foot', officer: 'Officer', commander: 'Commander', incident: 'Incident', scene: 'Scene', encounter: 'Encounter', overhead: 'Overhead', operation: 'Operation', inside: 'Inside' };
const RIGS = new Set(['strategic', 'tactical', 'street', 'follow', 'free']); // the player moves these; all others find their way by themselves
let fight = null;
const watching = () => mode === 'encounter' || mode === 'overhead' || mode === 'tactical';
/** The encounter that is on now, or stay with the one that has just ended. */
function chooseFight() {
  const all = (!replay && ops ? ops.own(E.encounters) : E.encounters) || [], same = all.find(e => e.id === fight?.id) || (fight?.building !== undefined && all.find(e => e.building === fight.building)); // a search becomes an encounter
  if (same && same.building === undefined) delete fight.building;
  if (same) Object.assign(fight, same); else if (all.length && (!fight || performance.now() - fight.seen > 12000)) { fight = { ...all[pick % all.length] }; history(); }
  if (same || (fight && !fight.seen)) fight.seen = performance.now();
  const now = (!attached() ? null : replay ? E.inside?.building : fight?.building) ?? null; if (now !== home) { home = now; if (home !== null) { indoor.view = 'overview'; indoor.floor = fight.floor || 0; if (!replay) visit(home); } }
  if (replay && E.inside && E.inside !== indoor.data) indoor.receive(E.inside, 1000 * Math.max(1, E.inside.now - (indoor.data?.now ?? E.inside.now)));
  if (home !== null && fight.floor !== undefined && indoor.floor !== fight.floor && indoor.data?.building === home) indoor.set(fight.floor, indoor.view);
  $('forces').replaceChildren(...(same ? forceLines(fight.forces) : []).map(f => Object.assign(document.createElement('li'), { textContent: f.text, className: 'side' + f.side })));
  if (mode === 'tactical' && !rig.tracking) return; // the player looks at something else
  $('target').textContent = !fight ? 'No encounter at the moment. Officers are on patrol; this camera waits for the next one.' : `${fight.words}, ${fight.officers} ${fight.officers === 1 ? 'officer' : 'officers'}${fight.bystanders ? `, ${fight.bystanders} bystanders` : ''}`;
}
let awaited = 0; // until then the followed vehicle may still be loading
let scenic = null; // where the camera stands at a scene
let mode = 'aerial', cine = false, followed = null, following = null, pick = 0, yaw = 0.6, pitch = -0.5, spin = 0;
const keys = new Set(), aerialDistrict = () => map.districts[pick % map.districts.length];
const take = k => { if (action.on && ops && k !== 'operation' && k !== 'tactical' && k !== 'cinematic') action.current = null; setMode(k); };
for (const [box, all] of [['views', VIEWS], ['cameras', MODES]]) for (const [k, name] of Object.entries(all)) $(box).append(Object.assign(document.createElement('button'), { textContent: name, value: k, hidden: k === 'operation', title: k in VIEWS ? `Key ${Object.keys(VIEWS).indexOf(k) + 1}` : '', onclick: e => { e.target.blur(); take(k); } }));
const press = () => { for (const b of [...$('views').children, ...$('cameras').children]) b.setAttribute('aria-pressed', String(b.value === mode || cine && b.value === 'cinematic')); };

// The camera of the player. It knows nothing of the clock of the simulation, so it moves just as well while the city is paused.
const rig = new Viewpoint({ ground: (x, z, about) => town ? ground(x, z, about) : 0, solid: (x, y, z) => !!sight?.inside(x, y, z), set: kept('metro.camera') || {} });
const flatCamera = new T.OrthographicCamera(-1, 1, 1, -1, 0, 6000);
/** Without perspective only from above, where it is of use. */
const flat_ = () => rig.set.flat && RIGS.has(mode) && mode !== 'street' && !within();
const lens = () => flat_() ? flatCamera : camera;
const within = () => mode === 'inside' ? !!indoor.data : home !== null && indoor.data?.building === home;
/** Whether the pictures go by themselves to what happens. As soon as the player moves the camera they do not. */
const attached = () => replay && !RIGS.has(mode) || cine || ['encounter', 'overhead', 'operation'].includes(mode) || mode === 'tactical' && rig.tracking;
let pass = null; // the way from the last picture to the one of another camera
const depart = () => { pass = { p: camera.position.clone(), q: camera.quaternion.clone(), t: 0, way: null }; };
let pinned = null, chosen = null; // what the player wants to return to: { incident } or { item }
/** The camera leaves the inside of a house: over its roof, because rooms have places of their own. */
function outside() { const b = map.buildings[home ?? house]; if (!b) return; camera.position.set(b.x + 30, (b.z || 0) + b.floors * 3.4 + 32, b.y + 30); camera.lookAt(b.x, b.z || 0, b.y); }
function setMode(m) {
  const was = mode, inside = within() || was === 'inside', stays = watching() && fight;
  cine = m === 'cinematic'; if (cine) m = direct();
  if (inside && m !== 'inside' && !(m === 'tactical' && stays) && !(m === 'encounter' || m === 'overhead')) { outside(); pass = null; } else if (m !== 'foot' && m !== 'inside' && !inside && spectator) depart();
  if (m === 'foot' && mode !== 'foot') enter(); else if (m !== 'foot') leave();
  if (m === 'inside') nearest = [camera.position.x, camera.position.z];
  const eye = camera.position.clone(), way = camera.getWorldDirection(new T.Vector3());
  mode = m; pick = 0; following = null; $('next').hidden = m === 'foot'; $('indoors').hidden = m !== 'inside'; $('history').hidden = $('forces').hidden = !watching();
  if (!(m === 'tactical' && stays)) fight = null, home = null;
  own = cine || ['operation', 'encounter', 'overhead', 'tactical'].includes(m);
  if (m === 'street') {
    const high = eye.y - ground(eye.x, eye.z), e = !town && map.edges.reduce((best, e) => { const f = e => Math.hypot((e.x1 + e.x2) / 2 - eye.x, (e.y1 + e.y2) / 2 - eye.z); return e.kind !== 'water' && f(e) < f(best) ? e : best; });
    if (high > 4 || was === 'foot') { const [cx, cz] = was === 'foot' ? [eye.x, eye.z] : centreOn(eye, way), q = town ? roadside(cx, cz) : null, o = q && q.kerb + 1; if (q) { eye.set(q.x - q.uz * o, 0, q.z + q.ux * o); const s = Math.sign(way.x * q.ux + way.z * q.uz) || 1; way.set(q.ux * s, 0, q.uz * s); } else eye.set((e.x1 + e.x2) / 2, 0, (e.y1 + e.y2) / 2 + ROAD[e.kind] / 2 + 1); }
  }
  if (RIGS.has(m)) {
    const goes = m === 'tactical' && rig.set.track && (stays || !!ops || !!replay || !!pinned); rig.take(m, eye, way); rig.tracking = goes; rig.behind = m === 'follow';
    if (goes) { const t = target(); rig.turned = rig.zoomed = false; rig.want.dist = rig.dist = t ? 38 : 160; if (t) { Object.assign(rig.at, { x: t.x, y: t.y, z: t.z }); fit(t); rig.dist = rig.want.dist; aside(t, true); } rig.place(); } // over the trees as long as there is nothing to see
  }
  press(); next(0);
  if (m === 'follow') { const t = target(); if (t) { Object.assign(rig.at, { x: t.x, y: t.y, z: t.z }); rig.place(); } } // at once, since the next report is about the place that is looked at
}
/** Turns the Tactical camera to a side from which no tree, wall or house stands before the place, until the player turns it. */
let sided = 0;
function aside(t, now) {
  if (rig.turned || !town || !now && performance.now() - sided < 2500) return; sided = performance.now();
  const one = mode === 'follow', w = rig.want, flat = one ? w.dist * Math.cos(w.pitch) : rig.dist * Math.cos(rig.pitch), rise = one ? w.dist * -Math.sin(w.pitch) + 1.2 : rig.dist * -Math.sin(rig.pitch) * Math.min(1, 28 / flat), up = t.y - (one ? 1.2 : 0.8);
  const v = lookout(t.x, up, t.z, w.yaw + Math.PI, Math.min(28, flat), rise), dx = t.x - v.x, dz = t.z - v.z; if (Math.hypot(dx, dz) < (one ? 1.5 : 3)) return; // none is free
  if (one) { w.pitch = Math.atan2(t.y - v.y, Math.hypot(dx, dz)); w.dist = Math.hypot(dx, v.y - t.y, dz); }
  const d = Math.atan2(dz, dx) - rig.want.yaw; rig.want.yaw += Math.atan2(Math.sin(d), Math.cos(d)); if (now) rig.yaw = rig.want.yaw;
}
/** As far away as it takes to have everybody in the picture who takes part, until the player zooms. */
function fit(t) { if (rig.zoomed || t.wide === undefined) return; const d = Math.min(95, Math.max(38, t.wide * 1.7 + 8)); if (Math.abs(d / rig.want.dist - 1) > 0.15) rig.want.dist = d; }
const centreOn = (eye, way) => { const t = way.y < -0.05 ? Math.min(600, Math.max(0, eye.y - ground(eye.x, eye.z)) / -way.y) : 0; return [eye.x + way.x * t, eye.z + way.z * t]; };
/** The pictures of the Cinematic camera: a dangerous encounter first, then whoever works at an incident, then somebody on the way there, then the city. */
let shot = 0;
function direct() {
  shot = performance.now(); if (replay || E?.encounters?.length && (!ops || ops.own(E.encounters).length)) return 'encounter'; if (ops) return 'operation';
  if (places().length && !(mode === 'scene' && cine)) return 'scene'; if (S.incidents.some(i => i.units > 0 && S.units.some(u => u.status === 'on_scene' && Math.hypot(u.x - i.x, u.y - i.y) < 60)) && !(mode === 'incident' && cine)) return 'incident';
  if ([...actors.values()].some(a => !a.person && a.p?.siren) && !(mode === 'vehicle' && cine)) return 'vehicle'; return 'aerial';
}
function film() { if (!cine || replay || ops || performance.now() - shot < (mode === 'encounter' ? 9000 : 16000)) return; if (mode === 'encounter' && (E.encounters || []).some(e => e.id === fight?.id)) return; const turn = pick, m = direct(); if (m === mode) return; mode = m; fight = null; home = null; following = null; pick = turn; $('history').hidden = $('forces').hidden = !watching(); press(); next(0); }

/** What the player's camera looks at when it is attached: { x, y, z } or null. */
function target() {
  if (mode === 'follow') return above(spectator.where(spectator.picked.first), 1.2);
  if (pinned?.item) return above(spectator.where(pinned.item), 0.8);
  if (pinned) { const i = S.incidents.find(i => i.id === pinned.incident); if (i) return { x: i.x, y: ground(i.x, i.y) + 0.8, z: i.y }; pinned = null; }
  if (fight) {
    const all = (E.encounters || []).some(e => e.id === fight.id) ? [...actors].filter(([k, a]) => a.person && a.p && (k === 'p:' + fight.officer || k === 'p:' + fight.person || a.p.drawn || a.p.holds === 'sidearm') && Math.hypot(a.x - fight.x, a.z - fight.y) < 45).map(([, a]) => a) : [];
    const mid = (v, o) => (Math.min(o, ...v) + Math.max(o, ...v)) / 2, x = mid(all.map(a => a.x), fight.x), z = mid(all.map(a => a.z), fight.y); return { x, y: underfoot(x, z) + 0.8, z, wide: Math.max(0, ...all.map(a => Math.hypot(a.x - x, a.z - z))) };
  }
  const o = ops?.now || ops?.campaign?.operations.at(-1); if (!o) return null; const door = o.building >= 0 && map.buildings[o.building], x = door ? door.door_x ?? o.x : o.x, z = door ? door.door_y ?? o.y : o.y; return { x, y: ground(x, z) + 0.8, z };
}
const above = (w, y) => w && { ...w, y: w.y + y };
/** Back to what was chosen, or else to the encounter or the operation that goes on. */
function goBack() {
  if (mode === 'foot') return; const item = spectator.picked.first; pinned = item ? { item } : chosen;
  if (!pinned && !fight && !ops && !E?.encounters?.length) { const i = incidents()[0]; if (!i) { hud.say('Nothing is chosen, and there is no incident'); return; } pinned = chosen = { incident: i.id }; $('target').textContent = words(i.type); }
  if (mode === 'follow' && item) { depart(); return; } if (mode !== 'tactical' && mode !== 'strategic' || within()) setMode('tactical'); else depart();
  if (!fight && !pinned) chooseFight(); const t = target(); if (!t) { hud.say('Nothing is chosen, and no incident is being followed'); pass = null; return; }
  Object.assign(rig.at, { x: t.x, y: t.y, z: t.z }); rig.tracking = rig.set.track || !!item; if (mode === 'tactical') { rig.want.dist = Math.min(rig.want.dist, 60); rig.turned = rig.zoomed = false; fit(t); aside(t, true); } rig.place(); $('mission').dataset.for = '';
}
function followNow() { if (!spectator.picked.first) nearestOne(0); setMode('follow'); }
/** Somebody to follow when nobody was chosen: whoever is on duty near the middle of the picture comes first. */
function nearestOne(step) {
  const [cx, cz] = centreOfView(), all = [...latest()].filter(([, p]) => p.person || p.moving).sort(([, a], [, b]) => (step ? 0 : (b.unit !== undefined) - (a.unit !== undefined)) || (step ? 0 : Math.hypot(a.x - cx, a.z - cz) - Math.hypot(b.x - cx, b.z - cz))), i = all.findIndex(([k]) => spectator.picked.has(k)), one = all[step ? (i + 1) % all.length : 0];
  if (one) spectator.picked.choose(spectator.item(...one)); else { const u = S.units.find(u => u.status !== 'station'); if (u) spectator.picked.choose({ key: 'u:' + u.id, unit: u.id }); } spectator.told = null; spectator.tell(true); if (step) depart();
}
const latest = () => snaps.at(-1)?.m || new Map();
/** The nearest point of a road that people walk along: place, direction of travel and the distances to its kerb and its lane. */
function roadside(x, z) {
  let best = null;
  for (const e of map.edges) {
    if (['water', 'tunnel', 'highway', 'bridge'].includes(e.kind)) continue;
    if (!e.course) { const dx = e.x2 - e.x1, dz = e.y2 - e.y1, l = Math.hypot(dx, dz), q = { x: (e.x1 + e.x2) / 2, z: (e.y1 + e.y2) / 2, up: 0, ux: dx / l, uz: dz / l, kerb: ROAD[e.kind] / 2, lane: ROAD[e.kind] / 4 }, d = Math.hypot(q.x - x, q.z - z); if (!best || d < best.d) best = { ...q, d }; continue; }
    const p = points(e);
    for (let i = 1; i < p.length; i++) { const [a, b] = [p[i - 1], p[i]], l = Math.hypot(b[0] - a[0], b[1] - a[1]); if (l < 0.5) continue; const t = Math.max(0, Math.min(1, ((x - a[0]) * (b[0] - a[0]) + (z - a[1]) * (b[1] - a[1])) / l / l)), q = a.map((v, k) => v + (b[k] - v) * t), d = Math.hypot(q[0] - x, q[1] - z); if (!best || d < best.d) best = { d, x: q[0], z: q[1], up: q[2], ux: (b[0] - a[0]) / l, uz: (b[1] - a[1]) / l, kerb: q[5], lane: q[3] }; }
  }
  return best;
}
// --- on foot --------------------------------------------------------------------------------------------------------------------------
let walk = null, entering = 0;
/** Start beside the street nearest to the camera. The city must run in real time or slower, or its people would outrun their bodies. */
async function enter() {
  const turn = ++entering, q = roadside(camera.position.x, camera.position.z), { ux, uz } = q, side = o => ({ x: q.x - uz * o, z: q.z + ux * o }), w = q.kerb;
  if (speed > 1) await post('/api/speed', { speed: 1 });
  $('target').textContent = 'Loading';
  try {
    const { CityWalk } = await import('./physical/city.js'), extra = map.props.filter(p => map.prop_slots[p[1]] === 'street_light').map(([, , x, y]) => ({ look: 'metal', x, y: 2, z: y, hx: 0.12, hy: 2, hz: 0.12 }));
    const avatar = $('avatar').value;
    await model(avatar, Q.near); // selected character must have a real model, not a stand-in
    if (turn !== entering || mode !== 'foot') return;
    const made = await CityWalk.create({ avatar, scene, camera, canvas: $('view'), map, load: model, actors: () => actors, detail: Q.near, extra, ground: town ? ground : null, solids: town ? (...a) => town.solids(...a) : null, start: { ...side(w + 2.2), up: q.up, road: side(w - 1.2), along: Math.atan2(-uz, ux) }, report: async (type, a, b, x) => { const r = await post('/api/command', { type, a, b, x }); poll(); return r.ok && !(await r.json().catch(() => ({}))).error; } });
    if (turn !== entering || mode !== 'foot') { made.free(); return; }
    walk = made;
    $('target').textContent = $('avatar').selectedOptions[0].textContent;
  } catch (e) { if (turn === entering) { setMode('street'); $('target').textContent = 'The physical layer could not be loaded: ' + e.message; } }
}
function leave() { entering++; walk?.free(); walk = null; }
/** Officers and commanders are followed by person: in the car, on foot at a scene, or at the station they work from. */
let person = null, personAt = 0;
async function track(id) {
  if (id >= 0) person = { id };
  const d = person && await get('/api/detail?kind=member&id=' + person.id).catch(() => null);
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
const MEETS = { talk: 'talking with somebody', listen: 'taking a statement', treat: 'giving first aid', drag: 'pulling somebody out of the line of fire', escort: 'leading somebody away', shove: 'struggling with somebody', work: 'handcuffing somebody', carry: 'carrying a patient', approach: 'closing in', defend: 'facing a threat', cover: 'in cover', overwatch: 'covering a colleague', shelter: 'sheltering', lead: 'leading a team', column: 'moving with a team' };
const TASKS = { ...MEETS, survey: 'looking around', examine: 'examining the scene', record: 'writing a report', radio: 'on the radio', direct: 'directing traffic', place: 'closing off the scene', operate: 'operating a drone or a robot', hose: 'fighting the fire', guard: 'keeping watch', ready: 'on guard' };
/** In words, what the officers near the camera are doing. */
function nearby() {
  const count = new Map(), at = camera.position;
  for (const a of actors.values()) if (a.person && a.p?.officer && TASKS[a.p.doing] && Math.hypot(a.x - at.x, a.z - at.z) < 70) count.set(a.p.doing, (count.get(a.p.doing) || 0) + 1);
  return [...count].sort(([a], [b]) => (b in MEETS) - (a in MEETS)).map(([k, n]) => `${n} on duty ${TASKS[k]}`).join(', ');
}
// --- inside ---------------------------------------------------------------------------------------------------------------------------
const indoor = new InteriorView({ bodies: solids => new Bodies({ model, solids, cars: () => [], limit: () => speed > 8 ? 0 : Q.falls ?? 0 }), undress, drop, speed: SPEED,
  feet: (a, p, dt, ground) => { a.carried = keep(a, TRUNK); carry(a, dt); return () => { a.planted = keep(a, LEGS); plant(a, dt, ground); }; },
  figure, detail: (a, away) => { detail(a, away); if (a.near?.shown) express(a, a.p, performance.now() / 1000); }, modelOf, play: (a, name) => play(a, basis(a, a.once?.why === 'reload' ? 'ready' : name)), pose: (a, p, dt) => { hold(a, p); limbs(a, p); hurting(a, p); if (p.officer && !(a.once && a.once.clip !== 'aim')) crouch(a, p, dt); else a.low5 = null, a.sunk = 0; recoil(a, dt * (speed ? 1 : 0)); const way = grip(a, p, dt * (speed ? 1 : 0), a.once?.clip, ducks(p)); into(a, [a.playing, p.doing, a.inHand, way].join(), dt, p.doing); arrive(a, dt); }, dress: (a, p) => { const o = p.unit !== undefined && gear.crew(p.unit).find(o => o.id === p.id); if (o) gear.dress(a, o, a.id); }, onWords: () => history(), sound: (...v) => gear.sound(...v) });
let home = null; // the building in which the encounter goes on that the camera follows
let nearest = null, house = -1;
/** Stations and other public buildings come first, the nearest of them at the top. Homes can be asked for by number only. */
const PUBLIC = ['police_station', 'police_headquarters', 'government_building', 'intelligence_headquarters', 'operations_centre', 'marine_facility', 'prison', 'hospital', 'fire_station'];
function enterable() { const [x, z] = nearest || [0, 0], far = b => Math.hypot(b.x - x, b.y - z); return map.buildings.filter(b => PUBLIC.includes(b.kind)).sort((a, b) => (/police/.test(b.kind) - /police/.test(a.kind)) || far(a) - far(b)); }
async function visit(id) {
  house = id;
  const d = await get('/api/interior?id=' + id).catch(() => null);
  if (!d || d.error || id !== house || (mode !== 'inside' && home !== id)) return;
  const fresh = indoor.data?.building !== d.building; indoor.receive(d);
  if (fresh || $('floor').options.length !== d.floors) $('floor').replaceChildren(...Array.from({ length: d.floors }, (_, i) => new Option(i ? `Floor ${i}` : 'Ground floor', i)));
  $('floor').value = String(indoor.floor); $('target').textContent = d.name || words(d.kind);
}
const words = k => { const t = k.replaceAll('_', ' '); return t[0].toUpperCase() + t.slice(1); };
$('floor').onchange = e => { indoor.set(+e.target.value, indoor.view); e.target.blur(); };
$('inview').onchange = e => { indoor.set(indoor.floor, e.target.value); e.target.blur(); };
/** Scenes and searches, those with work going on first. They last longer than the incident itself. */
const places = () => [...(S.scenes || []).filter(s => s.stage !== 'over'), ...(S.searches || []).filter(s => s.stage === 'active')];
const told2 = i => i.services ? `${words(i.kind)} scene at ${i.street}, ${i.stage}: ${i.services.map(s => S.agencies[s.agency].short).filter((n, k, l) => l.indexOf(n) === k).join(', ') || 'nobody there yet'}${i.recorded ? `, ${i.recorded} findings recorded` : ''}${i.closed ? ', road closed' : ''}` : `Search for a missing ${i.kind}: ${i.searched} of ${i.streets} streets, ${i.clues.length} ${i.clues.length === 1 ? 'report' : 'reports'}`;
const incidents = () => [...S.incidents].sort((a, b) => b.units - a.units || b.severity - a.severity);
function next(step = 1) {
  if (mode === 'inside') { if (step && indoor.view !== 'overview' && indoor.data) { indoor.next(); return; } pick += step; const all = enterable(); visit(all[pick % all.length].id); return; }
  pick += step; let text = '';
  if (mode === 'strategic') { if (step) { const d = map.districts[pick % map.districts.length]; depart(); rig.at = { x: d.x + d.w / 2, y: ground(d.x + d.w / 2, d.y + d.h / 2), z: d.y + d.h / 2 }; rig.place(); text = d.name; } $('target').textContent = text; return; }
  if (mode === 'follow') { if (step || !spectator.picked.first) nearestOne(step); following = spectator.picked.first?.key ?? null; if (!step) { rig.turned = rig.zoomed = false; if (spectator.picked.first?.person) { rig.want.dist = Math.min(rig.want.dist, 6); rig.want.pitch = -0.4; } } $('target').textContent = spectator.picked.first ? '' : 'Nobody is there to follow'; return; }
  if (mode === 'free' || mode === 'street') { $('target').textContent = ''; return; }
  if (mode === 'tactical' && !rig.tracking && !step) { $('target').textContent = ''; return; }
  if (mode === 'tactical' && step) { if (!(E.encounters || []).length && S.incidents.length) { const i = incidents()[(pick - 1) % S.incidents.length]; chosen = { incident: i.id }; spectator.clear(); goBack(); $('target').textContent = words(i.type); return; } depart(); pinned = null; rig.tracking = rig.set.track; }
  if (watching()) { // another one, the gravest first
    const all = E.encounters || [], i = all.findIndex(e => e.id === fight?.id);
    if (step && all.length) { fight = { ...all[(i + 1) % all.length] }; history(); }
    chooseFight(); return;
  }
  if (mode === 'officer' || mode === 'commander') { nextPerson(); return; }
  if (mode === 'incident') { const i = incidents()[pick % (S.incidents.length || 1)]; followed = i ? i.id : null; text = i ? `${i.type}, ${S.agencies[i.lead].short} leads` : 'No incident is open'; }
  if (mode === 'scene') { const all = places(), i = all[pick % (all.length || 1)]; followed = i ? i.incident : null; text = i ? told2(i) : 'No scene is controlled and nobody is being looked for'; }
  if (mode === 'vehicle' || mode === 'person') {
    const all = [...actors].filter(([, a]) => mode === 'person' ? a.person : !a.person && a.p?.moving).sort(([, x], [, y]) => (mode === 'vehicle' ? +(y.p?.unit !== undefined) - +(x.p?.unit !== undefined) : 0) || (y.v || 0) - (x.v || 0));
    if (all.length) { const [k, a] = all[pick % all.length]; following = k; text = a.p?.callsign || a.id.replaceAll('_', ' '); if (a.person) { text = a.p?.officer ? 'Officer on foot' : 'Resident on foot'; const kind = a.p.officer ? 'member' : 'civilian', id = a.p.id; get(`/api/detail?kind=${kind}&id=${id}`).then(d => { if (following === k && d.name) $('target').textContent = kind === 'member' ? d.name : `${d.name}, ${d.age}${d.destination ? ', to ' + d.destination : ''}`; }).catch(() => {}); } } else text = mode === 'person' ? 'Nobody is out walking right now' : 'No vehicle is moving right now';
  }
  if (mode === 'aerial') text = aerialDistrict().name;
  if (mode === 'headquarters') { const a = S.agencies[pick % S.agencies.length]; text = a.name; }
  if (mode === 'worksite') { const d = sites()[pick % sites().length]; text = d ? `${d.label}, ${map.stages[d.stage].replaceAll('_', ' ')}` : 'Nothing is damaged'; }
  $('target').textContent = text;
}
const sites = () => [...S.damages].sort((a, b) => b.props.length - a.props.length || b.severity - a.severity);
$('next').onclick = () => next();
const look = (x, y, z) => { camera.lookAt(x, y, z); };
const look3 = (x, z, angle, r, up = ground(x, z)) => { const px = x + Math.cos(angle) * r, pz = z + Math.sin(angle) * r; camera.position.set(px, Math.max(up, town ? ground(px, pz, up + 6) : 0) + r * 0.3 - pitch * 6, pz); look(x, up + 2.5, z); };
/** An angle near `angle` from which (x, z) can be seen at distance r without standing in a building or looking through one. */
function openAngle(x, z, angle, r, except, margin = 0.8, from = 0.4) {
  // How far (px, pz) lies outside the walls of a building, which may stand askew.
  const inside = (b, px, pz, m) => { const c = Math.cos(b.h || 0), s = Math.sin(b.h || 0), dx = px - b.x, dz = pz - b.y; return Math.abs(dx * c + dz * s) < b.w / 2 + m && Math.abs(dz * c - dx * s) < b.d / 2 + m; };
  const near = map.buildings.filter(b => b !== except && Math.hypot(b.x - x, b.y - z) < Math.hypot(b.w, b.d) / 2 + r + 2);
  const blocked = s => { for (let t = from; t <= 1.05; t += 0.1) { const px = x + Math.cos(s) * r * t, pz = z + Math.sin(s) * r * t; if (near.some(b => inside(b, px, pz, margin))) return true; } return false; };
  for (let i = 0; i < 16; i++) { const s = angle + (i % 2 ? 1 : -1) * Math.ceil(i / 2) * Math.PI / 8; if (!blocked(s)) return s; }
  return null;
}
/** Whether a vehicle stands between two points, or around the second one. */
function throughVehicle(cars, a, b, only) {
  return cars.some(({ x, z, floor, yaw, p }) => {
    const big = HEAVY.has(p?.vehicle), half = big ? 4 : 2.7, tall = floor + (big ? 3.2 : 1.8), c = Math.cos(yaw), k = Math.sin(yaw);
    for (let t = only ? 1 : 0.06; t < 1.001; t += 0.047) {
      const px = a.x + (b.x - a.x) * t - x, pz = a.z + (b.z - a.z) * t - z;
      if (a.y + (b.y - a.y) * t < tall && Math.abs(px * c - pz * k) < half && Math.abs(px * k + pz * c) < 1.5) return true;
    }
    return false;
  });
}
/** Where to stand for a view of (x, z): not in or behind a building, a vehicle, a wall or a tree, near the angle and distance that were wished for. */
let woods = { x: 0, z: 0, until: 0, trees: [], walls: [] };
function lookout(x, up, z, angle, r, high) {
  if (town && !(Math.hypot(woods.x - x, woods.z - z) < 6 && woods.until > performance.now())) woods = { x, z, until: performance.now() + 4000, trees: town.treesNear(x, z, 30), walls: town.wallsNear(x, z, 30) };
  const head = new T.Vector3(x, up + 1.4, z), near = new T.Vector3(), cars = [...actors.values()].filter(a => !a.person && a.x !== undefined && Math.hypot(a.x - x, a.z - z) < r + 5);
  // First with nothing in between, then at least outside the buildings and the crowns.
  for (const strict of [true, false]) for (const [far, tall] of [[1, 1], [0.8, 0.7], [0.6, 0.5], [0.45, 0.35]]) {
    for (let i = 0; i < 14; i++) {
      const wish = angle + (i % 2 ? 1 : -1) * Math.ceil(i / 2) * Math.PI / 7, d = r * far;
      if (openAngle(x, z, wish, d, undefined, 2.2) !== wish) continue; // shop fronts and porches reach out of the plan of a house
      const v = new T.Vector3(x + Math.cos(wish) * d, up + Math.max(1.7, high * tall), z + Math.sin(wish) * d);
      if (!town) return v;
      near.lerpVectors(head, v, 0.25); // whoever leans on a wall is not hidden by it
      if (!throughVehicle(cars, head, v, !strict) && !throughTree(woods.trees, v, strict ? near : v) && !throughWall(woods.walls, v, strict ? near : v)) return v;
    }
  }
  return new T.Vector3(x + 0.5, up + 2.6, z + 0.5);
}
/** Goes there smoothly; when a building is in between, at once. */
function travel(want, share, far) {
  const at = camera.position, dx = want.x - at.x, dz = want.z - at.z, d = Math.hypot(dx, dz);
  if (d > far || want.y - at.y > 12 || d > 0.5 && openAngle(at.x, at.z, Math.atan2(dz, dx), d, undefined, 0.8, 0) !== Math.atan2(dz, dx)) { at.copy(want); return true; }
  at.lerp(want, share);
  if (woods.trees.length && throughTree(woods.trees, at, at)) { at.copy(want); return true; } // not through the leaves
  return false;
}
/** The height of the street there: what the nearest figure stands on, because the highest surface can be a bridge or a roof. */
function underfoot(x, z) {
  let best = 60, up = null;
  for (const a of actors.values()) if (a.person && a.floor !== undefined) { const d = Math.hypot(a.x - x, a.z - z); if (d < best) best = d, up = a.floor; }
  return up === null ? ground(x, z) : town ? ground(x, z, up + 1) : up;
}
/** Whether a tree stands between two points: its trunk, or its crown above the lowest branches. */
function throughTree(trees, a, b) {
  for (let t = 0; t <= 1.001; t += 0.08) {
    const x = a.x + (b.x - a.x) * t, y = a.y + (b.y - a.y) * t, z = a.z + (b.z - a.z) * t;
    if (trees.some(([tx, foot, tz, wide, high]) => { const d = Math.hypot(x - tx, z - tz), up = y - foot; return up < high && d < (up > high * 0.15 ? 0.85 * wide : 0.35); })) return true;
  }
  return false;
}
/** Whether a wall does. */
function throughWall(walls, a, b) {
  for (let t = 0; t <= 1.001; t += 0.04) for (const [into, lo, hi] of walls) { at3.lerpVectors(a, b, t).applyMatrix4(into); if (at3.x > lo[0] - 0.2 && at3.x < hi[0] + 0.2 && at3.z > lo[2] - 0.2 && at3.z < hi[2] + 0.2 && at3.y < hi[1] && at3.y > lo[1] - 1) return true; }
  return false;
}
const at3 = new T.Vector3();
/** The incident camera shows the encounter itself while there is one at that incident, and otherwise those who work there. */
function burning() {
  if (mode !== 'incident') return false;
  const i = S.incidents.find(i => i.id === followed), e = i && (E.encounters || []).find(e => e.building === undefined && Math.hypot(e.x - i.x, e.y - i.y) < 60);
  if (!e) { if (fight) fight = null; return false; }
  if (fight?.id === e.id) Object.assign(fight, e); else fight = { ...e };
  return true;
}
const held = (...k) => +k.some(c => keys.has(c));
const wishes = () => ({ ahead: held('KeyW', 'ArrowUp') - held('KeyS', 'ArrowDown'), right: held('KeyD', 'ArrowRight') - held('KeyA', 'ArrowLeft'), up: rig.orbits ? 0 : held('KeyE') - held('KeyQ'), turn: rig.orbits ? held('KeyE') - held('KeyQ') : 0, fast: keys.has('ShiftLeft') || keys.has('ShiftRight'), slow: keys.has('AltLeft') });
function steer(dt) {
  if (mode === 'foot') { walk?.update(dt); return; }
  if (RIGS.has(mode) && !within()) { const t = target(), w = wishes(); if (w.turn) rig.turned = true; if (mode === 'tactical' && rig.tracking && t && (fight || pinned?.incident !== undefined)) { fit(t); aside(t); } if (mode === 'follow' && t?.person && t.yaw === undefined && !rig.zoomed) aside(t); rig.step(dt, w, t); camera.position.copy(rig.eye); const g = rig.goal; look(g.x, g.y, g.z); return; }
  if (mode === 'inside') { indoor.steer(camera, yaw, pitch); return; }
  if (mode === 'aerial') {
    if (!dragging) spin += dt * 0.02;
    const d = aerialDistrict(), x = d.x + d.w / 2, z = d.y + d.h / 2, r = Math.min(town ? 700 : 1e9, Math.max(d.w, d.h) * 0.62), up = ground(x, z);
    camera.position.set(x + Math.cos(yaw + spin) * r, up + r * 0.42 * (1 - pitch), z + Math.sin(yaw + spin) * r); look(x, up, z);
  } else if (mode === 'headquarters' || (mode === 'operation' && !ops?.now && !ops?.campaign?.operations.length)) { // nothing has happened yet
    const id = S.agencies[pick % S.agencies.length].id, b = map.buildings.filter(b => b.agency === id).sort((p, q) => /headquarters/.test(q.kind) - /headquarters/.test(p.kind))[0];
    if (b) { const f = town ? [b.door_x - b.x, b.door_y - b.y] : nearestRoad(b.x, b.y), wish = Math.atan2(f[1], f[0]) + 0.5 + (yaw - 0.6), r = Math.max(b.w, b.d) * 1.55, up = b.z || 0, free = town ? openAngle(b.x, b.y, wish, r, b) : wish, s = free ?? wish; camera.position.set(b.x + Math.cos(s) * r, up + (free === null ? r * 1.6 : 17) - pitch * 12, b.y + Math.sin(s) * r); look(b.x, up + 9, b.y); }
  } else if (mode === 'worksite') {
    const d = sites()[pick % (sites().length || 1)], seen = d && destruction.sites.get(d.id)?.data, front = seen && d.kind === 'building' && Destruction.front(seen), c = seen?.cells[0];
    if (d) { const b = d.kind === 'building', f = front ? [front.nx, front.nz] : b && !town ? nearestRoad(d.x, d.y) : [0, 1], s = Math.atan2(f[1], f[0]) + 0.55 + (yaw - 0.6), r = b ? 26 : d.kind === 'prop' ? 8 : 15; look3(front ? front.x + f[0] * 4 : c && c[6] ? c[6] : seen ? seen.x : d.x, front ? front.y + f[1] * 4 : c && c[7] ? c[7] : seen ? seen.y : d.y, s, r, seen?.z); }
  } else if (mode === 'overhead' || mode === 'tactical') { // from above, as wide as those who take part have spread
    if (home !== null && indoor.data?.building === home) { indoor.frameAll(camera, [fight.officer, fight.person], yaw, pitch, dt, true); return; }
    if (!fight) return;
    const on = (E.encounters || []).some(e => e.id === fight.id), all = on ? [...actors].filter(([k, a]) => a.person && a.p && (k === 'p:' + fight.officer || k === 'p:' + fight.person || a.p.drawn || a.p.holds === 'sidearm') && Math.hypot(a.x - fight.x, a.z - fight.y) < 24).map(([, a]) => a) : [];
    const xs = [fight.x, ...all.map(a => a.x)], zs = [fight.y, ...all.map(a => a.z)], mid = v => (Math.min(...v) + Math.max(...v)) / 2, x = mid(xs), z = mid(zs), up = underfoot(x, z);
    const wide = Math.max(6, Math.min(15, Math.max(Math.max(...xs) - Math.min(...xs), Math.max(...zs) - Math.min(...zs)) / 2 + 3)), r = wide * 1.75, s = yaw + 0.3, want = fight.id <= BATTLE ? lookout(x, up, z, s, r * 0.8, r * 0.7) : new T.Vector3(x + Math.cos(s) * r * 0.42, up + r, z + Math.sin(s) * r * 0.42), aimAt = new T.Vector3(x, up + 0.8, z);
    fight.at ||= aimAt.clone();
    if (fight.id <= BATTLE ? travel(want, Math.min(1, dt * 1.6), 60) : camera.position.distanceTo(want) > 90 && camera.position.copy(want)) fight.at.copy(aimAt); else { if (fight.id > BATTLE) camera.position.lerp(want, Math.min(1, dt * 1.6)); fight.at.lerp(aimAt, Math.min(1, dt * 1.6)); }
    look(fight.at.x, fight.at.y, fight.at.z);
  } else if (mode === 'operation') { // the place, or the first crew that comes near it
    const m = ops?.now || ops?.campaign?.operations.at(-1), door = m?.building >= 0 && map.buildings[m.building]; if (!m) return;
    const o = door ? { ...m, x: door.door_x ?? m.x, y: door.door_y ?? m.y } : m; // a house is watched at its door
    const all = [...actors.values()].filter(a => a.p && Math.hypot(a.x - o.x, a.z - o.y) < 160), near = a => Math.hypot(a.x - o.x, a.z - o.y);
    const working = all.filter(a => a.person && a.p.officer && near(a) < 45), coming = all.filter(a => !a.person && a.p.siren && near(a) > 25).sort((a, b) => near(a) - near(b))[0];
    const focus = !working.length && coming && o.stage === 'approach' && Math.floor(performance.now() / 9000) % 2 ? coming : null;
    const x = focus ? focus.x : working.length ? (working.reduce((t, a) => t + a.x, o.x) / (working.length + 1)) : o.x, z = focus ? focus.z : working.length ? (working.reduce((t, a) => t + a.z, o.y) / (working.length + 1)) : o.y;
    const r = focus ? 15 : working.length ? 14 + working.reduce((t, a) => Math.max(t, Math.hypot(a.x - x, a.z - z)), 0) * 0.5 : 24, up = ground(x, z);
    if (scenic?.of !== 'o' + o.id + (focus ? 'c' : '')) { const q = roadside(o.x, o.y); scenic = { of: 'o' + o.id + (focus ? 'c' : ''), side: Math.atan2(q.z - o.y, q.x - o.x) || 0 }; }
    scenic.side += dt * 0.03;
    travel(lookout(x, up, z, scenic.side + yaw - 0.6, r, r * 0.38 - pitch * 5 - 2.5), Math.min(1, dt * 1.2), 60); // from below the street, before it was loaded, at once
    look(x, up + 1.2, z);
  } else if (mode === 'encounter' || burning()) {
    if (home !== null && indoor.data?.building === home) { indoor.frameAll(camera, [fight.officer, fight.person], yaw, pitch, dt, false); return; }
    if (!fight || !(E.encounters || []).some(e => e.id === fight.id)) return; // the place stays in view when it is over
    if (fight.id <= BATTLE) { // many against many: beside those who move or shoot, looking to where the others are
      const f = fight.focus = focusOf([...actors.values()].filter(a => takesPart(a.p) && Math.hypot(a.x - fight.x, a.z - fight.y) < 130).map(a => ({ id: a.p.id * 4 + (a.p.officer ? 2 : 1), x: a.x, z: a.z, side: a.p.side, act: a.p.act })), fight.focus, performance.now());
      if (!f) { // the people of a fight elsewhere are only fetched once the camera is there
        const there = ground(fight.x, fight.y);
        if (Math.hypot(camera.position.x - fight.x, camera.position.z - fight.y) > 60) { camera.position.copy(lookout(fight.x, there, fight.y, yaw - 0.05, 13, 5)); look(fight.x, there + 1.1, fight.y); }
        return;
      }
      const away = f.foe ? Math.hypot(f.foe.x - f.who.x, f.foe.z - f.who.z) : 0, back = f.foe ? Math.atan2(f.who.z - f.foe.z, f.who.x - f.foe.x) : fight.back || 0; fight.back = back;
      if ((E.moments || []).some(m => (m.kind === 'attack' || m.kind === 'force') && E.now - m.t < 12)) fight.loud = E.now;
      fight.loud ??= E.now;
      fight.calm = (fight.calm || 0) + ((E.now - fight.loud > 8 ? 1 : 0) - (fight.calm || 0)) * Math.min(1, dt); // while nobody shoots: farther away and higher, to see where everybody is
      const r = (Math.min(13, 6.5 + away * 0.12) + 8 * fight.calm) * (fight.near || 1), up = underfoot(f.who.x, f.who.z), ahead = Math.min(0.4, 3.5 / Math.max(3.5, away));
      const want = lookout(f.who.x, up, f.who.z, back + 0.55 + (yaw - 0.6), r, 2 + 6 * fight.calm - pitch * 2);
      const aimAt = new T.Vector3(f.who.x + ((f.foe?.x ?? f.who.x) - f.who.x) * ahead, up + 1.1, f.who.z + ((f.foe?.z ?? f.who.z) - f.who.z) * ahead);
      fight.at ||= aimAt.clone();
      if (travel(want, Math.min(1, dt * 1.7), 45)) fight.at.copy(aimAt); else fight.at.lerp(aimAt, Math.min(1, dt * 2.2));
      const floor = underfoot(camera.position.x, camera.position.z) + 1.2; if (camera.position.y < floor) camera.position.y = floor;
      look(fight.at.x, fight.at.y, fight.at.z); return;
    }
    const groups = fight.fighters !== undefined, place = new T.Vector3(fight.x, underfoot(fight.x, fight.y), fight.y), who = actors.get('p:' + fight.person)?.object.position;
    const one = groups ? place : who || place; // two groups: the place where they met, and one of them who is still near
    const o = groups ? (who && who.distanceTo(place) < 30 ? who : place) : actors.get('p:' + fight.officer)?.object.position || one, apart = Math.min(40, Math.hypot(one.x - o.x, one.z - o.z));
    const mx = (one.x + o.x) / 2, mz = (one.z + o.z) / 2, r = ((groups ? 8 : 4.5) + apart * 0.75) * (fight.near || 1);
    // Stay on one side until a wall, a vehicle or a tree comes between.
    if (town && !(Math.hypot(fight.wood?.x - mx, fight.wood?.z - mz) < 6 && fight.wood.until > performance.now())) fight.wood = { x: mx, z: mz, until: performance.now() + 3000, trees: town.treesNear(mx, mz, 30), walls: town.wallsNear(mx, mz, 30) };
    const foot = Math.max(one.y, o.y), centre = new T.Vector3(mx, one.y + 1.0, mz), chest = new T.Vector3(one.x, one.y + 1.2, one.z), leaves = (s, far) => {
      if (!fight.wood) return false;
      const from = new T.Vector3(mx + Math.cos(s) * far, foot + 2 + apart * 0.12, mz + Math.sin(s) * far);
      return fight.wood.trees.length > 0 && throughTree(fight.wood.trees, from, centre) || fight.wood.walls.length > 0 && (throughWall(fight.wood.walls, from, centre) || throughWall(fight.wood.walls, from, chest));
    };
    if (!groups && apart > 13 && fight.wood) { // far apart: from beside the officers, past them to the person
      const back = Math.atan2(o.z - one.z, o.x - one.x), spot = aside => new T.Vector3(o.x + 3.6 * Math.cos(back) - aside * Math.sin(back), o.y + 2.5 - pitch * 2, o.z + 3.6 * Math.sin(back) + aside * Math.cos(back)), head = new T.Vector3(o.x, o.y + 1.5, o.z);
      const clear = v => !throughWall(fight.wood.walls, v, head) && !throughTree(fight.wood.trees, v, head) && openAngle(o.x, o.z, Math.atan2(v.z - o.z, v.x - o.x), 5) === Math.atan2(v.z - o.z, v.x - o.x) &&
        ![...actors.values()].some(a => !a.person && Math.hypot(a.object.position.x - v.x, a.object.position.z - v.z) < (HEAVY.has(a.p?.vehicle) ? 4 : 2.8));
      const from = [fight.aside, 2.6, -2.6, 4.5, -4.5].find(k => k !== undefined && clear(spot(k)));
      if (from !== undefined) {
        fight.aside = from; const want = spot(from), at = new T.Vector3(o.x + (one.x - o.x) * 0.35, o.y + 1.1, o.z + (one.z - o.z) * 0.35);
        if (camera.position.distanceTo(want) > 60 || !fight.gaze) { camera.position.copy(want); fight.gaze = at; } else { camera.position.lerp(want, Math.min(1, dt * 1.8)); fight.gaze.lerp(at, Math.min(1, dt * 1.8)); }
        look(fight.gaze.x, fight.gaze.y, fight.gaze.z); return;
      }
    }
    fight.gaze = null;
    const cars = [...actors.values()].filter(a => !a.person && Math.hypot(a.object.position.x - mx, a.object.position.z - mz) < r + 5);
    const hidden = (s, far = r) => leaves(s, far) || cars.some(({ object: { position: c }, yaw: h, p }) => {
      const half = HEAVY.has(p?.vehicle) ? 3.8 : 2.8;
      for (let t = 0.6; t < far + 0.8; t += 0.4) { const x = mx + Math.cos(s) * t - c.x, z = mz + Math.sin(s) * t - c.z; if (Math.abs(x * Math.cos(h) - z * Math.sin(h)) < half && Math.abs(x * Math.sin(h) + z * Math.cos(h)) < 1.5) return true; }
      return false;
    });
    const part = [...actors].filter(([k, a]) => a.person && (a.p?.drawn || k === 'p:' + fight.person || k === 'p:' + fight.officer) && Math.hypot(a.x - mx, a.z - mz) < 45);
    const inView = (s, far) => part.reduce((n, [k, a]) => {
      const x = a.x - mx - Math.cos(s) * far, z = a.z - mz - Math.sin(s) * far, d = Math.hypot(x, z), ahead = -(x * Math.cos(s) + z * Math.sin(s)) / d;
      return n + (d > 2 && ahead > 0.8 ? (k === 'p:' + fight.officer || k === 'p:' + fight.person ? 3 : 1) : 0);
    }, 0);
    const wish = fight.side ?? Math.atan2(o.z - one.z, o.x - one.x) + 1.1, poor = performance.now() - (fight.chosen || 0) > 8000 && inView(wish, r) < part.length / 2;
    if (fight.side === undefined || poor || hidden(wish) || openAngle(mx, mz, wish, r) !== wish)
      search: for (const near of [1, 0.7, 0.45, 0]) { // no free side at that distance: from closer, and in the end from higher up
        if (!near) { fight.side = wish; fight.above = 3.2; fight.near = 1; break; }
        const far = r / (fight.near || 1) * near;
        let best = null, most = -1; // of the free sides the one from which most of those who take part can be seen
        for (let i = 0; i < 16; i++) { const s = wish + (i % 2 ? 1 : -1) * Math.ceil(i / 2) * Math.PI / 8, seen = inView(s, far) - i * 0.12; if (seen > most && !hidden(s, far) && openAngle(mx, mz, s, far) === s) best = s, most = seen; }
        if (best !== null) { fight.side = best; fight.above = 0; fight.near = near; fight.chosen = performance.now(); break search; }
      }
    const s = fight.side + (yaw - 0.6);
    // A crowd in between: over their heads.
    const between = [...actors].filter(([k, a]) => { if (!a.person || k === 'p:' + fight.person || k === 'p:' + fight.officer) return false; const { x, z } = a.object.position, along = (x - mx) * Math.cos(s) + (z - mz) * Math.sin(s), aside = (z - mz) * Math.cos(s) - (x - mx) * Math.sin(s); return along > 0.8 && along < r + 2 && Math.abs(aside) < 1.4; }).length;
    fight.over = (fight.over ?? Math.min(1, between / 3)) + (Math.min(1, between / 3) - (fight.over ?? 0)) * Math.min(1, dt * 0.6);
    const flat = r * (1 - 0.3 * fight.over), want = new T.Vector3(mx + Math.cos(s) * flat, foot + 2.0 + apart * 0.12 - pitch * 3 - 1.5 + (fight.above || 0) + Math.min(3, (fight.bystanders || 0) * 0.15) * (1 - fight.over) + (r * 0.9 + 1.5) * fight.over, mz + Math.sin(s) * flat);
    if (camera.position.distanceTo(want) > 60) camera.position.copy(want); else camera.position.lerp(want, Math.min(1, dt * 2.5));
    look(mx, one.y + 1.0, mz);
  } else if (mode === 'scene') {
    const i = places().find(i => i.incident === followed);
    if (!i) { if (pick || followed !== null) { followed = null; } if (places().length) next(0); return; }
    $('target').textContent = told2(i);
    // Between the place itself and those who work there, from the side of the street.
    const busy = [...actors.values()].filter(a => a.person && a.p?.officer && a.p.doing && Math.hypot(a.x - i.x, a.z - i.y) < 45), n = busy.length + 2;
    const x = busy.reduce((t, a) => t + a.x, 2 * i.x) / n, z = busy.reduce((t, a) => t + a.z, 2 * i.y) / n, wide = busy.reduce((t, a) => Math.max(t, Math.hypot(a.x - x, a.z - z)), 6);
    if (scenic?.of !== i.incident) scenic = { of: i.incident, x, z, side: null };
    scenic.x += (x - scenic.x) * Math.min(1, dt * 0.5); scenic.z += (z - scenic.z) * Math.min(1, dt * 0.5);
    const r = Math.min(30, 11 + wide * 0.8), open = s => openAngle(scenic.x, scenic.z, s, r) === s;
    if (scenic.side === null || !open(scenic.side)) { const q = roadside(i.x, i.y); scenic.side = openAngle(scenic.x, scenic.z, Math.atan2(q.z - i.y, q.x - i.x) + 0.5, r) ?? yaw; }
    const a = scenic.side + (yaw - 0.6), up = ground(scenic.x, scenic.z, i.z), want = new T.Vector3(scenic.x + Math.cos(a) * r, up + r * (open(scenic.side) ? 0.32 : 1.3) - pitch * 6 - 3, scenic.z + Math.sin(a) * r);
    if (camera.position.distanceTo(want) > 60) camera.position.copy(want); else camera.position.lerp(want, Math.min(1, dt * 1.5));
    look(scenic.x, up + 1, scenic.z);
  } else if (mode === 'incident') {
    const i = S.incidents.find(i => i.id === followed);
    if (!i) { next(0); return; }
    // Look at the people who answered, if any have arrived; otherwise at the place itself.
    const busy = [...actors.values()].filter(a => a.person && a.p?.officer && a.p.doing && Math.hypot(a.x - i.x, a.z - i.y) < 60).sort((a, b) => (b.p.doing in MEETS) - (a.p.doing in MEETS) || a.p.id - b.p.id)[0];
    if (busy) { // that one and whoever works close by
      const b = busy.object.position, team = [...actors.values()].filter(a => a.person && a.p && (a.p.officer || a.p.doing) && Math.hypot(a.x - b.x, a.z - b.z) < 9), n = team.length || 1;
      const x = team.reduce((t, a) => t + a.x, 0) / n || b.x, z = team.reduce((t, a) => t + a.z, 0) / n || b.z, r = 5.5 + team.reduce((t, a) => Math.max(t, Math.hypot(a.x - x, a.z - z)), 1);
      const o = { x, y: b.y, z }, s = openAngle(x, z, yaw + 0.5, r) ?? yaw;
      const want = new T.Vector3(o.x + Math.cos(s) * r, o.y + 1.4 + r * 0.16 - pitch * 3, o.z + Math.sin(s) * r);
      if (camera.position.distanceTo(want) > 60) camera.position.copy(want); else camera.position.lerp(want, Math.min(1, dt * 1.5));
      look(o.x, o.y + 1.1, o.z); return;
    }
    const u = S.units.find(u => u.status === 'on_scene' && Math.hypot(u.x - i.x, u.y - i.y) < 60), x = u ? u.x + 7 : i.x, z = u ? u.y + 7 : i.y, s = openAngle(x, z, yaw + 0.5, 11);
    if (s === null) { const up = ground(x, z); camera.position.set(x + 26, up + 34 - pitch * 12, z + 26); look(x, up + 1, z); } else look3(x, z, s, 11);
  } else {
    let a = actors.get(following);
    if (mode === 'officer' || mode === 'commander') {
      if (!person || person.x === undefined) return;
      if (performance.now() - personAt > 2500) { personAt = performance.now(); track(-1); }
      a = actors.get('p:' + (4 * person.id + 2)) || (person.unit >= 0 && [...actors.values()].find(v => !v.person && v.p?.unit === person.unit));
      if (!a) { look3(person.x, person.y, yaw, 38); return; }
      if (a.person) { const o = a.object.position, s = yaw + 0.7; /* the side away from the vehicle */ camera.position.lerp(new T.Vector3(o.x + Math.cos(s) * 3.2, o.y + 1.65 - pitch * 0.6, o.z + Math.sin(s) * 3.2), Math.min(1, dt * 4)); look(o.x, o.y + 1.1, o.z); return; }
    }
    if (!a) { if (performance.now() > awaited) next(0); return; }
    const o = a.object.position, r = a.person ? 3.6 : 11, s = a.yaw + (yaw - 0.6), want = new T.Vector3(o.x - Math.cos(s) * r, o.y + (a.person ? 2.0 : 4.2) - pitch * 2, o.z + Math.sin(s) * r);
    if (camera.position.distanceTo(want) > 90) camera.position.copy(want); else camera.position.lerp(want, Math.min(1, dt * 5));
    look(o.x, o.y + (a.person ? 1.35 : 1.4), o.z);
  }
}
let dragging = false, down = null;
$('view').addEventListener('pointerdown', e => { dragging = true; down = { x: e.clientX, y: e.clientY, t: performance.now(), far: 0, pan: e.button !== 0 || e.ctrlKey }; $('view').setPointerCapture(e.pointerId); document.activeElement?.blur?.(); });
$('view').addEventListener('pointerup', e => {
  dragging = false; const d = down; down = null; if (!d || d.pan || d.far > 5 || performance.now() - d.t > 500 || mode === 'foot' || within()) return;
  const hit = spectator.click(e.clientX, e.clientY, e.shiftKey); if (hit?.incident) { chosen = { incident: hit.incident.id }; $('target').textContent = `${words(hit.incident.type)}: key G goes there`; } else if (!e.shiftKey) { chosen = null; if (mode === 'follow' && hit) { depart(); following = hit.item.key; } }
});
$('view').addEventListener('pointermove', e => {
  if (!dragging) return; down.far += Math.abs(e.movementX) + Math.abs(e.movementY); if (down.far <= 5) return; const pan = down.pan;
  if (RIGS.has(mode) && !within()) { if (pan && rig.orbits && mode !== 'follow') rig.pan(e.movementX, e.movementY, innerHeight); else { rig.behind = false; rig.turned = true; rig.turn(e.movementX, e.movementY); } return; }
  yaw += e.movementX * 0.005; pitch = Math.max(-1.45, Math.min(1, pitch + e.movementY * 0.004));
});
$('view').addEventListener('dblclick', () => { if (mode === 'foot' || within()) return; if (chosen) goBack(); else if (spectator.picked.first) setMode('follow'); });
$('view').addEventListener('contextmenu', e => e.preventDefault());
$('view').addEventListener('wheel', e => { e.preventDefault(); if (mode === 'foot') return; if (RIGS.has(mode) && !within() && !e.altKey) rig.zoomed = true, rig.zoom(e.deltaY); else rig.lens(e.deltaY * 0.03); keepCamera(); }, { passive: false });

const bookmarks = () => bookmarks.all ||= new Bookmarks(map?.name || 'city');
function loadView(v) { if (mode === 'foot') return; const was = within(); if (was) outside(); depart(); if (was) pass = null; if (!rig.load(v)) return; cine = false; leave(); mode = v.mode; pinned = null; fight = null; home = null; following = null; own = mode === 'tactical'; press(); keepCamera(); panel.refresh(); $('indoors').hidden = true; $('target').textContent = ''; $('history').hidden = $('forces').hidden = !watching(); }
let saving = 0; const keepCamera = () => { clearTimeout(saving); saving = setTimeout(() => { kept('metro.camera', rig.set); panel?.refresh(); }, 250); };
const KEYS = [['1 to 6', 'Strategic, Tactical, Street, Follow, Free, Cinematic'], ['W A S D, arrows', 'Move. From any other camera this takes the free one'], ['Q E', 'Down and up; around a place: turn'], ['Shift, Alt', 'Faster, slower'], ['Mouse', 'Drag: look around. Right button: move the ground. Wheel: closer. Alt and wheel: field of view'], ['[ ]', 'Speed of the camera'], ['Click', 'Choose somebody, a vehicle or an incident; with Shift several'], ['Double click, F', 'Follow'], ['G', 'Back to what is chosen, or to the incident'], ['T', 'Go to new incidents by itself, or not'], ['O', 'With or without perspective'], ['B, Shift+1 to 9', 'Save this view, go to a saved one'], ['Space', 'Pause and go on'], [', .', 'Slower and faster simulation'], ['N', 'Next'], ['H', 'Display: full, minimal, hidden'], ['C', 'Camera settings']];
const hud = new Hud(m => { $('hud').textContent = `Display: ${m}`; });
let resume = 1, paced = false;
const setSpeed = v => post('/api/speed', { speed: v }).then(poll);
function pause() { if (replay) { $('play').click(); return; } if (speed > 0) { resume = speed; paced = !!lastPace; setSpeed(0); hud.say('Paused'); } else { (paced ? post('/api/pace', { on: true }).then(poll) : setSpeed(resume)); hud.say('Running'); } }
let lastPace = null;
function quicker(step) { const all = [0, 1, 60, 300, 1200, 6000], i = all.findIndex(v => v >= speed); const v = all[Math.max(0, Math.min(all.length - 1, (i < 0 ? all.length - 1 : i) + step))]; setSpeed(v); hud.say(v ? v === 1 ? 'Real time' : `${v / 60}×` : 'Paused'); }
const MOVES = /^(Key[WASDQE]|Arrow(Up|Down|Left|Right))$/;
let pressed = 0; // when the first of the keys that are down was pressed
addEventListener('keydown', e => {
  if (/SELECT|TEXTAREA/.test(e.target.tagName) || e.target.tagName === 'INPUT' && !/checkbox|button/.test(e.target.type) || e.ctrlKey || e.metaKey) return;
  if (e.code === 'KeyH' && !e.repeat) return hud.next();
  if (mode === 'foot') { if (e.code === 'KeyV') setMode('street'); return; }
  if (/^Arrow|^Space$/.test(e.code) || e.altKey) e.preventDefault();
  if (MOVES.test(e.code) && (!RIGS.has(mode) || within())) setMode('free'); // nobody has to stay with an incident
  if (!keys.size) pressed = performance.now(); keys.add(e.code); if (e.repeat) { if (e.code === 'BracketLeft' || e.code === 'BracketRight') rig.faster(e.code === 'BracketLeft' ? 0.9 : 1.1), keepCamera(); return; }
  const n = /^Digit([1-9])$/.exec(e.code)?.[1];
  if (n && e.shiftKey) { const b = bookmarks().all[n - 1]; if (b) loadView(b.view); else hud.say(`No view is saved as ${n}`); } else if (n && n <= 6) take(Object.keys(VIEWS)[n - 1]);
  const does = {
    KeyN: () => next(), KeyF: followNow, KeyG: goBack, KeyC: () => panel.toggle(), Space: () => { if (e.target.tagName !== 'BUTTON') pause(); }, Comma: () => quicker(-1), Period: () => quicker(1),
    KeyO: () => { rig.set.flat = !rig.set.flat; keepCamera(); hud.say(rig.set.flat ? mode === 'street' || !RIGS.has(mode) ? 'Without perspective, in the Strategic, Tactical, Follow and Free cameras' : 'Without perspective' : 'With perspective'); },
    KeyT: () => { rig.set.track = !rig.set.track; if (!rig.set.track) rig.tracking = false; keepCamera(); hud.say(rig.set.track ? 'The camera goes to new incidents by itself' : 'The camera stays where you put it'); },
    KeyB: () => { if (!RIGS.has(mode)) setMode('free'); if (bookmarks().all.length >= 9) return hud.say('Nine views are saved; remove one first'); panel.save(); hud.say(`Saved as view ${bookmarks().all.length}`); },
    BracketLeft: () => { rig.faster(1 / 1.25); keepCamera(); hud.say(`Camera speed ${rig.set.speed.toFixed(2)}×`); }, BracketRight: () => { rig.faster(1.25); keepCamera(); hud.say(`Camera speed ${rig.set.speed.toFixed(2)}×`); },
    Escape: () => { if (hud.mode === 'hidden') hud.set('full'); else if (panel && !panel.box.hidden) panel.toggle(false); else { chosen = pinned = null; spectator.clear(); } },
  }[e.code]; does?.();
});
addEventListener('keyup', e => keys.delete(e.code)); addEventListener('blur', () => keys.clear());

for (const [v, name] of [[0, 'Pause'], [1, 'Real time'], [60, '1×'], [300, '5×'], [1200, '20×'], [6000, '100×']]) $('speeds').append(Object.assign(document.createElement('button'), { textContent: name, value: String(v), onclick: () => post('/api/speed', { speed: v }).then(poll) }));

// --- what a spectator adds ---------------------------------------------------------------------------------------------------------------
let spectator = null, panel = null;
function equip_() {
  spectator = new Spectator({ canvas: $('view'), lens, state: () => S, map: () => map, actors, latest, crowd, ground: (x, z, about) => town ? ground(x, z, about) : 0.1, get, view: () => mode, follow: () => setMode('follow'), go: goBack });
  const choice = (name, options, get_, put) => { const l = element('label', name + ' '), s = document.createElement('select'); s.append(...options.map(([v, t]) => new Option(t, v))); s.value = get_(); s.onchange = () => { put(s.value); kept('metro.picture', picture); s.blur(); }; l.append(s); return l; };
  const fluid = element('label'), tick = Object.assign(document.createElement('input'), { type: 'checkbox', checked: picture.adapt }); tick.onchange = () => { picture.adapt = tick.checked; adapt.set(tick.checked); kept('metro.picture', picture); tick.blur(); }; fluid.append(tick, ' Coarser picture when it is slow');
  panel = cameraPanel({ rig, changed: () => { kept('metro.camera', rig.set); if (!rig.set.track) rig.tracking = false; }, marks: () => spectator.keep(), shown: spectator.shown, bookmarks, go: loadView, now: () => { if (!RIGS.has(mode)) setMode('free'); return rig.save(); }, keys: KEYS,
    extras: [element('h3', 'Picture'), choice('Shadows', [['auto', 'As the detail says'], ['0', 'Off'], ['2048', 'Soft'], ['4096', 'Sharp']], () => picture.shadow, v => { picture.shadow = v; settle(); }), fluid] });
  $('lensing').onclick = e => { e.target.blur(); $('lensing').setAttribute('aria-expanded', String(panel.toggle())); }; $('return').onclick = e => { e.target.blur(); goBack(); }; $('hud').onclick = e => { e.target.blur(); hud.next(); };
}

// --- loop -----------------------------------------------------------------------------------------------------------------------------
const adapt = new Adapt(() => { sharpness(); finish.set(adapt.plain ? 'low' : qualityName()); }); adapt.on = picture.adapt;
function sharpness() { renderer.setPixelRatio(Math.min(devicePixelRatio, Q.ratio) * adapt.scale); }
function settle() { const q = qualityName(); air.set(q); trail.set(q); meadow.set(q); lamps.set(q); finish.set(q); indoor.scene.environment = Q.lod < 2 ? indoorImage(renderer) : null; indoor.lights.set(Q.lod < 2 ? 5 : 0); const shadow = shadowSize(); sharpness(); renderer.shadowMap.enabled = renderer.shadowMap.needsUpdate = shadow > 0; sun.castShadow = shadow > 0; if (shadow) { sun.shadow.map?.dispose(); sun.shadow.map = null; sun.shadow.mapSize.set(shadow, shadow); const c = sun.shadow.camera; c.near = 100; c.far = 1300; c.updateProjectionMatrix(); sun.shadow.bias = -0.0006; sun.shadow.normalBias = 0.05; sun.shadow.radius = 1.6; } }
$('quality').onchange = async e => { Q = QUALITY[e.target.value]; settle(); for (const a of actors.values()) drop(a); actors.clear(); for (const l of stock.values()) if (Array.isArray(l)) for (const [m] of l) parked.remove(m), m.dispose(); stock.clear(); parkedKey = ''; destruction.reset(); burntKey = ''; if (mode === 'foot') setMode('street'); adapt.set(picture.adapt); await construct(); };
let frames = 0, since = performance.now(), before = performance.now();
/** The camera of this picture: where the mode wants it, or on the way there from the last one. `real` is the time since the last picture: on a slow
 *  computer a flight or a pressed key takes as long as on a fast one, in fewer pictures. */
function sail(real) {
  if (pass?.true) { camera.position.copy(pass.true.p); camera.quaternion.copy(pass.true.q); }
  if (RIGS.has(mode) && !within()) for (let left = Math.min(real, 2, keys.size ? Math.max(0.05, (performance.now() - pressed) / 1000) : 2); left > 0; left -= 0.1) steer(Math.min(left, 0.1)); else steer(Math.min(real, 0.1));
  const deep = RIGS.has(mode) && rig.orbits && !within();
  const near = mode === 'foot' ? 0.3 : Math.max(deep || mode === 'free' ? Math.min(12, (rig.eye.y - ground(rig.eye.x, rig.eye.z, rig.eye.y)) * 0.02) : 0, 0.3), fov = mode === 'foot' ? 55 : rig.set.fov; // farther from the eye the depth would be too coarse for lines on a road
  if (Math.abs(camera.near - near) > near * 0.05 || Math.abs(camera.fov - fov) > 0.01) { camera.near = near; camera.fov = fov; camera.updateProjectionMatrix(); }
  if (pass) {
    pass.way ||= passage(pass.p, camera.position); if (within() || mode === 'foot' || pass.p.distanceTo(camera.position) > 3000 || (pass.t += Math.min(real, pass.way.time / 3)) >= pass.way.time) pass = null;
    else { const k = ease(pass.t / pass.way.time); pass.true = { p: camera.position.clone(), q: camera.quaternion.clone() }; camera.position.lerpVectors(pass.p, pass.true.p, k); camera.position.y += pass.way.rise * 4 * k * (1 - k); camera.position.y = Math.max(camera.position.y, ground(camera.position.x, camera.position.z, camera.position.y) + 0.6); camera.quaternion.slerpQuaternions(pass.q, pass.true.q, k); }
  }
  if (flat_()) { // as much as the perspective shows at the place that is looked at; the ground under the lower edge stays in the picture
    const h = rig.half(), eye = camera.position.y - ground(camera.position.x, camera.position.z), low = Math.max(0, (h * Math.cos(rig.pitch) + 3 - eye) / Math.max(0.3, Math.sin(-rig.pitch)));
    flatCamera.position.copy(camera.position); flatCamera.quaternion.copy(camera.quaternion); Object.assign(flatCamera, { top: h, bottom: -h, right: h * camera.aspect, left: -h * camera.aspect, near: -Math.min(500, low), far: 6000 }); flatCamera.updateProjectionMatrix(); flatCamera.updateMatrixWorld();
  }
}
/** What the streaming of the town has to know instead: a wide view from the same place. */
function wide() { const c = camera.clone(false); c.fov = 96; c.updateProjectionMatrix(); return c; }
function loop(now) {
  requestAnimationFrame(loop);
  const real = Math.max(0, (now - before) / 1000), dt = Math.min(0.25, real); before = now;
  const w = innerWidth, hh = innerHeight;
  if (camera.aspect !== w / hh || renderer.domElement.width !== Math.floor(w * renderer.getPixelRatio())) { renderer.setSize(w, hh, false); camera.aspect = w / hh; camera.updateProjectionMatrix(); }
  motion(dt); contact(actors); carlights.frame(actors, camera, speed ? dt : 0, air.dark ?? 0, viewTime ?? 0); angles.frame((mode === 'tactical' || mode === 'overhead') && hud.mode === 'full', actors, dt); fights.scale = mode === 'overhead' || mode === 'tactical' ? 2.5 : 1; adapt.frame(dt * 1000); fights.frame(viewTime, dt); crews.frame(dt, speed); crews.siren(gear.audio(), speed ? [...actors.values()].filter(a => a.p?.siren) : []); gear.frame(dt); hum.frame(gear.audio(), [...actors.values()].filter(a => a.flight), camera.position, speed > 0 && speed <= 10); sail(real); town?.update(flat_() ? wide() : camera, flat_()); renderer.info.reset(); daylight(dt); destruction.uniforms.height.value = renderer.domElement.height; destruction.uniforms.light.value = air.brightness; destruction.frame(dt, speed > 0); if (town && !within()) { const p = camera.position; meadow.frame(camera, speed ? dt : 0, { ground: (x, z) => { const y = ground(x, z, p.y), kind = town.surface(x, z, y); return [kind, y, town.tint(kind)]; }, low: p.y - ground(p.x, p.z, p.y), ready: town.settled(), weather: S.weather }); } trail.frame(actors, camera, speed ? dt : 0, { wet: air.wet, bright: air.brightness, ground: (x, z, y) => town?.surface(x, z, y), tall: renderer.domElement.height, pace: speed || 1 }); const inside = within(); indoor.dark = air.dark ?? 0; if (inside) { indoor.frame(dt, speed); renderer.toneMappingExposure = Q.lod < 2 ? 1.15 : 1.0; } renderer.shadowMap.needsUpdate ||= inside || frames % 2 === 0; finish.render(inside ? indoor.scene : scene, inside ? camera : lens(), inside ? 0 : dusk); if (inside || mode === 'foot') spectator.flat.hidden = true; else { spectator.flat.hidden = false; spectator.draw(hud.mode); } // the shadows are drawn anew in every second picture
  markers.visible = hud.mode !== 'hidden' && spectator.shown.incidents;
  for (const m of markers.children) m.visible = Math.hypot(m.position.x - camera.position.x, m.position.z - camera.position.z) > 45; // it would hide what happens there
  frames++;
  if (now - since > 1000) { $('nearby').textContent = mode === 'inside' ? indoor.text() : nearby(); $('stats').textContent = `${Math.round(frames * 1000 / (now - since))} fps, ${(renderer.info.render.triangles / 1e6).toFixed(2)}M triangles, ${renderer.info.render.calls} draws, ${crowd.shown} people far away${adapt.scale < 1 ? `, picture at ${Math.round(adapt.scale * 100)} %` : ''}; vehicle contacts: ${map.physics || 'unknown'}`; frames = 0; since = now; }
}
let polling = false;
async function poll() {
  if (polling) return; polling = true;
  try {
    if (!replay && ((mode === 'inside' && house >= 0) || home !== null)) await visit(home ?? house);
    if (replay) return await replayPoll();
    const r = await get('/api/state'); S = r.state; speed = r.speed; signals?.update(S); const [cx, cz] = centreOfView(), c = v => Math.max(-99999, Math.min(99999, v)).toFixed(1); E = await get(`/api/entities?x=${c(cx)}&y=${c(cz)}`); snapshot(); lastPace = r.pace; spectator?.receive(); spectator?.tell(); film(); crews.receive(E.scenes, E.children); terrain?.receive(E); fights.receive(E.moments, E.now); if (S.campaign) { missionPoll(r); if (!teams) { teams = new Groups($('groups'), post, () => spectator?.picked.items || []); teams.after = poll; } teams.receive(S); } lookForAction(); if (watching()) chooseFight(); gear.watch(); mark(); $('city').textContent = map.name; $('clock').textContent = `${S.clock}, ${S.weather}`;
    [...$('speeds').children].forEach(b => b.setAttribute('aria-pressed', String(b.value === 'auto' ? !!r.pace : !r.pace && +b.value === speed)));
    await damage();
  } catch { /* the next poll tries again */ } finally { polling = false; }
}
// --- seeing it again --------------------------------------------------------------------------------------------------------------------
// The server keeps what could be seen of the last significant encounters. Playing it feeds the same snapshots to the same figures as the
// live view, so nothing is staged. The city goes on meanwhile.
let replay = null, teams = null;
async function chooseReplay(id) {
  const all = await get('/api/replays'), one = all.find(r => r.id === id);
  if (!one) return stopReplay();
  const frames = []; for (let from = 0; ;) { const part = await get(`/api/replay?id=${id}&from=${from}`); if (!part.frames?.length) break; frames.push(...part.frames); from = part.next; }
  if (!frames.length) return stopReplay();
  for (let plan = null, i = 0; i < frames.length; i++) if (frames[i].inside) { if (frames[i].inside.rooms) plan = frames[i].inside; frames[i].inside = { ...plan, ...frames[i].inside }; } // the plan comes once
  setMode('cinematic'); mode = 'encounter'; press(); $('history').hidden = $('forces').hidden = false; fight = null; pinned = chosen = null; snaps.length = 0; viewTime = null; $('target').textContent = '';
  replay = { one, frames, at: frames[0].now, rate: 1, last: performance.now() };
  $('scrub').max = String(frames.at(-1).now - frames[0].now); $('player').hidden = false; $('speeds').hidden = true; document.body.classList.add('again'); await replayPoll(true);
}
function stopReplay() { if (!replay) return; replay = null; fight = null; home = null; snaps.length = 0; viewTime = null; $('player').hidden = true; $('speeds').hidden = false; document.body.classList.remove('again'); $('replays').value = ''; if (ops && attached()) operationView(); }
async function replayPoll(moved) {
  const R = replay, now = performance.now(), first = R.frames[0].now;
  R.at = Math.min(R.frames.at(-1).now, R.at + (now - R.last) / 1000 * R.rate); R.last = now; speed = R.rate;
  E = R.frames.findLast(f => f.now <= R.at) || R.frames[0]; S = { ...S, now: E.now };
  if (moved) { snaps.length = 0; viewTime = null; indoor.data = null; }
  if (!snaps.length || E.now !== snaps.at(-1).now) snapshot();
  crews.receive(E.scenes, E.children); terrain?.receive(E); fights.receive(E.moments, E.now); chooseFight(); spectator?.receive(); $('scrub').value = String(R.at - first); mark();
  $('clock').textContent = `Replay, day ${Math.floor(E.now / 86400) + 1}, ${clock(E.now)}`; $('play').textContent = R.rate ? 'Pause' : 'Play';
}
// --- the combat observer ------------------------------------------------------------------------------------------------------------------
const action = new ActionWatch(), notices = new Map();
/** Shows this encounter without starting the camera over. */
function show(e) { if (!watching()) setMode('encounter'); if (mode === 'tactical') pinned = null, rig.tracking = true; fight = { ...e }; history(); chooseFight(); }
function notice(e, text, does, on) {
  let n = notices.get(e.id);
  if (!n) { n = document.createElement('li'); notices.set(e.id, n); $('notices').prepend(n); }
  n.replaceChildren(Object.assign(document.createElement('span'), { textContent: text }), Object.assign(document.createElement('button'), { textContent: does, onclick: on }));
  clearTimeout(n.timer); n.timer = setTimeout(() => { n.remove(); notices.delete(e.id); }, does === 'Watch' ? 120000 : 45000);
  while (notices.size > 4) { const [id, old] = notices.entries().next().value; clearTimeout(old.timer); old.remove(); notices.delete(id); }
}
function lookForAction() {
  const seen = ops ? ops.own(E.encounters) : E.encounters, { began, ended } = action.receive(seen), time = performance.now();
  for (const e of began) notice(e, headline(e, map.districts), 'Watch', () => { action.current = e; action.since = action.shot = time; show(e); });
  for (const e of ended) notice(e, `${headline(e, map.districts)}: over`, 'Replay', async () => { const r = (await get('/api/replays')).find(r => r.about === e.id && r.closed); if (r) chooseReplay(r.id); else $('target').textContent = 'The recording is not ready yet, or nothing happened that was worth keeping.'; });
  if (mode === 'foot' || !attached() || pinned || cine && !ops && !action.on) return; // whoever walks there themselves is only told
  const e = action.choose(seen, time); if (e) show(e);
  if (ops && own) { if (mode === 'operation' && seen.length) show(seen[0]); else if (watching() && !seen.length && fight && performance.now() - fight.seen > 9000) operationView(); }
  if (mode === 'tactical') return; // from above, and for as long as the player wants
  const m = action.view(mode === 'overhead' ? 'tactical' : mode, time, home !== null), to = m === 'tactical' ? 'overhead' : m; if (to !== mode) { mode = to; press(); }
}
$('action').onclick = async () => {
  const on = !action.on; await post('/api/watch', { on });
  if (on) { action.on = true; if (mode !== 'encounter' && mode !== 'overhead' && mode !== 'foot') setMode('encounter'); } else action.stop();
  $('action').setAttribute('aria-pressed', String(on)); document.body.classList.toggle('action', on); poll();
};
// --- Operations Mode ----------------------------------------------------------------------------------------------------------------------
let order = null, ops = null, own = true; // `own`: one of the cameras that show the operations is on; `attached` says whether it goes along with them
const element = (tag, text, more = {}) => Object.assign(document.createElement(tag), { textContent: text }, more);
const listOf = lines => { const ul = document.createElement('ul'); ul.append(...lines.map(l => typeof l === 'string' ? element('li', l) : l)); return ul; };
/** Goes to the place of the operation. The picture there changes to the encounter as soon as there is one. */
function operationView() { if (mode === 'tactical') { fight = null; return; } fight = null; const film_ = cine; if (mode !== 'operation') setMode('operation'); cine = film_; press(); }
async function replayOf(o) {
  $('target').textContent = 'Loading the recording';
  const all = (await get('/api/replays')).filter(r => r.from >= o.began - 60 && r.from <= (o.ended || Infinity) && r.district === o.district), r = all.at(-1);
  if (r) chooseReplay(r.id); else $('target').textContent = 'Nothing of this operation was recorded: there was no dangerous encounter, or it is too long ago.';
}
/** Every operation of the campaign, the last one first. */
function history_(c) {
  const d = document.createElement('details');
  d.append(element('summary', 'All operations'), listOf(c.operations.filter(o => o.stage === 'over').reverse().map(o => `${o.name}, day ${Math.floor(o.began / 86400) + 1}: ${KIND[o.kind].toLowerCase()}; ${o.outcome}${o.cost ? `; cost ${money(o.cost)}` : ''}`)));
  return d;
}
function missionPoll(r) {
  if (!ops) { ops = new Operations(); document.body.classList.add('operations'); [...$('cameras').children].forEach(b => { b.hidden = false; }); }
  const { began, ended } = ops.receive(S.campaign), box = $('mission'), o = ops.now;
  if (began && attached() && !pinned && rig.set.track) { action.current = null; action.over = 0; depart(); operationView(); }
  if (began || ended) box.dataset.for = '';
  const c = S.campaign, last = c.operations.at(-1), key = JSON.stringify(o ? [o.id, o.stage, o.crews, o.specialists, o.shots, o.detained, o.officers_hurt, o.others_hurt, attached()] : [last?.id, 'over', S.now >= c.next, !last && c.next - S.now > 3600]);
  order ||= new Command($('command'), post); order.after = poll; order.receive(S.campaign); document.body.classList.toggle('commands', !$('command').hidden);
  if (box.dataset.for === key) return;
  box.dataset.for = key; box.hidden = false; box.classList.toggle('danger', o?.stage === 'danger');
  const does = document.createElement('div'); does.className = 'does';
  if (o) {
    const facts = [`${o.crews} ${o.crews === 1 ? 'crew' : 'crews'} and ${o.specialists} specialist ${o.specialists === 1 ? 'team' : 'teams'} there`, o.shots && `${o.shots} ${o.shots === 1 ? 'shot' : 'shots'}, ${o.hits} ${o.hits === 1 ? 'hit' : 'hits'}`, o.detained && `${o.detained} detained`, o.officers_hurt && `${o.officers_hurt} ${o.officers_hurt === 1 ? 'officer' : 'officers'} hurt`, o.others_hurt && `${o.others_hurt} ${o.others_hurt === 1 ? 'other person' : 'other people'} hurt`].filter(Boolean);
    box.replaceChildren(element('h2', `Operation ${o.name}`), element('p', `${KIND[o.kind]}, ${map.districts[o.district].name}`, { className: 'soft' }), element('p', o.task), element('h3', ops.stage()), listOf(facts), does);
    if (!attached()) does.append(element('button', 'Back to the operation', { onclick: () => { pinned = chosen = null; spectator.clear(); rig.tracking = true; setMode('tactical'); rig.tracking = true; box.dataset.for = ''; poll(); } }));
    return;
  }
  if (!last) { box.replaceChildren(element('h2', 'The campaign begins'), element('p', c.next - S.now > 3600 ? `The first operation begins at about ${clock(c.next).slice(0, 5)}. Until then the city passes quickly.` : 'The first operation is being prepared.')); return; }
  const state = condition(c), line = x => { const li = document.createElement('li'); li.append(element('strong', x.name + ': '), x.text); return li; }, details = document.createElement('details');
  details.append(element('summary', 'State of the services and groups'), element('h3', 'Services'), listOf(state.services.map(line)), element('h3', 'Groups'), listOf(state.groups.map(line)));
  const t = c.total, worn = state.services.filter(s => s.worn);
  box.replaceChildren(element('h2', `Operation ${last.name} is over`), element('p', `${KIND[last.kind]}: ${last.outcome}`, { className: 'soft' }), listOf(results(last)), element('h3', 'Carried into the next one'), listOf(worn.length ? worn.map(line) : ['Everybody is fit and every vehicle is ready.']),
    details, history_(c), element('p', `Funds ${money(c.funds)}, spent ${money(c.spent)} on ${t.operations} ${t.operations === 1 ? 'operation' : 'operations'}.`, { className: 'soft' }), element('p', `Campaign so far: ${t.operations} ${t.operations === 1 ? 'operation' : 'operations'}, ${t.detained} detained, ${t.officers_hurt} ${t.officers_hurt === 1 ? 'officer' : 'officers'} hurt, ${t.deaths} ${t.deaths === 1 ? 'death' : 'deaths'}.`, { className: 'soft' }), does);
  does.append(element('button', 'Next operation now', { onclick: async e => { e.target.disabled = true; if (!attached()) { pinned = chosen = null; setMode('tactical'); rig.tracking = true; } if (!(await post('/api/next', {})).error) await post('/api/pace', { on: true }); poll(); } }), element('button', 'Replay', { onclick: () => replayOf(last) }), element('button', 'Hold here', { onclick: () => post('/api/speed', { speed: 0 }) }));
}
new ResizeObserver(() => document.body.style.setProperty('--bar', $('bottom').offsetHeight + 'px')).observe($('bottom'));
$('more').onclick = () => { const all = $('bottom').classList.toggle('all'); $('more').setAttribute('aria-pressed', String(all)); };
async function listReplays() {
  const all = await get('/api/replays'), box = $('replays'), was = box.value;
  box.replaceChildren(Object.assign(document.createElement('option'), { value: '', textContent: all.length ? 'Live' : 'Live (no replays yet)' }), ...all.filter(r => r.closed).reverse().map(r => Object.assign(document.createElement('option'), { value: String(r.id), textContent: `Day ${Math.floor(r.from / 86400) + 1}, ${clock(r.from)}, ${map.districts[r.district].name}: ${r.words.toLowerCase()}, ${r.outcome || 'recording ends'}` })));
  box.value = [...box.options].some(o => o.value === was) ? was : '';
}
$('replays').onfocus = listReplays;
$('replays').onchange = e => { const v = e.target.value; e.target.blur(); if (v === '') stopReplay(); else chooseReplay(+v); };
$('play').onclick = () => { if (!replay) return; if (replay.rate) replay.rate = 0; else { if (replay.at >= replay.frames.at(-1).now) { replay.at = replay.frames[0].now; snaps.length = 0; viewTime = null; } replay.rate = 1; } replay.last = performance.now(); };
$('scrub').oninput = e => { if (!replay) return; replay.at = replay.frames[0].now + +e.target.value; replay.last = performance.now(); replayPoll(true); };
$('live').onclick = stopReplay;

async function start() {
  if (new URLSearchParams(location.search).get('operations') === '1') $('speeds').prepend(element('button', 'Automatic', { value: 'auto', title: 'Quick between operations, real time in danger', onclick: () => post('/api/pace', { on: true }) }));
  const registry = await get('/api/registry');
  for (const e of registry) category[e.id] = e.category;
  configureAvatar($('avatar'), registry, new URLSearchParams(location.search).get('character'));
  $('avatar').onchange = e => { e.target.blur(); if (mode === 'foot') { leave(); enter(); } };
  map = await get('/api/map'); sight = new Sight(map.buildings); equip_();
  const r = await get('/api/state'); S = r.state; speed = r.speed;
  if (!r.assets) { $('message').textContent = 'The 3D models have not been built yet. Run: python -m CityAssets build'; return; }
  settle(); await construct(); await poll();
  $('message').textContent = ''; setMode('aerial');
  $('blood').value = blood() ? 'on' : 'off'; $('blood').onchange = e => { setBlood(e.target.value === 'on'); fights.marks.show(); indoor.fights.marks.show(); };
  $('sound').onclick = () => { const on = gear.toggleSound(); $('sound').textContent = on ? 'Sound on' : 'Sound off'; $('sound').setAttribute('aria-pressed', String(on)); };
  const [kind, id] = (new URLSearchParams(location.search).get('follow') || '').split(':');
  if (kind === 'officer') { mode = 'officer'; track(+id); }
  if (kind === 'division') { mode = 'commander'; const d = await get('/api/detail?kind=division&id=' + +id); if (d.commander_person >= 0) track(d.commander_person); }
  if (kind === 'scene') { mode = 'scene'; followed = +id; }
  if (kind === 'vehicle') { mode = 'vehicle'; following = 'v:' + id; awaited = performance.now() + 15000; const v = await get('/api/detail?kind=vehicle&id=' + +id); if (v.x !== undefined) camera.position.set(v.x + 20, ground(v.x, v.y) + 15, v.y + 20), look(v.x, ground(v.x, v.y), v.y); }
  if (kind === 'incident') { mode = 'incident'; followed = +id; }
  if (kind === 'encounter') { setMode('encounter'); const e = E.encounters?.find(e => e.id === +id); if (e) { fight = { ...e }; chooseFight(); } }
  if (kind === 'replay') { const r = (await get('/api/replays')).find(r => r.about === +id); if (r) await chooseReplay(r.id); else $('message').textContent = 'No recording of this encounter is kept any more.'; }
  if (kind === 'inside') { mode = 'inside'; $('indoors').hidden = false; visit(+id); }
  if (kind) press();
  const camera_ = new URLSearchParams(location.search).get('camera');
  if (camera_ in MODES || camera_ in VIEWS) setMode(camera_);
  if (new URLSearchParams(location.search).get('play') === '1') setMode('foot');
  if (S.campaign) { action.on = true; setMode(camera_ in MODES || camera_ in VIEWS ? camera_ : 'tactical'); await post('/api/pace', { on: true }); }
  else if (r.watch || new URLSearchParams(location.search).get('action') === '1') $('action').click();
  setInterval(poll, 400); requestAnimationFrame(loop);
  window.observer = { preset: more => { Object.assign(Q, more); }, pace, devices, crews, indoor, fights, bodies, riders, fight: () => fight, action, notices, time: () => viewTime, visit, walk: () => walk, setMode, next, actors, gear, track, trail, meadow, chooseReplay, replay: () => replay, camera, destruction, renderer, air, town: () => town, ground, state: () => S, view: (x, y, z, a, b) => { setMode('free'); pass = null; const c = Math.cos(b); rig.take('free', { x, y, z }, { x: Math.cos(a) * c, y: Math.sin(b), z: Math.sin(a) * c }); camera.position.copy(rig.eye); look(rig.goal.x, rig.goal.y, rig.goal.z); }, rig, spectator, crowd, adapt, hud, lens, mode: () => cine ? 'cinematic' : mode, shot: () => mode, goBack, loadView, attached, travelling: () => !!pass }; // for tests and screenshots
}
$('quality').value = Object.keys(QUALITY).find(k => QUALITY[k] === Q);
start().catch(e => { $('message').textContent = 'The city could not be loaded: ' + e.message; });
