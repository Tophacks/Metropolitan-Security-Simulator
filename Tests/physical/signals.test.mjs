// SPDX-License-Identifier: Apache-2.0
import { test } from 'node:test';
import assert from 'node:assert/strict';
import * as T from '../../Tools/command_centre/static/vendor/three.min.js';
import { signalApproaches, SignalView } from '../../Tools/command_centre/static/signals.js';

const map = { traffic_signals: [{ node: 5, x: 0, y: 0 }],
  edges: [
    { kind: 'street', x1: -100, y1: 0, x2: 0, y2: 0 },
    { kind: 'arterial', x1: 0, y1: 0, x2: 0, y2: 100 },
    { kind: 'street', x1: 0, y1: 0, x2: 100, y2: 0 },
    { kind: 'water', x1: 0, y1: 0, x2: 0, y2: -100 },
    { kind: 'street', x1: 80, y1: 100, x2: 80, y2: 200 },
  ] };

test('only regulated approaches carry signal heads, on the roadside facing traffic', () => {
  const a = signalApproaches(map);
  assert.equal(a.length, 3);
  assert.deepEqual(a.map(x => x.axis), [0, 1, 0]);
  assert.equal(a[0].x, -9); assert.equal(a[0].z, 5.15);
  assert.equal(a[1].x, 8.15); assert.equal(a[1].z, 9);
  assert.equal(a[2].x, 9); assert.equal(a[2].z, -5.15);
  assert.equal(a[1].yaw, 0);
  assert.deepEqual(signalApproaches({ edges: map.edges }), []);
});

test('observer uses only the authoritative phase, clearance, and missing state', () => {
  const parent = new T.Group(), view = new SignalView(parent, map);
  assert.equal(parent.children.length, 2);
  const c = new T.Color(), colour = i => (view.lens.getColorAt(i, c), c.getHex());
  const expect = (axis, colourRed, colourGreen) => {
    view.approaches.forEach((a, i) => {
      if (a.axis !== axis) return;
      assert.equal(colour(i * 3), colourRed);
      assert.equal(colour(i * 3 + 2), colourGreen);
      assert.equal(colour(i * 3 + 1), 0x3b2505);
    });
  };
  view.update({ traffic_signals: [{ node: 5, green_axis: 0 }] });
  expect(0, 0x3a0c0c, 0x20ff68); expect(1, 0xff2929, 0x093e19);
  const version = view.lens.instanceColor.version;
  view.update({ traffic_signals: [{ node: 5, green_axis: 0 }] });
  assert.equal(view.lens.instanceColor.version, version);
  view.update({ traffic_signals: [{ node: 5, green_axis: -1 }] });
  expect(0, 0xff2929, 0x093e19); expect(1, 0xff2929, 0x093e19);
  view.update({ traffic_signals: [{ node: 5, green_axis: 1 }] });
  expect(0, 0xff2929, 0x093e19); expect(1, 0x3a0c0c, 0x20ff68);
  view.update({});
  expect(0, 0x3a0c0c, 0x093e19); expect(1, 0x3a0c0c, 0x093e19);
  view.dispose(); assert.equal(parent.children.length, 0);
});
