// SPDX-License-Identifier: Apache-2.0
// Accountability for officers: lapses, who notices them, who speaks up, how they are investigated and what follows.
#include "World/Simulation.h"

#include <algorithm>

namespace metro {

namespace conduct {
constexpr const char* kPublicNames[] = {"poor judgement",  "poor communication", "an incomplete report",
                                        "a late report",   "excessive firmness", "a false report",
                                        "neglect of duty", "improper favour",    "a complaint without substance"};
} // namespace conduct

void Simulation::ruleCheck(Rule r, bool kept) {
    ++w.officerStats.occasions[idx(r)];
    w.officerStats.breaches[idx(r)] += !kept;
}

/// Pull toward wrongdoing at one opportunity, 0..0.6. Strain and a poor culture push; integrity and the risk of discovery hold
/// back. For most people, most of the time, this is close to nothing.
double Simulation::temptation(Id person, double pressure) const {
    const Officer& o = officer(person);
    const Person& p = at(w.people, person);
    const Agency& ag = at(w.agencies, p.agency);
    const double push = 0.45 * pressure + 0.25 * (1 - p.morale) + 0.2 * o.stress + 0.3 * (1 - ag.culture);
    // A professional standards department that steps in early helps people to resist.
    const double hold = p.integrity + 0.25 * o.deterrence + 0.1 * o.trait(Trait::Conscientiousness) + 0.1 * (ag.vigilance - 0.5);
    return std::clamp(0.35 + push - hold, 0.0, 0.6) + 0.002;
}

Id Simulation::lapse(Id person, ConductKind kind, double severity, Id incident) {
    Conduct c;
    c.id = sizeOf(w.conduct);
    c.person = person;
    c.incident = incident;
    c.kind = kind;
    c.severity = clamp01(severity);
    c.t = w.now;
    w.conduct.push_back(c);
    if (isMisconduct(kind)) {
        ++w.officerStats.misconduct;
        mind(person).deterrence = clamp01(mind(person).deterrence - 0.02); // it seems to have gone unnoticed
    } else {
        ++w.officerStats.mistakes;
        if (severity > 0.12) remember(person, MemoryKind::Mistake, -0.3, 0.2 + 0.4 * severity);
    }
    return c.id;
}

/// Colleagues who were there, the supervisor and residents may each bring a lapse to light.
void Simulation::witness(Id id, const std::vector<Id>& present) {
    const Conduct c = at(w.conduct, id);
    const bool wrong = isMisconduct(c.kind);
    const Agency& ag = at(w.agencies, at(w.people, c.person).agency);
    for (Id q : present) {
        if (q == c.person || at(w.conduct, id).known) continue;
        Officer& o = mind(q);
        // Loyalty to a friend and fear of consequences compete with principle.
        const double voice = 0.55 * at(w.people, q).integrity + 0.25 * ag.culture + 0.15 * effectOf(ag, Policy::Transparency) +
                             0.35 * c.severity - 0.35 * std::max(0.0, trustIn(o, c.person)) - 0.2 * o.trait(Trait::Neuroticism) -
                             0.35;
        const bool speaks = o.rng.chance(clamp01(voice) * (wrong ? 1 : 0.4));
        if (wrong) ruleCheck(Rule::SpeakUp, speaks), bond(q, c.person, -0.12 * (0.5 + c.severity));
        if (!speaks) continue;
        send(MessageKind::Concern, q, o.supervisor, c.incident);
        expose(id, q);
        if (o.rng.chance(0.35)) bond(c.person, q, -0.25); // it gets around who said it
    }
    if (at(w.conduct, id).known) return;
    Officer& o = mind(c.person);
    const double eye = o.supervisor == kNone ? 0 : 0.08 + 0.18 * officer(o.supervisor).skill(Craft::Judgement);
    const bool resident = (c.kind == ConductKind::ExcessiveFirmness || c.kind == ConductKind::ImproperFavour) &&
                          o.rng.chance(0.2 + 0.4 * c.severity);
    if (resident || o.rng.chance(eye)) expose(id, resident ? kNone : o.supervisor);
}

/// The matter becomes known. Honest mistakes are settled by the supervisor at once; the rest go to an investigation, which is
/// opened on the hour because this may be called while an incident is being processed.
void Simulation::expose(Id id, Id source) {
    Conduct& c = at(w.conduct, id);
    if (c.known) return;
    c.known = true;
    w.officerStats.misconductKnown += isMisconduct(c.kind);
    if (c.kind < ConductKind::ExcessiveFirmness) {
        c.upheld = true;
        c.closed = w.now;
        discipline(c, 0);
        if (source != kNone && source != c.person) bond(c.person, source, c.sanction <= Sanction::Coaching ? 0.02 : -0.05);
        return;
    }
    remember(c.person, MemoryKind::Complaint, -0.4, 0.3 + 0.5 * c.severity, source);
}

void Simulation::openConductCase(Id id) {
    const Conduct c = at(w.conduct, id);
    const Id agency = at(w.people, c.person).agency, type = typeIndex("misconduct");
    const Officer& o = officer(c.person);
    // A first, minor neglect is settled by the supervisor, as is everything in a scenario without formal investigations.
    const bool minor = c.kind == ConductKind::NeglectOfDuty && c.severity < 0.35 && o.warnings == 0 && o.supervisor != kNone;
    if (type == kNone || minor) {
        Conduct& own = at(w.conduct, id);
        own.closed = w.now;
        own.upheld = isMisconduct(c.kind);
        if (own.upheld) discipline(own, 0);
        return;
    }
    ++at(w.people, c.person).complaints;
    // Somebody already under investigation answers for everything in one case, which grows stronger with each allegation.
    for (auto& open : w.conduct)
        if (open.person == c.person && open.investigation != kNone && open.closed == 0) {
            at(w.conduct, id).investigation = open.investigation;
            double& evidence = at(w.investigations, open.investigation).evidence;
            evidence = clamp01(evidence + (isMisconduct(c.kind) ? 0.1 : 0.02));
            return;
        }
    ++at(w.agencies, agency).stats.misconduct;
    const Id incident = createIncident(type, at(w.buildings, at(w.agencies, agency).facilities[0]).district, c.severity);
    Incident& inc = at(w.incidents, incident);
    inc.lead = inc.subject = agency;
    inc.subjectPerson = c.person;
    openInvestigation(inc);
    Investigation& v = w.investigations.back();
    // What can be found depends on what happened.
    Rng& r = mind(c.person).rng;
    const double trace =
        isMisconduct(c.kind) ? r.normal(0.6 + 0.25 * c.severity + (c.selfReported ? 0.2 : 0), 0.1) : r.range(0.05, 0.25);
    // Nobody examines themselves as well as others, and the commission does it best.
    v.evidence = clamp01(clamp01(trace) * (v.agency == agency ? 0.7 : v.oversight ? 1 + 0.2 * w.oversight.funding : 1));
    at(w.conduct, id).investigation = v.id;
    log(LogCategory::Accountability, 1, "A complaint is lodged about conduct in the " + at(w.agencies, agency).shortName + ".",
        agency, incident);
}

bool Simulation::conductFinding(Investigation& v, const Incident& inc) {
    Conduct* main = nullptr; // the gravest allegation in the case decides
    int more = 0;
    for (auto& c : w.conduct) {
        if (c.investigation != v.id) continue;
        if (main) ++more;
        if (!main || isMisconduct(c.kind) > isMisconduct(main->kind) ||
            (isMisconduct(c.kind) == isMisconduct(main->kind) && c.severity > main->severity))
            main = &c;
    }
    if (!main) return false; // a case from before this city had individual officers
    Conduct& c = *main;
    Agency& ag = at(w.agencies, v.subjectAgency);
    const bool wrong = isMisconduct(c.kind);
    v.substantiated = mind(c.person).rng.chance(clamp01(1.15 * v.evidence - 0.12));
    w.officerStats.upheld += v.substantiated;
    w.officerStats.upheldWrongly += v.substantiated && !wrong;
    c.upheld = v.substantiated;
    c.closed = w.now;
    if (c.upheld) discipline(c, more);
    for (auto& other : w.conduct)
        if (other.investigation == v.id && &other != &c)
            other.closed = w.now, other.upheld = c.upheld && isMisconduct(other.kind),
            other.sanction = other.upheld ? c.sanction : Sanction::None;
    if (!c.upheld) {
        v.finding = "Not substantiated on the available evidence.";
        if (wrong)
            mind(c.person).deterrence = clamp01(mind(c.person).deterrence - 0.05);
        else
            remember(c.person, MemoryKind::Cleared, 0.35, 0.4);
        return true;
    }
    v.finding = std::string("Substantiated. Outcome: ") + kSanctionNames[idx(c.sanction)] + ".";
    const double openness = effectOf(ag, Policy::Transparency), harm = 0.05 * c.severity * (1.2 - openness);
    ag.reputation = clamp01(ag.reputation - harm);
    District& d = at(w.districts, inc.district);
    d.confidence = clamp01(d.confidence - 0.5 * harm);
    ag.culture = clamp01(ag.culture + 0.004);
    // Colleagues hear about it, and draw conclusions about what is tolerated.
    for (const auto& p : w.people)
        if (p.agency == ag.id && p.status < PersonStatus::Retired) mind(p.id).deterrence = sway(mind(p.id).deterrence, 0.01);
    return true;
}

/// Progressive discipline: the same act by somebody with the same file always leads to the same result.
void Simulation::discipline(Conduct& c, int more) {
    Person& p = at(w.people, c.person);
    if (p.status >= PersonStatus::Retired) return;
    Officer& o = mind(c.person);
    const bool mistake = c.kind < ConductKind::ExcessiveFirmness;
    double weight = c.severity * (mistake ? 0.25 : 0.9) + (mistake ? 0.04 : 0.2) * o.warnings - (c.selfReported ? 0.15 : 0) +
                    0.1 * std::min(more, 4);
    if (c.kind == ConductKind::FalseReport) weight += 0.1; // the cover-up counts for more than the slip
    Sanction s = weight < 0.18   ? Sanction::Coaching
                 : weight < 0.38 ? Sanction::Warning
                 : weight < 0.55 ? Sanction::Reprimand
                 : weight < 0.85 ? Sanction::Suspension
                 : weight < 1.0  ? Sanction::Demotion
                                 : Sanction::Dismissal;
    if (mistake) s = std::min(s, Sanction::Reprimand);
    if (s == Sanction::Demotion && p.rank == 0) s = Sanction::Suspension;
    // Senior officials answer to the Director, who can dismiss them; the service itself goes no further than this.
    if (p.official != kNone) s = std::min(s, holdsPost(p) ? Sanction::Reprimand : Sanction::Suspension);
    c.sanction = s;
    if (s >= Sanction::Suspension && p.unit != kNone)
        o.pending = std::max(o.pending, s);
    else
        applySanction(c.person, s);
    if (s >= Sanction::Reprimand)
        log(LogCategory::Accountability, 1,
            p.name + " (" + at(w.agencies, p.agency).shortName + ") receives a " + kSanctionNames[idx(s)] + " for " +
                conduct::kPublicNames[idx(c.kind)] + ".",
            p.agency);
}

void Simulation::applySanction(Id person, Sanction s) {
    Person& p = at(w.people, person);
    Officer& o = mind(person);
    ++w.officerStats.sanctions[idx(s)];
    if (s == Sanction::Coaching) { // a mistake talked through is worth more than one hidden
        size_t weakest = 0;
        for (size_t i = 1; i < kCraftCount; ++i)
            if (o.craft[i] < o.craft[weakest]) weakest = i;
        o.craft[weakest] = clamp01(o.craft[weakest] + 0.01 * (1 - o.craft[weakest]));
        if (o.supervisor != kNone) bond(person, o.supervisor, 0.01);
        return;
    }
    ++o.warnings;
    o.warned = w.now;
    o.deterrence = clamp01(o.deterrence + 0.08 * static_cast<double>(s));
    o.performance = clamp01(o.performance - 0.03 * static_cast<double>(s));
    remember(person, MemoryKind::Sanction, -0.25 - 0.1 * static_cast<double>(s), 0.4 + 0.1 * static_cast<double>(s),
             o.supervisor);
    bond(person, o.supervisor, -0.03 * static_cast<double>(s));
    if (s == Sanction::Demotion && p.rank > 0) --p.rank, o.ambition = clamp01(o.ambition - 0.1);
    if (s == Sanction::Suspension && p.status == PersonStatus::Active) {
        p.status = PersonStatus::Suspended;
        p.statusUntil = w.now + 30 * kDay;
        schedule(p.statusUntil, EventType::PersonRecovered, person);
        if (o.mode != DutyMode::OffDuty) shiftEnd(person);
        if (o.mode == DutyMode::OffDuty) enter(person, DutyMode::Unavailable, Activity::None);
    }
    if (s == Sanction::Dismissal) {
        p.status = PersonStatus::Dismissed;
        ++at(w.agencies, p.agency).stats.left;
        ++at(w.agencies, p.agency).monthStats.left;
        if (o.mode != DutyMode::OffDuty) shiftEnd(person);
    }
}

} // namespace metro
