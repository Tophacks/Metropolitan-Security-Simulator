// SPDX-License-Identifier: Apache-2.0
// The same pictures of the same city, for comparing two versions of the observer. Every picture is of a saved game that stands still, so the people, the
// vehicles, the hour and the weather are the same in both versions; the cameras are placed by rules that depend on the saved state alone.
//   node Benchmarks/visuals.mjs --out DIR --saves DIR [--tree CHECKOUT] [--binary build/metrosim] [--only name,name] [--detail high] [--spots FILE] [--size 1280x720]
import { spawn } from 'node:child_process';
import { mkdir, readFile, writeFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { resolve } from 'node:path';

const { chromium } = createRequire(import.meta.url)('playwright');
const opt = Object.fromEntries(process.argv.slice(2).join(' ').split('--').filter(Boolean).map(s => { const [k, ...v] = s.trim().split(' '); return [k, v.join(' ') || true]; }));
const tree = opt.tree ? resolve(opt.tree) + '/' : fileURLToPath(new URL('../', import.meta.url)), detail = opt.detail || 'high';
let spots = JSON.parse(await readFile(opt.spots || new URL('visuals.json', import.meta.url), 'utf8'));
if (opt.only) spots = spots.filter(s => opt.only.split(',').some(o => s.name.startsWith(o)));
await mkdir(opt.out, { recursive: true });
const args = [tree + 'Tools/command_centre/server.py', '--town12', '--port', '0', '--seed', '7', '--saves', opt.saves, ...(opt.binary ? ['--binary', opt.binary] : [])];
const server = spawn(process.env.PYTHON || 'python3', args, { stdio: ['ignore', 'pipe', 'inherit'], cwd: tree });
let browser; const cost = {};
try {
  const url = await new Promise((ok, no) => { let t = ''; server.stdout.on('data', d => { t += d; const m = t.match(/Command centre: (http:\S+)/); if (m) ok(m[1]); }); server.once('exit', c => no(new Error('server stopped: ' + c))); });
  browser = await chromium.launch(opt.gpu ? {} : { args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
  const page = await browser.newPage({ viewport: { width: +(opt.size?.split('x')[0] || 1280), height: +(opt.size?.split('x')[1] || 720) } });
  page.setDefaultTimeout(300000); page.on('pageerror', e => console.log('PAGE ERROR', e.message));
  await page.goto(url + 'observer.html?detail=' + detail); await page.waitForFunction(() => window.observer);
  const post = (path, body) => page.evaluate(([path, body]) => fetch(path, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) }).then(r => r.json()), [path, body]);
  await post('/api/speed', { speed: 0 });
  let loaded = null;
  for (const s of spots) {
    if (s.load !== loaded) { const r = await post('/api/load', { name: s.load }); if (!r.ok) throw new Error(`${s.load}: ${JSON.stringify(r)}`); loaded = s.load; }
    const got = await page.evaluate(async s => {
      const o = window.observer, wait = n => new Promise(r => setTimeout(r, n)), get = u => fetch(u).then(r => r.json());
      document.querySelectorAll('body > :not(canvas)').forEach(e => { e.style.visibility = 'hidden'; });
      const near = async (x, y) => (await get(`/api/entities?x=${x.toFixed(1)}&y=${y.toFixed(1)}`));
      if (s.inside) { // rooms: the first building of the kind, a floor and one of the cameras of the interior view
        const b = (await get('/api/map')).buildings.filter(b => b.kind === s.inside.kind)[s.inside.n || 0]; o.setMode('inside'); await o.visit(b.id); o.indoor.set(s.inside.floor || 0, s.inside.view); o.indoor.pick = s.inside.pick || 0;
        const t0 = performance.now(); let quiet = 0; while (performance.now() - t0 < 120000 && quiet < 4) { await wait(1000); quiet = o.indoor.pending.size ? 0 : quiet + 1; }
        const r = o.renderer.info.render; return { building: b.id, calls: r.calls, triangles: r.triangles, seconds: Math.round((performance.now() - t0) / 1000) };
      }
      let c = s.at, h = s.heading || 0;
      if (s.find) { // the first person or vehicle that fits, ordered by distance from the place, then by key
        const e = await near(...s.at), list = (s.find.kind === 'vehicle' ? e.vehicles : e.people).filter(p => Object.entries(s.find.where || {}).every(([k, v]) => v === '*' ? p[k] !== undefined : Array.isArray(v) ? v.includes(p[k]) : v === null ? p[k] === undefined : p[k] === v));
        const d = p => Math.hypot(p.x - s.at[0], p.y - s.at[1]); list.sort((a, b) => d(a) - d(b) || (a.key ?? a.id) - (b.key ?? b.id));
        const p = list[s.find.n || 0]; if (!p) return { missing: list.length }; c = [p.x, p.y]; h = p.h; s.found = p;
      }
      const a = h + (s.turn || 0) * Math.PI / 180, x = c[0] + s.away * Math.cos(a), z = c[1] + s.away * Math.sin(a);
      const place = () => { const base = o.ground(c[0], c[1], s.found?.z), eye = (s.above ? o.ground(x, z) : base) + s.up; o.view(x, eye, z, Math.atan2(c[1] - z, c[0] - x), Math.atan2(base + (s.look ?? 1) - eye, s.away)); };
      if (s.fov) { o.camera.fov = s.fov; o.camera.updateProjectionMatrix(); }
      place(); const t0 = performance.now(); let quiet = 0;
      while (performance.now() - t0 < 180000 && quiet < 3) { await wait(1000); place(); const t = o.town(); quiet = (!t || (t.settled() && ![...t.cells.values()].some(c => c.state === 'loading'))) && ![...o.actors.values()].some(a => a.near?.parts && !a.near.parts.length) && performance.now() - t0 > (s.wait || 9) * 1000 ? quiet + 1 : 0; }
      const r = o.renderer.info.render; return { found: s.found && (s.found.key ?? s.found.id), calls: r.calls, triangles: r.triangles, seconds: Math.round((performance.now() - t0) / 1000) };
    }, s);
    await page.evaluate(() => new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r))));
    await page.screenshot({ path: `${opt.out}/${s.name}.png` });
    if (s.fov) await page.evaluate(() => { observer.camera.fov = 55; observer.camera.updateProjectionMatrix(); });
    cost[s.name] = got; console.log(s.name, JSON.stringify(got));
  }
  await writeFile(`${opt.out}/cost.json`, JSON.stringify({ detail, cost }, null, 1) + '\n');
} finally { await browser?.close(); server.kill(); }
