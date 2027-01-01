// SPDX-License-Identifier: Apache-2.0
// Installed regional 3D smoke test: real models, WebGL, core state and local
// physical layer. Software WebGL validates compatibility, not GPU performance.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';

const { chromium } = createRequire(import.meta.url)('playwright');
const home = process.env.METRO_INSTALLED_HOME;
const serverPath = home ? join(home, 'Tools/command_centre/server.py') : fileURLToPath(new URL('../../Tools/command_centre/server.py', import.meta.url));
const saves = await mkdtemp(join(tmpdir(), 'metro-observer-'));
const args = [serverPath, '--region', '--port', '0', '--seed', '7', '--saves', saves];
if (process.env.METROSIM) args.push('--binary', process.env.METROSIM);
const server = spawn(home ? join(home, 'runtime/python.exe') : process.env.PYTHON || 'python3', args, { stdio: ['ignore', 'pipe', 'inherit'] });
let browser;
try {
  const url = await new Promise((resolve, reject) => {
    let output = '';
    server.stdout.on('data', d => {
      output += String(d);
      const m = output.match(/Command centre: (http:\S+)/);
      if (m) resolve(m[1]);
    });
    server.once('exit', code => reject(new Error(`server stopped (${code})`)));
    server.once('error', reject);
  });
  const gpu = process.env.METRO_GPU === '1';
  browser = await chromium.launch(gpu ? {} : { args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'] });
  const viewport = gpu ? { width: 1440, height: 900 } : { width: 640, height: 360 };
  const page = await browser.newPage({ viewport });
  page.setDefaultTimeout(120000);
  const errors = [];
  page.on('pageerror', e => errors.push(e.message));
  page.on('response', r => {
    if (r.url().startsWith(url + 'assets/') && r.status() >= 400) errors.push(`Asset request failed: ${r.url()} (${r.status()})`);
  });
  const state = async () => (await (await page.request.get(url + 'api/state')).json()).state;
  const before = await state();
  const world = await (await page.request.get(url + "api/map")).json();
  assert.equal(before.agencies.length, 14);
  await page.goto(url + (gpu ? 'observer.html' : 'observer.html?detail=low'));
  await page.waitForFunction(() => window.observer?.renderer.info.render.calls > 0 && window.observer.renderer.info.render.triangles > 0);
  assert.equal(await page.locator('#city').textContent(), 'Greater Harrowgate');
  assert.equal(await page.locator('#message').textContent(), '');
  assert.equal(await page.evaluate(() => observer.state().agencies.length), 14);
  // Blood is a setting of the picture that outlives the page; the sounds are made here, stay within the scale, and a shot is louder than what it hits.
  assert.equal(await page.locator('#blood').inputValue(), 'on');
  await page.getByRole('button', { name: 'More', exact: true }).click(); // the named cameras, the character and blood
  await page.selectOption('#blood', 'off'); assert.equal(await page.evaluate(() => localStorage.getItem('metro.blood')), 'off');
  await page.selectOption('#blood', 'on'); assert.equal(await page.evaluate(() => localStorage.getItem('metro.blood')), 'on');
  const loud = await page.evaluate(async () => {
    const { Sounds } = await import('./sounds.js'), most = {};
    for (const [name, tool, away] of [['shot', 'service_pistol', 5], ['far', 'service_pistol', 200], ['rifle', 'patrol_rifle', 5], ['wall', 'wall', 5], ['ground', 'ground', 5], ['metal', 'metal', 5], ['body', 'body', 5], ['case', 'case', 5]]) {
      const context = new OfflineAudioContext(2, 2 * 44100, 44100); new Sounds(context).play(tool, away, 0);
      most[name] = (await context.startRendering()).getChannelData(0).reduce((m, v) => (v !== v ? NaN : Math.max(m, Math.abs(v))), 0);
    }
    return most;
  });
  for (const [name, v] of Object.entries(loud)) assert.ok(v > 0.02 && v < 1, `${name}: ${v}`);
  assert.ok(loud.rifle > loud.shot && loud.shot > loud.far && loud.shot > loud.ground && loud.shot > loud.case, JSON.stringify(loud));
  // Record measured animation-frame intervals and draw load, not a predicted FPS or a software-based GPU claim.
  const measure = async mode => {
    const result = await page.evaluate(async () => {
      const renderer = observer.renderer, gl = renderer.getContext();
      const debug = gl.getExtension('WEBGL_debug_renderer_info');
      const times = [];
      const start = performance.now();
      let last = start;
      let calls = 0, triangles = 0;
      for (let i = 0; i < 32; i++) {
        await new Promise(resolve => requestAnimationFrame(resolve));
        const now = performance.now();
        if (i > 1) times.push(now - last);
        last = now;
        calls = Math.max(calls, renderer.info.render.calls);
        triangles = Math.max(triangles, renderer.info.render.triangles);
      }
      const sorted = [...times].sort((a, b) => a - b);
      const mean = times.reduce((a, b) => a + b, 0) / times.length;
      return { samples: times.length, fps: 1000 / mean, median_ms: sorted[Math.floor(sorted.length / 2)],
        p95_ms: sorted[Math.ceil(0.95 * sorted.length) - 1], max_draw_calls: calls, max_triangles: triangles,
        renderer: debug ? gl.getParameter(debug.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER) };
    });
    assert.ok(result.fps > 0 && result.max_draw_calls > 0 && result.max_triangles > 0);
    console.log('OBSERVER_PERFORMANCE ' + JSON.stringify({ mode, viewport, requested_gpu: gpu, ...result }));
  };
  await measure('aerial');

  // Aerial mode must cover the whole region, not always the first district.
  for (const district of world.districts) {
    assert.equal(await page.locator('#target').textContent(), district.name);
    await page.getByRole('button', { name: 'Next', exact: true }).click();
  }
  // Inspect the regional institutions. Camera selection is observational.
  await page.getByRole('button', { name: 'Headquarters', exact: true }).click();
  for (const agency of before.agencies) {
    await page.getByText(agency.name, { exact: true }).waitFor();
    await page.getByRole('button', { name: 'Next', exact: true }).click();
  }
  assert.deepEqual(await state(), before);

  // Advance the actual city and wait until the renderer reads the new state.
  const advance = await page.request.post(url + 'api/skip', { data: { hours: 1 } });
  assert.ok(advance.ok());
  await page.waitForFunction(() => observer.state().now === 3600);
  const after = await state();
  assert.equal(after.now, 3600);
  // An actual skinned original response officer, not a fallback mannequin.
  assert.equal(await page.locator('#avatar option').count(), 56);
  await page.selectOption('#avatar', 'response_officer');
  await page.getByRole('button', { name: 'On foot', exact: true }).click();
  await page.waitForFunction(() => {
    const w = observer.walk();
    return w?.self()?.grounded === true && w.self().model === 'response_officer' &&
      w.view.figures.get(w.me)?.actualModel === true;
  });
  await page.selectOption('#avatar', 'municipal_officer');
  await page.waitForFunction(() => {
    const w = observer.walk();
    return w?.self()?.grounded === true && w.self().model === 'municipal_officer' &&
      w.view.figures.get(w.me)?.actualModel === true;
  });
  await measure('on_foot');
  await page.getByRole('button', { name: 'Aerial', exact: true }).click();
  await page.waitForFunction(() => observer.walk() === null);
  assert.deepEqual(await state(), after, 'viewing the paused city must not issue operational orders');
  assert.deepEqual(errors, []);
  console.log('ok: installed region renders real models, follows all fourteen agency headquarters, reads the live clock and enters/leaves on foot');
} finally {
  await browser?.close();
  server.kill();
  if (server.exitCode === null && server.signalCode === null) await new Promise(resolve => server.once('exit', resolve));
  await rm(saves, { recursive: true, force: true });
}
