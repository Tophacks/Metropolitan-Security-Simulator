// SPDX-License-Identifier: Apache-2.0
// The training yard: an interactive demonstration of the physical layer that needs neither the simulation core nor built assets.
//     /physical.html?seed=7&people=16&detail=1&play=1
import * as T from '../vendor/three.min.js';
import { loadPhysics, Physics, TICK } from './physics.js';
import { World } from './world.js';
import { yard } from './scenes.js';
import { Library } from './pose.js';
import { PhysicalView } from './view.js';
import { Player } from './player.js';
import { Hud } from './hud.js';
import { Viewpoint, ease, passage } from '../viewpoint.js';
import { Bookmarks, Hud as Display, cameraPanel } from '../spectator.js';
import { configureAvatar } from './character-selection.js';

const $ = id => document.getElementById(id), query = new URLSearchParams(location.search), whole = (k, d, lo, hi) => { const n = parseInt(query.get(k) ?? '', 10); return Number.isFinite(n) ? Math.max(lo, Math.min(hi, n)) : d; };
const seed = whole('seed', 7, 0, 2 ** 31), detail = whole('detail', 1, 0, 2), ratio = +query.get('ratio') || Math.min(devicePixelRatio, 1.5); let people = whole('people', 16, 0, 400);
const renderer = new T.WebGLRenderer({ canvas: $('view'), antialias: true }); renderer.setPixelRatio(ratio); renderer.toneMapping = T.ACESFilmicToneMapping; renderer.shadowMap.enabled = query.get('shadows') !== '0'; renderer.shadowMap.type = T.PCFShadowMap;
const scene = new T.Scene(), camera = new T.PerspectiveCamera(60, 1, 0.1, 400), sun = new T.DirectionalLight(0xfff0dc, 3);
scene.background = new T.Color(0xa9c3d8); scene.fog = new T.Fog(0xa9c3d8, 70, 260); scene.add(new T.HemisphereLight(0xbfd4e6, 0x6f6a5e, 1.5), sun, sun.target); sun.castShadow = true; sun.shadow.mapSize.set(2048, 2048); Object.assign(sun.shadow.camera, { left: -32, right: 32, top: 32, bottom: -32, near: 1, far: 160 }); sun.shadow.bias = -0.0005; sun.shadow.normalBias = 0.04;

const [J, clips, registry] = await Promise.all([loadPhysics(), fetch('physical/clips.json').then(r => r.json()), fetch('/api/registry').then(r => (r.ok ? r.json() : [])).catch(() => [])]);
const library = new Library(clips), category = Object.fromEntries(registry.map(e => [e.id, e.category])), loader = new T.GLTFLoader(), built = registry.length > 0 && query.get('assets') !== '0' && (await fetch('/assets/character/civilian_a_LOD2.glb', { method: 'HEAD' }).catch(() => ({}))).ok;
const load = built ? (id, lod) => loader.loadAsync(`/assets/${category[id]}/${id}_LOD${lod}.glb`) : null;
configureAvatar($('avatar'), registry, query.get('character'));
const player = new Player($('view')), hud = new Hud();
let world, view, me = null, spot = null, owed = 0, paused = false, frame, mode = 'orbit', follow = 0, spin = 0.7, tilt = 0.55, zoom = 34, speed = 1, cost = { sim: 0, draw: 0 };

function build() {
  view?.free(); world?.free(); me = null; const data = yard({ people, player: false }); world = new World(J, data, seed); view = new PhysicalView({ J, scene, library, data: world.scene, load, detail }); step(); $('seed').textContent = `seed ${seed}${built ? '' : ', plain figures'}`; owed = 0;
}
/** One tick of the authoritative world, and its frame for the viewer. */
function step() { if (me !== null) world.control(me, player.intent(!!frame?.people.find(p => p.id === me)?.vehicle)); world.tick(); frame = world.frame(me); view.push(frame); if (me !== null) hud.hear(frame.events, me); }
function control(on) {
  if (on === (me !== null)) return;
  if (on) { const at = spot || { x: -14, z: 7, yaw: 0 }; me = world.join({ model: $('avatar').value, x: at.x, y: 0.3, z: at.z, yaw: at.yaw }); player.start(at.yaw); } else { const p = frame.people.find(p => p.id === me); spot = p && { x: p.x, z: p.z, yaw: p.yaw }; world.leave(me); me = null; player.stop(); camera.position.y += 1; }
  hud.show(on); $('role').textContent = on ? 'Spectate' : 'Take control'; $('cameras').hidden = $('next').hidden = on; $('target').textContent = '';
}
const MODES = { orbit: 'Orbit', person: 'Person', vehicle: 'Vehicle', tactical: 'Tactical', street: 'Street', follow: 'Follow', free: 'Free' }, RIGS = new Set(['tactical', 'street', 'follow', 'free']);
// The same camera as in the city, with its settings. It goes on while the yard is paused.
const kept = () => { try { return JSON.parse(localStorage.getItem('metro.camera')); } catch { return null; } }, rig = new Viewpoint({ set: kept() || {} }), held = new Set(), on = (...k) => +k.some(c => held.has(c)), marks = new Bookmarks('yard'), display = new Display(); let pass = null;
const keep = () => { try { localStorage.setItem('metro.camera', JSON.stringify(rig.set)); } catch { /* the settings last until the page is closed */ } };
const depart = () => { pass = { p: camera.position.clone(), q: camera.quaternion.clone(), t: 0, way: null }; };
const flatCamera = new T.OrthographicCamera(-1, 1, 1, -1, -80, 400), lens = () => rig.set.flat && RIGS.has(mode) && mode !== 'street' && me === null ? flatCamera : camera;
const followed = () => { const l = frame.people; if (!l.length) return null; const p = l[(follow % l.length + l.length) % l.length], f = view.figures.get(p.id); return f ? { x: f.x, y: f.y + 1.1, z: f.z } : null; };
const load_ = v => { depart(); if (rig.load(v)) { mode = v.mode; press(); keep(); panel.refresh(); } };
const panel = cameraPanel({ rig, changed: keep, bookmarks: () => marks, go: load_, now: () => { if (!RIGS.has(mode)) look('free'); return rig.save(); }, keys: [['2 to 5', 'Tactical, Street, Follow, Free'], ['W A S D', 'Move'], ['Q E', 'Down and up; around a place: turn'], ['Shift, Alt', 'Faster, slower'], ['Mouse', 'Drag: look around. Right button: move the ground. Wheel: closer'], ['[ ]', 'Speed of the camera'], ['O', 'With or without perspective'], ['B, Shift+1 to 9', 'Save this view, go to a saved one'], ['Space', 'Pause and go on'], ['N', 'Next person or vehicle'], ['H', 'Display: full, minimal, hidden'], ['C', 'Camera settings']] });
const press = () => [...$('cameras').children].forEach(b => b.setAttribute('aria-pressed', String(b.value === mode)));
function look(m, step = 0) {
  if (m !== mode && frame && me === null) { depart(); if (RIGS.has(m)) { const w = camera.getWorldDirection(new T.Vector3()); rig.take(m, camera.position, w); if (m === 'tactical') rig.want.dist = Math.min(rig.want.dist, 30); if (m === 'follow') rig.want.dist = 6; } }
  mode = m; follow += step; press(); const t = subject(); $('target').textContent = m === 'orbit' || RIGS.has(m) && m !== 'follow' ? '' : t ? (m === 'vehicle' ? t.model.replaceAll('_', ' ') : `${t.model.replaceAll('_', ' ')}, ${{ spar: 'training', medic: 'on call', drive: 'driver', course: 'on the course', stroll: 'out for a walk' }[t.role] || t.role}`) : 'Nobody to follow'; }
const subject = () => { const l = mode === 'vehicle' ? frame.vehicles : frame.people; return l.length ? l[(follow % l.length + l.length) % l.length] : null; };
for (const [k, name] of Object.entries(MODES)) $('cameras').append(Object.assign(document.createElement('button'), { textContent: name, value: k, onclick: () => look(k) }));
for (const n of [...new Set([6, 16, 40, 100, 200, people])].sort((a, b) => a - b)) $('people').append(new Option(n, n, n === people, n === people));
$('people').onchange = e => { const on = me !== null; control(false); people = +e.target.value; build(); if (on) control(true); e.target.blur(); };
$('avatar').onchange = e => { const on = me !== null; if (on) { control(false); control(true); } e.target.blur(); };
$('role').onclick = e => { control(me === null); e.target.blur(); }; $('next').onclick = () => look(mode, 1); $('restart').onclick = e => { const on = me !== null; control(false); spot = null; build(); if (on) control(true); e.target.blur(); };
$('pause').onclick = e => { paused = !paused; e.target.setAttribute('aria-pressed', String(paused)); e.target.blur(); };
addEventListener('keydown', e => { if (/SELECT|INPUT/.test(e.target.tagName)) return; if (e.ctrlKey || e.metaKey) return; if (e.code === 'KeyV') return control(me === null); if (e.code === 'KeyH' && !e.repeat) return display.next(); if (me !== null) return;
  if (/^Key[WASDQE]$|^Arrow/.test(e.code)) { if (!RIGS.has(mode)) look('free'); e.preventDefault(); } if (e.altKey) e.preventDefault(); held.add(e.code); if (e.repeat) return;
  const n = /^Digit([1-9])$/.exec(e.code)?.[1]; if (n && e.shiftKey && marks.all[n - 1]) load_(marks.all[n - 1].view); else if (n && !e.shiftKey && !e.altKey) { const m = { 2: 'tactical', 3: 'street', 4: 'follow', 5: 'free' }[n]; if (m) look(m); } // the same keys as in the city
  ({ KeyN: () => look(mode, 1), KeyC: () => panel.toggle(), KeyB: () => { panel.save(); display.say('Saved'); }, KeyO: () => { rig.set.flat = !rig.set.flat; keep(); panel.refresh(); }, BracketLeft: () => { rig.faster(0.8); keep(); panel.refresh(); }, BracketRight: () => { rig.faster(1.25); keep(); panel.refresh(); }, Space: () => { if (e.target.tagName !== 'BUTTON') { e.preventDefault(); $('pause').click(); } }, Escape: () => { if (display.mode === 'hidden') display.set('full'); else panel.toggle(false); } })[e.code]?.();
}); addEventListener('keyup', e => held.delete(e.code)); addEventListener('blur', () => held.clear());
$('lensing').onclick = e => { e.target.blur(); panel.toggle(); }; $('view').addEventListener('contextmenu', e => { if (me === null) e.preventDefault(); });
let drag = false, moves = false; $('view').addEventListener('pointerdown', e => { drag = me === null; moves = e.button !== 0; }); addEventListener('pointerup', () => { drag = false; }); $('view').addEventListener('pointermove', e => { if (drag && RIGS.has(mode)) { if (moves && mode === 'tactical') rig.pan(e.movementX, e.movementY, innerHeight); else rig.turn(e.movementX, e.movementY); } else if (drag) spin -= e.movementX * 0.005, tilt = Math.max(0.05, Math.min(1.45, tilt + e.movementY * 0.004)); }); $('view').addEventListener('wheel', e => { if (me === null && RIGS.has(mode)) { rig.zoom(e.deltaY); keep(); } else if (me === null) zoom = Math.max(3, Math.min(90, zoom * Math.exp(e.deltaY * 0.001))); }, { passive: true });

function aim(dt) {
  if (me !== null) {
    const f = view.figures.get(me), p = frame.people.find(p => p.id === me); if (!f || !p) return; const car = p.vehicle !== null ? frame.vehicles.find(v => v.id === p.vehicle) : null;
    player.camera(camera, { x: f.x, y: f.y, z: f.z, low: p.mode === 'down' || p.stance === 'crouch' }, dt, !!car, (...a) => view.local.world.ray(...a), p.yaw); sun.target.position.set(f.x, 0, f.z);
  } else if (RIGS.has(mode)) {
    rig.step(dt, { ahead: on('KeyW', 'ArrowUp') - on('KeyS', 'ArrowDown'), right: on('KeyD', 'ArrowRight') - on('KeyA', 'ArrowLeft'), up: rig.orbits ? 0 : on('KeyE') - on('KeyQ'), turn: rig.orbits ? on('KeyE') - on('KeyQ') : 0, fast: on('ShiftLeft', 'ShiftRight'), slow: on('AltLeft') }, mode === 'follow' ? followed() : null);
    const g = rig.goal; camera.position.copy(rig.eye); camera.lookAt(g.x, g.y, g.z); sun.target.position.set(rig.orbits ? g.x : rig.eye.x, 0, rig.orbits ? g.z : rig.eye.z);
    if (lens() !== camera) { const h = rig.half(); flatCamera.position.copy(camera.position); flatCamera.quaternion.copy(camera.quaternion); Object.assign(flatCamera, { top: h, bottom: -h, right: h * camera.aspect, left: -h * camera.aspect }); flatCamera.updateProjectionMatrix(); }
  } else {
    const s = mode === 'orbit' ? null : subject(), f = s && (mode === 'vehicle' ? view.cars.get(s.id)?.object?.position : view.figures.get(s.id)), at = f ? [f.x, f.y + 1, f.z] : [0, 1, 0], r = mode === 'orbit' ? zoom : mode === 'vehicle' ? 9 : Math.min(zoom, 5); if (mode === 'orbit' && !drag && !paused) spin += dt * 0.03;
    camera.position.set(at[0] + Math.cos(spin) * Math.cos(tilt) * r, Math.max(0.4, at[1] + Math.sin(tilt) * r), at[2] + Math.sin(spin) * Math.cos(tilt) * r); camera.lookAt(...at); sun.target.position.set(at[0], 0, at[2]);
  }
  const fov = me === null && RIGS.has(mode) ? rig.set.fov : 60; if (Math.abs(camera.fov - fov) > 0.01) { camera.fov = fov; camera.updateProjectionMatrix(); }
  if (me !== null) pass = null; else if (pass) { pass.way ||= passage(pass.p, camera.position); if ((pass.t += dt) >= pass.way.time) pass = null; else { const k = ease(pass.t / pass.way.time), q = camera.quaternion.clone(); camera.position.lerpVectors(pass.p, camera.position.clone(), k); camera.quaternion.slerpQuaternions(pass.q, q, k); } }
  sun.position.copy(sun.target.position).add(new T.Vector3(-32, 58, 26));
}
let before = performance.now(), since = before, frames = 0;
function loop(now) {
  requestAnimationFrame(loop); const dt = Math.min(0.1, (now - before) / 1000); before = now;
  const w = innerWidth, h = innerHeight; if (camera.aspect !== w / h || renderer.domElement.width !== Math.floor(w * ratio)) { renderer.setSize(w, h, false); camera.aspect = w / h; camera.updateProjectionMatrix(); }
  let t = performance.now(); if (!paused) owed += dt * speed; let n = 0; while (owed >= TICK) { owed -= TICK; if (n++ < 8) step(); } cost.sim = performance.now() - t; cost.ticks = Math.min(n, 8);
  view.draw(owed / TICK, paused ? 0 : dt, camera); aim(dt); if (me !== null) hud.update(frame.people.find(p => p.id === me), frame); t = performance.now(); renderer.render(scene, lens()); cost.draw = performance.now() - t;
  frames++; samples?.push([now, cost.sim, cost.ticks, view.cost.pose, cost.draw]);
  if (now - since > 1000) { $('stats').textContent = `${Math.round(frames * 1000 / (now - since))} fps, ${frame.people.length} people, physics ${(cost.sim / Math.max(1, cost.ticks)).toFixed(2)} ms per tick`; frames = 0; since = now; }
}
let samples = null;
build(); look('orbit'); $('message').textContent = ''; if (query.get('play') === '1') control(true); requestAnimationFrame(loop);
/** For tests, screenshots and Benchmarks/physical/browser.mjs. */
window.yard = {
  get world() { return world; }, get view() { return view; }, get me() { return me; }, get frame() { return frame; }, camera, renderer, player, control, look, built, pause: on => { paused = on; },
  rig, get mode() { return mode; }, view_from: (s, t, z) => { pass = null; spin = s; tilt = t; zoom = z; }, ready: () => [...view.figures.values()].every(f => f.ready),
  async measure(seconds) {
    samples = []; await new Promise(r => setTimeout(r, seconds * 1000)); const s = samples; samples = null; const mid = i => { const l = s.map(x => x[i]).sort((a, b) => a - b); return l[l.length >> 1]; }, gaps = s.slice(1).map((x, i) => x[0] - s[i][0]).sort((a, b) => a - b), ticks = s.reduce((n, x) => n + x[2], 0), sim = s.reduce((n, x) => n + x[1], 0);
    return { frames: s.length, fps: +((s.length - 1) * 1000 / (s.at(-1)[0] - s[0][0])).toFixed(1), frame_ms_p95: +gaps[Math.floor(gaps.length * 0.95)].toFixed(1), tick_ms: +(sim / Math.max(1, ticks)).toFixed(3), pose_ms: +mid(3).toFixed(2), render_ms: +mid(4).toFixed(2), triangles: renderer.info.render.triangles, draws: renderer.info.render.calls, wasm_mib: +(Physics.memory(J).reserved / 2 ** 20).toFixed(0), heap_mib: performance.memory ? +(performance.memory.usedJSHeapSize / 2 ** 20).toFixed(0) : null };
  },
};
