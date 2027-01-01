// SPDX-License-Identifier: Apache-2.0
// What a spectator adds to the picture and never to the simulation: a selection, markers, the ways that people and vehicles go, bookmarks, and how much of
// the page is shown. All of it is drawn on a flat canvas over the 3D view, so it looks the same with and without perspective and costs no draw call.
import * as T from './vendor/three.min.js';
import { DEFAULTS, LIMITS } from './viewpoint.js';

export const HUDS = ['full', 'minimal', 'hidden'];
export const SHOWN = { incidents: 'Incidents', units: 'Units', institutions: 'Institutions', names: 'Names', paths: 'Movement (debugging)', network: 'Road network (debugging)' };
const DEFAULT_SHOWN = { incidents: true, units: true, institutions: true, names: true, paths: false, network: false };
const STATUS = { station: 'At the station', patrolling: 'On patrol', responding: 'On the way to an incident', on_scene: 'At an incident', returning: 'On the way back' };
export const words = s => String(s ?? '').replaceAll('_', ' ');
const el = (tag, text = '', more = {}) => Object.assign(document.createElement(tag), { textContent: text }, more);
const store = (key, value) => { try { if (value === undefined) return JSON.parse(localStorage.getItem(key)); localStorage.setItem(key, JSON.stringify(value)); } catch { return null; } };

// --- choosing ------------------------------------------------------------------------------------------------------------------------------
/** The nearest thing to a click, or null. Whoever stands in front wins over what lies behind at about the same spot. */
export function pickAt(px, py, things) {
  let best = null, least = Infinity;
  for (const t of things) { const d = Math.hypot(t.px - px, t.py - py); if (!t.seen || d > t.reach) continue; const cost = d / t.reach + (t.depth || 0) * 0.35 + (t.rank || 0); if (cost < least) least = cost, best = t; }
  return best;
}
/** Everybody who belongs to a unit, and its vehicle. */
export const teamOf = (unit, all) => unit === undefined || unit === null || unit < 0 ? [] : [...all].filter(([, p]) => p.unit === unit).map(([k]) => k);

export class Selection {
  constructor() { this.items = []; }
  get first() { return this.items[0] || null; }
  has(key) { return this.items.some(i => i.key === key); }
  /** One, or with `add` one more; the same once again takes it out. */
  choose(item, add = false) { if (!item) { if (!add) this.items = []; return; } if (add) this.items = this.has(item.key) ? this.items.filter(i => i.key !== item.key) : [...this.items, item].slice(-24); else this.items = [item]; }
}

// --- bookmarks -----------------------------------------------------------------------------------------------------------------------------
export class Bookmarks {
  constructor(place, keep = store) { this.key = 'metro.views.' + place; this.keep = keep; const all = keep(this.key); this.all = Array.isArray(all) ? all.filter(b => b && typeof b.name === 'string' && b.view).slice(0, 9) : []; }
  add(name, view) { if (this.all.length >= 9) return -1; this.all.push({ name, view }); this.keep(this.key, this.all); return this.all.length; }
  remove(i) { this.all.splice(i, 1); this.keep(this.key, this.all); }
}

/** The settings of the camera as a panel. The city and the training yard show the same one. */
export function cameraPanel({ rig, changed, marks, shown = null, extras = [], bookmarks, go, now, keys }) {
  const box = el('section', '', { id: 'lens', hidden: true }); box.setAttribute('aria-label', 'Camera settings');
  const slider = (k, name, step, text) => { const l = el('label', name + ' '), i = el('input', '', { type: 'range', min: LIMITS[k][0], max: LIMITS[k][1], step, value: rig.set[k] }), o = el('output', text(rig.set[k])); i.oninput = () => { rig.set[k] = +i.value; o.textContent = text(+i.value); changed(); }; l.append(i, o); l.refresh = () => { i.value = rig.set[k]; o.textContent = text(rig.set[k]); }; return l; };
  const tick = (name, get, put) => { const l = el('label'), i = el('input', '', { type: 'checkbox', checked: get() }); i.onchange = () => { put(i.checked); changed(); i.blur(); }; l.append(i, ' ' + name); l.refresh = () => { i.checked = get(); }; return l; };
  const set = (k, name) => tick(name, () => rig.set[k], v => { rig.set[k] = v; });
  const times = v => v.toFixed(v < 1 ? 2 : 1) + '×', parts = [slider('speed', 'Speed', 0.1, times), slider('fov', 'Field of view', 1, v => Math.round(v) + '°'), slider('smooth', 'Softness', 0.1, times), slider('sense', 'Mouse', 0.1, times), set('flat', 'No perspective (O)'), set('collide', 'Stop at buildings'), set('track', 'Go to new incidents by itself (T)')];
  const list = el('ol'); list.className = 'views';
  const refresh = () => { parts.forEach(p => p.refresh()); list.replaceChildren(...bookmarks().all.map((b, i) => { const li = el('li'); li.append(el('button', b.name, { onclick: e => { e.target.blur(); go(b.view); }, title: `Shift+${i + 1}` }), el('button', 'Remove', { onclick: () => { bookmarks().remove(i); refresh(); } })); li.lastChild.setAttribute('aria-label', 'Remove ' + b.name); return li; })); };
  const save = () => { const n = bookmarks().all.length + 1; bookmarks().add(`View ${n}`, now()); refresh(); };
  box.append(el('h2', 'Camera'), ...parts, el('button', 'Reset', { onclick: () => { Object.assign(rig.set, DEFAULTS); refresh(); changed(); } }), el('h3', 'Bookmarks'), list, el('button', 'Save this view (B)', { onclick: e => { e.target.blur(); save(); } }));
  if (shown) { box.append(el('h3', 'Markers')); for (const [k, name] of Object.entries(SHOWN)) { const t = tick(name, () => shown[k], v => { shown[k] = v; marks?.(); }); parts.push(t); box.append(t); } }
  box.append(...extras); const help = el('details'); help.append(el('summary', 'Keys')); const dl = el('dl'); for (const [k, what] of keys) dl.append(el('dt', k), el('dd', what)); help.append(dl); box.append(help);
  document.body.append(box); refresh(); return { box, refresh, save, toggle: on => { box.hidden = !(on ?? box.hidden); refresh(); return !box.hidden; } };
}

/** Full, minimal, or nothing at all for a recording. The last one says once how to come back. */
export class Hud {
  constructor(changed = () => {}) { this.mode = 'full'; this.changed = changed; this.tip = el('p', '', { id: 'tip' }); this.tip.setAttribute('role', 'status'); document.body.append(this.tip); addEventListener('pointermove', () => { document.body.classList.remove('still'); clearTimeout(this.rest); if (this.mode === 'hidden') this.rest = setTimeout(() => document.body.classList.add('still'), 1500); }); }
  set(mode) { this.mode = HUDS.includes(mode) ? mode : 'full'; for (const m of HUDS) document.body.classList.toggle('hud-' + m, m === this.mode); if (this.mode === 'hidden') this.say('Press H to bring the display back', 1800); else document.body.classList.remove('still'); this.changed(this.mode); }
  next() { this.set(HUDS[(HUDS.indexOf(this.mode) + 1) % HUDS.length]); }
  say(text, time = 2200) { this.tip.textContent = text; this.tip.classList.add('on'); clearTimeout(this.timer); this.timer = setTimeout(() => this.tip.classList.remove('on'), time); }
}

// --- on the picture ------------------------------------------------------------------------------------------------------------------------
export class Spectator {
  /** @param o { canvas, lens, state, map, actors, latest, crowd, ground, get, view, follow, go } */
  constructor(o) {
    this.o = o; this.picked = new Selection(); this.shown = { ...DEFAULT_SHOWN, ...store('metro.markers') }; for (const k in this.shown) if (!(k in DEFAULT_SHOWN) || typeof this.shown[k] !== 'boolean') this.shown[k] = DEFAULT_SHOWN[k] ?? false;
    this.flat = el('canvas', '', { id: 'marks' }); this.flat.setAttribute('aria-hidden', 'true'); o.canvas.after(this.flat); this.pen = this.flat.getContext('2d');
    this.panel = el('section', '', { id: 'picked', hidden: true }); this.panel.setAttribute('aria-label', 'Selection'); document.body.append(this.panel);
    this.trails = new Map(); this.units = new Map(); this.asked = 0; this.told = null; this.P = new T.Vector3();
  }
  keep() { store('metro.markers', this.shown); }
  project(x, y, z) { const v = this.P.set(x, y, z).project(this.o.lens()); return { px: (v.x + 1) / 2 * this.w, py: (1 - v.y) / 2 * this.h, depth: v.z, seen: v.z > -1 && v.z < 1 && Math.abs(v.x) < 1.05 && Math.abs(v.y) < 1.05 }; }

  /** New positions from the simulation: units go evenly from one to the next, and the last places of everybody near are kept for their trails. */
  receive() {
    const S = this.o.state(), t = performance.now(), here = new Set();
    for (const u of S.units) { here.add(u.id); const m = this.units.get(u.id), at = m && this.spot(m); this.units.set(u.id, { u, x0: at?.x ?? u.x, z0: at?.z ?? u.y, x: u.x, z: u.y, t }); }
    for (const id of this.units.keys()) if (!here.has(id)) this.units.delete(id);
    for (const item of this.picked.items) this.seek(item);
    if (!this.shown.paths) { this.trails.clear(); return; }
    const latest = this.o.latest(); for (const [k, p] of latest) { const l = this.trails.get(k) || []; const e = l.at(-1); if (!e || Math.hypot(e[0] - p.x, e[1] - p.z) > 0.4) l.push([p.x, p.z, p.up]); if (l.length > 24) l.shift(); this.trails.set(k, l); }
    for (const k of this.trails.keys()) if (!latest.has(k)) this.trails.delete(k);
  }
  spot(m) { const k = Math.min(1, (performance.now() - m.t) / 450); return { x: m.x0 + (m.x - m.x0) * k, z: m.z0 + (m.z - m.z0) * k }; }
  /** Where to look for something chosen: where it is, or else where it was last. Reports are only about what is near the camera, so it has to go there first. */
  seek(item) { const w = this.where(item); if (w) item.last = { x: w.x, y: w.y, z: w.z }; return w || item?.last || null; }
  /** Where something chosen is now, as { x, y, z, yaw, person }, or null when the simulation no longer reports it here. */
  where(item) {
    if (!item) return null; const { actors, crowd, latest, ground } = this.o, a = actors.get(item.key);
    if (a?.x !== undefined) return { x: a.object.position.x, y: a.object.position.y, z: a.object.position.z, yaw: a.v > 0.6 ? -a.yaw : undefined, person: !!a.person };
    const c = crowd?.at(item.key) || latest().get(item.key); if (c) return { x: c.x, y: c.y !== undefined && c.floor !== undefined ? c.floor : ground(c.x, c.z, c.up), z: c.z, person: !!item.person };
    if (item.unit >= 0) { /* whoever got into a vehicle is where it is */ for (const v of actors.values()) if (!v.person && v.p?.unit === item.unit && v.x !== undefined) return { x: v.object.position.x, y: v.object.position.y, z: v.object.position.z, yaw: v.v > 0.6 ? -v.yaw : undefined }; const m = this.units.get(item.unit); if (m) { const s = this.spot(m); return { ...s, y: ground(s.x, s.z) }; } }
    return null;
  }
  /** What is chosen, with its place at that moment: the camera may be gone before the next report comes. */
  item(k, p) { const last = { x: p.x, y: this.o.ground(p.x, p.z, p.up), z: p.z }; return p.person ? { key: k, last, person: true, id: p.id, officer: !!p.officer, unit: p.unit ?? -1 } : p.unit !== undefined ? { key: k, last, unit: p.unit, id: p.id } : { key: k, last, id: p.id, unit: -1 }; }
  /** Things on the screen that can be chosen. */
  things() {
    const out = [], { ground } = this.o, S = this.o.state();
    for (const [k, p] of this.o.latest()) { const w = this.where({ key: k, person: p.person }) || { x: p.x, y: ground(p.x, p.z, p.up), z: p.z }, foot = this.project(w.x, w.y, w.z), top = this.project(w.x, w.y + (p.person ? 1.8 : 1.5), w.z), s = Math.hypot(top.px - foot.px, top.py - foot.py); out.push({ px: (foot.px + top.px) / 2, py: (foot.py + top.py) / 2, depth: foot.depth, seen: foot.seen || top.seen, reach: Math.max(p.person ? 9 : 11, s * (p.person ? 0.6 : 1.3)), item: this.item(k, p), rank: p.person ? 0 : 0.15 }); }
    if (this.marking()) {
      if (this.shown.units) for (const m of this.units.values()) if (m.u.status !== 'station') { const s = this.spot(m); out.push({ ...this.project(s.x, ground(s.x, s.z) + 3, s.z), reach: 13, item: { key: 'u:' + m.u.id, unit: m.u.id }, rank: 0.3 }); }
      if (this.shown.incidents) for (const i of S.incidents) out.push({ ...this.project(i.x, ground(i.x, i.y) + 6, i.y), reach: 15, incident: i, rank: 0.2 });
    }
    return out;
  }
  marking() { const v = this.o.view(); return v === 'strategic' || v === 'tactical' || v === 'free' || v === 'follow'; }
  /** @returns what was hit: a selection or an incident, or null */
  click(px, py, add) { const hit = pickAt(px, py, this.things()); if (hit?.incident) return hit; this.picked.choose(hit?.item || null, add); this.told = null; this.tell(true); return hit; }
  team() { const f = this.picked.first; if (!(f?.unit >= 0)) return; const all = [...this.o.latest()].filter(([, p]) => p.unit === f.unit); this.picked.items = [f, ...all.filter(([k]) => k !== f.key).map(([k, p]) => this.item(k, p))]; this.told = null; this.tell(true); }
  clear() { this.picked.choose(null); this.tell(true); }

  /** The panel about what is chosen. It asks the simulation for the same details as the files of the command centre. */
  async tell(now = false) {
    const f = this.picked.first, box = this.panel; if (!f) { box.hidden = true; return; }
    if (!now && performance.now() - this.asked < 2500) return; this.asked = performance.now();
    const S = this.o.state(), u = f.unit >= 0 && S.units.find(u => u.id === f.unit), p = this.o.latest().get(f.key), agency = i => S.agencies.find(a => a.id === i)?.name || '', ask = (kind, id) => this.o.get(`/api/detail?kind=${kind}&id=${id}`).catch(() => null), rows = []; let title = '', people = [];
    if (this.picked.items.length > 1) { const n = this.picked.items.filter(i => i.person).length, v = this.picked.items.length - n; rows.push(['Chosen', [n && `${n} ${n === 1 ? 'person' : 'people'}`, v && `${v} ${v === 1 ? 'vehicle' : 'vehicles'}`].filter(Boolean).join(', ')]); }
    if (f.person) {
      const d = await ask(f.officer ? 'member' : 'civilian', f.id); title = d?.name || (f.officer ? 'Officer' : 'Resident');
      if (f.officer) rows.push(['Service', agency(d?.agency)], ['Rank', words(d?.rank)], ['Division', d?.division_name], ['Unit', u?.callsign]); else rows.push(['Age', d?.age], ['On the way to', d?.destination]);
      rows.push(['Doing', words(p?.doing) || (p ? 'Walking or waiting' : 'Out of sight')], ['Condition', d?.health === undefined ? '' : d.health >= 0.995 ? 'Well' : d.health > 0.7 ? 'Lightly hurt' : d.health > 0 ? 'Hurt' : 'Dead'], ['Fatigue', d?.fatigue]);
    } else {
      const c = u && await ask('crew', u.id); title = u?.callsign || p?.callsign || words(p?.vehicle) || 'Vehicle'; rows.push(['Service', u && agency(u.agency)], ['Status', u ? STATUS[u.status] || words(u.status) : p?.airborne ? 'In the air' : p?.moving ? 'Driving' : 'Standing'], ['Vehicle', words(u?.vehicle || p?.vehicle)], ['Readiness', c?.readiness === undefined ? '' : Math.round(c.readiness * 100) + ' %']); people = c?.officers || [];
    }
    if (this.picked.first !== f) return;
    const key = JSON.stringify([title, rows, people.map(o => [o.name, o.health])]); if (key === this.told) return; this.told = key;
    const dl = el('dl'); for (const [k, v] of rows) if (v || v === 0) dl.append(el('dt', k), el('dd', v)); const does = el('div', '', { className: 'does' }), act = (name, title_, f_) => el('button', name, { title: title_, onclick: e => { e.target.blur(); f_(); } });
    does.append(act('Follow this', 'Key F', () => this.o.follow()), act('Go there', 'Key G', () => this.o.go())); if (f.unit >= 0) does.append(act('Whole team', 'Everybody of this unit', () => this.team())); does.append(act('Close', 'Key Esc', () => this.clear()));
    const crew = el('ul'); crew.append(...people.map(o => el('li', `${o.name}, ${words(o.rank)}${o.health < 0.995 ? ', hurt' : ''}`))); box.replaceChildren(el('h2', title), dl, ...(people.length ? [el('h3', 'Crew'), crew] : []), does); box.hidden = false;
  }

  draw(hud) {
    const c = this.flat, g = this.pen, r = Math.min(2, devicePixelRatio); this.w = innerWidth; this.h = innerHeight;
    if (c.width !== Math.floor(this.w * r) || c.height !== Math.floor(this.h * r)) { c.width = Math.floor(this.w * r); c.height = Math.floor(this.h * r); }
    const wants = hud !== 'hidden' && (this.picked.items.length || this.marking() && (this.shown.incidents || this.shown.units || this.shown.institutions) || this.shown.paths || this.shown.network); if (!wants) { if (this.dirty) g.clearRect(0, 0, c.width, c.height); this.dirty = false; return; }
    this.dirty = true; g.setTransform(r, 0, 0, r, 0, 0); g.clearRect(0, 0, this.w, this.h); g.font = '12px "Segoe UI", "Noto Sans", sans-serif'; g.textBaseline = 'middle'; this.boxes = [];
    if (this.shown.network) this.network(); if (this.shown.paths) this.paths(); if (this.marking()) this.markers(); this.rings();
  }
  label(x, y, text, strong) { // where one is already, no second one is written over it
    const g = this.pen, w = g.measureText(text).width + 10, b = [x + 11, y - 9, w, 18]; if (!strong && this.boxes.some(o => b[0] < o[0] + o[2] && b[0] + b[2] > o[0] && b[1] < o[1] + o[3] && b[1] + b[3] > o[1])) return; this.boxes.push(b);
    g.fillStyle = '#13211cd0'; g.beginPath(); g.roundRect(...b, 4); g.fill(); g.fillStyle = '#f2f6f3'; g.fillText(text, b[0] + 5, y);
  }
  markers() {
    const g = this.pen, S = this.o.state(), { ground, map } = this.o, high = this.o.view() === 'strategic', eye = this.o.lens().position, colour = id => { const a = S.agencies.find(a => a.id === id); return typeof a?.colour === 'string' ? a.colour : a?.colour !== undefined ? '#' + Number(a.colour).toString(16).padStart(6, '0') : '#6fb7ff'; };
    const near = (x, z, d) => high || Math.hypot(x - eye.x, z - eye.z) < d;
    if (this.shown.incidents) for (const i of S.incidents) { const p = this.project(i.x, ground(i.x, i.y) + 6, i.y); if (!p.seen) continue; g.fillStyle = i.lawful ? '#6fb7ff' : '#ff6b57'; g.strokeStyle = '#0c1a15'; g.lineWidth = 2; g.beginPath(); g.moveTo(p.px, p.py - 9); g.lineTo(p.px + 9, p.py); g.lineTo(p.px, p.py + 9); g.lineTo(p.px - 9, p.py); g.closePath(); g.stroke(); g.fill(); if (this.shown.names) this.label(p.px, p.py, words(i.type)); }
    if (this.shown.units) for (const m of this.units.values()) { if (m.u.status === 'station') continue; const s = this.where({ key: 'u:' + m.u.id, unit: m.u.id }); if (!s || !near(s.x, s.z, 900)) continue; const p = this.project(s.x, s.y + 3, s.z); if (!p.seen) continue; g.beginPath(); g.arc(p.px, p.py, 6, 0, 7); g.fillStyle = colour(m.u.agency); g.fill(); g.lineWidth = 2; g.strokeStyle = m.u.status === 'responding' ? '#ffd166' : m.u.status === 'on_scene' ? '#ff6b57' : '#f2f6f3'; g.stroke(); if (this.shown.names && (high || this.picked.has('u:' + m.u.id) || Math.hypot(s.x - eye.x, s.z - eye.z) < 160)) this.label(p.px, p.py, m.u.callsign); }
    if (this.shown.institutions) for (const b of this.places ||= map().buildings.filter(b => b.agency >= 0)) { if (!near(b.x, b.y, 500)) continue; const p = this.project(b.x, (b.z || 0) + b.floors * 3.4 + 4, b.y); if (!p.seen) continue; g.fillStyle = colour(b.agency); g.strokeStyle = '#0c1a15'; g.lineWidth = 2; g.beginPath(); g.rect(p.px - 5, p.py - 5, 10, 10); g.stroke(); g.fill(); if (this.shown.names) this.label(p.px, p.py, b.name); }
  }
  rings() {
    const g = this.pen, { ground } = this.o; g.lineWidth = 2.5;
    this.picked.items.forEach((it, n) => { const w = this.where(it); if (!w) return; const r = w.person ? 0.6 : 2.9; g.strokeStyle = n ? '#8fd3bb' : '#ffd166'; g.beginPath(); let on = false; for (let i = 0; i <= 28; i++) { const a = i / 28 * 2 * Math.PI, p = this.project(w.x + Math.cos(a) * r, w.y + 0.12, w.z + Math.sin(a) * r); if (!p.seen) { on = false; continue; } if (on) g.lineTo(p.px, p.py); else g.moveTo(p.px, p.py), on = true; } g.stroke(); });
  }
  /** Where everybody near has just been, and which way they face. */
  paths() {
    const g = this.pen, { ground } = this.o; g.lineWidth = 1.5;
    for (const [k, l] of this.trails) { const q = this.o.latest().get(k); g.strokeStyle = q?.officer || q?.unit !== undefined ? '#6fb7ff' : q?.person ? '#ffa25e' : '#e6d36a'; const w = this.where({ key: k, person: q?.person }), all = w ? [...l.slice(0, -1), [w.x, w.z, w.y]] : l; g.beginPath(); let on = false; for (const [x, z, up] of all) { const p = this.project(x, (up ?? ground(x, z)) + 0.15, z); if (!p.seen) { on = false; continue; } if (on) g.lineTo(p.px, p.py); else g.moveTo(p.px, p.py), on = true; } g.stroke(); if (w && q) { const a = this.project(w.x, w.y + 0.15, w.z), b = this.project(w.x + Math.cos(q.h) * 2.2, w.y + 0.15, w.z + Math.sin(q.h) * 2.2); if (a.seen && b.seen) { g.beginPath(); g.moveTo(a.px, a.py); g.lineTo(b.px, b.py); g.setLineDash([3, 3]); g.stroke(); g.setLineDash([]); } } }
  }
  /** The roads as the simulation plans on them: every edge with its course. */
  network() {
    const g = this.pen, { ground, map } = this.o, eye = this.o.lens().position; g.lineWidth = 1.5; g.strokeStyle = '#8fd3bbb0';
    for (const e of map().edges) { if (Math.min(Math.hypot(e.x1 - eye.x, e.y1 - eye.z), Math.hypot(e.x2 - eye.x, e.y2 - eye.z)) > (this.o.view() === 'strategic' ? 3000 : 450)) continue; const pts = [[e.x1, e.y1]]; for (let i = 0; e.course && i + 6 < e.course.length; i += 7) pts.push([e.course[i], e.course[i + 1], e.course[i + 2]]); pts.push([e.x2, e.y2]); g.beginPath(); let on = false; for (const [x, z, up] of pts) { const p = this.project(x, (up ?? ground(x, z)) + 0.3, z); if (!p.seen) { on = false; continue; } if (on) g.lineTo(p.px, p.py); else g.moveTo(p.px, p.py), on = true; } g.stroke(); }
  }
}
