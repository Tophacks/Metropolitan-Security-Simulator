// SPDX-License-Identifier: Apache-2.0
import assert from 'node:assert/strict';
import test from 'node:test';
import { briefing, ministerPolicies } from '../../Tools/command_centre/static/briefing.js';

const state = history => ({
  history,
  agencies: [
    { id: 0, balance: -10, positions: [{ holder: null }] },
    { id: 1, balance: 50, positions: [{ holder: { name: 'A' }, acting: true }] },
    { id: 2, balance: 0, positions: [{ holder: { name: 'B' } }] },
  ],
  requests: [{}],
  investigations: [{ accountability: true, open: false, reviewed: false }, { accountability: true, open: true }, { accountability: false, open: false }],
  oversight: { recommendations: [{ status: 'rejected' }, { status: 'accepted' }] },
  establishment: { concerns: [{ open: true }, { open: false }] },
});
const day = (d, confidence = 0.55 + d * 0.01) => [d, confidence, d ? 12 : 0, d, 12 - d, 1000, 1, 0.6];

test('no history: report no measurements, but surface actionable institutional state', () => {
  const b = briefing(state([]));
  assert.equal(b.week.recorded, 0);
  assert.equal(b.week.incidents, null);
  assert.equal(b.week.confidenceChange, null);
  assert.equal(b.week.latestResponse, null);
  assert.deepEqual(b.vacancies.map(a => a.id), [0, 1]);
  assert.deepEqual(b.negativeBalances.map(a => a.id), [0]);
  assert.deepEqual([b.requests, b.conduct, b.refusedAdvice, b.concerns], [1, 1, 1, 1]);
});

test('a single completed day is not described as a trend', () => {
  const w = briefing(state([day(0)])).week;
  assert.equal(w.incidents, 0);
  assert.equal(w.latestResponse, null);
  assert.equal(w.from, 1);
  assert.equal(w.to, 1);
  assert.equal(w.confidenceChange, null);
});

test('the seven most recent complete days have exact recorded totals and endpoint deltas', () => {
  const rows = Array.from({ length: 10 }, (_, d) => day(d));
  const s = state(rows), before = JSON.stringify(s), w = briefing(s).week;
  assert.equal(w.expected, 7);
  assert.equal(w.recorded, 7);
  assert.equal(w.from, 4);
  assert.equal(w.to, 10);
  assert.equal(w.incidents, 42);
  assert.ok(Math.abs(w.confidenceChange - 0.06) < 1e-10);
  assert.equal(w.damageChange, -6);
  assert.equal(w.latestResponse, 12);
  assert.equal(JSON.stringify(s), before, 'the briefing cannot change the simulation');
});

test('a sampled history cannot masquerade as a complete weekly incident total', () => {
  const w = briefing(state([day(0), day(4), day(7), day(9)])).week;
  assert.equal(w.expected, 7);
  assert.equal(w.recorded, 3);
  assert.equal(w.complete, false);
  assert.equal(w.incidents, null);
  assert.equal(w.from, 5);
  assert.equal(w.to, 10);
});

test('only strategic police policy controls are exposed, retaining the engine indices', () => {
  const names = ['visible_patrol', 'community_engagement', 'investigation_focus', 'force_restraint', 'prevention', 'overtime_use', 'fleet_maintenance', 'transparency', 'mutual_aid', 'preparedness', 'training_investment', 'staff_welfare', 'recruitment_standards'];
  const expected = [1, 3, 4, 7, 9].map(index => ({ name: names[index], index }));
  for (const tier of ['municipal', 'provincial']) assert.deepEqual(ministerPolicies(tier, names), expected);
  for (const tier of ['emergency', 'federal', 'marine', 'specialist', 'unknown', undefined]) assert.deepEqual(ministerPolicies(tier, names), []);
  assert.deepEqual(ministerPolicies('municipal', ['new_policy', 'transparency', 'prevention']), [{ name: 'transparency', index: 1 }, { name: 'prevention', index: 2 }]);
});
