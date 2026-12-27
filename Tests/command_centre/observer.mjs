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
  browser = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'] });
  const page = await browser.newPage({ viewport: { width: 640, height: 360 } });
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
  await page.goto(url + 'observer.html?detail=low');
  await page.waitForFunction(() => window.observer?.renderer.info.render.calls > 0 && window.observer.renderer.info.render.triangles > 0);
  assert.equal(await page.locator('#city').textContent(), 'Greater Harrowgate');
  assert.equal(await page.locator('#message').textContent(), '');
  assert.equal(await page.evaluate(() => observer.state().agencies.length), 14);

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
  await page.getByRole('button', { name: 'On foot', exact: true }).click();
  await page.waitForFunction(() => observer.walk()?.self()?.grounded === true);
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
