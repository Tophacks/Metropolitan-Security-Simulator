// SPDX-License-Identifier: Apache-2.0
// What vehicles are made of, seen from close by: the grain of paint, rubber, cloth and steel, rust where the paint is gone, road dirt and rain.
// One small picture of scanned surfaces (CC0, see THIRD_PARTY_NOTICES.md) serves every vehicle and every finish, and adds no draw call. How dirty
// and how worn a vehicle is comes from the simulation: the distance since it was last cleaned, and its condition.
import * as T from './vendor/three.min.js';

const SIZE = 256, LAYERS = 6;
/** By finish: which scan (coating, rubber, cloth, metal, tread plate), how many metres it covers, how deep and how uneven it is. */
export const FINISH = [[/rubber/i, 1, 0.34, 0.9, 0.35], [/cloth|seat|canvas/i, 2, 0.30, 0.8, 0.2], [/steel_dark|deck/i, 4, 0.55, 0.5, 0.3], [/steel|nickel|alloy|chrome/i, 3, 0.80, 0.35, 0.5], [/trim|cover|screen/i, 1, 0.20, 0.25, 0.25], [/./, 0, 0.50, 0.10, 0.30]];
export const finishOf = name => FINISH.find(([re]) => re.test(name)).slice(1);
export const rain = { value: 0 };

let shared = null;
function scans() {
  if (shared) return shared;
  shared = new T.DataArrayTexture(new Uint8Array(SIZE * SIZE * LAYERS * 4).fill(128), SIZE, SIZE, LAYERS);
  Object.assign(shared, { wrapS: T.RepeatWrapping, wrapT: T.RepeatWrapping, magFilter: T.LinearFilter, minFilter: T.LinearMipmapLinearFilter, generateMipmaps: true, anisotropy: 4, needsUpdate: true });
  const im = new Image(); im.onload = () => { const c = Object.assign(document.createElement('canvas'), { width: SIZE, height: SIZE * LAYERS }), g = c.getContext('2d', { willReadFrequently: true }); g.drawImage(im, 0, 0); shared.image.data.set(g.getImageData(0, 0, SIZE, SIZE * LAYERS).data); shared.needsUpdate = true; }; im.src = '/surfaces/surfaces.png';
  return shared;
}
/** Dirt and wear of a vehicle as the shader wants them: road dirt, missing care, and a number of its own for the pattern. */
export const soilOf = p => [Math.min(1, Math.max(0, p?.dirt ?? 0.25)), Math.min(1, Math.max(0, 1 - (p?.condition ?? 1))), ((p?.id ?? 0) * 0.618) % 1];
/** @param many the finish sits in the vertices (`scan`, four numbers) because several finishes were joined. */
export function weathered(m, soil = new T.Vector3(0.25, 0, 0), many = false) {
  const before = m.onBeforeCompile, key = m.customProgramCacheKey?.() || '', [layer, metres, deep, uneven] = finishOf(m.name), glass = /glass/i.test(m.name); m.userData.soil = soil;
  m.onBeforeCompile = (s, r) => {
    before?.call(m, s, r); Object.assign(s.uniforms, { scans: { value: scans() }, soil: { value: soil }, rain });
    s.vertexShader = s.vertexShader.replace('#include <common>', `#include <common>\n${many ? 'attribute vec4 scan; attribute vec2 place;' : ''} varying vec2 vPlace; varying vec3 vOn; varying vec3 vFace; flat varying vec4 vScan;`)
      .replace('#include <begin_vertex>', `#include <begin_vertex>\n vPlace = ${many ? 'place' : 'vec2(abs(normal.y) > 0.7 || abs(normal.z) > 0.7 ? position.x : position.z, abs(normal.y) > 0.7 ? position.z : position.y)'}; vOn = position; vFace = normal; vScan = ${many ? 'scan' : `vec4(${[layer, metres, deep, uneven].map(v => v.toFixed(3))})`};`);
    s.fragmentShader = s.fragmentShader.replace('#include <common>', `#include <common>
      precision highp sampler2DArray; uniform sampler2DArray scans; uniform vec3 soil; uniform float rain; varying vec2 vPlace; varying vec3 vOn; varying vec3 vFace; flat varying vec4 vScan; vec3 grain; float dust, rust, close;
      float speck(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f); vec4 h = fract(sin(vec4(dot(i, vec2(127.1, 311.7)), dot(i + vec2(1, 0), vec2(127.1, 311.7)), dot(i + vec2(0, 1), vec2(127.1, 311.7)), dot(i + 1.0, vec2(127.1, 311.7)))) * 43758.5453); return mix(mix(h.x, h.y, f.x), mix(h.z, h.w, f.x), f.y); }`)
      .replace('#include <color_fragment>', `#include <color_fragment>
        close = smoothstep(26.0, 7.0, length(vViewPosition)); grain = texture(scans, vec3(vPlace / vScan.y, vScan.x)).rgb; dust = 0.0; rust = 0.0;
        { vec2 q = vec2(vOn.x, vOn.y + vOn.z * 0.7); float blot = speck(q * 2.3 + soil.z * 40.0) * 0.6 + speck(q * 9.0) * 0.4, wheel = vScan.x == 1.0 && abs(vOn.y) < 0.6 ? 0.06 : 0.0;
          float foot = smoothstep(0.95, 0.12, vOn.y + 0.55 * (blot - 0.5)), lies = smoothstep(0.55, 1.0, vFace.y) * 0.45, behind = smoothstep(-1.2, -2.6, vOn.x) * 0.25;
          dust = clamp(soil.x * (foot * (vScan.x == 1.0 ? 0.5 : 0.85) + lies * 0.6 + behind + wheel) * (0.45 + 0.9 * blot), 0.0, 0.85) * ${glass ? '0.45' : '(vScan.x == 2.0 ? 0.1 : 1.0)'};
          ${glass ? '' : 'rust = vScan.x == 2.0 || vScan.x == 1.0 ? 0.0 : smoothstep(0.62, 0.80, texture(scans, vec3(vPlace / 0.9 + soil.z, 5.0)).b * 0.75 + blot * 0.35) * smoothstep(0.25, 0.85, soil.y) * smoothstep(1.3, 0.2, vOn.y);'} }
        diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.235, 0.195, 0.150) * (0.8 + 0.4 * grain.b), dust * (1.0 - 0.35 * rain)); diffuseColor.rgb = mix(diffuseColor.rgb, vec3(0.20, 0.085, 0.035), rust); ${glass ? 'diffuseColor.a = min(1.0, diffuseColor.a + dust * 0.5);' : ''}
        diffuseColor.rgb *= 1.0 - rain * (vScan.x == 1.0 || vScan.x == 2.0 ? 0.25 : 0.45 * dust);`)
      .replace('#include <normal_fragment_maps>', `#include <normal_fragment_maps>
        if (close * vScan.z > 0.01) { vec3 a = dFdx(-vViewPosition), b = dFdy(-vViewPosition); vec2 u = dFdx(vPlace), v = dFdy(vPlace); vec3 t = cross(b, normal) * u.x + cross(normal, a) * v.x, w = cross(b, normal) * u.y + cross(normal, a) * v.y; float k = max(dot(t, t), dot(w, w));
          if (k > 0.0) { vec2 n = (grain.rg * 2.0 - 1.0) * vScan.z * close; ${glass ? '' : 'n *= 1.0 + 2.0 * rust;'} normal = normalize(normal + (t * n.x + w * n.y) * inversesqrt(k)); } }`);
    const rough = `\n roughnessFactor = clamp(roughnessFactor + (grain.b - 0.5) * vScan.w * close * 0.6, 0.04, 1.0); roughnessFactor = mix(roughnessFactor, 0.92, max(dust, rust)); roughnessFactor = mix(roughnessFactor, min(roughnessFactor, 0.16), rain * smoothstep(0.1, 0.8, vFace.y + 0.5) * (vScan.x == 2.0 ? 0.0 : 0.85));`;
    for (const at of ['float roughnessFactor = vFinish.x;', '#include <roughnessmap_fragment>']) if (s.fragmentShader.includes(at)) { s.fragmentShader = s.fragmentShader.replace(at, at + rough); break; }
    for (const at of ['float metalnessFactor = vFinish.y;', '#include <metalnessmap_fragment>']) if (s.fragmentShader.includes(at)) { s.fragmentShader = s.fragmentShader.replace(at, at + '\n metalnessFactor *= 1.0 - max(dust, rust);'); break; }
  };
  m.customProgramCacheKey = () => `${key} weathered ${many} ${glass}`; return m;
}
/** Gives one vehicle materials of its own, which share their programs with all others, and returns what to change when it gets dirty. */
export function soiled(object, p) {
  const soil = new T.Vector3(...soilOf(p)), own = new Map();
  object.traverse(o => { if (!o.isMesh || !o.material.userData.weathers) return; if (!own.has(o.material)) own.set(o.material, o.material.userData.weathers(soil)); o.material = own.get(o.material); });
  return soil;
}
