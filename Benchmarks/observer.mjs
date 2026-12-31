// SPDX-License-Identifier: Apache-2.0
// What one picture of the 3D observer costs. Two passes over the same second of the same city: first with drawing switched off at the last
// step (the calls that draw do nothing), so that the time is that of the page's own work and does not depend on a graphics card; then with drawing, for
// the number of draw calls and triangles. A frame rate is printed with the name of the renderer: under SwiftShader it says nothing about a GPU.
//   node Benchmarks/observer.mjs --name my-machine [--binary build/metrosim] [--saves DIR --load NAME] [--at X,Y] [--detail medium] [--gpu]
import { spawn } from 'node:child_process';
import { mkdtemp, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const { chromium } = createRequire(import.meta.url)('playwright');
const opt = Object.fromEntries(process.argv.slice(2).join(' ').split('--').filter(Boolean).map(s => { const [k, ...v] = s.trim().split(' '); return [k, v.join(' ') || true]; }));
const detail = opt.detail || 'medium', frames = +(opt.frames || 90), saves = opt.saves || await mkdtemp(join(tmpdir(), 'metro-bench-'));
const args = [fileURLToPath(new URL('../Tools/command_centre/server.py', import.meta.url)), '--town12', '--port', '0', '--seed', '7', '--saves', saves];
if (opt.binary) args.push('--binary', opt.binary);
const server = spawn(process.env.PYTHON || 'python3', args, { stdio: ['ignore', 'pipe', 'inherit'] });
let browser;
try {
  const url = await new Promise((ok, no) => { let t = ''; server.stdout.on('data', d => { t += d; const m = t.match(/Command centre: (http:\S+)/); if (m) ok(m[1]); }); server.once('exit', c => no(new Error('server stopped ' + c))); });
  browser = await chromium.launch(opt.gpu ? {} : { args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
  const page = await browser.newPage({ viewport: opt.gpu ? { width: 1920, height: 1080 } : { width: 960, height: 540 } });
  page.setDefaultTimeout(300000);
  await page.goto(url + 'observer.html?detail=' + detail);
  await page.waitForFunction(() => window.observer);
  const post = (path, body) => page.evaluate(([path, body]) => fetch(path, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) }).then(r => r.json()), [path, body]);
  await post('/api/speed', { speed: 0 });
  if (opt.load) await post('/api/load', { name: opt.load }); else await post('/api/skip', { hours: 36 });
  const at = opt.at ? opt.at.split(',').map(Number) : await page.evaluate(async () => { // where most people are out of doors
    const s = (await (await fetch('/api/state')).json()).state; let best = [0, 0, -1];
    for (const u of s.units.slice(0, 40)) { const e = await (await fetch(`/api/entities?x=${u.x.toFixed(1)}&y=${u.y.toFixed(1)}`)).json(), n = e.people.filter(p => Math.hypot(p.x - u.x, p.y - u.y) < 90).length; if (n > best[2]) best = [u.x, u.y, n]; }
    return best;
  });
  const settle = () => page.evaluate(async ([x, y]) => { observer.view(x + 14, observer.ground(x, y) + 9, y + 14, Math.atan2(-14, -14), -0.4); await new Promise(r => setTimeout(r, 1000)); }, at);
  await settle(); await page.waitForTimeout(opt.gpu ? 8000 : 25000);
  await post('/api/speed', { speed: 1 }); await page.waitForTimeout(4000);
  const run = (draw, n) => page.evaluate(async ([draw, n]) => {
    const gl = observer.renderer.getContext(), P = Object.getPrototypeOf(gl), names = ['drawElements', 'drawArrays', 'drawElementsInstanced', 'drawArraysInstanced'], kept = names.map(k => P[k]);
    if (!draw) names.forEach(k => { P[k] = () => {}; });
    // The loop asks for the next picture first of all; from there to the end of its task is what the page itself does.
    const times = [], gaps = []; let last = performance.now(), calls = 0, triangles = 0, n0 = 0; const raf = window.requestAnimationFrame;
    await new Promise(done => { window.requestAnimationFrame = f => raf.call(window, t => { const a = performance.now(); f(t); const b = performance.now(); times.push(b - a); gaps.push(b - last); last = b; const r = observer.renderer.info.render; calls += r.calls; triangles += r.triangles; n0++; if (times.length > n) done(); }); });
    window.requestAnimationFrame = raf; names.forEach((k, i) => { P[k] = kept[i]; });
    const q = (v, p) => [...v].sort((a, b) => a - b)[Math.floor(p * (v.length - 1))], cut = times.slice(5), figures = [...observer.actors.values()].filter(a => a.person);
    return { script_median_ms: q(cut, 0.5), script_p95_ms: q(cut, 0.95), frame_median_ms: q(gaps.slice(5), 0.5), calls: Math.round(calls / n0), triangles: Math.round(triangles / n0), figures: figures.length, vehicles: observer.actors.size - figures.length };
  }, [draw, n]);
  const script = await run(false, frames), drawn = await run(true, opt.gpu ? frames : 12);
  const renderer = await page.evaluate(() => { const gl = observer.renderer.getContext(), d = gl.getExtension('WEBGL_debug_renderer_info'); return gl.getParameter(d ? d.UNMASKED_RENDERER_WEBGL : gl.RENDERER); });
  const result = { name: opt.name || 'unnamed', detail, load: opt.load || 'town12, seed 7, 36 hours', at, renderer, hardware_gpu: !/swiftshader|llvmpipe|software/i.test(renderer), script, drawn };
  console.log(JSON.stringify(result, null, 1));
  if (opt.out) await writeFile(opt.out, JSON.stringify(result, null, 1) + '\n');
  if (opt.shot) await page.screenshot({ path: opt.shot });
} finally { await browser?.close(); server.kill(); if (!opt.saves) await rm(saves, { recursive: true, force: true }); }
