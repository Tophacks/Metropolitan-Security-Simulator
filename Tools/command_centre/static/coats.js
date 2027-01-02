// SPDX-License-Identifier: Apache-2.0
// One surface for everything on a vehicle that is painted, plated or rubber, and one for each wheel: a car is then drawn in a few calls instead of
// more than twenty. Colour, roughness and metal sit in the vertices. Glass, lamps, beacons, liveries with a picture and the colour that belongs to
// the owner of a private car keep materials of their own.
import * as T from './vendor/three.min.js';
import { finishOf, weathered } from './surfaces.js';

const OWN = /glass|lamp|beacon|M_(silver|teal|wine)\b/i;
const joins = m => !m.map && !m.normalMap && !m.transparent && !m.alphaTest && !OWN.test(m.name) && (!m.emissive || m.emissive.getHex() === 0);
const shared = {};
/** `road`: of a vehicle, which gets dirty and wet; each one then has its own copy of the material (`surfaces.js`). */
function coat(road, soil) {
  if (shared[road] && !soil) return shared[road];
  const m = new T.MeshStandardMaterial({ name: 'M_coat', vertexColors: true, envMapIntensity: 1.15 });
  m.onBeforeCompile = s => {
    s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nattribute vec2 finish; varying vec2 vFinish;').replace('#include <begin_vertex>', '#include <begin_vertex>\nvFinish = finish;');
    s.fragmentShader = s.fragmentShader.replace('#include <common>', '#include <common>\nvarying vec2 vFinish;').replace('#include <roughnessmap_fragment>', 'float roughnessFactor = vFinish.x;').replace('#include <metalnessmap_fragment>', 'float metalnessFactor = vFinish.y;');
  };
  m.customProgramCacheKey = () => 'coat';
  if (road) { weathered(m, soil, true); m.userData.weathers = k => coat(true, k); }
  return soil ? m : shared[road] = m;
}
/** The materials that stay apart in a vehicle weather too: liveries, glass and the colour of a private car. */
export function weathers(o) {
  const m = o.isMesh && o.material; if (!m || m.userData.weathers || /lamp|beacon/i.test(m.name) || o.name === 'coat') return;
  const plain = m.clone(); m.userData.weathers = soil => { const c = plain.clone(); c.color.copy(m.color); return weathered(c, soil); }; weathered(m);
}
/** Drawn a little nearer to the viewer than it is, so that a shirt never shows through the vest that is worn over it. */
export function lifted(m, by = 0.014) {
  const before = m.onBeforeCompile, key = m.customProgramCacheKey?.() || '';
  m.onBeforeCompile = (s, r) => { before?.call(m, s, r); s.vertexShader = s.vertexShader.replace('#include <project_vertex>', `#include <project_vertex>\n{ vec4 over = projectionMatrix * vec4(mvPosition.xy, min(mvPosition.z + ${by.toFixed(3)}, -0.05), 1.0); gl_Position.z = over.z / over.w * gl_Position.w; }`); };
  m.customProgramCacheKey = () => key + ' lifted'; return m;
}
/** What is large enough for its shadow to be seen. The inside of a mouth is not. */
export const casts = o => !/mouth|tooth|tongue|skin_wet|lips|eyeball|eye|lash|nail|glass|reflective|lamp|beacon|patch|lettering|visor/i.test(o.material.name) && !/strands/.test(o.name + o.parent?.name);
/** `whole`: everything belongs to one piece, as in equipment; otherwise wheels stay apart. */
export function weld(scene, whole = false) {
  scene.updateMatrixWorld(true); const groups = new Map();
  scene.traverse(o => {
    if (!o.isMesh || !joins(o.material) || o.children.length) return;
    let owner = scene; if (whole) owner = o.parent; else for (let q = o.parent; q && q !== scene; q = q.parent) if (/^wheel_/.test(q.name)) { owner = q; break; }
    if (!whole && owner === scene && /^wheel_/.test(o.name)) return; // a wheel of one piece turns by itself
    if (!groups.has(owner)) groups.set(owner, []); groups.get(owner).push(o);
  });
  for (const [owner, list] of groups) {
    if (list.length < 2) continue;
    const n = list.reduce((s, o) => s + o.geometry.attributes.position.count, 0), position = new Float32Array(n * 3), normal = new Float32Array(n * 3), color = new Float32Array(n * 3), finish = new Float32Array(n * 2), scan = whole ? null : new Float32Array(n * 4), place = whole ? null : new Float32Array(n * 2), index = [];
    const back = owner.matrixWorld.clone().invert(), v = new T.Vector3(), turn = new T.Matrix3(); let from = 0, most = null;
    for (const o of list) {
      const g = o.geometry, m = o.material, kind = finishOf(m.name), c = g.attributes.position.count, local = back.clone().multiply(o.matrixWorld); turn.getNormalMatrix(local);
      for (let i = 0; i < c; i++) {
        v.fromBufferAttribute(g.attributes.position, i).applyMatrix4(local).toArray(position, (from + i) * 3); v.fromBufferAttribute(g.attributes.normal, i).applyMatrix3(turn).normalize().toArray(normal, (from + i) * 3);
        color.set([m.color.r, m.color.g, m.color.b], (from + i) * 3); finish.set([m.roughness, m.metalness], (from + i) * 2);
        if (scan) { scan.set(kind, (from + i) * 4); if (g.attributes.uv) place.set([g.attributes.uv.getX(i), g.attributes.uv.getY(i)], (from + i) * 2); }
      }
      if (g.index) for (let i = 0; i < g.index.count; i++) index.push(from + g.index.getX(i)); else for (let i = 0; i < c; i++) index.push(from + i);
      if (/M_(white|graphite|navy|deep_red|black)/.test(m.name) && c > (most?.c || 0)) most = { c, colour: m.color.getHex() };
      from += c; o.removeFromParent();
    }
    const g = new T.BufferGeometry(); g.setAttribute('position', new T.BufferAttribute(position, 3)); g.setAttribute('normal', new T.BufferAttribute(normal, 3)); g.setAttribute('color', new T.BufferAttribute(color, 3)); g.setAttribute('finish', new T.BufferAttribute(finish, 2)); if (scan) { g.setAttribute('scan', new T.BufferAttribute(scan, 4)); g.setAttribute('place', new T.BufferAttribute(place, 2)); } g.setIndex(index);
    const mesh = new T.Mesh(g, coat(!whole)); mesh.name = 'coat'; mesh.userData.paint = most?.colour; owner.add(mesh);
  }
  return scene;
}
