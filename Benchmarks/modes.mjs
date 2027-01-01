// SPDX-License-Identifier: Apache-2.0
// The four places side by side: training yard, Living City (Town12), Operations Mode and the generated region. Four things are kept apart: what the
// core needs for a simulated second, what the page's own work needs (drawing switched off), what has to be drawn, and how long a drawn picture takes.
// Only the last one depends on a graphics card, and it is printed with the name of the renderer: under SwiftShader it says nothing about a GPU.
//   node Benchmarks/modes.mjs [--places yard,city,operations,region] [--root other/checkout] [--binary metrosim] [--detail medium] [--frames 60] [--out FILE]
import { spawn, execFileSync } from 'node:child_process';
import { mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import { cpus, tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const { chromium } = createRequire(import.meta.url)('playwright');
const opt = Object.fromEntries(process.argv.slice(2).join(' ').split('--').filter(Boolean).map(s => { const [k, ...v] = s.trim().split(' '); return [k, v.join(' ') || true]; }));
const root = resolve(opt.root || fileURLToPath(new URL('..', import.meta.url))), detail = opt.detail || 'medium', frames = +(opt.frames || 60), median = l => l.toSorted((a, b) => a - b)[l.length >> 1], r = (x, n = 2) => (x === undefined ? undefined : +x.toFixed(n));

/** Times the page's own loop: with drawing off for the work of the page, with drawing on for a whole picture. */
const loop = (page, n) => page.evaluate(async n => {
  const o = window.observer, gl = (o || window.yard).renderer.getContext(), P = Object.getPrototypeOf(gl), names = ['drawElements', 'drawArrays', 'drawElementsInstanced', 'drawArraysInstanced'], kept = names.map(k => P[k]), raf = window.requestAnimationFrame;
  const pass = (draw, n) => new Promise(done => {
    const work = [], gaps = [], own = []; let last = performance.now(), calls = 0, triangles = 0; if (!draw) names.forEach(k => { P[k] = () => {}; });
    window.requestAnimationFrame = f => raf.call(window, t => {
      const a = performance.now(); f(t); const b = performance.now(); work.push(b - a); gaps.push(b - last); last = b; own.push((o?.bodies?.stats.ms || 0) + (o?.indoor?.bodies?.stats.ms || 0)); const i = (o || window.yard).renderer.info.render; calls += i.calls; triangles += i.triangles;
      if (work.length === n) { names.forEach((k, j) => { P[k] = kept[j]; }); window.requestAnimationFrame = raf; done({ work, gaps, own, calls: calls / n, triangles: triangles / n }); }
    });
  });
  const q = (l, p) => l.slice(4).sort((a, b) => a - b)[Math.floor(p * (l.length - 5))], off = await pass(false, n), on = await pass(true, 10), info = (o || window.yard).renderer.info, d = gl.getExtension('WEBGL_debug_renderer_info');
  const people = o ? [...o.actors.values()].filter(a => a.person).length : window.yard.frame.people.length, vehicles = o ? o.actors.size - people : window.yard.frame.vehicles.length;
  return { people, vehicles, page_ms: q(off.work, 0.5), page_ms_p95: q(off.work, 0.95), bodies_ms: o ? q(off.own, 0.5) : undefined, falls: o?.bodies?.stats.falls, riders: o?.riders?.count, draw_calls: Math.round(on.calls), triangles: Math.round(on.triangles), geometries: info.memory.geometries, textures: info.memory.textures, heap_mb: performance.memory ? performance.memory.usedJSHeapSize / 1048576 : undefined, picture_ms: q(on.gaps, 0.5), renderer: gl.getParameter(d ? d.UNMASKED_RENDERER_WEBGL : gl.RENDERER) };
}, n);

async function measure(place) {
  const saves = await mkdtemp(join(tmpdir(), 'metro-modes-')), args = [join(root, 'Tools/command_centre/server.py'), '--port', '0', '--saves', saves, ...{ yard: ['--yard'], city: ['--town12'], operations: ['--town12'], region: ['--region'] }[place]];
  if (place !== 'yard') args.push('--seed', '7', ...(opt.binary ? ['--binary', resolve(opt.binary)] : []));
  const server = spawn(process.env.PYTHON || 'python3', args, { stdio: ['ignore', 'pipe', 'inherit'] }); let browser;
  try {
    const url = await new Promise((ok, no) => { let t = ''; server.stdout.on('data', d => { t += d; const m = t.match(/http:\S+/); if (m) ok(new URL('/', m[0]).href); }); server.once('exit', c => no(new Error('server stopped ' + c))); });
    browser = await chromium.launch(opt.gpu ? {} : { args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--enable-precise-memory-info'] });
    const page = await browser.newPage({ viewport: { width: 640, height: 360 } }); page.setDefaultTimeout(120000); const out = { place };
    if (place === 'yard') {
      await page.goto(`${url}physical.html?seed=3&people=40&assets=1`); await page.waitForFunction(() => window.yard?.ready()); await page.waitForTimeout(2000);
      Object.assign(out, await page.evaluate(() => { const w = yard.world, t = []; for (let i = 0; i < 120; i++) { const a = performance.now(); w.tick(); t.push(performance.now() - a); } t.sort((a, b) => a - b); return { simulated_second_ms: t[60] * 60 }; }));
      return { ...out, ...await loop(page, frames) };
    }
    const post = (path, data) => fetch(url + path, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(data) }).then(r => r.json()), get = path => fetch(url + path).then(r => r.json()); await post('api/speed', { speed: 0 }); let at;
    if (place === 'operations') {
      await post('api/new', { seed: 14, tension: 0.5, profile: 'action', operations: true, settings: { kind: 5, ground: 2 } }); await post('api/skip', { hours: 20.01 / 3600 });
      const o = (await get('api/state')).state.campaign.operations.at(-1); at = [o.x, o.y];
    } else {
      await post('api/skip', { hours: 36 }); let most = -1;
      const { buildings } = await get('api/map'); // where most people are out of doors
      for (let i = 0; i < buildings.length; i += Math.ceil(buildings.length / 250)) { const b = buildings[i], n = (await get(`api/entities?x=${b.x}&y=${b.y}`)).people.filter(p => Math.hypot(p.x - b.x, p.y - b.y) < 60).length; if (n > most) most = n, at = [b.x, b.y]; }
    }
    await post('api/save', { name: 'here', operations: place === 'operations' }); const t = []; for (let i = 0; i < 7; i++) { const a = performance.now(); await post('api/skip', { hours: 300.01 / 3600 }); t.push((performance.now() - a) / 300); } out.simulated_second_ms = median(t); await post('api/load', { name: 'here', operations: place === 'operations' });
    const q = []; for (let i = 0; i < 9; i++) { const a = performance.now(); await get(`api/entities?x=${at[0]}&y=${at[1]}`); q.push(performance.now() - a); } out.snapshot_ms = median(q);
    if (process.platform === 'linux') { const pid = execFileSync('pgrep', ['-P', String(server.pid)]).toString().trim().split('\n')[0]; out.core_mb = +(await readFile(`/proc/${pid}/status`, 'utf8')).match(/VmRSS:\s+(\d+)/)[1] / 1024; }
    await page.goto(`${url}observer.html?detail=${detail}${place === 'operations' ? '&operations=1' : ''}`); await page.waitForFunction(() => window.observer?.state());
    const look = () => page.evaluate(([x, y]) => { const up = observer.ground(x, y); observer.view(x + 14, up + 9, y + 14, -2.356, -0.4); }, at); await look(); await page.waitForTimeout(4000); await look();
    await page.waitForFunction(() => { const n = observer.actors.size; window.__same = n === window.__n ? (window.__same || 0) + 1 : 0; window.__n = n; return n > 3 && window.__same > 5; }, null, { polling: 700, timeout: 60000 }).catch(() => {}); await post('api/speed', { speed: 1 }); await page.waitForTimeout(3000);
    return { ...out, ...await loop(page, frames) };
  } finally { await browser?.close(); server.kill(); await new Promise(done => (server.exitCode === null ? server.once('exit', done) : done())); await rm(saves, { recursive: true, force: true }); }
}
const rows = []; for (const place of (opt.places || 'yard,city,operations,region').split(',')) { const row = await measure(place); for (const k in row) if (typeof row[k] === 'number') row[k] = r(row[k]); rows.push(row); console.log(JSON.stringify(row)); }
const result = { name: opt.name || 'unnamed', cpu: cpus()[0].model, detail, picture: '640 x 360', hardware_gpu: !/swiftshader|llvmpipe|software/i.test(rows[0].renderer), rows };
if (opt.out) await writeFile(opt.out, JSON.stringify(result, null, 1) + '\n');
