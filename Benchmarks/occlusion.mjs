// SPDX-License-Identifier: Apache-2.0
// The same pictures with and without the buildings that stand behind others: they have to be equal, also after the camera has moved a little without a new
// choice. Prints what is saved. Places are junctions of the map, seen from the street, from a low roof and from the air; the city stands still.
//   node Benchmarks/occlusion.mjs [--places 12] [--part 0/2] [--detail high] [--binary build/metrosim] [--out FILE]
import { spawn } from 'node:child_process';
import { writeFile, mkdtemp } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const { chromium } = createRequire(import.meta.url)('playwright');
const opt = Object.fromEntries(process.argv.slice(2).join(' ').split('--').filter(Boolean).map(s => { const [k, ...v] = s.trim().split(' '); return [k, v.join(' ') || true]; })), tree = fileURLToPath(new URL('../', import.meta.url));
const server = spawn(process.env.PYTHON || 'python3', [tree + 'Tools/command_centre/server.py', '--town12', '--port', '0', '--seed', '7', '--saves', await mkdtemp(join(tmpdir(), 'metro-occlusion-')), ...(opt.binary ? ['--binary', opt.binary] : [])], { stdio: ['ignore', 'pipe', 'inherit'] });
let browser;
try {
  const url = await new Promise((ok, no) => { let t = ''; server.stdout.on('data', d => { const m = (t += d).match(/Command centre: (http:\S+)/); if (m) ok(m[1]); }); server.once('exit', c => no(new Error('server stopped: ' + c))); });
  browser = await chromium.launch(opt.gpu ? {} : { args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
  const page = await browser.newPage({ viewport: { width: 480, height: 270 } }); page.setDefaultTimeout(600000); page.on('pageerror', e => console.log('PAGE ERROR', e.message));
  await page.request.post(url + 'api/speed', { data: { speed: 0 } }); await page.goto(url + 'observer.html?detail=' + (opt.detail || 'high')); await page.waitForFunction(() => window.observer?.renderer.info.render.calls > 0);
  const [part, parts] = (opt.part || '0/1').split('/').map(Number);
  const rows = await page.evaluate(async ({ places, part, parts }) => {
    const o = observer, t = o.town(), r = o.renderer, map = await (await fetch('/api/map')).json(), ends = map.edges.map(e => [e.x1, e.y1]), out = []; window.requestAnimationFrame = () => 0; await new Promise(f => setTimeout(f, 300));
    let scene = t.ground; while (scene.parent) scene = scene.parent; const cam = o.camera.clone(), w = 480, h = 270, { WebGLRenderTarget } = await import('/vendor/three.min.js'), target = new WebGLRenderTarget(w, h), shot = () => { r.shadowMap.needsUpdate = true; r.info.reset(); r.setRenderTarget(target); r.render(scene, cam); const px = new Uint8Array(w * h * 4); r.readRenderTargetPixels(target, 0, 0, w, h, px); r.setRenderTarget(null); return { px, calls: r.info.render.calls, triangles: r.info.render.triangles }; };
    const differ = (a, b) => { let n = 0; for (let i = 0; i < a.length; i += 4) if (Math.abs(a[i] - b[i]) + Math.abs(a[i + 1] - b[i + 1]) + Math.abs(a[i + 2] - b[i + 2]) > 24) n++; return n; };
    for (let k = part; k < places; k += parts) {
      const [x, z] = ends[Math.floor((k + 0.5) / places * ends.length)], up = o.ground(x, z), high = [1.7, 1.7, 12, 1.7, 60][k % 5], yaw = k * 2.4, look = [0, 0.1, -0.1, 0, -0.4][k % 5]; cam.aspect = w / h; cam.fov = 60; cam.near = 0.3; cam.updateProjectionMatrix();
      const put = (a, b, c) => { cam.position.set(x + a, up + high + b, z + c); cam.lookAt(x + a + Math.cos(yaw) * 100, up + high + b + Math.tan(look) * 100, z + c + Math.sin(yaw) * 100); cam.updateMatrixWorld(); };
      put(0, 0, 0); for (let s = performance.now(); performance.now() - s < 25000;) { t.streamed = 0; t.last = null; t.update(cam); if (t.settled() && !t.uncut.length) break; await new Promise(f => setTimeout(f, 100)); }
      const time = (on, n = 5) => { t.occlude = on; const s = performance.now(); for (let i = 0; i < n; i++) { t.last = null; t.update(cam); } return (performance.now() - s) / n; };
      const row = { place: k, high, all_ms: time(false), some_ms: time(true), covered: t.covered }, a = 2 * Math.PI * (k * 0.37 % 1);
      for (const [name, far] of [['here', 0], ['moved', 3.9]]) { put(0, 0, 0); time(true, 1); put(Math.cos(a) * far, 0, Math.sin(a) * far); const some = shot(); put(0, 0, 0); time(false, 1); put(Math.cos(a) * far, 0, Math.sin(a) * far); const all = shot(); row[name] = differ(some.px, all.px); if (!far) Object.assign(row, { calls: [all.calls, some.calls], triangles: [all.triangles, some.triangles] }); }
      out.push(row);
    }
    return out;
  }, { places: +(opt.places || 12), part, parts });
  for (const r of rows) console.log(JSON.stringify(r)); if (opt.out) await writeFile(opt.out, JSON.stringify(rows, null, 1) + '\n');
} finally { await browser?.close(); server.kill(); }
