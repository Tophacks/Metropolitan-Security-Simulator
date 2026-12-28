// SPDX-License-Identifier: Apache-2.0
// Real UI playthrough, against the authoritative C++ core. Requires Playwright
// and a freshly built metrosim. Does not substitute an invented state or clock.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const { chromium } = createRequire(import.meta.url)('playwright');
const saves = await mkdtemp(join(tmpdir(), 'metro-alpha-'));
const args = [fileURLToPath(new URL('../../Tools/command_centre/server.py', import.meta.url)), '--port', '0', '--seed', '7', '--saves', saves];
const region = process.env.METRO_REGION === '1';
if (region) args.push('--region');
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
  const page = await browser.newPage({ viewport: { width: 1440, height: 900 } });
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  const get = async path => (await page.request.get(url + path)).json();
  const state = async () => (await get('api/state')).state;
  const button = name => page.getByRole('button', { name, exact: true });
  const heading = name => page.getByRole('heading', { name, exact: true });
  const tab = name => page.getByRole('tab', { name: new RegExp('^' + name) });
  const action = async (path, act, type = null) => {
    const response = page.waitForResponse(r => r.url() === url + path && r.request().method() === 'POST'
      && (!type || r.request().postDataJSON()?.type === type), { timeout: 90000 });
    await act();
    const result = await response;
    assert.ok(result.ok(), await result.text());
    const body = await result.json();
    if (path === 'api/skip') assert.ok(Number.isInteger(body.now));
    else assert.equal(body.ok, true);
  };
  const slider = async (name, value, type) => action('api/command', () => page.getByRole('slider', { name, exact: true })
    .evaluate((input, v) => {
      input.value = String(v);
      input.dispatchEvent(new Event('input', { bubbles: true }));
      input.dispatchEvent(new Event('change', { bubbles: true }));
    }, value), type);

  await page.goto(url);
  await heading('Security minister’s briefing').waitFor();
  await heading('First daily review').waitFor();
  const initial = await state();
  assert.equal(initial.now, 0);
  assert.equal(initial.agencies.length, region ? 14 : 3);
  assert.equal((await get('api/map')).districts.length, region ? 6 : 1);
  assert.equal(Object.values(initial.civilians).reduce((sum, n) => sum + n, 0), region ? 3000 : 500);
  if (region) {
    await heading('Vice-minister’s regional report').waitFor();
    assert.ok(initial.regional_brief);
    const federal = initial.agencies.find(a => a.tier === 'federal');
    assert.ok(federal);
    await button(federal.name).click();
    await heading('Leadership').waitFor();
    assert.equal(await page.getByRole('slider').count(), 1, 'federal service is not micromanaged');
    assert.equal(await button('Dismiss').count(), 0);
    assert.equal(await button('Look for a new chief').count(), 0);
    await button('All agencies').click();
  }
  const emergency = initial.agencies.find(a => a.tier === 'emergency');
  assert.ok(emergency, 'the district has an autonomous emergency agency');
  await button(emergency.name).click();
  await heading('Leadership').waitFor();
  assert.equal(await page.getByRole('slider').count(), 1, 'emergency service exposes only its budget share');
  assert.equal(await button('Dismiss').count(), 0);
  assert.equal(await button('Look for a new chief').count(), 0);
  assert.equal(await page.getByRole('slider', { name: 'Share of the envelope', exact: true }).count(), 1);
  await button('Agency file').click();
  await page.getByRole('dialog').getByRole('button', { name: 'Performance', exact: true }).waitFor();
  await button('Close').click();
  await button('All agencies').click();
  const agency = initial.agencies[0], previous = agency.positions[0].holder.id;
  await button(agency.name).click();
  await heading('Leadership').waitFor();
  assert.equal(await page.getByRole('slider').count(), 6, 'police have a budget share and five strategic directives');
  assert.equal(await page.getByLabel('Authorised strength', { exact: true }).count(), 0);
  assert.equal(await heading('Departments').count(), 0);
  await action('api/command', () => button('Look for a new chief').click(), 'open_search');
  const search = (await state()).establishment.searches[0];
  await page.getByRole('dialog').waitFor();
  // Leave the board, ensure it remains open, and return voluntarily from the
  // briefing. Simply viewing it must not mutate simulation state.
  await button('Close').click();
  await tab('Briefing').click();
  await heading('Appointment boards').waitFor();
  const beforeBoard = await state();
  await button('Review appointment board: ' + agency.name).click();
  await page.getByRole('dialog').waitFor();
  assert.deepEqual(await state(), beforeBoard);
  const detail = await get(`api/detail?kind=search&id=${search.id}`);
  const candidate = detail.candidates.find(c => !c.withdrawn && c.official !== previous);
  assert.ok(candidate);
  await button(candidate.name).click();
  await action('api/command', () => button('Interview').click(), 'interview_candidate');
  const interviewed = await get(`api/detail?kind=search&id=${search.id}`);
  const note = interviewed.candidates.find(c => c.official === candidate.official).evidence.find(e => e.kind === 'interview');
  assert.ok(note);
  await page.getByRole('dialog').getByText(note.text, { exact: true }).waitFor();
  await action('api/command', () => button('Appoint ' + candidate.name).click(), 'appoint_leader');
  await page.getByRole('dialog').waitFor({ state: 'hidden' });
  assert.equal((await state()).agencies[0].positions[0].holder.id, candidate.official);
  await button(agency.name).click();
  await heading('Leadership').waitFor();

  await slider('Community engagement', 80, 'set_policy');
  await slider('Share of the envelope', 40, 'set_budget_share');
  await tab('Decisions').click();
  await slider('Funding', 65, 'set_oversight_funding');
  const policy = await state();
  assert.equal(policy.agencies[0].directive[1], 0.8);
  assert.equal(policy.agencies[0].share, 0.4);
  assert.equal(policy.oversight.funding, 0.65);
  await tab('Recovery').click();
  assert.equal(await page.getByLabel('Yearly recovery budget in millions').count(), 0);
  assert.equal(await page.getByRole('button', { name: /^(Give|Remove) priority$/ }).count(), 0);
  await tab('Briefing').click();

  for (let i = 0; i < 7; i++) await action('api/skip', () => button('Skip a day').click());
  await heading('Review of completed days').waitFor();
  await page.getByText('Days 1–7 · 7 of 7 daily records available.', { exact: false }).waitFor();
  const week = await state();
  assert.equal(week.now, 7 * 86400);
  assert.equal(week.history.length, 7);
  assert.ok(week.history.reduce((sum, row) => sum + row[3], 0) > 0);
  await button('Save').click();
  await page.locator('#saveName').fill('browser first week');
  await action('api/save', () => page.getByRole('dialog').getByRole('button', { name: 'Save', exact: true }).click());
  await page.getByRole('dialog').waitFor({ state: 'hidden' });
  await action('api/skip', () => button('Skip a day').click());
  await button('Load').click();
  await action('api/load', () => page.getByRole('dialog').getByRole('button', { name: 'Load', exact: true }).click());
  await page.getByRole('dialog').waitFor({ state: 'hidden' });
  await page.getByText('Days 1–7 · 7 of 7 daily records available.', { exact: false }).waitFor();
  assert.deepEqual(await state(), week);
  assert.deepEqual(errors, []);
  console.log('ok: actual minister UI, minister control scope, candidate interview/appointment, policies, budget, oversight, seven days and exact save/load');
} finally {
  await browser?.close();
  server.kill();
  // Wait for the server to release files before removing them.
  if (server.exitCode === null && server.signalCode === null) await new Promise(resolve => server.once('exit', resolve));
  await rm(saves, { recursive: true, force: true });
}
