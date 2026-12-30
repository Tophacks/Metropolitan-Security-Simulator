// SPDX-License-Identifier: Apache-2.0
// The minister opens part of the briefing in Town12 and reads it while the city goes on: it has to stay open, and only that part.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const { chromium } = createRequire(import.meta.url)('playwright');
const saves = await mkdtemp(join(tmpdir(), 'metro-records-'));
const args = [fileURLToPath(new URL('../../Tools/command_centre/server.py', import.meta.url)), '--port', '0', '--seed', '7', '--town12', '--saves', saves];
if (process.env.METROSIM) args.push('--binary', process.env.METROSIM);
const server = spawn(process.env.PYTHON || 'python3', args, { stdio: ['ignore', 'pipe', 'inherit'] });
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
  browser = await chromium.launch(process.env.CHROMIUM_PATH ? { executablePath: process.env.CHROMIUM_PATH } : {});
  const page = await browser.newPage({ viewport: { width: 1440, height: 900 } }), errors = [];
  page.on('pageerror', error => errors.push(error.message));
  await page.goto(url);
  await page.getByRole('tab', { name: /^Decisions/ }).click();
  const parts = page.locator('#panel details');
  await parts.nth(1).waitFor();
  const all = () => parts.evaluateAll(l => l.map(d => [d.dataset.key, d.open]));
  const keys = (await all()).map(([key]) => key);
  assert.ok(keys.every(Boolean) && new Set(keys).size === keys.length, 'every part that opens has a name of its own');
  const last = keys.at(-1);
  await parts.last().locator('summary').click();
  await page.evaluate(() => { document.querySelector('#panel').firstElementChild.dataset.old = '1'; });
  await page.request.post(url + 'api/speed', { data: { speed: 60 } });
  await page.waitForFunction(() => !document.querySelector('#panel').firstElementChild.dataset.old); // the panel was drawn again
  assert.deepEqual((await all()).filter(([, open]) => open).map(([key]) => key), [last]);
  assert.deepEqual(errors, []);
  console.log('ok: a part of the briefing stays open while the city goes on');
} finally {
  await browser?.close();
  server.kill();
  if (server.exitCode === null && server.signalCode === null) await new Promise(resolve => server.once('exit', resolve));
  await rm(saves, { recursive: true, force: true });
}
