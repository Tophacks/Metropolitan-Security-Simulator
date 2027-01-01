// SPDX-License-Identifier: Apache-2.0
// The minister opens part of the briefing in Town12 and reads it while the city goes on: it has to stay open, and only that part.
// Then a city in which much happens, until officers have asked for a specialist team: every part of the briefing has to show it.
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
  page.on('console', m => { if (m.type() === 'error' && !/Failed to load resource/.test(m.text())) errors.push(m.text()); });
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

  await page.request.post(url + 'api/speed', { data: { speed: 0 } });
  await page.request.post(url + 'api/new', { data: { seed: 9, profile: 'high_intensity' } });
  const state = async () => (await (await page.request.get(url + 'api/state')).json()).state;
  let asked = 0;
  for (let day = 0; day < 20 && !asked; ++day) {
    await page.request.post(url + 'api/skip', { data: { hours: 24 } });
    asked = (await state()).public_safety?.specialists?.length || 0;
  }
  assert.ok(asked, 'nobody asked for a specialist team in twenty days');
  await page.reload();
  await page.getByRole('tab', { name: /^Decisions/ }).waitFor(); // all() does not wait: before the page is drawn it finds no tabs
  const tabs = await page.getByRole('tab').all();
  assert.ok(tabs.length > 1, 'the panel has no tabs');
  for (const tab of tabs) {
    await tab.click();
    await page.waitForFunction(() => document.querySelector('#panel').innerText.trim().length > 60);
  }
  const seen = [];
  for (const tab of tabs) { await tab.click(); await page.waitForTimeout(1500); seen.push(await page.locator('#panel').innerText()); }
  assert.ok(seen.some(t => /Specialist teams/.test(t) && /Asked for on day \d+, \d\d:\d\d/.test(t)), 'the request is not shown');
  assert.deepEqual(errors, []);
  console.log('ok: a part of the briefing stays open while the city goes on, and requests for specialist teams are shown');
} finally {
  await browser?.close();
  server.kill();
  if (server.exitCode === null && server.signalCode === null) await new Promise(resolve => server.once('exit', resolve));
  await rm(saves, { recursive: true, force: true });
}
