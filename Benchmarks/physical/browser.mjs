// SPDX-License-Identifier: Apache-2.0
// Frame rate, cost per tick and memory of the training yard in a real browser, at different numbers of autonomous characters.
//     node Benchmarks/physical/browser.mjs [--name machine] [--counts 10,50,100,200] [--seconds 6] [--size 1280x720] [--gpu]
// Needs Playwright (`npm install playwright`, or set NODE_PATH to a global one). Without --gpu it draws in software, which measures the
// processor and says nothing about a machine with a graphics card. Starts its own server, so no other setup is needed.
import { spawn } from 'node:child_process';
import { createRequire } from 'node:module';
import { writeFileSync } from 'node:fs';
import { cpus } from 'node:os';
import { fileURLToPath } from 'node:url';

const { chromium } = createRequire(import.meta.url)('playwright'), arg = (k, d) => { const i = process.argv.indexOf('--' + k); return i < 0 ? d : process.argv[i + 1]; }, gpu = process.argv.includes('--gpu'), [width, height] = arg('size', '1280x720').split('x').map(Number), seconds = +arg('seconds', 6);
const server = spawn('python3', [fileURLToPath(new URL('../../Tools/command_centre/server.py', import.meta.url)), '--yard', '--port', '0'], { stdio: ['ignore', 'pipe', 'inherit'] }), rows = []; let renderer;
try {
  const url = await new Promise((ok, no) => { server.stdout.on('data', d => { const m = String(d).match(/http:\S+physical\.html/); if (m) ok(m[0]); }); server.on('exit', () => no(new Error('the server stopped'))); });
  for (const n of arg('counts', '10,50,100,200').split(',')) {
    const browser = await chromium.launch({ args: gpu ? ['--enable-gpu', '--ignore-gpu-blocklist', '--enable-precise-memory-info'] : ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--enable-precise-memory-info'] }), page = await browser.newPage({ viewport: { width, height } });
    page.on('pageerror', e => { throw e; }); await page.goto(`${url}?seed=7&people=${n}&ratio=1`); await page.waitForFunction(() => window.yard?.ready(), null, { timeout: 60000 }); await page.waitForTimeout(1500);
    renderer = await page.evaluate(() => { const g = yard.renderer.getContext(), e = g.getExtension('WEBGL_debug_renderer_info'); return g.getParameter(e ? e.UNMASKED_RENDERER_WEBGL : g.RENDERER); }); rows.push({ people: +n, built_models: await page.evaluate(() => yard.built), ...await page.evaluate(s => yard.measure(s), seconds) }); await browser.close();
  }
} finally { server.kill(); }
console.log(renderer); console.table(rows); const name = arg('name');
if (name) writeFileSync(new URL(`../results/physical-browser-${name}.json`, import.meta.url), JSON.stringify({ machine: `${cpus()[0].model.trim()}, ${cpus().length} threads`, renderer, command: `node Benchmarks/physical/browser.mjs --name ${name}`, size: [width, height], seconds, rows }, null, 1) + '\n');
