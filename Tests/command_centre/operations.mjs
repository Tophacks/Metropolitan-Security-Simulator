// SPDX-License-Identifier: Apache-2.0
// Operations Mode in the browser: the camera goes to a fight by itself, also when it is far away from the last place.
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
const saves = await mkdtemp(join(tmpdir(), 'metro-operations-'));
const args = [serverPath, '--town12', '--port', '0', '--seed', '7', '--saves', saves];
if (process.env.METROSIM) args.push('--binary', process.env.METROSIM);
const server = spawn(home ? join(home, 'runtime/python.exe') : process.env.PYTHON || 'python3', args, { stdio: ['ignore', 'pipe', 'inherit'] });
let browser;
try {
  const url = await new Promise((resolve, reject) => {
    let output = '';
    server.stdout.on('data', d => { const m = (output += String(d)).match(/Command centre: (http:\S+)/); if (m) resolve(new URL('/', m[1]).href); });
    server.once('exit', code => reject(new Error(`server stopped (${code})`)));
    server.once('error', reject);
  });
  browser = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'] });
  const page = await browser.newPage({ viewport: { width: 640, height: 360 } }), errors = [];
  page.setDefaultTimeout(120000);
  page.on('pageerror', e => errors.push(e.message));
  // Two groups who shoot at each other from the first second.
  const made = await page.request.post(url + 'api/new', { data: { seed: 14, tension: 0.5, profile: 'action', operations: true, settings: { kind: 5, ground: 2 } } });
  assert.deepEqual(await made.json(), { ok: true });
  await page.goto(url + 'observer.html?operations=1&detail=low');
  const watched = () => page.waitForFunction(() => {
    const o = window.observer, f = o?.fight(), c = o?.camera.position;
    return f && f.id <= -10000000 && Math.hypot(c.x - f.x, c.z - f.y) < 200 && [...o.actors.values()].filter(a => a.p?.side !== undefined).length >= 4;
  });
  await watched();
  const away = await page.evaluate(() => { const f = observer.fight(), c = observer.camera.position; c.x += 3000; c.z -= 2000; return Math.hypot(c.x - f.x, c.z - f.y); });
  assert.ok(away > 1000);
  await page.waitForTimeout(1500);
  await watched();
  assert.deepEqual(errors, []);
  console.log('ok: the camera finds a fight in Operations Mode, and finds it again from far away');
} finally {
  await browser?.close();
  server.kill();
  if (server.exitCode === null && server.signalCode === null) await new Promise(resolve => server.once('exit', resolve));
  await rm(saves, { recursive: true, force: true });
}
