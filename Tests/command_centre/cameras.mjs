// SPDX-License-Identifier: Apache-2.0
// The spectator's cameras in the browser: every mode, moving while the city is paused, choosing, following, coming back, bookmarks, the views without
// perspective, the three displays, a crowd of 250, and Operations Mode, which begins with the Tactical camera and lets go of the player who moves it.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';
import { selectionReady } from './camera_ready.mjs';

const { chromium } = createRequire(import.meta.url)('playwright');
const home = process.env.METRO_INSTALLED_HOME, serverPath = home ? join(home, 'Tools/command_centre/server.py') : fileURLToPath(new URL('../../Tools/command_centre/server.py', import.meta.url));
const saves = await mkdtemp(join(tmpdir(), 'metro-cameras-')), args = [serverPath, '--town12', '--port', '0', '--seed', '7', '--saves', saves];
if (process.env.METROSIM) args.push('--binary', process.env.METROSIM);
const server = spawn(home ? join(home, 'runtime/python.exe') : process.env.PYTHON || 'python3', args, { stdio: ['ignore', 'pipe', 'inherit'] });
let browser;
try {
  const url = await new Promise((resolve, reject) => { let output = ''; server.stdout.on('data', d => { const m = (output += String(d)).match(/Command centre: (http:\S+)/); if (m) resolve(new URL('/', m[1]).href); }); server.once('exit', code => reject(new Error(`server stopped (${code})`))); server.once('error', reject); });
  browser = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'] });
  const page = await browser.newPage({ viewport: { width: 960, height: 540 } }), errors = []; page.setDefaultTimeout(60000); page.on('pageerror', e => errors.push(e.message));
  // The software renderer gets few pixels; nothing here is about how fast or how fine the picture is.
  const open = async query => { await page.goto(url + 'observer.html?detail=low' + query); await page.waitForFunction(() => window.observer?.renderer.info.render.calls > 0); await page.evaluate(() => { observer.adapt.on = false; Object.defineProperty(observer.adapt, 'scale', { get: () => 0.3 }); observer.adapt.changed(); }); };
  const post = async (path, data) => { const r = await page.request.post(url + path, { data }); assert.ok(r.ok(), path); return r.json(); }, state = async () => (await (await page.request.get(url + 'api/state')).json()).state;
  const eye = () => page.evaluate(() => observer.camera.position.toArray()), far = (a, b) => Math.hypot(...a.map((v, i) => v - b[i])), mode = () => page.evaluate(() => observer.mode()), rest = () => page.waitForFunction(() => !observer.travelling());
  const hold = async (key, metres) => { const from = await eye(); await page.keyboard.down(key); await page.waitForFunction(([f, m]) => Math.hypot(...observer.camera.position.toArray().map((v, i) => v - f[i])) > m, [from, metres]); await page.keyboard.up(key); return from; };

  // `node cameras.mjs city` or `operations` does one half only.
  if (process.argv[2] !== 'operations') {
  // --- the living city, paused
  await post('api/skip', { hours: 12 }); await post('api/speed', { speed: 0 }); await open(''); const before = await state();
  assert.equal(await page.evaluate(() => observer.attached()), false, 'nothing leads the camera of the living city');
  for (const [n, name] of ['Strategic', 'Tactical', 'Street', 'Follow', 'Free', 'Cinematic'].entries()) {
    await page.keyboard.press(String(n + 1)); assert.equal(await mode(), name.toLowerCase()); assert.equal(await page.getByRole('button', { name, exact: true }).getAttribute('aria-pressed'), 'true', name);
    await rest(); if (name === 'Strategic') assert.ok(await page.evaluate(() => observer.camera.position.y - observer.ground(observer.camera.position.x, observer.camera.position.z) > 300)); if (name === 'Street') await page.waitForFunction(() => { const c = observer.camera.position; return Math.abs(c.y - observer.ground(c.x, c.z, c.y) - 1.75) < 0.5; });
  }
  await hold('w', 2); assert.equal(await mode(), 'free', 'moving takes the camera from the director');
  // On a slow computer a flight takes fewer pictures, not more time
  await page.keyboard.press('1'); await rest(); const pictures = await page.evaluate(async () => {
    const real = window.requestAnimationFrame; let n = 0; window.requestAnimationFrame = f => setTimeout(() => { n++; f(performance.now()); }, 700); await new Promise(done => setTimeout(done, 1500));
    observer.setMode('tactical'); n = 0; while (observer.travelling() || !n) await new Promise(done => setTimeout(done, 50)); window.requestAnimationFrame = real; return n; });
  assert.ok(pictures <= 5, `the flight took ${pictures} pictures`);
  await page.keyboard.press('2'); await rest(); await hold('d', 3); await hold('e', 1); await page.getByRole('button', { name: 'Free', exact: true }).click(); await rest(); await hold('e', 4); assert.deepEqual(await state(), before, 'looking around does not change the city');
  // The wheel, the field of view and dragging
  await page.keyboard.press('2'); await rest(); const d0 = await page.evaluate(() => observer.rig.dist); await page.mouse.move(320, 150); await page.mouse.wheel(0, 600); await page.waitForFunction(d => observer.rig.dist > d * 1.3, d0);
  const yaw = await page.evaluate(() => observer.rig.yaw); await page.mouse.down(); await page.mouse.move(420, 170, { steps: 4 }); await page.mouse.up(); await page.waitForFunction(y => Math.abs(observer.rig.yaw - y) > 0.2, yaw);
  // Without perspective and back, in the same place and without building the city again
  const place = await eye(), geometries = await page.evaluate(() => observer.renderer.info.memory.geometries); await page.keyboard.press('o'); await page.waitForFunction(() => observer.lens().isOrthographicCamera && observer.lens().top > 1); assert.ok(far(await eye(), place) < 60); await page.keyboard.press('o'); await page.waitForFunction(() => observer.lens().isPerspectiveCamera);
  assert.ok(geometries > 0 && await page.evaluate(() => observer.renderer.info.memory.geometries) > 0.8 * geometries);
  // Bookmarks outlive the page
  await page.keyboard.press('5'); await rest(); await page.waitForTimeout(700); await page.keyboard.press('b'); const kept = await eye(); await hold('e', 15); await page.keyboard.press('Shift+Digit1'); await rest(); assert.ok(far(await eye(), kept) < 0.5, 'the saved view'); assert.equal(await page.evaluate(() => JSON.parse(localStorage.getItem('metro.views.' + document.getElementById('city').textContent)).length), 1);
  // Over a gap in the ground of the town, where nothing lies at any height, the camera stays where it is
  const gap = await page.evaluate(() => { for (let x = 1000; x < 2400; x += 7) for (let z = 4300; z < 5600; z += 7) if (observer.ground(x, z, 420) === 420 && observer.ground(x, z) === 0) return [x, z]; return null; }); assert.ok(gap, 'a place without ground');
  const still = await page.evaluate(async ([x, z]) => { const wait = ms => new Promise(done => setTimeout(done, ms)), p = observer.camera.position.clone(); observer.view(x, 420, z, 1, -0.5); await wait(4000); const y = observer.rig.eye.y; observer.view(p.x, p.y, p.z, 0, -0.5); return y; }, gap); assert.ok(Math.abs(still - 420) < 0.01, `the camera climbed to ${still}`);
  // Three displays
  await page.keyboard.press('h'); assert.equal(await page.locator('#stats').isVisible(), false); assert.equal(await page.locator('#clock').isVisible(), true); await page.keyboard.press('h'); for (const id of ['top', 'bottom', 'marks']) assert.equal(await page.locator('#' + id).isVisible(), false, id); await page.keyboard.press('Escape'); assert.equal(await page.locator('#bottom').isVisible(), true);
  // Choosing by a click, the panel, following and coming back, while the city runs
  await page.keyboard.press('4'); await page.waitForFunction(() => observer.spectator.picked.first); await post('api/speed', { speed: 1 }); await page.waitForFunction(() => { const w = observer.spectator.where(observer.spectator.picked.first), a = observer.rig.at; return w && Math.hypot(w.x - a.x, w.z - a.z) < 12; }); await rest(); await post('api/speed', { speed: 0 });
  // Wait for the paused server tick to be rendered, then for three distinct
  // pictures with a stable projection. Two timer samples of the same stale
  // picture are not evidence that the person is stationary.
  const pausedAt = (await state()).now;
  await page.evaluate(() => { window.__metroSelectionStable = null; });
  await page.waitForFunction(selectionReady, pausedAt, { polling: 1500 });
  const spot = await page.evaluate(() => { const s = observer.spectator, w = s.where(s.picked.first), p = s.project(w.x, w.y + 0.9, w.z); s.clear(); return [p.px, p.py]; }); await page.mouse.click(...spot, { delay: 700 }); await page.waitForFunction(() => observer.spectator.picked.first); await page.locator('#picked dl').waitFor(); await page.keyboard.press('h'); assert.equal(await page.locator('#picked').isVisible(), false, 'nothing about the selection in the minimal display'); await page.keyboard.press('h'); await page.keyboard.press('h'); assert.ok((await page.locator('#picked h2').textContent()).length > 1);
  await page.keyboard.press('5'); await rest(); await hold('e', 60); await page.keyboard.press('g'); await rest(); await page.waitForFunction(() => { const w = observer.spectator.where(observer.spectator.picked.first), a = observer.rig.at; return w && Math.hypot(w.x - a.x, w.z - a.z) < 5; });
  // Somebody chosen from the last report is followed although the next reports would be about a place too far from them
  await page.keyboard.press('Escape'); await page.evaluate(async () => {
    const real = window.requestAnimationFrame, wait = ms => new Promise(done => setTimeout(done, ms)); window.requestAnimationFrame = f => setTimeout(() => real(f), 2500); await wait(1000); // such a report comes before the next picture
    const c = observer.camera.position; observer.view(c.x - 900, c.y, c.z, Math.PI, -0.3); [...document.querySelectorAll('button')].find(b => b.textContent === 'Follow').click(); await wait(4000); window.requestAnimationFrame = real; }); assert.equal(await mode(), 'follow');
  await page.waitForFunction(() => { const s = observer.spectator, w = s.where(s.picked.first), a = observer.rig.at; return w && Math.hypot(w.x - a.x, w.z - a.z) < 12; }); await rest();
  // Somebody chosen long ago, whom the reports about another part of the town leave out, is found again
  for (const key of ['4', 'g']) {
    await page.keyboard.press('5'); await rest(); await page.waitForFunction(() => { const s = observer.spectator, one = [...s.o.latest()].find(([, p]) => p.unit === undefined); if (one) s.picked.choose(s.item(...one)); return !!one; }); await page.waitForTimeout(1500);
    await page.evaluate(() => { const c = observer.camera.position; observer.view(c.x - 1800, c.y + 60, c.z, Math.PI, -0.3); }); await page.waitForFunction(() => !observer.spectator.where(observer.spectator.picked.first));
    await page.keyboard.press(key); await page.waitForFunction(() => { const w = observer.spectator.where(observer.spectator.picked.first), a = observer.rig.at; return w && Math.hypot(w.x - a.x, w.z - a.z) < 12; }); await rest();
  }
  await page.keyboard.press('Space'); await page.waitForFunction(() => document.querySelector('#speeds [aria-pressed=true]')?.value !== '0'); await page.keyboard.press('Space'); await page.waitForFunction(() => document.querySelector('#speeds [aria-pressed=true]')?.value === '0');
  await page.keyboard.press('Escape'); assert.equal(await page.evaluate(() => observer.spectator.picked.first), null);
  // 250 people in the open, where the Tactical camera was before, since the last place followed can be among houses: whoever does not get a figure of their own is shown as one of the light ones, and all of them are only pictures
  const now = await state(); await page.evaluate(([x, , z]) => { const real = window.fetch, c = { x, z }, up = observer.ground(c.x, c.z); observer.view(c.x, up + 45, c.z, 0, -0.9); window.fetch = async (u, o) => { const r = await real(u, o); if (!String(u).startsWith('/api/entities')) return r; const e = await r.json(); e.people = Array.from({ length: 250 }, (_, i) => ({ key: 4 * (900000 + i) + 1, id: 900000 + i, x: c.x + 14 + (i % 16) * 3, y: c.z + ((i >> 4) - 8) * 3, z: up, h: i, build: i % 4, moving: false, clothes: i % 12, health: 1 })); return new Response(JSON.stringify(e)); }; }, place);
  await page.waitForFunction(() => observer.crowd.shown > 80); assert.ok(await page.evaluate(() => [...observer.actors.values()].filter(a => a.person).length <= 14)); assert.deepEqual(await state(), now);
  }
  if (process.argv[2] !== 'city') {
  // --- Operations Mode
  await post('api/new', { seed: 14, tension: 0.5, profile: 'action', operations: true, settings: { kind: 5, ground: 2 } }); await open('&operations=1');
  assert.equal(await mode(), 'tactical', 'where operations begin'); const near = () => page.waitForFunction(() => { const f = observer.fight(), a = observer.rig.at; return f && Math.hypot(a.x - f.x, a.z - f.y) < 60; }); await near(); assert.equal(await page.evaluate(() => observer.attached()), true);
  await hold('w', 5); assert.equal(await page.evaluate(() => observer.attached()), false, 'the player has the camera'); const mine = await page.evaluate(() => ({ ...observer.rig.at })); await page.waitForTimeout(6000); const later = await page.evaluate(() => ({ ...observer.rig.at })); assert.ok(Math.hypot(mine.x - later.x, mine.z - later.z) < 40, 'and keeps it');
  await page.keyboard.press('g'); await near(); assert.equal(await page.evaluate(() => observer.attached()), true); await page.keyboard.press('6'); assert.ok(['encounter', 'overhead', 'operation'].includes(await page.evaluate(() => observer.shot()))); await page.keyboard.press('5'); await page.waitForTimeout(3000); assert.equal(await mode(), 'free', 'no encounter takes it away');
  }
  assert.deepEqual(errors, []); console.log('ok: six cameras, paused movement, selection, bookmarks, orthographic views, displays, a crowd of 250 and Operations Mode');
} finally {
  await browser?.close(); server.kill(); if (server.exitCode === null && server.signalCode === null) await new Promise(resolve => server.once('exit', resolve)); await rm(saves, { recursive: true, force: true });
}
