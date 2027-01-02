// SPDX-License-Identifier: Apache-2.0
import assert from 'node:assert/strict';
import test from 'node:test';
import { selectionReady } from './camera_ready.mjs';

function picture() {
  let renderedAt = 97, simulationAt = 100, moving = false, x = 220, visible = true;
  const render = { frame: 1 }, picked = { first: { key: 'person:7' } };
  const spectator = { picked, where: () => ({ x, y: 0, z: 0 }), project: x => ({ px: x, py: 200, seen: visible }) };
  globalThis.window = { observer: { spectator, state: () => ({ now: simulationAt }), time: () => renderedAt, travelling: () => moving, renderer: { info: { render } } } };
  return {
    renderedAt: v => { renderedAt = v; }, simulationAt: v => { simulationAt = v; },
    moving: v => { moving = v; }, visible: v => { visible = v; },
    frame: v => { render.frame++; x = v; }, choose: key => { picked.first = { key }; },
  };
}

test('the paused server tick must have reached the picture', () => {
  const p = picture();
  for (let i = 0; i < 5; ++i) { p.frame(220); assert.equal(selectionReady(100), false); }
  p.renderedAt(100); p.simulationAt(99);
  assert.equal(selectionReady(100), false);
  p.simulationAt(100);
  for (let i = 0; i < 2; ++i) { p.frame(220); assert.equal(selectionReady(100), false); }
  p.frame(220); assert.equal(selectionReady(100), true);
});

test('polling a slow renderer repeatedly does not count as multiple frames', () => {
  const p = picture(); p.renderedAt(100);
  for (let i = 0; i < 10; ++i) assert.equal(selectionReady(100), false);
  p.frame(254); assert.equal(selectionReady(100), false); // the delayed frame moves 34 pixels
  p.frame(254); assert.equal(selectionReady(100), false);
  p.frame(254); assert.equal(selectionReady(100), true);
});

test('a changing target, camera transition or invisible target resets convergence', () => {
  const p = picture(); p.renderedAt(100); p.frame(220); assert.equal(selectionReady(100), false);
  p.frame(220); assert.equal(selectionReady(100), false);
  p.choose('person:8'); p.frame(220); assert.equal(selectionReady(100), false);
  p.moving(true); p.frame(220); assert.equal(selectionReady(100), false);
  p.moving(false); p.frame(220); assert.equal(selectionReady(100), false);
  p.visible(false); p.frame(220); assert.equal(selectionReady(100), false);
  p.visible(true);
  for (let i = 0; i < 2; ++i) { p.frame(220); assert.equal(selectionReady(100), false); }
  p.frame(220); assert.equal(selectionReady(100), true);
});
