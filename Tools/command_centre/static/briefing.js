// SPDX-License-Identifier: Apache-2.0
// The minister's briefing is an observer of the authoritative state. No extra
// objectives, simulated incidents, or hidden changes to the city are generated here.
export function briefing(state) {
  const last = state.history.at(-1);
  // Older histories are sampled by the engine. Never treat a missing day as
  // zero incidents or present a sampled subtotal as a complete week's total.
  const start = last ? Math.max(0, last[0] - 6) : 0;
  const days = last ? state.history.filter(row => row[0] >= start && row[0] <= last[0]) : [];
  const expected = last ? last[0] - start + 1 : 0;
  const complete = days.length === expected && days.every((row, i) => row[0] === start + i);
  const first = days[0];
  const change = col => days.length > 1 ? last[col] - first[col] : null;
  return {
    vacancies: state.agencies.filter(a => !a.positions[0]?.holder || a.positions[0]?.acting),
    negativeBalances: state.agencies.filter(a => a.balance < 0),
    requests: state.requests.length,
    conduct: state.investigations.filter(v => v.accountability && !v.open && !v.reviewed).length,
    refusedAdvice: state.oversight.recommendations.filter(r => r.status === 'rejected').length,
    concerns: state.establishment.concerns.filter(c => c.open).length,
    week: {
      from: first ? first[0] + 1 : null,
      to: last ? last[0] + 1 : null,
      recorded: days.length,
      expected,
      complete,
      incidents: complete && expected > 0 ? days.reduce((sum, row) => sum + row[3], 0) : null,
      confidence: last ? last[1] : null,
      confidenceChange: change(1),
      morale: last ? last[7] : null,
      moraleChange: change(7),
      latestResponse: last && last[2] > 0 ? last[2] : null,
      damage: last ? last[4] : null,
      damageChange: change(4),
    },
  };
}

// Conservative gameplay scope: only strategic police directives are exposed.
const POLICE_TIERS = new Set(['municipal', 'provincial']);
const STRATEGIC_POLICIES = new Set(['community_engagement', 'force_restraint', 'prevention', 'transparency', 'preparedness']);
export function ministerPolicies(tier, names) {
  return POLICE_TIERS.has(tier)
    ? names.flatMap((name, index) => STRATEGIC_POLICIES.has(name) ? [{ name, index }] : [])
    : [];
}
