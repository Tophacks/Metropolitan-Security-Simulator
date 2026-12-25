// SPDX-License-Identifier: Apache-2.0
// Officers at an incident: an uncertain picture, a choice of approach, calls for assistance, lessons, and the report afterwards.
// Everything is an abstract game quantity; no real procedure is described.
#include "Intelligence/Cognition.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace scenes {
constexpr SimTime kAskAgain = 15 * kMinute;
constexpr int kMostRequests = 2;
constexpr double kDanger[kSituationCount] = {0.5, 0.45, 0.55, 0.9, 1.1}; ///< how much strength a scene of this kind calls for
constexpr double kExposure[kApproachCount] = {0.35, 0.5, 0.7, 0.9, 0.1}; ///< how far an approach exposes the crew

struct Effect {
    double tension = 0; ///< change in five minutes
    double power = 1;   ///< pace of the work
};
/// What an approach really does. Officers never see this; they learn it from results.
Effect effect(Situation s, Approach a, const Officer& o) {
    const bool crowd = s == Situation::Assembly, conflict = s == Situation::Conflict, danger = s == Situation::Danger;
    switch (a) {
    case Approach::Dialogue: {
        const double reach = crowd || conflict ? 1.0 : danger ? 0.6 : 0.5;
        const double talk = 0.6 * o.skill(Craft::DeEscalation) + 0.4 * o.skill(Craft::Communication);
        return {-(0.01 + 0.09 * talk) * reach, crowd ? 1.0 : 0.85};
    }
    case Approach::Procedure:
        return {-0.02 - 0.02 * o.skill(Craft::Procedure), 1.0};
    case Approach::Firm: {
        const double control = o.skill(Craft::Judgement);
        return {crowd ? 0.10 : conflict ? 0.045 - 0.05 * control : danger ? -0.02 - 0.04 * control : 0.05, 1.2};
    }
    case Approach::Hold:
        return {-0.005, 0.55};
    default:
        return {0, 0.8};
    }
}
double benefit(const Effect& e) { return 0.5 - 2.2 * e.tension + 0.35 * (e.power - 0.9); }
double risk(Approach a, double severity, double strength) {
    const double exposed = 1 - strength;
    return kExposure[idx(a)] * severity * exposed * exposed;
}
/// Firmness is out of place at a lawful assembly and in minor matters.
bool gentle(Situation s, double severity) { return s == Situation::Assembly || (s != Situation::Danger && severity < 0.3); }
} // namespace scenes

Situation Simulation::situationOf(const Incident& inc) const {
    const IncidentTypeDef& t = def(inc);
    if (t.lawful) return Situation::Assembly;
    bool armed = false;
    for (const auto& n : t.needs) armed |= n.capability == kCapabilityNames[idx(Capability::Tactical)];
    if (armed) return Situation::Danger;
    if (t.hazard.distrust > 0) return Situation::Conflict;
    if (!t.needs.empty() && t.needs[0].capability != kCapabilityNames[idx(Capability::Patrol)] &&
        t.needs[0].capability != kCapabilityNames[idx(Capability::Investigation)])
        return Situation::Aid;
    return Situation::Service;
}

Scene* Simulation::sceneOf(Id incident) {
    for (auto& s : w.scenes)
        if (s.incident == incident) return &s;
    return nullptr;
}

void Simulation::crewSent(const Unit& u) {
    for (Id p : u.crew) joinIncident(p, false);
}

void Simulation::joinIncident(Id person, bool onScene) {
    Officer& o = mind(person);
    ++o.chain;
    if (!o.plan.empty()) ++w.officerStats.interrupted, o.plan.clear();
    enter(person, DutyMode::Incident, onScene ? Activity::Scene : Activity::Travel);
}

void Simulation::crewArrived(Id unit) {
    const Unit& u = at(w.units, unit);
    for (Id p : u.crew) enter(p, DutyMode::Incident, Activity::Scene);
    const Incident& inc = at(w.incidents, u.incident);
    if (Scene* s = sceneOf(inc.id)) {
        // Whoever turns up when it matters is remembered.
        if (s->requests > 0 && !s->helped) {
            s->helped = true;
            remember(s->lead, MemoryKind::Supported, 0.4, 0.5, u.crew[0], inc.district, static_cast<int>(situationOf(inc)));
        }
        bond(s->lead, u.crew[0], 0.03);
        bond(u.crew[0], s->lead, 0.015);
        return;
    }
    Officer& o = mind(u.crew[0]);
    Scene s;
    s.incident = inc.id;
    s.lead = u.crew[0];
    const Situation kind = situationOf(inc);
    const double heat = kind == Situation::Assembly   ? 0.22
                        : kind == Situation::Conflict ? 0.32
                        : kind == Situation::Danger   ? 0.45
                                                      : 0.12;
    s.tension = s.started = clamp01(heat + 0.4 * inc.severity * (kind == Situation::Assembly ? 0.5 : 1) +
                                    0.3 * (0.6 - at(w.districts, inc.district).confidence) + o.rng.normal(0, 0.05));
    // The officer arrives with the control room's version of events.
    s.belief = inc.reportedSeverity;
    s.doubt = 0.1 + 0.35 * (1 - inc.certainty);
    ++w.officerStats.scenes;
    w.officerStats.firstError += std::abs(s.belief - inc.severity);
    w.scenes.push_back(s);
}

void Simulation::crewReleased(const Unit& u) {
    for (Id p : u.crew) enter(p, DutyMode::Aftercare, Activity::Return);
}

void Simulation::chooseApproach(Scene& s, const Incident& inc, double strength) {
    using namespace scenes;
    Officer& o = mind(s.lead);
    const Person& p = at(w.people, s.lead);
    const Situation kind = situationOf(inc);
    const double restraint = effectOf(at(w.agencies, p.agency), Policy::ForceRestraint);
    const auto trait = [&](Trait t) { return o.trait(t) - 0.5; };

    const double past = recall(o, kind); // bad memories of such scenes make people careful
    const double caution = clamp01(0.5 + 0.5 * trait(Trait::Neuroticism) - 0.3 * past);
    const bool unsure = w.officerModel.uncertainty;
    const double worst = clamp01(s.belief + (unsure ? caution * s.doubt : 0));
    const bool mild = gentle(kind, s.belief);
    const double noise = (0.02 + 0.07 * o.stress + 0.05 * p.fatigue) * (1.3 - o.skill(Craft::Judgement));
    const bool advised = o.focus && w.now < o.adviceUntil;

    std::array<double, kApproachCount> u{};
    for (size_t k = 0; k < kApproachCount; ++k) {
        const auto a = static_cast<Approach>(k);
        u[k] = o.lessons[idx(kind) * kApproachCount + k] - risk(a, worst, strength) * (0.6 + 0.8 * caution);
        if (a == s.approach) u[k] += 0.03; // changing tack has a cost of its own
        switch (a) {
        case Approach::Assess: // knowing more is worth most when the picture is unclear
            u[k] += unsure ? 1.2 * s.doubt * s.doubt - 0.04 : -0.04;
            break;
        case Approach::Dialogue:
            u[k] += 0.10 * trait(Trait::Agreeableness) + 0.08 * trait(Trait::Extraversion) +
                    0.12 * (o.skill(Craft::DeEscalation) - 0.5);
            break;
        case Approach::Procedure:
            u[k] += 0.12 * trait(Trait::Conscientiousness);
            break;
        case Approach::Firm: {
            const double respect = 0.4 + 0.3 * p.integrity + 0.3 * o.deterrence;
            u[k] += -0.16 * trait(Trait::Agreeableness) + 0.15 * (o.stress - 0.3) - 0.05 * o.mood -
                    restraint * respect * (mild ? 0.35 : 0.06);
            break;
        }
        default:
            u[k] += 0.08 * trait(Trait::Neuroticism);
        }
        if (!w.officerModel.deliberate) u[k] = o.rng.uniform();
        u[k] += o.rng.normal(0, noise);
        // Advice may tip a close call. It may not talk an officer into something the rules forbid.
        if (advised && o.adviceApproach == static_cast<int>(k) && !(a == Approach::Firm && mild))
            u[k] += std::clamp(o.adviceBias, -1.0, 1.0) * kMaxBias;
    }
    const size_t best = static_cast<size_t>(std::max_element(u.begin(), u.end()) - u.begin());
    s.approach = static_cast<Approach>(best);
    o.choiceAtScene = true;
    o.choice = static_cast<int>(best);
    o.choiceWorth = u[best];
    o.runnerUp = kNone;
    for (size_t k = 0; k < kApproachCount; ++k)
        if (k != best && (o.runnerUp == kNone || u[k] > o.runnerUpWorth))
            o.runnerUp = static_cast<int>(k), o.runnerUpWorth = u[k];

    // Compare with the best permitted choice, judged with full knowledge.
    double top = -1, mine = 0;
    size_t ideal = 0;
    for (size_t k = 0; k < kApproachCount; ++k) {
        const auto a = static_cast<Approach>(k);
        if (a == Approach::Firm && gentle(kind, inc.severity)) continue;
        const double v = benefit(effect(kind, a, o)) - risk(a, inc.severity, strength);
        if (v > top) top = v, ideal = k;
    }
    mine = benefit(effect(kind, s.approach, o)) - risk(s.approach, inc.severity, strength);
    ++w.officerStats.sceneChoices;
    ++w.officerStats.approaches[best];
    w.officerStats.bestChoices += ideal == best;
    w.officerStats.regret += std::max(0.0, top - mine);
    w.officerStats.beliefError += std::abs(s.belief - inc.severity);
}

/// Five minutes at a scene. Returns how fast the crews work compared with the usual pace.
double Simulation::sceneUpdate(Incident& inc) {
    using namespace scenes;
    Scene* found = sceneOf(inc.id);
    if (!found) return 1;
    std::vector<Id> present;
    bool coming = false;
    for (Id uid : inc.units) {
        const Unit& u = at(w.units, uid);
        if (u.status != UnitStatus::OnScene) coming = true;
        if (u.status == UnitStatus::OnScene)
            for (Id p : u.crew)
                if (at(w.people, p).status == PersonStatus::Active) present.push_back(p);
    }
    if (present.empty()) return 1;
    Scene& s = *found;
    if (std::find(present.begin(), present.end(), s.lead) == present.end()) {
        // Command passes to the most senior member still there. Something is always lost in the telling.
        const Id before = s.lead;
        s.lead = *std::max_element(present.begin(), present.end(),
                                   [&](Id a, Id b) { return at(w.people, a).rank < at(w.people, b).rank; });
        s.doubt = std::min(0.4, s.doubt + (send(MessageKind::Handover, before, s.lead, inc.id) ? 0.04 : 0.12));
        s.conduct = kNone;
    }
    Officer& o = mind(s.lead);
    Person& p = at(w.people, s.lead);
    const Situation kind = situationOf(inc);
    double strength = 0.2, trust = 0;
    for (Id q : present) {
        strength += 0.15 * (0.6 + 0.4 * at(w.people, q).skill) * (1 - 0.4 * at(w.people, q).fatigue);
        if (q != s.lead) trust += trustIn(o, q);
    }
    strength = clamp01(strength);
    if (present.size() > 1) trust /= static_cast<double>(present.size() - 1);

    // Look: a noisy observation is weighed against what was believed before.
    const double noise = 0.26 * (1.2 - 0.7 * o.skill(Craft::Awareness)) * (1 + 0.5 * p.fatigue + 0.4 * o.stress) *
                         (1 - 0.35 * o.practice[idx(kind)]) * (s.approach == Approach::Assess ? 0.6 : 1);
    const double observed = clamp01(inc.severity + o.rng.normal(0, noise));
    const double gain = w.officerModel.uncertainty ? s.doubt * s.doubt / (s.doubt * s.doubt + noise * noise) : 1;
    s.belief = lerp(s.belief, observed, gain);
    s.doubt = std::max(0.04, s.doubt * std::sqrt(1 - gain) + 0.01); // the scene keeps changing, so certainty is never complete

    chooseApproach(s, inc, strength);
    ++s.spent[idx(s.approach)];

    // Honest slips: likelier when tired, strained or new to this kind of scene.
    const double slip =
        0.011 * (1.5 - o.skill(Craft::Judgement)) * (1 + p.fatigue + o.stress) * (1.2 - 0.6 * o.practice[idx(kind)]);
    double extra = 0;
    if (o.rng.chance(slip)) {
        const bool words = o.skill(Craft::Communication) < o.skill(Craft::Judgement);
        extra = o.rng.range(0.04, 0.12);
        s.conduct = lapse(s.lead, words ? ConductKind::PoorCommunication : ConductKind::Misjudgement, clamp01(extra * 5), inc.id);
        witness(s.conduct, present);
    }
    // Firmness where the rules ask for restraint is a breach, whether from bad judgement or bad will.
    const bool mild = gentle(kind, s.belief), firm = s.approach == Approach::Firm;
    if (mild) ruleCheck(Rule::Proportionate, !firm);
    if (firm && (s.conduct == kNone || !isMisconduct(at(w.conduct, s.conduct).kind))) {
        const double t = temptation(s.lead, 0.25 + 0.5 * o.stress);
        const bool wilful = o.rng.chance(mild ? 0.1 + t : 0.08 * t);
        if (wilful || (mild && s.conduct == kNone)) {
            s.conduct = lapse(s.lead, wilful ? ConductKind::ExcessiveFirmness : ConductKind::Misjudgement,
                              clamp01(0.2 + 0.5 * s.tension + o.rng.range(0, 0.3)), inc.id);
            witness(s.conduct, present);
        }
    }

    // Act: the approach moves the mood of the scene, which otherwise follows the facts.
    const Effect e = effect(kind, s.approach, o);
    const double settle = kind == Situation::Assembly ? 0.2 : inc.severity;
    s.tension = clamp01(s.tension + e.tension + extra + 0.04 * (settle - s.tension) + o.rng.normal(0, 0.01));

    // Call for help when the scene may be more than those present, and those on the way, can handle.
    const bool needed = !coming && kDanger[idx(kind)] * inc.severity > strength;
    if (!coming && s.requests < kMostRequests && (s.requests == 0 || w.now - s.asked >= kAskAgain)) {
        const double caution = 0.5 + 0.8 * (o.trait(Trait::Neuroticism) - 0.5) - 0.2 * recall(o, kind);
        const double feared = kDanger[idx(kind)] * clamp01(s.belief + (w.officerModel.uncertainty ? caution * s.doubt : 0));
        const bool asks = feared > strength + 0.06 * (o.trait(Trait::Extraversion) - 0.5) + o.rng.normal(0, 0.02);
        if (needed) ruleCheck(Rule::SeekSupport, asks);
        w.officerStats.helpNeeded += needed;
        w.officerStats.helpAsked += asks;
        w.officerStats.helpAskedNeeded += asks && needed;
        if (asks && send(MessageKind::AssistanceRequest, s.lead, kNone, inc.id)) {
            ++s.requests;
            s.asked = w.now;
            log(LogCategory::Incident, 0,
                p.name + " (" + at(w.agencies, p.agency).shortName + ") asks for assistance in " +
                    at(w.districts, inc.district).name + ".",
                p.agency, inc.id);
        }
    }

    // Learn: compare the result with what was expected.
    if (w.officerModel.learning) {
        double& lesson = o.lessons[idx(kind) * kApproachCount + idx(s.approach)];
        const double seen = benefit(e) + o.rng.normal(0, 0.08 * (1.3 - o.skill(Craft::Judgement)));
        lesson = clamp01(lerp(lesson, seen, 0.03 + 0.07 * (1 - o.practice[idx(kind)])));
    }
    if (s.approach == Approach::Dialogue)
        o.craft[idx(Craft::DeEscalation)] = clamp01(o.skill(Craft::DeEscalation) + 0.0006 * (1 - o.skill(Craft::DeEscalation)));
    for (Id q : present) {
        Officer& m = mind(q);
        const double load = 0.014 * s.tension * (0.3 + inc.severity) * (0.6 + 0.8 * m.trait(Trait::Neuroticism));
        m.stress = clamp01(m.stress + load * (1 - 0.4 * m.practice[idx(kind)]));
    }
    return e.power * (0.97 + 0.08 * trust);
}

void Simulation::sceneClosed(const Incident& inc, bool good) {
    const auto found = std::find_if(w.scenes.begin(), w.scenes.end(), [&](const Scene& s) { return s.incident == inc.id; });
    if (found == w.scenes.end()) return;
    const Scene s = *found;
    w.scenes.erase(found);
    const Situation kind = situationOf(inc);
    const double relief = s.started - s.tension;
    w.officerStats.relief += relief;
    const double result = std::clamp((good ? 0.2 : -0.5) + relief - (s.escalated ? 0.4 : 0), -1.0, 1.0);

    std::vector<Id> crew;
    for (Id u : inc.units)
        if (at(w.units, u).status == UnitStatus::OnScene)
            crew.insert(crew.end(), at(w.units, u).crew.begin(), at(w.units, u).crew.end());
    for (Id p : crew) {
        Officer& o = mind(p);
        ++o.scenes;
        o.practice[idx(kind)] = clamp01(o.practice[idx(kind)] + 0.008 * (1 - o.practice[idx(kind)]));
        const double weight = 0.15 + 0.6 * inc.severity + (p == s.lead ? 0.1 : 0);
        if (weight > 0.35 || result < 0)
            remember(p, result >= 0 ? MemoryKind::SceneWell : MemoryKind::SceneBadly, result, weight,
                     p == s.lead ? kNone : s.lead, inc.district, static_cast<int>(kind));
        if (inc.casualties > 0 && inc.severity > 0.6)
            remember(p, MemoryKind::Casualty, -0.4, inc.severity, kNone, inc.district, static_cast<int>(kind));
        if (p != s.lead) bond(p, s.lead, 0.05 * result), bond(s.lead, p, 0.03 * result);
    }
    if (s.requests > 0 && !s.helped)
        remember(s.lead, MemoryKind::LetDown, -0.35, 0.4, kNone, inc.district, static_cast<int>(kind));
    Officer& lead = mind(s.lead);
    if (at(w.people, s.lead).status >= PersonStatus::Retired) return;
    lead.performance = lerp(lead.performance, clamp01(0.55 + 0.6 * result), 0.02);
    lead.reports.push_back({inc.id, w.now + kDay, s.conduct, false, false});

    // Residents complain about real misconduct more often than not, but some complaints have no substance.
    if (lead.rng.chance(0.002 + 0.03 * std::max(0.0, s.tension - 0.5))) {
        Conduct c;
        c.id = sizeOf(w.conduct);
        c.person = s.lead;
        c.incident = inc.id;
        c.kind = ConductKind::UnfoundedComplaint;
        c.severity = lead.rng.range(0.1, 0.6);
        c.t = w.now;
        w.conduct.push_back(c);
        ++w.officerStats.unfounded;
        expose(c.id, kNone);
    }
}

void Simulation::fileReport(Id person) {
    Officer& o = mind(person);
    if (o.reports.empty()) return;
    const auto next = std::min_element(o.reports.begin(), o.reports.end(),
                                       [](const ReportDuty& a, const ReportDuty& b) { return a.due < b.due; });
    const ReportDuty d = *next;
    o.reports.erase(next);
    Person& p = at(w.people, person);
    const double late = std::max(0.0, static_cast<double>(w.now - d.due) / kDay);
    double accuracy = clamp01(0.42 + 0.42 * o.skill(Craft::Procedure) + 0.12 * o.trait(Trait::Conscientiousness) -
                              0.22 * p.fatigue - 0.1 * std::min(late, 3.0) + (d.returned ? 0.12 : 0) + o.rng.normal(0, 0.06));
    if (!d.overdue) ruleCheck(Rule::TimelyReport, true);

    // An own lapse at the scene belongs in the report. Fear, shame and a distant supervisor speak against writing it down.
    bool honest = true;
    if (d.conduct != kNone && !at(w.conduct, d.conduct).known) {
        const double fear = 0.3 * at(w.conduct, d.conduct).severity + 0.15 * o.warnings + 0.2 * o.trait(Trait::Neuroticism) -
                            0.25 * trustIn(o, o.supervisor);
        honest = !o.rng.chance(std::min(1.0, 3 * temptation(person, fear)));
        if (honest) {
            at(w.conduct, d.conduct).selfReported = true;
            expose(d.conduct, person);
        } else {
            accuracy = clamp01(accuracy - 0.2);
        }
    }
    ruleCheck(Rule::HonestReport, honest);
    if (!honest) lapse(person, ConductKind::FalseReport, clamp01(0.3 + 0.5 * at(w.conduct, d.conduct).severity), d.incident);

    if (p.unit == kNone) { // nobody else has to clear it from the pile; a crew counts its own paperwork
        Agency& ag = at(w.agencies, p.agency);
        const double cleared = std::min(1.0, ag.backlog);
        ag.backlog -= cleared;
        ag.ops.reportsFiled += cleared;
    }
    ++o.filed;
    ++w.officerStats.reports;
    w.officerStats.reportAccuracy += accuracy;
    o.craft[idx(Craft::Procedure)] = clamp01(o.skill(Craft::Procedure) + 0.0008 * (1 - o.skill(Craft::Procedure)));
    if (Id boss = o.supervisor; boss != kNone) {
        const double eye = mind(boss).skill(Craft::Judgement);
        if (!honest && o.rng.chance(0.1 + 0.4 * eye)) expose(sizeOf(w.conduct) - 1, boss);
        o.performance = lerp(o.performance, accuracy, 0.02);
        if (accuracy < 0.45 && !d.returned && o.rng.chance(0.4 + 0.5 * eye)) {
            ++w.officerStats.returned;
            lapse(person, ConductKind::IncompleteReport, 0.1, d.incident);
            o.reports.push_back({d.incident, w.now + kDay, kNone, true, false});
            return;
        }
    }
    // Good notes help whoever investigates; careless or false ones hinder them.
    for (size_t i = w.investigations.size(), n = 0; i-- > 0 && n < 60; ++n)
        if (Investigation& v = w.investigations[i]; v.open && v.incident == d.incident) {
            v.evidence = clamp01(v.evidence + 0.4 * (accuracy - 0.62));
            break;
        }
}

} // namespace metro
