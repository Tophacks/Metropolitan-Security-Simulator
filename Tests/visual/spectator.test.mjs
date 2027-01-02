// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { Adapt, Sight } from '../../Tools/command_centre/static/scale.js';
import { Bookmarks, Selection, pickAt, teamOf } from '../../Tools/command_centre/static/spectator.js';
import { POSES, frameOf } from '../../Tools/command_centre/static/crowd.js';

const house = { x: 100, y: 0, w: 40, d: 60, h: 0, floors: 5, z: 0 }, eye = { x: 0, y: 2, z: 0 };
test('a house hides who is behind it, and nobody else', () => {
  const s = new Sight([house]);
  assert.ok(s.hidden(eye, 180, 1, 0), 'behind it');
  assert.ok(!s.hidden(eye, 60, 1, 0), 'before it'); assert.ok(!s.hidden(eye, 180, 1, 80), 'beside it'); assert.ok(!s.hidden({ x: 0, y: 200, z: 0 }, 180, 1, 0), 'seen over the roof');
  const edge = 180 * 27.5 / 80; assert.ok(!s.hidden(eye, 180, 1, edge, 1), 'half of them can be seen at the corner');
});
test('a turned house hides along its own sides', () => {
  const long = { ...house, w: 80, d: 12 }; assert.ok(!new Sight([long]).hidden(eye, 180, 1, 40)); assert.ok(new Sight([{ ...long, h: Math.PI / 2 }]).hidden(eye, 180, 1, 40));
});
test('the camera knows when it would be in a house', () => {
  const s = new Sight([house]); assert.ok(s.inside(100, 5, 0)); assert.ok(!s.inside(100, 40, 0), 'above the roof'); assert.ok(!s.inside(60, 5, 0), 'on the street'); assert.ok(!new Sight([{ ...house, floors: 0 }]).inside(100, 1, 0), 'an empty plot');
});

const play = (a, seconds, ms) => { for (let t = 0; t < seconds * 1000;) { const m = typeof ms === 'function' ? ms(a) : ms; a.frame(m); t += m; } return a; };
test('the picture gets coarser only when that helps', () => {
  assert.equal(play(new Adapt(() => {}), 20, 16).scale, 1, 'fast enough');
  const pixels = play(new Adapt(() => {}), 12, a => 40 * a.scale ** 2); assert.ok(pixels.scale < 1, 'limited by pixels');
  const other = new Adapt(() => {}); let least = 1; play(other, 60, a => { least = Math.min(least, a.scale); return 40; }); assert.equal(other.scale, 1, 'goes back when it does not help'); assert.equal(least, 0.85, 'and tries one step only');
});
test('single hitches change nothing, and it can be switched off', () => {
  const a = new Adapt(() => {}); for (let i = 0; i < 600; i++) a.frame(i % 60 ? 16 : 900); assert.equal(a.scale, 1);
  const b = play(new Adapt(() => {}), 12, a => 40 * a.scale ** 2); b.set(false); assert.equal(play(b, 12, 40).scale, 1); assert.equal(b.plain, false);
});

test('a click chooses the nearest thing that can be seen and reached', () => {
  const t = (px, more) => ({ px, py: 0, reach: 10, seen: true, ...more });
  const a = t(0), b = t(6); assert.equal(pickAt(1, 0, [a, b]), a); assert.equal(pickAt(5, 0, [a, b]), b); assert.equal(pickAt(40, 0, [a, b]), null); assert.equal(pickAt(0, 0, [t(0, { seen: false })]), null);
  const front = t(0, { depth: 0.1 }); assert.equal(pickAt(0, 0, [t(0, { depth: 0.9 }), front]), front);
});
test('a selection takes one or several, and a team is who belongs to the unit', () => {
  const s = new Selection(), a = { key: 'a' }, b = { key: 'b' }; s.choose(a); s.choose(b); assert.deepEqual(s.items, [b]); s.choose(a, true); assert.equal(s.items.length, 2); s.choose(b, true); assert.deepEqual(s.items, [a]); s.choose(null, true); assert.equal(s.first, a); s.choose(null); assert.equal(s.first, null);
  const all = new Map([['a', { unit: 3 }], ['b', { unit: 4 }], ['c', { unit: 3 }], ['d', {}]]); assert.deepEqual(teamOf(3, all), ['a', 'c']); assert.deepEqual(teamOf(-1, all), []); assert.deepEqual(teamOf(undefined, all), []);
});
test('bookmarks are kept for each place, nine at most, and damaged ones are left out', () => {
  const kept = new Map(), keep = (k, v) => v === undefined ? kept.get(k) ?? null : void kept.set(k, structuredClone(v)), b = new Bookmarks('town', keep);
  for (let i = 0; i < 12; i++) b.add('View ' + i, { x: i }); assert.equal(b.all.length, 9); assert.equal(b.add('more', {}), -1); b.remove(0);
  assert.equal(new Bookmarks('town', keep).all[0].name, 'View 1'); assert.equal(new Bookmarks('yard', keep).all.length, 0);
  kept.set('metro.views.town', [{ name: 5 }, null, { name: 'good', view: {} }]); assert.equal(new Bookmarks('town', keep).all.length, 1); kept.set('metro.views.town', 'nonsense'); assert.equal(new Bookmarks('town', keep).all.length, 0);
});
test('a light figure goes round its steps without a jump', () => {
  for (const c of Object.keys(POSES)) for (const p of [0, 0.3, 0.999, 1, -0.2, 7.5]) { const [a, b, k] = frameOf(c, p); assert.ok(Number.isInteger(a) && Number.isInteger(b) && k >= 0 && k < 1, c); }
  const [, next] = frameOf('walk', 0.999), [first] = frameOf('walk', 0); assert.equal(next, first); assert.deepEqual(frameOf('unknown', 0.4), frameOf('idle', 0));
});
