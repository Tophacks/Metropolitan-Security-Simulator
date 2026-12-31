// SPDX-License-Identifier: Apache-2.0
// The training yard in a real browser, played with a real keyboard: node Tests/physical/browser.mjs. Needs Playwright, but no simulation
// core and no built assets. It is not part of `node --test` because of that dependency.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const { chromium } = createRequire(import.meta.url)('playwright'), server = spawn('python3', [fileURLToPath(new URL('../../Tools/command_centre/server.py', import.meta.url)), '--yard', '--port', '0'], { stdio: ['ignore', 'pipe', 'inherit'] }); let browser;
try {
  const url = await new Promise((ok, no) => { server.stdout.on('data', d => { const m = String(d).match(/http:\S+physical\.html/); if (m) ok(m[0]); }); server.on('exit', () => no(new Error('the server stopped'))); });
  browser = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'] }); const page = await browser.newPage({ viewport: { width: 640, height: 360 } }), problems = []; page.on('pageerror', e => problems.push(e.message)); page.on('console', m => { if (m.type() === 'error') problems.push(m.text()); });
  await page.goto(`${url}?seed=3&people=8&assets=0&ratio=1&shadows=0`); await page.waitForFunction(() => window.yard?.ready(), null, { timeout: 40000 }); assert.equal(await page.evaluate(() => yard.me), null, 'starts as a spectator'); await page.click('text=Person'); assert.notEqual(await page.textContent('#target'), '');
  const until = (f, what) => page.waitForFunction(f, null, { timeout: 25000, polling: 30 }).catch(() => assert.fail(what)), put = (x, z, yaw) => page.evaluate(([x, z, yaw]) => { const c = yard.world.characters.get(yard.me); c.capsule.place(x, 0.05, z); c.take(); c.yaw = yard.player.yaw = yaw; }, [x, z, yaw]), key = page.keyboard;
  await page.evaluate(() => { window.self = () => yard.frame.people.find(p => p.id === yard.me); }); await page.click('#role'); await until(() => window.self()?.grounded && yard.ready(), 'takes control');
  await key.down('KeyW'); await key.down('ShiftLeft'); await until(() => Math.hypot(self().vx, self().vz) > 5.5, 'sprints'); await key.press('Space'); await until(() => !self().grounded && self().vy > 0, 'jumps'); await key.up('KeyW'); await key.up('ShiftLeft'); await until(() => self().grounded && Math.hypot(self().vx, self().vz) < 0.1, 'lands and stands still'); /* the jump may touch the edge of an obstacle first and fall on from there */ await key.press('KeyQ'); await until(() => self().mode === 'dodge', 'rolls'); await until(() => self().mode === 'move', 'gets up from the roll');
  await put(-12, 22.6, Math.PI / 2); await until(() => yard.frame.offers.some(o => /patrol car/.test(o.label)), 'offers the car'); await key.press('KeyE'); await until(() => self().mode === 'seated', 'gets in'); await key.down('KeyW'); await until(() => yard.frame.vehicles.find(v => v.driver === yard.me)?.speed > 4, 'drives'); await key.up('KeyW'); await key.down('Space'); await until(() => yard.frame.offers[0]?.label.startsWith('Get out'), 'brakes'); await key.up('Space'); await key.press('KeyE'); await until(() => self().mode === 'move', 'gets out');
  await page.evaluate(() => yard.world.characters.get(yard.me).knock(yard.world, 3, 2, 1)); await until(() => yard.view.figures.get(yard.me).doll, 'becomes a ragdoll'); await until(() => self().mode === 'move' && !yard.view.figures.get(yard.me).doll, 'gets up'); await key.press('KeyV'); await until(() => yard.me === null, 'goes back to spectating');
  await page.selectOption('#people', '40'); await until(() => yard.frame.people.length === 40 && yard.ready(), 'changes the number of people'); assert.deepEqual(problems, []); console.log('ok: the yard loads, plays and changes size in a browser');
} finally { await browser?.close(); server.kill(); }
