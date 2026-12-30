// SPDX-License-Identifier: Apache-2.0
// Draws physical damage and reconstruction. Everything here is derived from /api/sites, which the simulation computes from its damage
// records, so the same record gives the same picture after a camera change, a reload or a restored save. This file keeps no damage.
import * as T from './vendor/three.min.js';

const WALLS = { masonry: 'fracture_masonry', concrete: 'fracture_concrete', timber: 'fracture_timber', cladding: 'fracture_cladding', asphalt: 'fracture_asphalt', glass: 'fracture_glass', bodywork: 'fracture_cladding', furniture: 'fracture_timber' };
const MATERIALS = ['glass', 'masonry', 'concrete', 'timber', 'cladding', 'asphalt', 'bodywork', 'furniture'];
const GROUND = 0.1, STOREY = 3.6, MAX_SMOKE = 1400, MAX_FIRE = 700, SHAPES = 3;
/** Repeatable 0..1 number, so that no visit looks different from the last. */
const noise = (a, b = 0, c = 0) => { let x = Math.imul(a + 1, 0x9E3779B1) ^ Math.imul(b + 1, 0x85EBCA77) ^ Math.imul(c + 1, 0xC2B2AE3D); x = Math.imul(x ^ (x >>> 15), 0x2C1B3C6D); x = Math.imul(x ^ (x >>> 12), 0x297A2D39); return ((x ^ (x >>> 15)) >>> 0) / 2 ** 32; };
/** Depth of a dent in metres. The same curve as physics::panelDent. */
const panelDent = s => 0.45 * s * s + 0.05 * s;
/** Index of the outward direction: 0 faces -y, 1 +x, 2 +y, 3 -x, as in the simulation. */
const c4 = (nx, nz) => Math.abs(nx) > Math.abs(nz) ? (nx > 0 ? 1 : 3) : nz > 0 ? 2 : 0;
/** The upright outer faces of a building as rectangles around its origin, sorted by direction. */
function outerWalls(geometries, matrix) {
  const out = [[], [], [], []], p = [0, 1, 2].map(() => new T.Vector3()), n = new T.Vector3(), e = matrix.elements;
  for (const geo of geometries) {
    const g = flatten(geo).attributes.position;
    for (let i = 0; i < g.count; i += 3) {
      p.forEach((v, k) => v.fromBufferAttribute(g, i + k).applyMatrix4(matrix));
      n.copy(p[1]).sub(p[0]).cross(p[2].clone().sub(p[0]));
      if (n.length() < 4) continue; // columns, signs and flagpoles are not walls
      n.normalize();
      if (Math.abs(n.y) > 0.2) continue;
      const side = c4(n.x, n.z), nx = [0, 1, 0, -1][side], nz = [-1, 0, 1, 0][side], u = p.map(v => (v.x - e[12]) * -nz + (v.z - e[14]) * nx), y = p.map(v => v.y - GROUND);
      out[side].push({ lo: Math.min(...u), hi: Math.max(...u), bottom: Math.min(...y), top: Math.max(...y), out: (p[0].x - e[12]) * nx + (p[0].z - e[14]) * nz });
    }
  }
  return out;
}
const flatten = geo => geo.index ? geo.toNonIndexed() : geo.clone();
const box = (x, y, z) => flatten(new T.BoxGeometry(x, y, z));

/** Collects many small pieces into one mesh per material. */
class Batch {
  constructor() { this.parts = new Map(); }
  add(material, geo, matrix) { if (!this.parts.has(material)) this.parts.set(material, []); this.parts.get(material).push([geo, matrix]); }
  build(group) {
    const v = new T.Vector3(), nm = new T.Matrix3();
    for (const [material, list] of this.parts) {
      const n = list.reduce((s, [g]) => s + g.attributes.position.count, 0), position = new Float32Array(n * 3), normal = new Float32Array(n * 3);
      let o = 0;
      for (const [g, m] of list) {
        const p = g.attributes.position, q = g.attributes.normal;
        nm.getNormalMatrix(m);
        for (let i = 0; i < p.count; i++, o += 3) { v.fromBufferAttribute(p, i).applyMatrix4(m).toArray(position, o); v.fromBufferAttribute(q, i).applyMatrix3(nm).normalize().toArray(normal, o); }
      }
      const geo = new T.BufferGeometry();
      geo.setAttribute('position', new T.BufferAttribute(position, 3)); geo.setAttribute('normal', new T.BufferAttribute(normal, 3));
      const mesh = new T.Mesh(geo, material); mesh.castShadow = mesh.receiveShadow = true; group.add(mesh);
    }
  }
}

const rough = (color, roughness = 0.95, extra = {}) => new T.MeshStandardMaterial({ color, roughness, ...extra });
const HOLE = rough(0x0b0a09, 1), HOLE_DEEP = rough(0x1a1613, 1), SLAB = rough(0x5d5a55), EARTH = rough(0x3a2f24, 1), SOOT = rough(0x14110f, 1), SHARD = rough(0x9fb4bd, 0.08, { metalness: 0.2 }), FRESH_ROAD = rough(0x1b1c1e, 0.85), BOARD = rough(0xa58a5e);
const EMBER = new T.MeshStandardMaterial({ color: 0x200a02, emissive: 0xff5a12, emissiveIntensity: 2.2, roughness: 1 });

/**
 * city: { flat(id, lod), instances(parent, id, lod, matrices), standing(id) -> { matrix, kind, shade } of a building, map }
 */
export class Destruction {
  constructor(scene, city) {
    this.city = city; this.sites = new Map(); this.queue = []; this.pieces = {}; this.windows = {}; this.falling = [];
    this.newest = null; this.asked = null; this.busy = false; this.generation = 0;
    this.root = new T.Group(); this.equipment = new T.Group(); scene.add(this.root, this.equipment);
    this.lights = [0, 1].map(() => { const l = new T.PointLight(0xff7a2a, 0, 45, 1.6); scene.add(l); return l; });
    this.effects(scene);
  }
  /** Forget everything that was drawn. The next poll brings it back from the simulation. */
  reset() { this.generation++; for (const s of this.sites.values()) this.drop(s); this.sites.clear(); this.queue = []; this.falling = []; this.windows = {}; this.newest = null; this.equipmentKey = ''; }
  drop(s) { this.root.remove(s.group); s.group.traverse(o => { if (o.isMesh && !o.userData.shared) o.geometry.dispose(); }); this.falling = this.falling.filter(f => f.site !== s); }

  /** Ask for the damage around a point. Sites beyond the simulation's budget are dropped here and rebuilt when they return. */
  async update(x, z, now) {
    if (this.busy) return;
    this.busy = true;
    const generation = this.generation;
    try {
      const reply = await fetch(`/api/sites?x=${x.toFixed(1)}&y=${z.toFixed(1)}`), list = reply.ok ? await reply.json() : null;
      if (!list || generation !== this.generation) return;
      const first = this.newest === null || now < this.clock, seen = new Set();
      this.clock = now;
      for (const d of list) {
        seen.add(d.id);
        const key = JSON.stringify([d.stage, d.cells, d.pieces.length, d.severity, d.fire > 0]), old = this.sites.get(d.id);
        if (old && old.key === key) { old.data = d; continue; }
        const fresh = !first && (d.id > this.newest || (old && d.pieces.length > old.data.pieces.length));
        this.queue = this.queue.filter(q => q.d.id !== d.id);
        this.queue.push({ d, key, fresh });
      }
      for (const [id, s] of this.sites) if (!seen.has(id)) { this.drop(s); this.sites.delete(id); }
      this.queue = this.queue.filter(q => seen.has(q.d.id));
      this.newest = Math.max(this.newest ?? -1, ...list.map(d => d.id));
      this.list = list;
      await this.work(list, generation);
      this.burn(list);
    } finally { this.busy = false; }
  }
  /** One site per frame, so that arriving in a damaged district does not stall the view. */
  async frame(dt, running) {
    this.time = (this.time || 0) + (running ? dt : 0);
    this.uniforms.time.value = this.time;
    for (const l of this.lights) if (l.userData.base) l.intensity = l.userData.base * (0.8 + 0.2 * Math.sin(this.time * 11 + l.userData.base) * Math.sin(this.time * 7.3));
    this.fall(dt * (running ? 1 : 0));
    if (this.building || !this.queue.length) return; // nearest first
    this.building = true;
    const q = this.queue.shift(), generation = this.generation;
    try {
      const site = await this.draw(q.d, q.fresh && running); // nothing falls while time stands still
      if (generation !== this.generation) return;
      const old = this.sites.get(q.d.id);
      if (old) this.drop(old);
      this.root.add(site.group); this.sites.set(q.d.id, Object.assign(site, { key: q.key, data: q.d }));
    } finally { this.building = false; }
  }

  // --- pre-fractured pieces -------------------------------------------------------------------------------------------------------------
  /** The pieces of a panel, with the face toward +X (or up, for a slab), and their centres. */
  async panel(material) {
    return this.pieces[material] ||= this.city.flat(WALLS[material], 1).then(list => {
      // The exporter splits a piece per finish, so parts with the same centre line belong together.
      const groups = new Map();
      for (const [geo, mat, name] of list) { const k = name.match(/piece_\d+/)[0]; if (!groups.has(k)) groups.set(k, []); groups.get(k).push([flatten(geo), mat]); }
      const whole = new T.Box3(), out = [];
      for (const parts of groups.values()) {
        const b = new T.Box3();
        for (const [g] of parts) { g.computeBoundingBox(); b.union(g.boundingBox); }
        whole.union(b); out.push({ parts, centre: b.getCenter(new T.Vector3()), size: b.getSize(new T.Vector3()) });
      }
      return { pieces: out, size: whole.getSize(new T.Vector3()) };
    });
  }
  /** Every pane of a building model, found once per model: rectangles made of glass that face outward. */
  async panes(kind) {
    return this.windows[kind] ||= this.city.flat(kind, this.city.lod()).then(list => {
      const out = [], known = new Set(), a = new T.Vector3(), b = new T.Vector3(), c = new T.Vector3();
      for (const [geo, mat] of list) {
        if (!/glass/i.test(mat.name)) continue;
        const g = flatten(geo).attributes.position;
        for (let i = 0; i < g.count; i += 3) {
          a.fromBufferAttribute(g, i); b.fromBufferAttribute(g, i + 1); c.fromBufferAttribute(g, i + 2);
          const lo = a.clone().min(b).min(c), hi = a.clone().max(b).max(c), n = b.clone().sub(a).cross(c.clone().sub(a)).normalize();
          const across = Math.abs(n.x) > 0.9 ? 'z' : Math.abs(n.z) > 0.9 ? 'x' : null;
          if (!across || hi[across] - lo[across] < 0.35 || hi.y - lo.y < 0.35) continue;
          const at = lo.clone().add(hi).multiplyScalar(0.5), key = [at.x, at.y, at.z, n.x, n.z].map(v => v.toFixed(2)).join();
          if (known.has(key)) continue; // the other triangle of the same rectangle
          known.add(key);
          const w = hi[across] - lo[across], h = hi.y - lo.y, nw = Math.ceil(w / 3), nh = Math.ceil(h / 3.4);
          for (let k = 0; k < nw * nh; k++) {
            const p = at.clone(); p[across] += w * ((k % nw + 0.5) / nw - 0.5); p.y += h * ((Math.floor(k / nw) + 0.5) / nh - 0.5);
            out.push({ at: p, normal: n, w: w / nw, h: h / nh, across });
          }
        }
      }
      return out;
    });
  }

  async draw(d, fresh) {
    const site = { group: new T.Group(), facing: null }, batch = new Batch();
    // Everything is laid out around the height of the place; a building that stands askew is worked on in its own axes.
    site.group.position.y = d.z || 0;
    if (d.kind === 'building') { await this.wall(d, batch, site); }
    else if (d.kind === 'road') await this.road(d, batch);
    batch.build(site.frame ? (site.group.add(site.frame), site.frame) : site.group);
    await this.debris(d, site, fresh);
    return site;
  }

  async wall(d, batch, site) {
    const b = await this.city.standing(d.target);
    if (!b) return;
    if (b.heading) {
      const e = b.matrix.elements, x0 = e[12], z0 = e[14], c = Math.cos(b.heading), s = Math.sin(b.heading), turn = (x, z) => [x * c + z * s, z * c - x * s];
      const f = site.frame = new T.Group(); f.position.set(x0, 0, z0); f.rotation.y = -b.heading; f.updateMatrix();
      b.matrix = new T.Matrix4().makeTranslation(x0, d.z || 0, z0).multiply(new T.Matrix4().makeRotationY(-b.heading)).invert().multiply(b.matrix);
      d = { ...d, cells: d.cells.map(q => { q = [...q]; [q[6], q[7]] = turn(q[6] - x0, q[7] - z0); q[11] -= b.heading; return q; }) };
    }
    const [panel, pane, panes, shell] = await Promise.all([this.panel(d.material), this.panel('glass'), this.panes(b.kind), this.city.flat(b.kind, 2)]);
    const faces = outerWalls(shell.map(s => s[0]), b.matrix), wall = shell.map(s => s[1]).find(m => /brick|limestone|render|concrete|panel|MI_(Apt|Skysc|House|farm|Farm)\d+$/.test(m.name)) || rough(0x8a8781);
    const skin = wall.clone(); skin.color.multiply(b.shade);
    const patch = wall.clone(); patch.color.multiply(b.shade).lerp(new T.Color(0xffffff), 0.12); // new work is a little cleaner than the old
    const scale = new T.Vector3().setFromMatrixScale(b.matrix);
    const world = panes.map(p => ({ at: p.at.clone().applyMatrix4(b.matrix), normal: p.normal.clone().transformDirection(b.matrix), w: p.w * scale[p.across], h: p.h * scale.y }));
    for (const [cell, , , , , , x, y, z, width, height, heading, skinLost, bodyLost, repaired] of d.cells) {
      const nx = Math.cos(heading), nz = Math.sin(heading), tx = -nz, tz = nx, yaw = -heading;
      // Lateral and vertical position of a point relative to this component, and how far it stands out from the wall line.
      const local = p => [(p.x - x) * tx + (p.z - y) * tz, p.y - GROUND - z, (p.x - x) * nx + (p.z - y) * nz];
      const walls = faces[c4(nx, nz)], here = (x - b.matrix.elements[12]) * tx + (y - b.matrix.elements[14]) * tz, line = (x - b.matrix.elements[12]) * nx + (y - b.matrix.elements[14]) * nz;
      const reach = (u, v) => { let best = null; for (const f of walls) if (u >= f.lo && u <= f.hi && v >= f.bottom && v <= f.top && (best === null || f.out > best)) best = f.out; return best; };
      /** How far the wall stands out at a point, or null where there is no wall: above the roof line, beside a wing, over an edge. */
      const surface = (u, v) => { const l = reach(here + u - 0.25, z + v), m = reach(here + u + 0.25, z + v); return l === null || m === null || l < line - 18 ? null : Math.max(l, m) - line; };
      const put = (u, v, out, sx, sy, sz, tilt = 0) => new T.Matrix4().compose(new T.Vector3(x + tx * u + nx * out, GROUND + z + v, y + tz * u + nz * out), new T.Quaternion().setFromEuler(new T.Euler(tilt, yaw, 0, 'YXZ')), new T.Vector3(sx, sy, sz));
      const mine = world.filter(p => { const [u, v] = local(p.at); return p.normal.x * nx + p.normal.z * nz > 0.7 && Math.abs(u) <= width / 2 && Math.abs(v) <= height / 2; });
      // Walls: tile the component with panels and take out the pieces nearest to where it was struck.
      const gone = [];
      if (bodyLost > 0.03) {
        const nu = Math.max(1, Math.round(width / panel.size.z)), nv = Math.max(1, Math.round(height / panel.size.y)), mw = width / nu, mh = height / nv, su = mw / panel.size.z, sv = mh / panel.size.y;
        const cu = (noise(d.id, cell, 1) - 0.5) * 0.3, cv = (noise(d.id, cell, 2) - 0.5) * 0.3, all = [];
        for (let i = 0; i < nu * nv; i++) {
          const u = ((i % nu + 0.5) / nu - 0.5) * width, v = (Math.floor(i / nu) / nv - 0.5) * height;
          panel.pieces.forEach((p, k) => {
            const pu = u - p.centre.z * su, pv = v + p.centre.y * sv;
            all.push({ p, u, v, pu, pv, rank: Math.hypot(pu / width - cu, pv / height - cv) * (0.86 + 0.28 * noise(d.id * 64 + cell, i, k)), k: i * 64 + k });
          });
        }
        all.sort((p, q) => p.rank - q.rank);
        const lost = Math.round(all.length * Math.min(0.92, 0.06 + 0.86 * bodyLost)), rim = Math.round(3 + Math.sqrt(lost) * 2.2), mended = Math.round(lost * repaired);
        const at = surface, thin = 0.10 / panel.size.x;
        all.slice(0, lost + (repaired < 1 ? rim : 0)).forEach((q, n) => {
          const out = at(q.pu, q.pv);
          if (out === null) return; // above the roof line or beside a set-back wing
          const last = n >= lost, built = !last && n >= lost - mended; // rebuilt from the edge inward
          if (last && mine.some(w => { const [u, v] = local(w.at); return Math.abs(u - q.pu) < w.w / 2 + 0.2 && Math.abs(v - q.pv) < w.h / 2 + 0.2; })) return;
          const material = last || built ? null : (Math.abs((q.pv + z) / STOREY - Math.round((q.pv + z) / STOREY)) < 0.13 ? SLAB : noise(q.k, d.id) < 0.3 ? HOLE_DEEP : HOLE);
          const proud = last ? 0.13 + 0.12 * noise(q.k, 5) : built ? 0.12 : 0.10;
          // A cracked piece still hangs at the edge of the hole, a little loose.
          const m = put(q.u, q.v, out + proud, last ? 0.9 : thin, sv, su, 0);
          if (last) m.multiply(new T.Matrix4().makeTranslation(q.p.centre.x, q.p.centre.y, q.p.centre.z)).multiply(new T.Matrix4().makeRotationFromEuler(new T.Euler((noise(q.k, 7) - 0.5) * 0.16, (noise(q.k, 8) - 0.5) * 0.14, (noise(q.k, 9) - 0.5) * 0.14))).multiply(new T.Matrix4().makeTranslation(-q.p.centre.x, -q.p.centre.y, -q.p.centre.z));
          for (const [geo, own] of q.p.parts) batch.add(material || (built ? patch : /brick_pale|dark|timber|steel/.test(own.name) ? own : skin), geo, m);
          if (!last && !built) gone.push([q.pu, q.pv]);
        });
        if (d.cause === 'fire' && repaired < 1) for (let k = 0; k < 5; k++) this.soot(batch, put, at, cu * width + (noise(cell, k, d.id) - 0.5) * width * 0.8, (cv + 0.2) * height + k * 0.7, cell * 8 + k);
      }
      if (bodyLost > 0.03 && (!site.facing || bodyLost > site.facing.body)) site.facing = { body: bodyLost };
      // Windows: the pane breaks into the same shards every time, and some stay in the frame.
      mine.forEach((w, i) => {
        const [u, v, out] = local(w.at);
        if (noise(d.id * 16 + 3, cell, i) >= skinLost * 1.02 || noise(d.id * 16 + 4, cell, i) < repaired) return;
        if (gone.some(([a, b]) => Math.abs(a - u) < 0.9 && Math.abs(b - v) < 0.9)) return; // the wall around it is gone too
        batch.add(d.fire > 0 && noise(d.id, i, 6) < 0.6 ? EMBER : HOLE, this.pane ||= box(0.02, 1, 1), put(u, v, out + 0.012, 1, w.h, w.w));
        pane.pieces.forEach((p, k) => {
          const edge = Math.max(Math.abs(p.centre.z / pane.size.z), Math.abs(p.centre.y / pane.size.y - 0.5)) * 2;
          if (noise(cell * 512 + i, k, d.id) < edge * 0.75 - 0.12) for (const [geo] of p.parts) batch.add(SHARD, geo, put(u, v - w.h / 2, out + 0.035, 1, w.h / pane.size.y, w.w / pane.size.z, 0));
        });
        if (d.cause === 'fire') this.soot(batch, put, () => out, u, v + w.h * 0.62, i);
      });
    }
  }
  /** Height of the ground at a place, where the city has relief. */
  up(x, z, about = 0) { return this.city.ground ? this.city.ground(x, z, about) : about; }
  slope(x, z, heading, length, about) { if (!this.city.ground) return 0; const c = Math.cos(heading) * length / 2, s = Math.sin(heading) * length / 2; return Math.atan2(this.up(x + c, z + s, about) - this.up(x - c, z - s, about), length); }
  soot(batch, put, at, u, v, k) {
    const out = at(u, v);
    if (out !== null) batch.add(this.sootMaterial ||= new T.MeshStandardMaterial({ color: 0x0c0a09, roughness: 1, transparent: true, opacity: 0.4, depthWrite: false }), this.smear ||= flatten(new T.CircleGeometry(1, 9)).rotateY(Math.PI / 2), put(u, v, out + 0.16, 1, 0.9 + 0.8 * noise(k, 1), 0.7 + 0.5 * noise(k, 2)));
  }

  async road(d, batch) {
    const panel = await this.panel('asphalt');
    for (const [cell, , , , , , x, y, , length, width, heading, , lost, repaired] of d.cells) {
      const nu = Math.max(1, Math.round(length / panel.size.x)), nv = Math.max(1, Math.round(width / panel.size.z)), su = length / nu / panel.size.x, sv = width / nv / panel.size.z, all = [];
      const cu = (noise(d.id, cell, 1) - 0.5) * 0.4, cv = (noise(d.id, cell, 2) - 0.5) * 0.4, frame = new T.Matrix4().makeRotationY(-heading).multiply(new T.Matrix4().makeRotationZ(this.slope(x, y, heading, length, d.z))).setPosition(x, this.up(x, y, d.z) - (d.z || 0), y);
      for (let i = 0; i < nu * nv; i++) panel.pieces.forEach((p, k) => {
        const u = ((i % nu + 0.5) / nu - 0.5) * length, v = ((Math.floor(i / nu) + 0.5) / nv - 0.5) * width;
        all.push({ p, u, v, rank: Math.hypot((u + p.centre.x * su) / length - cu, (v + p.centre.z * sv) / width - cv) * (0.8 + 0.4 * noise(d.id * 64 + cell, i, k)), k: i * 64 + k });
      });
      all.sort((p, q) => p.rank - q.rank);
      const gone = Math.round(all.length * Math.min(0.7, 0.6 * lost)), rim = Math.round(4 + all.length * 0.3 * Math.sqrt(lost)), mended = Math.round((gone + rim) * repaired);
      all.slice(0, gone + rim).forEach((q, n) => {
        const built = n >= gone + rim - mended, broken = n < gone;
        const m = frame.clone().multiply(new T.Matrix4().makeTranslation(q.u, built ? 0.128 : broken ? 0.120 : 0.135 + 0.05 * noise(q.k, 3), q.v));
        if (!broken && !built) m.multiply(new T.Matrix4().makeTranslation(q.p.centre.x * su, 0, q.p.centre.z * sv)).multiply(new T.Matrix4().makeRotationFromEuler(new T.Euler((noise(q.k, 7) - 0.5) * 0.22, 0, (noise(q.k, 8) - 0.5) * 0.22))).multiply(new T.Matrix4().makeTranslation(-q.p.centre.x * su, 0, -q.p.centre.z * sv));
        m.scale(new T.Vector3(su * (broken || built ? 1 : 0.94), broken || built ? 0.05 : 1, sv * (broken || built ? 1 : 0.94)));
        for (const [geo, own] of q.p.parts) batch.add(built ? FRESH_ROAD : broken ? EARTH : own, geo, m);
      });
    }
  }

  // --- debris ---------------------------------------------------------------------------------------------------------------------------
  /** The simulation has already let every piece fall and settle. A new site plays that fall back; any other shows where they lie. */
  async debris(d, site, fresh) {
    const lists = {};
    for (const p of d.pieces) (lists[MATERIALS[p[0]]] ||= []).push(p);
    for (const [name, list] of Object.entries(lists)) {
      const panel = await this.panel(name), lies = name === 'asphalt';
      for (let s = 0; s < SHAPES; s++) {
        const own = list.filter((_, i) => i % SHAPES === s), piece = panel.pieces[(s * 5 + 2) % panel.pieces.length];
        if (!own.length) continue;
        const span = Math.max(piece.size.x, piece.size.y, piece.size.z), thick = name === 'glass' ? 3 : 1;
        for (const [geo, material] of piece.parts) {
          const g = geo.clone().translate(-piece.centre.x, -piece.centre.y, -piece.centre.z);
          if (!lies) g.rotateZ(Math.PI / 2); // lie on the face
          g.scale(1 / span, thick / span, 1 / span);
          const mesh = new T.InstancedMesh(g, name === 'glass' ? SHARD : material, own.length);
          mesh.castShadow = mesh.receiveShadow = true;
          const f = { site, mesh, own, base: own.map(p => this.up(p[5], p[6], d.z) - (d.z || 0)), t: fresh ? 0 : 1e9, long: Math.max(...own.map(p => p[10])) };
          this.lay(f); site.group.add(mesh);
          if (fresh) this.falling.push(f);
        }
      }
    }
  }
  lay(f) {
    const m = new T.Matrix4(), q = new T.Quaternion(), e = new T.Euler(), at = new T.Vector3(), s = new T.Vector3();
    f.own.forEach(([, size, x0, y0, z0, x, y, z, yaw, tilt, seconds], i) => {
      const t = Math.min(1, f.t / Math.max(0.05, seconds)), spin = (1 - t) * 5;
      at.set(x0 + (x - x0) * t, f.base[i] + GROUND + z0 + (z - z0) * t * t + size * 0.12, y0 + (y - y0) * t);
      f.mesh.setMatrixAt(i, m.compose(at, q.setFromEuler(e.set(tilt + spin, yaw + spin * 0.4, spin * 0.7)), s.setScalar(size)));
    });
    f.mesh.instanceMatrix.needsUpdate = true;
    if (f.t >= f.long) f.mesh.computeBoundingSphere(); else f.mesh.frustumCulled = false;
  }
  fall(dt) { for (const f of this.falling) { f.t += dt; this.lay(f); if (f.t >= f.long) f.mesh.frustumCulled = true; } this.falling = this.falling.filter(f => f.t < f.long); }

  // --- fire and smoke -------------------------------------------------------------------------------------------------------------------
  /** Particles have no state: the shader places each from its number and the time. The count is fixed however much burns. */
  effects(scene) {
    const n = MAX_SMOKE + MAX_FIRE, geo = new T.BufferGeometry();
    geo.setAttribute('position', new T.BufferAttribute(new Float32Array(n * 3), 3));
    geo.setAttribute('kind', new T.BufferAttribute(new Float32Array(n * 3), 3)); // seed, 1 for fire, strength
    this.uniforms = { time: { value: 0 }, height: { value: 800 }, light: { value: 1 }, wind: { value: 1 } };
    const material = new T.ShaderMaterial({
      uniforms: this.uniforms, transparent: true, depthWrite: false, blending: T.CustomBlending, blendSrc: T.OneFactor, blendDst: T.OneMinusSrcAlphaFactor,
      vertexShader: `attribute vec3 kind; uniform float time, height, wind; varying float fire, life, power, turn;
        void main() {
          fire = kind.y; power = kind.z; turn = kind.x * 40.0;
          float span = mix(9.0, 1.1, fire) * (0.7 + 0.6 * fract(kind.x * 7.13));
          life = fract(time / span + kind.x * 13.7);
          float away = 6.2832 * fract(kind.x * 31.7), r = mix(0.6 + 3.0 * life, 0.8 * (1.0 - life), fire) * (0.4 + power);
          vec3 p = position + vec3(cos(away) * r, mix(24.0, 3.2, fire) * life * (0.5 + 0.7 * power), sin(away) * r);
          p.xz += wind * vec2(5.0, 2.0) * life * life * (1.0 - fire);
          vec4 v = modelViewMatrix * vec4(p, 1.0);
          float size = mix(2.2 + 8.0 * life, 2.0 * (1.0 - 0.7 * life), fire) * (0.6 + 0.6 * power);
          gl_PointSize = min(size * projectionMatrix[1][1] * height * 0.5 / max(0.5, -v.z), 420.0);
          gl_Position = projectionMatrix * v;
        }`,
      fragmentShader: `uniform float light; varying float fire, life, power, turn;
        void main() {
          vec2 p = gl_PointCoord * 2.0 - 1.0; float c = cos(turn + life), s = sin(turn + life); p = mat2(c, -s, s, c) * p;
          float edge = 0.82 + 0.12 * sin(atan(p.y, p.x) * 5.0 + turn), a = smoothstep(edge, 0.1, length(p)) * smoothstep(0.0, 0.12, life) * (1.0 - life);
          vec3 smoke = mix(vec3(0.05), vec3(0.32), life) * light;
          vec3 flame = mix(vec3(1.0, 0.42, 0.08), vec3(0.55, 0.07, 0.01), life);
          float alpha = a * mix(0.62 * power, 0.55, fire);
          gl_FragColor = vec4(mix(smoke * alpha, flame * a, fire), alpha);
          #include <tonemapping_fragment>
          #include <colorspace_fragment>
        }`,
    });
    this.particles = new T.Points(geo, material); this.particles.frustumCulled = false; this.particles.renderOrder = 5; geo.setDrawRange(0, 0); scene.add(this.particles);
  }
  burn(list) {
    const spots = [];
    for (const d of list) {
      if (!(d.fire > 0 || d.smoke > 0.02)) continue;
      const cells = d.kind === 'building' && d.cells.length ? [...d.cells].sort((a, b) => b[13] - a[13]).slice(0, 4) : [null];
      for (const c of cells) spots.push(c ? { x: c[6] + Math.cos(c[11]) * 0.6, z: c[7] + Math.sin(c[11]) * 0.6, y: (d.z || 0) + GROUND + c[8], w: c[9] * 0.35, h: c[10] * 0.3, tx: -Math.sin(c[11]), tz: Math.cos(c[11]), fire: d.fire, smoke: d.smoke } : { x: d.x, z: d.y, y: (d.z || 0) + 1, w: 1.2, h: 0.2, tx: 1, tz: 0, fire: d.fire, smoke: d.smoke });
    }
    const p = this.particles.geometry.attributes.position, k = this.particles.geometry.attributes.kind;
    let n = 0;
    const emit = (fire, budget, most) => {
      const wanted = spots.map(s => Math.ceil((fire ? s.fire : s.smoke) * most)), total = wanted.reduce((a, b) => a + b, 0), share = Math.min(1, budget / Math.max(1, total));
      spots.forEach((s, i) => { for (let j = 0; j < Math.floor(wanted[i] * share); j++, n++) { const u = (noise(i, j, 1) - 0.5) * 2 * s.w, v = (noise(i, j, 2) - 0.5) * 2 * s.h; p.setXYZ(n, s.x + s.tx * u, s.y + v, s.z + s.tz * u); k.setXYZ(n, noise(i, j, 3 + fire), fire, fire ? s.fire : s.smoke); } });
    };
    emit(0, MAX_SMOKE, 70); emit(1, MAX_FIRE, 60);
    p.needsUpdate = k.needsUpdate = true; this.particles.geometry.setDrawRange(0, n);
    const hot = this.hot = spots.filter(s => s.fire > 0);
    this.lights.forEach((l, i) => { const s = hot[i * 4] || (i ? null : hot[0]); l.userData.base = s ? 500 * s.fire : 0; l.intensity = l.userData.base; if (s) l.position.set(s.x + 2 * s.tz, s.y + 1, s.z - 2 * s.tx); });
  }

  // --- reconstruction -------------------------------------------------------------------------------------------------------------------
  /** Which way a damaged building faces the site: the side with the worst wall damage, or any damaged side. */
  static front(d) {
    let best = null;
    for (const c of d.cells) if (!best || c[13] + 0.01 * c[12] > best[13] + 0.01 * best[12]) best = c;
    return best && { x: best[6], y: best[7], nx: Math.cos(best[11]), nz: Math.sin(best[11]), width: best[9] };
  }
  /** Barriers, scaffolding and machines, as many as the simulation says are there today. */
  async work(list, generation) {
    const key = JSON.stringify(list.map(d => [d.id, d.stage, d.props, d.cells.map(c => c[0])]));
    if (key === this.equipmentKey) return;
    let about = 0;
    const place = {}, put = (id, x, z, yaw, y = GROUND, sx = 1, sy = 1) => (place[id] ||= []).push(new T.Matrix4().compose(new T.Vector3(x, y + this.up(x, z, about), z), new T.Quaternion().setFromAxisAngle(new T.Vector3(0, 1, 0), yaw), new T.Vector3(sx, sy, 1)));
    for (const d of list) {
      about = d.z || 0;
      const b = d.kind === 'building', prop = d.kind === 'prop', cell = d.cells[0], front = b && Destruction.front(d);
      const f = front ? [front.nx, front.nz] : cell ? [-Math.sin(cell[11]), Math.cos(cell[11])] : [0, 1], ox = front ? front.x : prop && cell ? cell[6] : d.x, oz = front ? front.y : prop && cell ? cell[7] : d.y, along = [f[1], -f[0]], yaw = Math.atan2(f[0], f[1]);
      const at = (a, o) => [ox + along[0] * a + f[0] * o, oz + along[1] * a + f[1] * o];
      for (const [name, n] of d.props) {
        if (name === 'scaffold') { this.scaffold(d, put); continue; }
        for (let i = 0; i < Math.min(n, 8); i++) {
          const s = i % 2 ? 1 : -1, r = Math.floor(i / 2);
          if (name === 'barrier') put(name, ...(b ? at(s * (1.4 + 2.6 * r), 6.5) : prop ? at(s * 1.6, r * 2.6) : at((r - 1) * 2.6, s * Math.min(6, cell ? cell[10] * 0.5 + 1 : 4.5))), yaw + (prop ? Math.PI / 2 : 0));
          else if (name === 'construction_worker' || d.kind === 'vehicle') continue; // people and recovery trucks are entities of the simulation, never props
          else put(name, ...at(name === 'excavator' ? -9 : b ? 10 + 8 * i : prop ? 5 : 8 + 8 * i, b ? 8.5 : prop ? -2.8 : 1.5), yaw);
        }
      }
    }
    const fresh = new T.Group();
    for (const [id, matrices] of Object.entries(place)) await this.city.instances(fresh, id, Math.max(1, this.city.lod()), matrices);
    if (generation !== this.generation) return;
    this.equipmentKey = key;
    this.equipment.traverse(o => { if (o.isInstancedMesh) { o.geometry.dispose(); o.dispose(); } });
    this.equipment.clear(); this.equipment.add(fresh);
  }
  /** Bays stand in front of every side with a damaged wall, as wide and as high as the damage. */
  scaffold(d, put) {
    const sides = Map.groupBy(d.cells.filter(c => c[13] >= 0.04), c => c[1]);
    for (const cells of sides.values()) {
      const [, , , , , , x, y] = cells[0], h = cells[0][11], nx = Math.cos(h), nz = Math.sin(h), tx = -nz, tz = nx;
      const edge = cells.map(c => [(c[6] - x) * tx + (c[7] - y) * tz, c[9] / 2]), lo = Math.min(...edge.map(e => e[0] - e[1])), hi = Math.max(...edge.map(e => e[0] + e[1])), top = Math.max(...cells.map(c => c[8] + c[10] / 2));
      const bays = Math.min(5, Math.max(1, Math.round((hi - lo) / 10))), wide = (hi - lo) / bays / 10, levels = Math.min(5, Math.max(1, Math.ceil(top / 8 - 0.25)));
      for (let i = 0; i < bays; i++) for (let k = 0; k < levels; k++) { const u = lo + (i + 0.5) * (hi - lo) / bays; put('scaffold', x + tx * u + nx * 0.7, y + tz * u + nz * 0.7, Math.atan2(nx, nz), GROUND + 8 * k, wide); }
    }
  }
}

/** Pushes the damaged sides of a vehicle in. Sides: 0 front, 1 right, 2 rear, 3 left; models face +X. */
export function dent(object, hits) {
  if (!hits.some(h => h[2] > 0.01 || h[1] > 0.01)) return;
  object.updateMatrixWorld(true);
  const inverse = object.matrixWorld.clone().invert(), box3 = new T.Box3(), v = new T.Vector3(), meshes = [];
  object.traverse(o => { if (o.isMesh && !/wheel/.test(o.name + o.parent.name)) meshes.push([o, new T.Matrix4().multiplyMatrices(inverse, o.matrixWorld)]); });
  for (const [o, m] of meshes) { o.geometry.computeBoundingBox(); box3.union(o.geometry.boundingBox.clone().applyMatrix4(m)); }
  const half = box3.getSize(new T.Vector3()).multiplyScalar(0.5), mid = box3.getCenter(new T.Vector3());
  for (const [o, m] of meshes) {
    o.userData.shared = false;
    const back = m.clone().invert(), geo = o.geometry = o.geometry.clone(), p = geo.attributes.position;
    for (let i = 0; i < p.count; i++) {
      v.fromBufferAttribute(p, i).applyMatrix4(m).sub(mid);
      for (const [side, , body] of hits) {
        const lengthwise = side % 2 === 0, sign = side === 0 || side === 1 ? 1 : -1, reach = lengthwise ? v.x / half.x * sign : v.z / half.z * sign;
        const across = lengthwise ? v.z / half.z : v.x / half.x, depth = panelDent(body) * Math.max(0, (reach - (lengthwise ? 0.45 : 0.2)) / (lengthwise ? 0.55 : 0.8));
        // Crumple in steps the size of a hand, equal for equal positions so that the shell stays closed.
        const q = 0.55 + 0.75 * noise(Math.round(v.x * 5) + 90, Math.round(v.y * 5) + 90, Math.round(v.z * 5) + 90);
        const push = depth * q * (1.15 - 0.45 * across * across) * sign;
        if (lengthwise) { v.x -= push; v.y -= Math.abs(push) * 0.25 * Math.max(0, v.y / half.y); } else v.z -= push;
      }
      v.add(mid).applyMatrix4(back).toArray(p.array, i * 3);
    }
    p.needsUpdate = true; geo.computeVertexNormals();
    if (/glass/.test(o.material.name) && hits.some(h => h[1] > 0.4)) { o.material = o.material.clone(); o.material.color.setHex(0x8b979c); o.material.roughness = 0.7; }
  }
}
