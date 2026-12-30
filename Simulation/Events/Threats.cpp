// SPDX-License-Identifier: Apache-2.0
// Groups that last, and threats that go beyond ordinary crime. A group has members, money, weapons and a reputation among the
// services, and all of that changes with what happens to it. What the groups do is abstract: a place, a time, people and an
// effect on the city. How it is done is not described anywhere.
#include "Establishment/Establishment.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr int kLargestGroup = 12;
constexpr double kWeaponsCost = 4000;
} // namespace

/// A few angry people without trust in the government find each other. They are not members of any other group.
void Simulation::groupsFound() {
    Society& s = w.society;
    s.plots.state = w.seed ^ 0x706c6f7473ull;
    if (!w.law.enabled && w.scenario.legislation.empty()) return;
    if (w.civilians.size() <= 200) return;
    CrimeNetwork group;
    std::vector<std::pair<double, Id>> all;
    for (const auto& c : w.civilians)
        if (const Character& p = soul(c.id); p.network == kNone)
            all.push_back({p.anger + 0.5 * p.impulse + 0.6 * (1 - c.trust) - 0.5 * p.conscience + s.plots.normal(0, 0.1), c.id});
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t k = 0; k < 4 && k < all.size(); ++k) group.members.push_back(all[k].second);
    group.district = at(w.buildings, at(w.civilians, group.members[0]).home).district;
    group.influence = s.plots.range(0.3, 0.55);
    s.radical = sizeOf(w.regional.networks);
    for (Id c : group.members) {
        soul(c).network = s.radical;
        soul(c).conscience = std::min(soul(c).conscience, 0.35);
    }
    w.regional.networks.push_back(std::move(group));
}

/// What a group turns to on a day on which it does something out of the ordinary.
OffenceKind Simulation::plotOf(Id network) {
    Society& s = w.society;
    const double u = s.plots.uniform();
    if (!w.law.enabled) return OffenceKind::Surveillance;
    if (network == s.external)
        return u < 0.5    ? OffenceKind::Surveillance
               : u < 0.75 ? OffenceKind::Influence
               : u < 0.93 ? OffenceKind::CyberAttack
                          : OffenceKind::Sabotage;
    if (network == s.radical)
        return u < 0.5    ? OffenceKind::Vandalism
               : u < 0.83 ? OffenceKind::Threat
               : u < 0.93 ? OffenceKind::WeaponsTrade
                          : OffenceKind::Sabotage;
    const double funds = at(w.regional.networks, network).funds;
    return u < 0.4 && funds > kWeaponsCost ? OffenceKind::WeaponsTrade
           : u < 0.9                       ? OffenceKind::BorderViolation
                                           : OffenceKind::CyberAttack;
}

/// People join groups through people they know, and leave them after prison or when their conscience wins.
void Simulation::groupsDay() {
    Society& s = w.society;
    if (!w.law.enabled) return;
    for (Id id = 0; id < sizeOf(w.regional.networks); ++id) {
        CrimeNetwork& n = at(w.regional.networks, id);
        n.funds *= 0.985; // it is spent
        const double join = s.plots.uniform(), leave = s.plots.uniform();
        const Id who = n.members.empty() ? kNone : at(n.members, s.plots.index(sizeOf(n.members)));
        if (who == kNone) continue;
        if (atLarge(at(w.civilians, who)) && sizeOf(n.members) < kLargestGroup && join < 0.03 * (0.4 + n.influence))
            for (const auto& t : soul(who).ties) {
                Character& p = soul(t.other);
                if (t.close < 0.45 || p.network != kNone || !atLarge(at(w.civilians, t.other))) continue;
                if (p.need + 0.5 * p.anger - p.conscience < -0.15) continue;
                p.network = id;
                p.conscience = std::max(0.1, p.conscience - 0.1);
                n.members.push_back(t.other);
                ++n.joined, ++s.stats.joinedGroups;
                break;
            }
        Character& p = soul(who);
        if (sizeOf(n.members) > 2 && leave < 0.01 + 0.04 * p.charged * p.conscience) {
            p.network = kNone;
            p.conscience = clamp01(p.conscience + 0.15);
            n.members.erase(std::find(n.members.begin(), n.members.end(), who));
            ++n.left, ++s.stats.leftGroups;
        }
    }
    s.disruptions.erase(
        std::remove_if(s.disruptions.begin(), s.disruptions.end(), [&](const Disruption& d) { return d.until <= w.now; }),
        s.disruptions.end());
}

void Simulation::offenceBears(const Offence& o) {
    Society& s = w.society;
    if (!w.law.enabled) return;
    CrimeNetwork* group = o.network == kNone ? nullptr : &at(w.regional.networks, o.network);
    const auto worried = [&](Id building, double weight) { // whoever leads the service that is housed there
        const Id agency = at(w.buildings, building).agency;
        if (agency != kNone)
            if (Official* c = chief(at(w.agencies, agency))) c->stress = clamp01(c->stress + weight);
    };
    switch (o.kind) {
    case OffenceKind::CyberAttack: {
        const Id agency = at(w.buildings, o.building).agency;
        if (agency == kNone) break;
        const SimTime length = static_cast<SimTime>((2 + 16 * o.severity) * s.plots.range(0.6, 1.4) * kHour);
        s.disruptions.push_back({agency, o.id, w.now, w.now + length});
        ++s.stats.disruptions;
        worried(o.building, 0.08);
        break;
    }
    case OffenceKind::Threat:
        worried(o.building, 0.1 + 0.15 * o.severity);
        break;
    case OffenceKind::Influence: {
        District& d = at(w.districts, o.district);
        for (int k = 0; k < 15; ++k) {
            Civilian& c = at(w.civilians, s.plots.index(sizeOf(w.civilians)));
            const double sway = 0.06 * (1 - soul(c.id).civic);
            if (at(w.buildings, c.home).district != o.district) continue;
            c.trust = clamp01(c.trust - sway);
            soul(c.id).anger = clamp01(soul(c.id).anger + sway);
        }
        d.confidence = clamp01(d.confidence - 0.004 * (0.5 + o.severity));
        for (auto& a : s.assessments) // and the services are given something false to read
            if (a.network == s.external) a.confidence *= s.plots.range(0.85, 1);
        break;
    }
    case OffenceKind::WeaponsTrade:
        if (group && group->arms < 5) ++group->arms, group->funds = std::max(0.0, group->funds - kWeaponsCost);
        break;
    case OffenceKind::BorderViolation:
    case OffenceKind::Smuggling:
        if (group) group->funds += 3000 + 9000 * o.severity;
        break;
    default:
        if (group) group->funds += 0.5 * o.loss;
        break;
    }
}

bool Simulation::disrupted(Id agency) const {
    return std::any_of(w.society.disruptions.begin(), w.society.disruptions.end(),
                       [&](const Disruption& d) { return d.agency == agency && d.until > w.now; });
}

/// Somebody died of an assault or a robbery. If the police knew of it, the same case goes on with more people; if not, the
/// hospital tells them.
void Simulation::homicide(Id victim) {
    Society& s = w.society;
    if (!w.law.enabled) return;
    Id id = kNone;
    for (const auto& o : s.offences)
        if (o.victim == victim && (o.kind == OffenceKind::Assault || o.kind == OffenceKind::Robbery) &&
            o.stage == OffenceStage::Done && w.now - o.t < 30 * kDay)
            id = o.id;
    if (id == kNone) return;
    Offence& o = at(s.offences, id);
    o.fatal = true;
    o.severity = std::max(o.severity, 0.95);
    ++s.stats.homicides;
    if (o.incident == kNone) {
        offenceKnown(id);
        return;
    }
    const Id incident = o.incident;
    if (caseOf(incident) == kNone) openInvestigation(at(w.incidents, incident));
    const Id file = caseOf(incident);
    if (file == kNone) return;
    Case& f = at(s.cases, file);
    Investigation& v = at(w.investigations, f.investigation);
    v.effort *= 1.6;
    v.title = "Homicide in " + at(w.districts, o.district).name;
    if (f.stage == CaseStage::Unsolved) f.stage = CaseStage::Open, v.open = true;
    log(LogCategory::Incident, 2,
        "A victim of violence in " + at(w.districts, o.district).name + " has died. The case is a homicide.", f.agency, incident);
}

/// After the repair: did it break, or was it broken? Whoever leads there may look, and may miss it.
void Simulation::failureLookedAt(const Incident& inc) {
    if (!w.law.enabled || def(inc).key != "infrastructure_failure" || caseOf(inc.id) != kNone) return;
    for (const auto& o : w.society.offences) {
        if (o.incident != inc.id || o.kind != OffenceKind::Sabotage) continue;
        const Agency& ag = at(w.agencies, inc.lead);
        const double looks = 0.15 + 0.5 * effectOf(ag, Policy::InvestigationFocus) + 0.3 * inc.severity;
        if (!w.society.plots.chance(looks)) {
            ++w.society.stats.takenForFailure;
            return;
        }
        openInvestigation(inc);
        log(LogCategory::Incident, 2,
            "The damage in " + at(w.districts, inc.district).name + " was done on purpose, according to the " + ag.shortName +
                ".",
            inc.lead, inc.id);
        return;
    }
}

// --- Contradictory assessments ------------------------------------------------------------------------------------------------

/// Two services write about the same district and cannot both be right.
bool Simulation::assessmentsClash(Id& a, Id& b, Id& district) {
    const auto& all = w.society.assessments;
    for (const auto& x : all)
        for (const auto& y : all) {
            if (x.agency >= y.agency || x.district != y.district) continue;
            const bool other = x.network != y.network || x.external != y.external || x.members > 2 * y.members ||
                               y.members > 2 * x.members || std::abs(x.confidence - y.confidence) > 0.35;
            if (!other) continue;
            a = x.agency, b = y.agency, district = x.district;
            ++w.society.stats.contradictions;
            return true;
        }
    return false;
}

/// Those who compare the two are more likely than not to believe the one with something behind it.
Id Simulation::betterFounded(const Incident& inc, Id guess) {
    double lead = 0, subject = 0;
    for (const auto& a : w.society.assessments) {
        if (a.district != inc.district) continue;
        const double worth = a.network == kNone ? 0 : a.confidence;
        if (a.agency == inc.lead) lead = std::max(lead, worth);
        if (a.agency == inc.subject) subject = std::max(subject, worth);
    }
    if (lead == subject || w.society.plots.chance(0.3)) return guess;
    return lead > subject ? inc.lead : inc.subject;
}

void Simulation::clashSettled(const Incident& inc, Id right) {
    for (auto& a : w.society.assessments) {
        if (a.district != inc.district || (a.agency != inc.lead && a.agency != inc.subject)) continue;
        a.confidence = a.agency == right ? clamp01(a.confidence + 0.12) : 0.5 * a.confidence;
        const Id other = a.agency == inc.lead ? inc.subject : inc.lead;
        if (a.agency == right && !std::count(a.shared.begin(), a.shared.end(), other)) a.shared.push_back(other);
    }
}

} // namespace metro
