// SPDX-License-Identifier: Apache-2.0
// The same bodies in the three modes, in a real browser with the real core: somebody hurt in the Living City falls with limbs of their own and is
// still hurt after saving and loading; a blow struck on foot reaches the core; crews can be seen in their vehicles; people fall in Operations Mode.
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
const saves = await mkdtemp(join(tmpdir(), 'metro-bodies-'));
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
  const page = await browser.newPage({ viewport: { width: 320, height: 200 } }), errors = [];
  page.setDefaultTimeout(150000);
  page.on('pageerror', e => errors.push(e.message));
  const get = async path => (await page.request.get(url + path)).json(), post = async (path, data) => (await page.request.post(url + path, { data })).json();
  const near = async (x, y) => get(`api/entities?x=${x}&y=${y}`), find = async (p, key) => (await near(p.x, p.y)).people.find(q => q.key === key);
  const enter = async query => { await page.goto(`${url}observer.html?detail=low${query}`); await page.waitForFunction(() => window.observer?.state()); await page.evaluate(() => observer.preset({ falls: 6, seats: 10, people: 20, far: 30 })); };
  const look = (x, up, z) => page.evaluate(([x, up, z]) => observer.view(x + 3, up + 1.8, z + 2, Math.atan2(-2, -3), -0.3), [x, up, z]);
  await post('api/speed', { speed: 0 }); await post('api/skip', { hours: 8.5 });

  // Two residents who stand about in the street, well apart.
  const { buildings } = await get('api/map'), people = [];
  for (let i = 7; i < buildings.length && people.length < 2; i += 97) {
    const b = buildings[i]; if (people.some(p => Math.hypot(p.x - b.x, p.y - b.y) < 400)) continue;
    const p = (await near(b.x, b.y)).people.find(p => p.agency === undefined && p.health === undefined && !p.moving && !['sit', 'lie'].includes(p.doing)); if (p) people.push(p);
  }
  assert.equal(people.length, 2, 'nobody stands in the streets at half past eight');
  const [first, second] = people, key = 'p:' + first.key;

  // Living City: the core says that somebody is hurt, the yard's ragdoll shows how they fall, and their place stays that of the core.
  await enter(''); await look(first.x, first.z || 0, first.y);
  await page.waitForFunction(k => { const a = observer.actors.get(k); return a?.x !== undefined && observer.bodies.area && observer.bodies.rigs.get(a.id)?.rest; }, key);
  assert.deepEqual(await post('api/command', { type: 'report_injury', a: first.key, x: 0.6 }), { ok: true });
  await post('api/speed', { speed: 1 }); await page.waitForFunction(k => observer.actors.get(k)?.fell, key);
  await page.waitForFunction(k => { const a = observer.actors.get(k); if (!a?.bones || !a.fell || a.fell.age < 1.2) return false; a.object.updateMatrixWorld(true); return a.bones.head.matrixWorld.elements[13] - a.floor < 0.7; }, key);
  const shown = await page.evaluate(k => { const a = observer.actors.get(k); return [a.object.position.x, a.object.position.z]; }, key), lies = await find(first, first.key);
  assert.ok(Math.hypot(shown[0] - lies.x, shown[1] - lies.y) < 0.6, 'the body lies where the core has it'); assert.ok(lies.health < 0.8);
  await post('api/speed', { speed: 0 }); await post('api/save', { name: 'bodies' }); const hurt = await find(first, first.key); await post('api/skip', { hours: 0.2 });
  assert.deepEqual(await post('api/load', { name: 'bodies' }), { ok: true }); assert.deepEqual(await find(first, first.key), hurt, 'their condition survives saving and loading');

  // Crews in their vehicles.
  const glass = ['suv', 'ambulance', 'fire_engine', 'armoured_response', 'support_van']; let ride = null; // the licensed patrol car has windows that are painted on
  for (let i = 0; i < buildings.length && !ride; i += 97) ride = (await near(buildings[i].x, buildings[i].y)).vehicles.find(v => v.aboard?.some(p => p.seat < 2) && glass.includes(v.kind));
  assert.ok(ride, 'no crew on the road'); await look(ride.x + 2, ride.z || 0, ride.y + 2);
  await page.waitForFunction(k => { const c = observer.riders.cars.get(k); return c && [...c.people.values()].some(f => f.a?.object.visible); }, 'v:' + ride.id);

  // On foot: a blow struck with the keyboard is taken down by the core.
  await look(second.x, second.z || 0, second.y); await page.waitForFunction(k => observer.actors.get(k)?.x !== undefined, 'p:' + second.key);
  await page.evaluate(() => observer.setMode('foot')); await page.waitForFunction(k => observer.walk()?.bodies.has(k), 'p:' + second.key);
  const deadline = Date.now() + 120000; let after;
  do {
    await page.evaluate(k => { const w = observer.walk(), c = w.world.characters.get(w.bodies.get(k)?.id), me = w.world.characters.get(w.me); if (!c || c.mode !== 'move' || me.mode !== 'move') return; if (Math.hypot(c.x - me.x, c.z - me.z) > 1.1) { me.capsule.place(c.x + 0.9, c.y + 0.02, c.z); me.take(); } me.yaw = Math.atan2(me.z - c.z, c.x - me.x); }, 'p:' + second.key);
    await page.keyboard.press('KeyF', { delay: 60 }); await page.waitForTimeout(400); after = await find(second, second.key);
  } while (after?.health === undefined && Date.now() < deadline);
  assert.ok(after?.health < 1, 'the core has taken down what the player did');

  // Operations Mode: two groups fight, and whoever goes down does so with limbs of their own.
  assert.deepEqual(await post('api/new', { seed: 14, tension: 0.5, profile: 'action', operations: true, settings: { kind: 5, ground: 2 } }), { ok: true });
  await enter('&operations=1'); await post('api/speed', { speed: 1 });
  await page.waitForFunction(() => observer.bodies.stats.falls > 0 && [...observer.actors.values()].some(a => a.fell && a.p.side !== undefined));
  assert.deepEqual(errors, []);
  console.log('ok: bodies fall, ride and stay hurt alike in the Living City, on foot and in Operations Mode');
} finally {
  await browser?.close();
  server.kill();
  if (server.exitCode === null && server.signalCode === null) await new Promise(resolve => server.once('exit', resolve));
  await rm(saves, { recursive: true, force: true });
}
