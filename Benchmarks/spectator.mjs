// SPDX-License-Identifier: Apache-2.0
// What the 3D view costs with 10 to 500 people in the picture, for comparing two versions of it on one saved city.
//   node Benchmarks/spectator.mjs --name after --saves DIR --load NAME --at X,Y [--binary build/metrosim] [--root CHECKOUT] [--detail high] [--gpu] [--out FILE]
// The people are a load for the drawing only: the answers of the server are filled up to the number that is wanted, always in the same places in front of the
// same camera. The simulation is not told. `script` is the time of the page itself with the drawing calls switched off and does not depend on a graphics card.
// The frame times say something about a graphics card only if `hardware_gpu` is true.
import { spawn } from 'node:child_process';
import { writeFile } from 'node:fs/promises';
import { join, resolve } from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const { chromium } = createRequire(import.meta.url)('playwright');
const opt = Object.fromEntries(process.argv.slice(2).join(' ').split('--').filter(Boolean).map(s => { const [k, ...v] = s.trim().split(' '); return [k, v.join(' ') || true]; }));
const root = resolve(opt.root || fileURLToPath(new URL('..', import.meta.url))), detail = opt.detail || 'high', counts = (opt.people || '10,25,50,100,200,500').split(',').map(Number);
const args = [join(root, 'Tools/command_centre/server.py'), '--town12', '--port', '0', '--seed', '7', ...(opt.saves ? ['--saves', opt.saves] : []), ...(opt.binary ? ['--binary', resolve(opt.binary)] : [])];
const server = spawn(process.env.PYTHON || 'python3', args, { stdio: ['ignore', 'pipe', 'inherit'] });
let browser;
try {
  const url = await new Promise((ok, no) => { let t = ''; server.stdout.on('data', d => { t += d; const m = t.match(/Command centre: (http:\S+)/); if (m) ok(m[1]); }); server.once('exit', c => no(new Error('server stopped ' + c))); });
  browser = await chromium.launch(opt.gpu ? { args: ['--enable-precise-memory-info'] } : { args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--enable-precise-memory-info'] });
  const page = await browser.newPage({ viewport: opt.gpu ? { width: 1920, height: 1080 } : { width: 320, height: 180 } }); page.setDefaultTimeout(300000);
  await page.addInitScript(() => {
    localStorage.setItem('metro.picture', JSON.stringify({ adapt: false })); window.load = null; const real = window.fetch;
    window.fetch = async (u, o) => {
      const r = await real(u, o); if (!window.load || !String(u).startsWith('/api/entities')) return r;
      const e = await r.json(), { n, x, y, yaw, up } = window.load, rows = Math.ceil(Math.sqrt(n * 1.6)), out = [];
      for (let i = 0; i < n; i++) { const row = i % rows, col = Math.floor(i / rows), wide = Math.ceil(n / rows), d = 12 + row * 118 / rows, s = ((col + 0.5) / wide - 0.5) * 0.95 * d, walks = i % 2, on = walks ? (e.now * 1.3 + i * 3) % 12 - 6 : 0, h = yaw + Math.PI / 2; out.push({ key: 4 * (900000 + i) + 1, id: 900000 + i, x: x + Math.cos(yaw) * d + Math.cos(h) * (s + on), y: y + Math.sin(yaw) * d + Math.sin(h) * (s + on), z: up, h: walks ? h : yaw + i, build: i % 4, moving: !!walks, clothes: i % 12, health: 1 }); }
      e.people = out; window.answers = (window.answers || 0) + 1; return new Response(JSON.stringify(e), { headers: { 'Content-Type': 'application/json' } });
    };
  });
  if (!opt.load) await page.request.post(url + 'api/skip', { data: { hours: +(opt.hours || 12) } });
  await page.goto(`${url}observer.html?detail=${detail}`); await page.waitForFunction(() => window.observer?.renderer.info.render.calls > 0);
  const post = (path, body) => page.evaluate(([path, body]) => fetch(path, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) }).then(r => r.json()), [path, body]);
  await post('/api/speed', { speed: 0 }); if (opt.load) await post('/api/load', { name: opt.load });
  const at = String(opt.at || '0,0,0').split(',').map(Number), eye = { x: at[0], y: at[1], yaw: at[2] || 0 };
  const stand = () => page.evaluate(({ x, y, yaw }) => { const up = observer.ground(x, y); observer.view(x, up + 9, y, yaw, -0.17); return up; }, eye); await page.evaluate(({ x, y }) => observer.view(x, 500, y, 0, -0.5), eye); await page.waitForTimeout(2000); await page.waitForFunction(() => observer.town().settled(), null, { polling: 500 }); eye.up = await stand(); await post('/api/speed', { speed: 1 });
  const measure = (draw, n) => page.evaluate(async ([draw, n]) => {
    const gl = observer.renderer.getContext(), P = Object.getPrototypeOf(gl), names = ['drawElements', 'drawArrays', 'drawElementsInstanced', 'drawArraysInstanced'], kept = names.map(k => P[k]); if (!draw) names.forEach(k => { P[k] = () => {}; });
    const times = [], gaps = [], raf = window.requestAnimationFrame; let last = performance.now(), calls = 0, triangles = 0, k = 0;
    await new Promise(done => { window.requestAnimationFrame = f => raf.call(window, t => { const a = performance.now(); f(t); const b = performance.now(); times.push(b - a); gaps.push(b - last); last = b; calls += observer.renderer.info.render.calls; triangles += observer.renderer.info.render.triangles; if (++k === n) done(); }); });
    window.requestAnimationFrame = raf; names.forEach((x, i) => { P[x] = kept[i]; }); const q = (v, p) => +[...v].sort((a, b) => a - b)[Math.floor(p * (v.length - 1))].toFixed(2);
    return { median: q(times.slice(4), 0.5), p95: q(times.slice(4), 0.95), p99: q(times.slice(4), 0.99), frame: q(gaps.slice(2), 0.5), calls: Math.round(calls / k), triangles: Math.round(triangles / k) };
  }, [draw, n]);
  const rows = [];
  for (const n of counts) {
    await page.evaluate(l => { window.load = l; window.answers = 0; }, { n, ...eye }); await stand(); await page.waitForFunction(() => window.answers >= 2 && [...observer.actors.values()].some(a => a.person), null, { polling: 500 }); let stood = -1; for (let i = 0; i < 12; i++) { const shown = await page.evaluate(() => [...observer.actors.values()].filter(a => a.person).length + (observer.crowd?.shown ?? 0)); if (shown >= n * 0.98 || shown === stood) break; stood = shown; await page.waitForTimeout(5000); } await page.waitForTimeout(4000);
    const script = await measure(false, opt.gpu ? 240 : 150), drawn = await measure(true, opt.gpu ? 240 : 8);
    if (!await page.evaluate(() => [...observer.actors.values()].filter(a => a.person).length)) throw new Error('nobody was in the picture'); const gone = await page.evaluate(({ x, y }) => Math.hypot(observer.camera.position.x - x, observer.camera.position.z - y), eye); if (gone > 1) throw new Error(`the camera moved by ${gone.toFixed(1)} m while it was measured`);
    rows.push({ people: n, ...(await page.evaluate(() => { const f = [...observer.actors.values()].filter(a => a.person), i = observer.renderer.info.memory; return { figures: f.length, far: observer.crowd?.shown ?? 0, heap_mib: Math.round((performance.memory?.usedJSHeapSize || 0) / 2 ** 20), geometries: i.geometries, textures: i.textures }; })), script_ms: script.median, script_p95_ms: script.p95, script_p99_ms: script.p99, frame_ms: drawn.frame, draws: drawn.calls, triangles: drawn.triangles });
    if (opt.shot) await page.screenshot({ path: `${opt.shot}-${n}.png` });
  }
  const renderer = await page.evaluate(() => { const gl = observer.renderer.getContext(), d = gl.getExtension('WEBGL_debug_renderer_info'); return gl.getParameter(d ? d.UNMASKED_RENDERER_WEBGL : gl.RENDERER); });
  const more = await page.evaluate(async () => {
    window.load = null; const at = () => [observer.camera.position.x, observer.camera.position.z], [x, z] = at(), t = performance.now(); dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyW' })); let frames = 0; while (Math.hypot(at()[0] - x, at()[1] - z) < 1e-4 && frames < 60) { await new Promise(requestAnimationFrame); frames++; } dispatchEvent(new KeyboardEvent('keyup', { code: 'KeyW' }));
    return { key_to_movement: { frames, ms: Math.round(performance.now() - t) } };
  });
  // The simulation by itself: asked from outside, while the page stands still.
  await page.goto('about:blank'); const ask = (path, body) => fetch(url + path, body && { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) }).then(r => r.text()), asks = []; await ask('api/speed', { speed: 0 });
  for (let i = 0; i < 25; i++) { const a = performance.now(); await ask(`api/entities?x=${eye.x}&y=${eye.y}`); asks.push(performance.now() - a); } const a = performance.now(); await ask('api/skip', { hours: 1 }); Object.assign(more, { entities_ms: +asks.sort((p, q) => p - q)[12].toFixed(1), simulated_hour_ms: Math.round(performance.now() - a) });
  const result = { name: opt.name || 'unnamed', detail, load: opt.load || 'new city', at: eye, renderer, hardware_gpu: !/swiftshader|llvmpipe|software/i.test(renderer), rows, ...more };
  console.log(JSON.stringify(result, null, 1)); if (opt.out) await writeFile(opt.out, JSON.stringify(result, null, 1) + '\n');
} finally { await browser?.close(); server.kill(); }
