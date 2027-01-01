// SPDX-License-Identifier: Apache-2.0
// What makes a crowd look like individuals and still draws quickly.
//   compact  one surface for all clothes and equipment of a figure instead of up to thirty: colour, roughness, metal and weave sit in the vertices
//   Faces    who has which face, skin and hair: a uniform is one model, its wearers are not one person
//   clothes  colours of a civilian's own top and trousers, the same whenever they are seen
//   express  blinking, and lips that move while somebody talks
import * as T from './vendor/three.min.js';
import { casts, lifted } from './coats.js';

// --- one surface -----------------------------------------------------------------------------------------------------------------------
const SIZE = 256, LAYERS = 32;
/** The weaves and grains of all clothes, once for everybody. Layer 0 is smooth. */
class Weaves {
  constructor() { this.names = new Map([['', 0]]); this.data = new Uint8Array(SIZE * SIZE * 4 * LAYERS); for (let i = 0; i < SIZE * SIZE * LAYERS; i++) this.data.set([128, 128, 255, 255], i * 4); this.texture = new T.DataArrayTexture(this.data, SIZE, SIZE, LAYERS); Object.assign(this.texture, { wrapS: T.RepeatWrapping, wrapT: T.RepeatWrapping, minFilter: T.LinearMipmapLinearFilter, magFilter: T.LinearFilter, generateMipmaps: true, anisotropy: 4, needsUpdate: true }); }
  layer(map) {
    const name = map?.name || map?.source?.data?.name || ''; if (!map || !map.image) return 0;
    const key = name || map.uuid; if (this.names.has(key)) return this.names.get(key);
    const n = this.names.size; if (n >= LAYERS) return 0;
    const c = Object.assign(document.createElement('canvas'), { width: SIZE, height: SIZE }), g = c.getContext('2d', { willReadFrequently: true }); g.drawImage(map.image, 0, 0, SIZE, SIZE);
    this.data.set(g.getImageData(0, 0, SIZE, SIZE).data, n * SIZE * SIZE * 4); this.texture.needsUpdate = true; this.names.set(key, n); return n;
  }
}
let weaves = null;
/** `surf` holds roughness, metal, layer of the weave, and which colour of the wearer it takes: 1 top, 2 trousers, 0 none. */
export function cloth(tint = null) {
  const m = new T.MeshStandardMaterial({ name: 'M_clothes', vertexColors: true });
  m.userData.tint = tint; const own = { top: { value: new T.Color(tint?.top ?? 0xffffff) }, legs: { value: new T.Color(tint?.legs ?? 0xffffff) }, much: { value: new T.Vector2(tint?.top === undefined ? 0 : 0.8, tint?.legs === undefined ? 0 : 0.75) }, weave: { value: (weaves ||= new Weaves()).texture } };
  m.onBeforeCompile = s => {
    Object.assign(s.uniforms, { ownTop: own.top, ownLegs: own.legs, ownMuch: own.much, weave: own.weave });
    s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nattribute vec4 surf; attribute vec2 weft; varying vec4 vSurf; varying vec2 vWeft;').replace('#include <begin_vertex>', '#include <begin_vertex>\nvSurf = surf; vWeft = weft;');
    s.fragmentShader = s.fragmentShader.replace('#include <common>', '#include <common>\nprecision mediump sampler2DArray; uniform vec3 ownTop, ownLegs; uniform vec2 ownMuch; uniform sampler2DArray weave; varying vec4 vSurf; varying vec2 vWeft;')
      .replace('#include <color_fragment>', `#include <color_fragment>
        vec3 thread = texture(weave, vec3(vWeft, floor(vSurf.z + 0.5))).xyz * 2.0 - 1.0; float lit = dot(diffuseColor.rgb, vec3(0.3, 0.6, 0.1));
        diffuseColor.rgb = mix(diffuseColor.rgb, ownTop, ownMuch.x * step(0.5, vSurf.w) * step(vSurf.w, 1.5)); diffuseColor.rgb = mix(diffuseColor.rgb, ownLegs, ownMuch.y * step(1.5, vSurf.w));
        diffuseColor.rgb *= 1.0 - 0.35 * smoothstep(0.02, 0.45, length(thread.xy));`)
      .replace('#include <roughnessmap_fragment>', 'float roughnessFactor = vSurf.x;').replace('#include <metalnessmap_fragment>', 'float metalnessFactor = vSurf.y;')
      .replace('#include <normal_fragment_maps>', `if (vSurf.z > 0.5) { vec3 a = dFdx(-vViewPosition), b = dFdy(-vViewPosition); vec2 u = dFdx(vWeft), v = dFdy(vWeft); vec3 q = cross(b, normal), r = cross(normal, a), t = q * u.x + r * v.x, w = q * u.y + r * v.y; float k = max(dot(t, t), dot(w, w)); if (k > 0.0) normal = normalize((t * thread.x + w * thread.y) * inversesqrt(k) * 0.9 + normal * thread.z); }`)
      // Fibres stand up from cloth and catch light at its edge, which paint does not do.
      .replace('#include <emissivemap_fragment>', '#include <emissivemap_fragment>\n float edge = pow(1.0 - saturate(dot(normalize(vNormal), normalize(vViewPosition))), 3.0) * step(0.7, vSurf.x) * (1.0 - vSurf.y); diffuseColor.rgb += edge * (0.10 * diffuseColor.rgb + 0.035);');
  };
  m.customProgramCacheKey = () => 'clothes';
  return m;
}
const BASE = { material: null }, base = () => BASE.material ||= cloth(), over = () => BASE.over ||= Object.assign(lifted(cloth()), { name: 'M_over' });
/** Skin, faces, hair, glass and insignia have pictures or see-through edges of their own and stay as they are. */
const plain = m => !m.map && !m.transparent && !m.alphaTest && !m.alphaMap && !/skin|tooth|tongue|mouth|eye|hair|nail|lash|visor|glass|beacon|patch|lettering/i.test(m.name) && (!m.emissive || m.emissive.getHex() === 0 || m.emissiveIntensity === 0);
const count = g => g.attributes.position.count;
export function compact(scene) {
  const groups = new Map(), gone = []; let skeleton = null;
  scene.updateMatrixWorld(true);
  scene.traverse(o => { if (!o.isSkinnedMesh || o.morphTargetInfluences?.length || !plain(o.material)) return; const part = o.parent.isBone || !o.parent.parent || o.parent === scene || o.parent.children.some(c => c.isBone) ? o.name : o.parent.name, key = /^(vest|headwear)/.exec(part)?.[0] || 'clothes'; skeleton ||= o.skeleton; if (!groups.has(key)) groups.set(key, []); groups.get(key).push([o, part]); });
  if (!skeleton) return scene;
  let rig = null; scene.traverse(o => { if (o.isBone && !o.parent.isBone) rig ||= o.parent; });
  for (const [key, list] of groups) {
    const n = list.reduce((s, [o]) => s + count(o.geometry), 0), at = { position: [3, Float32Array], normal: [3, Float32Array], weft: [2, Float32Array], color: [3, Float32Array], surf: [4, Float32Array], skinIndex: [4, Uint16Array], skinWeight: [4, Float32Array] }, out = {}, index = [];
    for (const [k, [size, Kind]] of Object.entries(at)) out[k] = new Kind(n * size);
    // The cloth that a part is mostly made of takes the colour of the wearer; buttons, soles and seams keep theirs.
    const most = {}; for (const [o, part] of list) if (/^(top|bottom)/.test(part) && count(o.geometry) > (most[part]?.n || 0)) most[part] = { n: count(o.geometry), o };
    let from = 0;
    for (const [o, part] of list) {
      const g = o.geometry, m = o.material, c = count(g), layer = (weaves ||= new Weaves()).layer(m.normalMap), kind = most[part]?.o === o ? (part.startsWith('top') ? 1 : 2) : 0;
      for (const [k, name] of [['position', 'position'], ['normal', 'normal'], ['weft', 'uv'], ['skinIndex', 'skinIndex'], ['skinWeight', 'skinWeight']]) { const a = g.attributes[name], size = at[k][0]; if (a) for (let i = 0; i < c; i++) for (let d = 0; d < size; d++) out[k][(from + i) * size + d] = a.getComponent(i, d); }
      const scale = m.normalMap?.repeat; if (scale && (scale.x !== 1 || scale.y !== 1)) for (let i = from; i < from + c; i++) { out.weft[i * 2] *= scale.x; out.weft[i * 2 + 1] *= scale.y; }
      for (let i = from; i < from + c; i++) { out.color[i * 3] = m.color.r; out.color[i * 3 + 1] = m.color.g; out.color[i * 3 + 2] = m.color.b; out.surf[i * 4] = m.roughness; out.surf[i * 4 + 1] = m.metalness; out.surf[i * 4 + 2] = layer; out.surf[i * 4 + 3] = kind; }
      const x = g.index; if (x) for (let i = 0; i < x.count; i++) index.push(from + x.getX(i)); else for (let i = 0; i < c; i++) index.push(from + i);
      from += c; gone.push(o);
    }
    const g = new T.BufferGeometry(); for (const [k, [size, Kind]] of Object.entries(at)) g.setAttribute(k, new T.BufferAttribute(out[k], size, false)); g.setIndex(index);
    const mesh = new T.SkinnedMesh(g, /^vest/.test(key) ? over() : base()); mesh.name = key; mesh.bind(skeleton, list[0][0].bindMatrix); mesh.frustumCulled = false; rig.add(mesh);
  }
  for (const o of gone) { o.geometry.dispose(); o.removeFromParent(); }
  // What is left of a part keeps its name, so that a vest or a hat can still be taken off whole.
  for (const o of [...rig.children]) if (!o.isBone && !o.isMesh && !o.children.length && !/^SOCKET/.test(o.name)) rig.remove(o);
  return scene;
}

/** The parts of a figure hang on the same bones, but copying gives every part a skeleton of its own, and each of them is worked out and sent to the
 *  graphics card in every picture. Parts whose bones and rest poses are equal share one. */
export function share(root, known = []) {
  const same = (a, b) => a.bones.length === b.bones.length && a.bones.every((x, i) => x === b.bones[i]) && a.boneInverses.every((m, i) => m.equals(b.boneInverses[i]));
  root.traverse(o => { if (!o.isSkinnedMesh) return; const s = known.find(s => s === o.skeleton || same(s, o.skeleton)); if (s) { if (s !== o.skeleton) { o.skeleton.dispose(); o.skeleton = s; } } else known.push(o.skeleton); });
  return known;
}

// --- who it is -------------------------------------------------------------------------------------------------------------------------
/** Heads that fit under the same hat, by build. Under a helmet or cap the hair is cut to the hat, so these are not mixed. */
const HEADS = [
  ['civilian_a', 'civilian_c', 'civilian_e', 'civilian_h', 'government_official', 'response_officer', 'public_order_officer', 'hazard_officer', 'metropolitan_administrative', 'guard_administrative', 'protective_patrol'],
  ['civilian_b', 'civilian_f', 'civilian_g', 'investigative_agent', 'paramedic', 'flight_officer', 'forensic_officer', 'provincial_administrative', 'bureau_administrative', 'marine_administrative', 'coast_guard_administrative', 'transit_administrative', 'protective_administrative'],
  ['municipal_officer', 'bureau_formal', 'marine_formal', 'coast_guard_formal', 'transit_formal', 'protective_formal'], ['traffic_officer', 'metropolitan_formal', 'guard_formal'],
  ['suspect', 'technical_officer', 'canine_officer', 'marine_officer', 'marine_patrol', 'coast_guard_patrol', 'transit_patrol'], ['metropolitan_response', 'guard_response'],
  ['tactical_medic', 'provincial_response', 'marine_response', 'coast_guard_response', 'transit_response', 'protective_response'], ['construction_worker', 'rescue_officer'],
];
/** Faces that fit under the knitted face covering of the response teams. */
const COVERED = { response_officer: ['response_officer', 'civilian_a', 'government_official', 'metropolitan_administrative'] };
const mixed = n => { n = Math.imul(n ^ (n >>> 15), 0x2c1b3c6d); n = Math.imul(n ^ (n >>> 12), 0x297a2d39); return (n ^ (n >>> 15)) >>> 0; };
/** The model whose head this person has. It depends on who they are alone, so it is the same at every meeting. */
export function headOf(id, person, known = () => true) { const list = (COVERED[id] || HEADS.find(l => l.includes(id)))?.filter(known); return list?.length > 1 ? list[mixed((person | 0) + 77) % list.length] : id; }
const HEAD = /^(head|hair|hair_strands|lashes)(_\d+)?$/;
const partOf = o => { while (o && !HEAD.test(o.name) && !/^arms/.test(o.name)) { if (o.isBone || !o.parent) return null; o = o.parent; } return o?.name.replace(/_\d+$/, '') || null; };
/** Mean colour of a face, in linear light. All faces share one layout, so the ratio of two of them is the ratio of the skins. */
const tones = new Map(), tinted = new Map();
function tone(m) {
  const key = m.map.uuid; if (tones.has(key)) return tones.get(key);
  const c = document.createElement('canvas'), n = 16; c.width = c.height = n; const g = c.getContext('2d', { willReadFrequently: true }); g.drawImage(m.map.image, 0, 0, n, n);
  const d = g.getImageData(0, 0, n, n).data, sum = [0, 0, 0]; for (let i = 0; i < n * n; i++) for (let k = 0; k < 3; k++) sum[k] += (d[i * 4 + k] / 255) ** 2.2; tones.set(key, sum); return sum;
}
function tint(m, from, to) {
  const key = m.uuid + from.map.uuid + to.map.uuid; if (tinted.has(key)) return tinted.get(key);
  const a = tone(from), b = tone(to), q = m.clone(), f = k => a[k] > 0 ? b[k] / a[k] : 1; q.color.setRGB(m.color.r * f(0), m.color.g * f(1), m.color.b * f(2)); tinted.set(key, q); return q;
}
/** Gives a figure the head of another model, on its own neck, and the hands that go with it. */
export function giveHead(root, donor, bones) {
  let rig = null; const old = [], skin = {}; root.traverse(o => { if (o.isBone && !o.parent.isBone) rig ||= o.parent; });
  rig ||= [...bones.values()][0]?.parent; if (!rig) return;
  root.traverse(o => { if (!o.isMesh) return; const p = partOf(o); if (p && p !== 'arms') old.push(o); });
  const face = o => /skin_face/.test(o.material.name) && o.material.map, own = old.find(face)?.material;
  const fresh = []; donor.traverse(o => { if (!o.isSkinnedMesh) return; const p = partOf(o); if (!p) return; if (p === 'arms') { skin[/hand/.test(o.material.name) ? 'hand' : /nail/.test(o.material.name) ? 'nail' : 'arm'] ||= o.material; return; } fresh.push([o, p]); });
  if (!fresh.length) return;
  const theirs = fresh.map(([o]) => o).find(face)?.material;
  const top = fresh.map(([o]) => { const m = new T.SkinnedMesh(o.geometry, o.material); m.name = o.name; m.userData.head = true; m.castShadow = casts(m); m.frustumCulled = false; m.bind(new T.Skeleton(o.skeleton.bones.map(b => bones.get(b.name)), o.skeleton.boneInverses), o.bindMatrix); return m; });
  old.forEach(o => { o.visible = false; o.removeFromParent(); }); rig.add(...top);
  root.traverse(o => { if (o.isMesh && partOf(o) === 'arms') { const n = o.material.name, m = /hand/.test(n) ? skin.hand : /nail/.test(n) ? skin.nail : /skin/.test(n) ? skin.arm : null; if (m && !!m.map === !!o.material.map) o.material = m; else if (own && theirs && /hand|skin/.test(n)) o.material = tint(o.material, own, theirs); } }); // somebody in gloves has no skin on the arms to give
  return top;
}

const TOPS = [0x39414f, 0x6b4a3a, 0x7d8791, 0x2f4d3f, 0x7a2f35, 0xb39b77, 0x2b3a5e, 0x8c8f86, 0x4d3b57, 0x9c5a34, 0x23272c, 0x5b7588], LEGS = [0x23262d, 0x2b3346, 0x3d4a5e, 0x54504a, 0x1b1c20, 0x6a6457, 0x35302c, 0x444a4f];
const surfaces = new Map();
/** The clothes of somebody in private, shared by all who wear the same two colours. */
export const outfit = p => ({ top: TOPS[p.clothes % TOPS.length], legs: LEGS[mixed(p.id + 5) % LEGS.length] });
export function dressed(p) {
  const { top, legs } = outfit(p), key = top * 16777216 + legs;
  if (!surfaces.has(key)) surfaces.set(key, cloth({ top, legs })); return surfaces.get(key);
}
/** People are not all one height. The step and the reach follow, because the whole figure is scaled. */
export const stature = person => 0.965 + 0.07 * (mixed((person | 0) + 401) % 1000) / 1000;

// --- expression ------------------------------------------------------------------------------------------------------------------------
export function express(a, p, t) {
  if (!a.faces) { a.faces = []; for (const o of a.near?.parts || []) o.traverse(m => { if (m.isMesh && m.morphTargetDictionary && 'eyeBlinkLeft' in m.morphTargetDictionary) a.faces.push(m); }); if (!a.faces.length) { a.faces = null; return; } }
  const s = (t + (p.id % 97) * 0.41) % 4.3, blink = s < 0.09 ? s / 0.09 : s < 0.22 ? 1 - (s - 0.09) / 0.13 : 0, talks = !COVERED[a.id] && (p.doing === 'talk' || p.doing === 'argue' || p.doing === 'radio' || p.doing === 'square');
  const jaw = talks ? Math.max(0, 0.16 + 0.18 * Math.sin(t * 11 + p.id) * Math.sin(t * 3.7 + p.id * 2) + 0.10 * Math.sin(t * 17)) * (Math.sin(t * 0.9 + p.id) > -0.5 ? 1 : 0) : 0, brow = p.doing === 'argue' ? 0.5 : 0;
  for (const m of a.faces) { const d = m.morphTargetDictionary, w = m.morphTargetInfluences, set = (n, v) => { if (n in d) w[d[n]] = v; }; set('eyeBlinkLeft', blink); set('eyeBlinkRight', blink); set('jawOpen', jaw); set('browDownLeft', brow); set('browDownRight', brow); }
}
