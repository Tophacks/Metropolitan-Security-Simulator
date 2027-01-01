// SPDX-License-Identifier: Apache-2.0
// Comparison sheets of vehicles, drawn by the viewer's own loader, materials and light, so that they show what the game shows.
//   node Benchmarks/vehicles.mjs --out FILE.png [--tree CHECKOUT] [--ids a,b] [--views front,rear,cab] [--dirt 0.3] [--condition 1] [--rain 0] [--cell 640x400] [--columns 3]
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { extname, join, resolve } from 'node:path';

const { chromium } = createRequire(import.meta.url)('playwright');
const opt = Object.fromEntries(process.argv.slice(2).join(' ').split('--').filter(Boolean).map(s => { const [k, ...v] = s.trim().split(' '); return [k, v.join(' ') || true]; }));
const tree = opt.tree ? resolve(opt.tree) : fileURLToPath(new URL('..', import.meta.url)), type = { '.js': 'text/javascript', '.glb': 'model/gltf-binary', '.png': 'image/png' };
const server = createServer(async (q, r) => { const p = q.url.split('?')[0]; try { const b = p === '/' ? '<!doctype html><body style="margin:0;background:#888">' : await readFile(p.startsWith('/assets/') ? join(tree, 'CityAssets/Exports', p.slice(8)) : join(tree, 'Tools/command_centre/static', p)); r.writeHead(200, { 'Content-Type': p === '/' ? 'text/html' : type[extname(p)] || 'application/json' }); r.end(b); } catch { r.writeHead(404); r.end(); } });
await new Promise(ok => server.listen(0, '127.0.0.1', ok));
const category = Object.fromEntries(JSON.parse(await readFile(join(tree, 'CityAssets/registry.json'))).map(e => [e.id, e.category]));
const ids = (opt.ids || 'sedan,hatchback,suv,pickup,delivery_van,box_truck').split(','), views = (opt.views || 'front').split(','), [w, h] = (opt.cell || '640x400').split('x').map(Number), columns = +(opt.columns || 3), rows = Math.ceil(ids.length * views.length / columns);
const browser = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
try {
  const page = await browser.newPage({ viewport: { width: w * columns, height: h * rows } }); page.on('pageerror', e => console.log('PAGE ERROR', e.message)); page.on('console', m => { if (m.type() === 'error') console.log('CONSOLE', m.text()); });
  await page.goto(`http://127.0.0.1:${server.address().port}/`);
  const facts = await page.evaluate(async ([ids, views, w, h, columns, category, state]) => {
    const T = await import('/vendor/three.min.js'), coats = await import('/coats.js'), surfaces = await import('/surfaces.js').catch(() => null), varnish = /const varnish = (o => \{[\s\S]*?\n\});/.exec(await (await fetch('/observer.js')).text())[1];
    const shine = Function('return ' + varnish)(), renderer = new T.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true }), rows = Math.ceil(ids.length * views.length / columns), out = {};
    document.body.append(renderer.domElement); renderer.setSize(w * columns, h * rows); renderer.shadowMap.enabled = true; renderer.toneMapping = T.ACESFilmicToneMapping; renderer.toneMappingExposure = 1.0; renderer.setScissorTest(true); renderer.autoClear = false;
    const env = new T.Scene(), dome = new T.Mesh(new T.SphereGeometry(50, 32, 16), new T.ShaderMaterial({ side: T.BackSide, vertexShader: 'varying vec3 v; void main(){ v = normalize(position); gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }', fragmentShader: 'varying vec3 v; void main(){ float u = v.y; vec3 c = u > 0.0 ? mix(vec3(0.95, 0.97, 1.0), vec3(0.28, 0.46, 0.78), pow(u, 0.5)) : vec3(0.20, 0.20, 0.21); gl_FragColor = vec4(c, 1.0); }' })); env.add(dome); const sky = new T.PMREMGenerator(renderer).fromScene(env).texture;
    if (surfaces) surfaces.rain.value = state.rain;
    let n = 0;
    for (const id of ids) {
      const g = await new T.GLTFLoader().loadAsync(`/assets/${category[id]}/${id}_LOD${state.lod}.glb`); let triangles = 0; g.scene.traverse(shine); coats.weld(g.scene); if (coats.weathers) g.scene.traverse(coats.weathers);
      const ob = g.scene, soil = surfaces?.soiled(ob, { id: 3, ...state }); ob.traverse(o => { if (o.isMesh) { o.castShadow = o.receiveShadow = true; triangles += (o.geometry.index?.count ?? o.geometry.attributes.position.count) / 3; } });
      const box = new T.Box3().setFromObject(ob), size = box.getSize(new T.Vector3()), scene = new T.Scene(), sun = new T.DirectionalLight(0xfff1dd, 3.4), floor = new T.Mesh(new T.PlaneGeometry(200, 200).rotateX(-Math.PI / 2), new T.MeshStandardMaterial({ color: 0x6d6e70, roughness: 0.95 }));
      scene.background = new T.Color(0xa9b6c4); scene.environment = sky; floor.position.y = Math.min(0, box.min.y); floor.receiveShadow = true; sun.position.set(14, 22, 16); sun.castShadow = true; sun.shadow.mapSize.set(2048, 2048); Object.assign(sun.shadow.camera, { left: -16, right: 16, top: 16, bottom: -16, far: 80 }); sun.shadow.bias = -0.0005; scene.add(ob, sun, floor);
      let calls = 0; await new Promise(r => setTimeout(r, 250));
      for (const view of views) {
        const camera = new T.PerspectiveCamera(view === 'cab' ? 55 : 32, w / h, 0.05, 300), L = Math.max(size.x * 0.62, size.y * 1.1), d = L / Math.tan(16 * Math.PI / 180) * 0.62, mid = size.y * 0.42;
        const seat = category[id] === 'aircraft' ? size.x * 0.17 : category[id] === 'vessel' ? 1.2 : size.y > 2.2 ? box.max.x - 1.6 : 0.25;
        if (view === 'front') camera.position.set(d * 0.66, mid + d * 0.20, d * 0.70); else if (view === 'rear') camera.position.set(-d * 0.66, mid + d * 0.24, d * 0.70); else if (view === 'side') camera.position.set(0, mid, d); else camera.position.set(seat - 0.5, size.y > 2.2 ? 2.2 : size.y * 0.92, size.z / 2 + 0.55);
        if (view === 'cab') camera.lookAt(seat + 0.55, size.y > 2.2 ? 1.45 : size.y * 0.55, 0); else camera.lookAt(0, mid, 0);
        const x = n % columns * w, y = h * (rows - 1 - Math.floor(n / columns)); n++; renderer.setViewport(x, y, w, h); renderer.setScissor(x, y, w, h); renderer.clear(); renderer.render(scene, camera); calls = renderer.info.render.calls;
      }
      out[id] = { triangles, calls };
    }
    return out;
  }, [ids, views, w, h, columns, category, { dirt: +(opt.dirt ?? 0.3), condition: +(opt.condition ?? 1), rain: +(opt.rain ?? 0), lod: +(opt.lod ?? 0) }]);
  await page.screenshot({ path: opt.out }); console.log(JSON.stringify(facts));
} finally { await browser.close(); server.close(); }
