// SPDX-License-Identifier: Apache-2.0
// What an engagement adds to the ground: boulders, trunks and dry stone walls in open country, and smoke. All of it is where the
// simulation says, because people hide behind it.
import * as T from './vendor/three.min.js';

/** How thick a cloud is at a time, 0 to 1: it needs some seconds to spread and thins out at the end. */
export const thickness = (s, now) => Math.max(0, Math.min(1, (now - s.from) / 3, (s.until - now) / 6));
const noise = n => { const v = Math.sin(n * 127.1) * 43758.5453; return v - Math.floor(v); };
const PUFFS = 9;

export class Terrain {
  constructor(scene, ground) {
    this.scene = scene; this.ground = ground; this.shelters = null; this.key = ''; this.clouds = new Map();
    this.stone = new T.MeshStandardMaterial({ color: 0x7f7d74, roughness: 0.95, flatShading: true });
    this.bark = new T.MeshStandardMaterial({ color: 0x5b4632, roughness: 1 });
    this.wood = new T.MeshStandardMaterial({ color: 0xa98a60, roughness: 1 });
    const c = Object.assign(document.createElement('canvas'), { width: 64, height: 64 }), g = c.getContext('2d'), f = g.createRadialGradient(32, 32, 2, 32, 32, 32);
    f.addColorStop(0, 'rgba(255,255,255,0.9)'); f.addColorStop(0.6, 'rgba(255,255,255,0.45)'); f.addColorStop(1, 'rgba(255,255,255,0)'); g.fillStyle = f; g.fillRect(0, 0, 64, 64);
    this.puff = new T.CanvasTexture(c);
  }
  receive(E) {
    const all = E.shelters || [], key = all.map(s => [s.x, s.y].join()).join(';');
    if (key !== this.key) { this.key = key; this.build(all); }
    for (const s of E.smokes || []) {
      if (s.building !== undefined) continue;
      const k = [s.x, s.y, s.from].join();
      if (!this.clouds.has(k)) this.clouds.set(k, { ...s, sprites: this.cloud(s) });
    }
  }
  build(all) {
    this.shelters?.traverse(o => o.geometry?.dispose()); this.shelters?.removeFromParent(); this.shelters = null;
    if (!all.length) return;
    this.shelters = new T.Group();
    const add = (geometry, material, x, y, z, turn = 0, roll = 0) => { const m = new T.Mesh(geometry, material); m.position.set(x, y, z); m.rotation.set(roll, -turn, 0, 'YXZ'); m.castShadow = m.receiveShadow = true; this.shelters.add(m); return m; };
    all.forEach((s, n) => {
      const y = this.ground(s.x, s.y);
      if (s.kind === 'boulder') {
        const g = new T.IcosahedronGeometry(1, 1), p = g.attributes.position;
        for (let i = 0; i < p.count; i++) { const k = 0.8 + 0.35 * noise(Math.round(p.getX(i) * 50) + Math.round(p.getY(i) * 70) * 3 + Math.round(p.getZ(i) * 90) * 7 + n); p.setXYZ(i, p.getX(i) * k, p.getY(i) * k, p.getZ(i) * k); }
        g.computeVertexNormals(); add(g, this.stone, s.x, y + 0.35, s.y, s.h).scale.set(s.half, 0.95, 0.95);
      } else if (s.kind === 'trunk') {
        const trunk = add(new T.CylinderGeometry(0.36, 0.44, 2 * s.half, 12), this.bark, s.x, y + 0.38, s.y, s.h); trunk.rotation.set(0, -s.h, Math.PI / 2, 'YXZ');
        const cut = add(new T.CylinderGeometry(0.33, 0.33, 2 * s.half + 0.02, 12), this.wood, s.x, y + 0.38, s.y); cut.rotation.copy(trunk.rotation);
      } else for (let row = 0; row < 4; row++) for (let i = 0, count = Math.round(s.half * 4); i < count; i++) {
        const along = (i + (row % 2 ? 0.5 : 0)) / count * 2 * s.half - s.half + 0.2, q = n * 31 + row * 7 + i;
        add(new T.BoxGeometry(0.46, 0.25, 0.42 + 0.12 * noise(q)), this.stone, s.x + along * Math.cos(s.h), y + 0.12 + row * 0.25, s.y + along * Math.sin(s.h), s.h + 0.12 * (noise(q + 3) - 0.5));
      }
    });
    this.scene.add(this.shelters);
  }
  cloud(s) {
    return Array.from({ length: PUFFS }, (_, i) => { const p = new T.Sprite(new T.SpriteMaterial({ map: this.puff, color: 0xd4d8d8, transparent: true, opacity: 0, depthWrite: false })); const a = i * 2.4, r = i ? 1.2 + 1.8 * noise(i + s.x) : 0; p.position.set(s.x + r * Math.cos(a), this.ground(s.x, s.y) + 0.9 + 1.4 * noise(i + s.y), s.y + r * Math.sin(a)); p.userData.drift = noise(i * 5 + s.x) - 0.5; this.scene.add(p); return p; });
  }
  /** Moves the clouds on to the time that is shown. */
  update(now) {
    for (const [k, s] of this.clouds) {
      const on = thickness(s, now);
      if (now > s.until || now < s.from - 60) { for (const p of s.sprites) { p.material.dispose(); p.removeFromParent(); } this.clouds.delete(k); continue; }
      for (const p of s.sprites) { p.visible = on > 0; p.material.opacity = 0.62 * on; p.scale.setScalar(1.6 + 3 * on + 0.3 * Math.sin(now * 0.5 + p.userData.drift * 9)); p.material.rotation = p.userData.drift * now * 0.12; }
    }
  }
}
