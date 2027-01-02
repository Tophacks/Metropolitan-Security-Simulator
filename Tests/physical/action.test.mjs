// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { ActionWatch, forceLines, headline } from '../../Tools/command_centre/static/action.js';

const one = (id, grave, more) => ({ id, grave, words: 'A standoff', district: 0, ...more });

test('an encounter is announced once when it begins and once when it is over', () => {
  const a = new ActionWatch();
  assert.deepEqual(a.receive([one(1, 1)]).began, []); // officers who talk with somebody are no news
  assert.equal(a.receive([one(1, 2)]).began.length, 1);
  assert.equal(a.receive([one(1, 3)]).began.length, 0);
  assert.equal(a.receive([one(1, 0)]).ended.length, 0); // handcuffed by now, and still the same encounter
  assert.equal(a.receive([]).ended.length, 1);
  assert.equal(a.receive([]).ended.length, 0);
});

test('the camera is moved only when that was asked for', () => {
  const a = new ActionWatch();
  assert.equal(a.choose([one(1, 3)], 0), null);
  assert.equal(a.view('street', 99999, false), 'street');
  a.on = true;
  assert.equal(a.choose([one(1, 3)], 0).id, 1);
  assert.equal(a.view('street', 99999, false), 'street'); // whoever looks elsewhere is left alone
});

test('it stays with one, goes to a graver one, and looks at the place for a while when it is over', () => {
  const a = new ActionWatch(); a.on = true;
  assert.equal(a.choose([one(1, 2)], 0).id, 1);
  assert.equal(a.choose([one(1, 2), one(2, 2)], 20000), null);
  assert.equal(a.choose([one(1, 2), one(2, 3)], 5000), null); // not at once
  assert.equal(a.choose([one(1, 2), one(2, 3)], 20000).id, 2);
  assert.equal(a.choose([one(3, 2)], 30000), null);
  assert.equal(a.choose([one(3, 2)], 41000), null);
  assert.equal(a.choose([one(3, 2)], 43000).id, 3);
});

test('the picture changes between near and above, and stays near indoors', () => {
  const a = new ActionWatch(); a.on = true; a.choose([one(1, 3)], 0);
  assert.equal(a.view('encounter', 5000, false), 'encounter');
  assert.equal(a.view('encounter', 14000, false), 'tactical');
  assert.equal(a.view('tactical', 18000, false), 'tactical');
  assert.equal(a.view('tactical', 22000, false), 'encounter');
  assert.equal(a.view('tactical', 22000, true), 'encounter');
  a.current = { id: -10000000 };
  assert.equal(a.view('encounter', 90000, false), 'encounter'); // a large fight
});

test('the notice says what and where', () => {
  assert.equal(headline(one(1, 2), [{ name: 'Harbour' }]), 'A standoff in Harbour');
  assert.equal(headline(one(1, 2, { district: undefined }), []), 'A standoff');
});

test('a crew, a team, a group and a person are described in the same way', () => {
  const lines = forceLines([
    { kind: 'person', side: 1, name: 'The person', doing: 'uneasy', strength: 1, hurt: 0, left: 0 },
    { kind: 'group', side: 2, name: 'Second group', doing: 'leaving', strength: 2, hurt: 1, left: 3 }]);
  assert.deepEqual(lines, [{ side: 1, text: 'The person: uneasy' }, { side: 2, text: 'Second group (2): leaving, 1 hurt, 3 gone' }]);
  assert.deepEqual(forceLines(undefined), []);
});
