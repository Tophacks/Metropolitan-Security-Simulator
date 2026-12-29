// SPDX-License-Identifier: Apache-2.0
// How officers spend a shift. Three layers: the state machine says what is possible, utilities say what it is worth to this
// person now, and a small beam search looks a few activities ahead. Nobody gives these orders.
#include "Institutions/Fleet.h"
#include "Intelligence/Cognition.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace duty {
constexpr int kBeam = 4;            ///< paths kept at each depth; with kPlanSteps this bounds the work per decision
constexpr double kDiscount = 0.8;   ///< later steps are less certain, so they count for less
constexpr double kPlanSlack = 0.12; ///< a plan is dropped when something else has become this much better
constexpr Activity kOptions[] = {Activity::Patrol, Activity::Contact, Activity::Report, Activity::Rest,  Activity::Study,
                                 Activity::Peer,   Activity::CheckIn, Activity::Desk,   Activity::Return};

/// The part of the situation that planning looks at. Times are in hours.
struct Outlook {
    double fatigue = 0, stress = 0, backlog = 0, urgency = 0, left = 8, clock = 12;
    double contact = 0, peer = 0, check = 0, rest = 0, study = 0, patrol = 0; ///< since each was last done
    bool home = true, mobile = false;
};
/// What this officer, in this agency, cares about.
struct Leaning {
    double patrol = 0, contact = 0, report = 0, study = 0, peer = 0, check = 0, desk = 0;
};

double hours(Activity a) {
    switch (a) {
    case Activity::Patrol:
        return 0.35;
    case Activity::Contact:
    case Activity::CheckIn:
        return 0.2;
    case Activity::Return:
        return 0.15;
    case Activity::Desk:
        return 0.6;
    default:
        return 0.5;
    }
}

bool possible(const Outlook& o, Activity a) {
    switch (a) {
    case Activity::Patrol:
        return o.mobile;
    case Activity::Contact:
        return o.mobile && !o.home && o.clock >= 7 && o.clock < 21;
    case Activity::Return:
        return !o.home;
    case Activity::Report:
        return o.backlog >= 1;
    case Activity::Study:
    case Activity::Peer:
    case Activity::Desk:
        return o.home;
    default:
        return true;
    }
}

/// Worth of doing `a` next, roughly 0..1.
double worth(const Outlook& o, const Leaning& k, Activity a) {
    const auto due = [](double since, double every) { return clamp01(since / every); };
    switch (a) {
    case Activity::Patrol:
        return k.patrol * (0.35 + 0.65 * due(o.patrol, 1.5)) * (1 - 0.6 * o.fatigue * o.fatigue) * (o.left < 0.5 ? 0.3 : 1);
    case Activity::Contact:
        return k.contact * due(o.contact, 2.5);
    case Activity::Report:
        return k.report + 0.4 * o.urgency + 0.05 * std::min(o.backlog, 4.0) + (o.home ? 0.08 : -0.12);
    case Activity::Rest:
        return (0.75 * o.fatigue + 0.45 * o.stress) * due(o.rest, 3);
    case Activity::Study:
        return k.study * due(o.study, 8);
    case Activity::Peer:
        return (k.peer + 0.45 * o.stress) * due(o.peer, 4);
    case Activity::CheckIn:
        return k.check * due(o.check, 5);
    case Activity::Desk:
        return k.desk;
    case Activity::Return:
        return 0.08 + 0.25 * o.fatigue + 0.12 * std::min(o.backlog, 3.0) + (o.left < 0.75 ? 0.6 : 0);
    default:
        return 0;
    }
}

/// What the officer expects to be different afterwards.
void project(Outlook& o, Activity a) {
    const double h = hours(a);
    for (double* since : {&o.contact, &o.peer, &o.check, &o.rest, &o.study, &o.patrol}) *since += h;
    o.left -= h;
    o.clock += h;
    o.fatigue = clamp01(o.fatigue + 0.01 * h);
    switch (a) {
    case Activity::Patrol:
        o.patrol = 0, o.home = false;
        break;
    case Activity::Contact:
        o.contact = 0;
        break;
    case Activity::Report:
        o.backlog = std::max(0.0, o.backlog - 1);
        if (o.backlog < 1) o.urgency = 0;
        break;
    case Activity::Rest:
        o.rest = 0, o.fatigue = clamp01(o.fatigue - 0.06), o.stress = clamp01(o.stress - 0.04);
        break;
    case Activity::Study:
        o.study = 0;
        break;
    case Activity::Peer:
        o.peer = 0, o.stress = clamp01(o.stress - 0.05);
        break;
    case Activity::CheckIn:
        o.check = 0;
        break;
    case Activity::Return:
        o.home = true;
        break;
    default:
        break;
    }
}
} // namespace duty

bool Simulation::enter(Id person, DutyMode mode, Activity activity) {
    Officer& o = mind(person);
    if (!canEnter(o.mode, mode) || !allowed(mode, activity)) {
        ++w.officerStats.refusedTransitions;
        return false;
    }
    o.mode = mode;
    o.activity = activity;
    o.until = w.now;
    return true;
}

void Simulation::think(Id person, SimTime delay) {
    schedule(w.now + delay, EventType::OfficerNext, person, ++mind(person).chain);
}

void Simulation::shiftStart(Id person) {
    Officer& o = mind(person);
    if (o.mode != DutyMode::OffDuty) return;
    enter(person, DutyMode::Station, Activity::Desk);
    o.shiftEnds = endOfShift(w.now);
    o.plan.clear();
}

void Simulation::shiftEnd(Id person) {
    Officer& o = mind(person);
    Person& p = at(w.people, person);
    ++o.chain;
    p.onDuty = false;
    if (o.mode == DutyMode::OffDuty || o.mode == DutyMode::Unavailable) return;
    if (!o.reports.empty() && staysToWrite(p)) {
        fileReport(person);
        p.fatigue = std::min(1.0, p.fatigue + 0.03);
    }
    o.plan.clear();
    if (o.pending != Sanction::None) applySanction(person, std::exchange(o.pending, Sanction::None));
    enter(person, p.status == PersonStatus::Active ? DutyMode::OffDuty : DutyMode::Unavailable, Activity::None);
}

/// A conscientious officer finishes a report before going home.
bool Simulation::staysToWrite(const Person& p) const {
    return p.status == PersonStatus::Active &&
           officer(p.id).trait(Trait::Conscientiousness) + 0.4 * p.morale > 0.62 + 0.4 * p.fatigue;
}

Activity Simulation::decide(Id person, bool home, bool mobile) {
    using namespace duty;
    Officer& o = mind(person);
    const Person& p = at(w.people, person);
    const Agency& ag = at(w.agencies, p.agency);
    const auto since = [&](Activity a) { return static_cast<double>(w.now - o.last[idx(a)]) / kHour; };
    const auto trait = [&](Trait t) { return o.trait(t) - 0.5; };

    Outlook now;
    now.fatigue = p.fatigue, now.stress = o.stress;
    now.backlog = static_cast<double>(o.reports.size());
    if (p.unit != kNone && at(w.units, p.unit).crew[0] == person) // whoever leads a crew sees to all of its paperwork
        now.backlog = std::max(now.backlog, static_cast<double>(at(w.units, p.unit).reports));
    for (const auto& d : o.reports) now.urgency = std::max(now.urgency, clamp01(1 - static_cast<double>(d.due - w.now) / kDay));
    now.left = std::max(0.0, static_cast<double>(o.shiftEnds - w.now) / kHour);
    now.clock = static_cast<double>(w.now % kDay) / kHour;
    now.contact = since(Activity::Contact), now.peer = since(Activity::Peer), now.check = since(Activity::CheckIn);
    now.rest = since(Activity::Rest), now.study = since(Activity::Study), now.patrol = since(Activity::Patrol);
    now.home = home, now.mobile = mobile;

    const double keen = 0.25 * (p.morale - 0.5) + 0.2 * trait(Trait::Conscientiousness);
    double gap = 0;
    for (double c : o.craft) gap = std::max(gap, 1 - c);
    Leaning k;
    k.patrol = 0.18 + 0.5 * std::min(1.0, ag.patrolShare * (0.5 + effectOf(ag, Policy::VisiblePatrol))) + 0.5 * keen;
    k.contact = 0.22 + 0.4 * effectOf(ag, Policy::CommunityEngagement) + 0.5 * trait(Trait::Extraversion) +
                0.4 * trait(Trait::Agreeableness) + (o.goal == CareerGoal::Community ? 0.15 : 0);
    k.report = 0.32 + keen + 0.2 * o.skill(Craft::Procedure);
    k.study = 0.35 * gap + 0.35 * trait(Trait::Openness) + 0.15 * (o.ambition - 0.5) +
              (o.goal == CareerGoal::Mastery      ? 0.15
               : o.goal == CareerGoal::Retirement ? -0.1
                                                  : 0);
    k.peer = 0.22 + 0.5 * trait(Trait::Extraversion);
    k.check = 0.32 + 0.7 * trait(Trait::Conscientiousness) + 0.15 * trustIn(o, o.supervisor);
    k.desk = 0.3 + 0.2 * trait(Trait::Conscientiousness);

    const auto open = [&](const Outlook& s, Activity a, bool first) {
        return possible(s, a) && (!first || allowed(o.mode, a) || (o.mode == DutyMode::Station && a == Activity::Patrol));
    };
    ++w.officerStats.decisions;

    if (!w.officerModel.deliberate) {
        std::array<Activity, std::size(kOptions)> pool{};
        int n = 0;
        for (Activity a : kOptions)
            if (open(now, a, true)) pool[static_cast<size_t>(n++)] = a;
        return pool[static_cast<size_t>(o.rng.index(n))];
    }

    // Keep to the plan while it is still close to the best thing to do.
    if (!o.plan.empty()) {
        const Activity next = o.plan.front();
        double best = 0;
        for (Activity a : kOptions)
            if (open(now, a, true)) best = std::max(best, worth(now, k, a));
        if (open(now, next, true) && worth(now, k, next) >= best - kPlanSlack) {
            o.plan.erase(o.plan.begin());
            ++w.officerStats.planned;
            return next;
        }
        o.plan.clear();
        ++w.officerStats.interrupted;
    }

    struct Path {
        Outlook state;
        double value = 0;
        std::array<Activity, kPlanSteps> step{};
    };
    ++w.officerStats.searches;
    std::array<double, kActivityCount> first{};
    // Tired, strained or inexperienced people judge less consistently.
    const double noise = (0.015 + 0.06 * o.stress + 0.05 * p.fatigue) * (1.3 - o.skill(Craft::Judgement));
    const bool advised = o.focus && w.now < o.adviceUntil;
    std::array<Path, kBeam> beam;
    std::array<Path, kBeam * std::size(kOptions)> wide;
    size_t kept = 1;
    beam[0].state = now;
    const size_t depth = w.officerModel.planning ? kPlanSteps : 1;
    double gain = 1;
    for (size_t d = 0; d < depth; ++d, gain *= kDiscount) {
        size_t n = 0;
        for (size_t b = 0; b < kept; ++b)
            for (Activity a : kOptions) {
                if (!open(beam[b].state, a, d == 0)) continue;
                double v = worth(beam[b].state, k, a);
                if (d == 0) {
                    v += o.rng.normal(0, noise);
                    if (o.focus && cognition) v += std::clamp(cognition->officerBias(p, o, a), -kMaxBias, kMaxBias);
                    if (advised && o.adviceActivity == static_cast<int>(a)) v += std::clamp(o.adviceBias, -1.0, 1.0) * kMaxBias;
                    first[idx(a)] = std::max(1e-6, v);
                }
                Path& next = wide[n++] = beam[b];
                next.value += gain * v;
                next.step[d] = a;
                project(next.state, a);
            }
        kept = std::min<size_t>(n, kBeam);
        std::stable_sort(wide.begin(), wide.begin() + static_cast<std::ptrdiff_t>(n),
                         [](const Path& a, const Path& b) { return a.value > b.value; });
        std::copy_n(wide.begin(), kept, beam.begin());
    }
    const Path& best = beam[0];
    for (size_t d = 1; d < depth; ++d) o.plan.push_back(best.step[d]);
    o.choiceAtScene = false;
    o.choice = static_cast<int>(best.step[0]);
    o.choiceWorth = first[idx(best.step[0])];
    o.runnerUp = kNone;
    o.runnerUpWorth = 0;
    for (size_t a = 0; a < kActivityCount; ++a)
        if (static_cast<int>(a) != o.choice && first[a] > o.runnerUpWorth)
            o.runnerUpWorth = first[a], o.runnerUp = static_cast<int>(a);
    return best.step[0];
}

/// Next step for somebody working at the station: staff without a vehicle, and crew members who do not lead one.
void Simulation::officerNext(Id person, int chain) {
    if (mind(person).chain != chain) return;
    if (const DutyMode m = mind(person).mode; m != DutyMode::Station && m != DutyMode::Aftercare) return;
    finishActivity(person);
    if (mind(person).mode == DutyMode::Aftercare && mind(person).activity != Activity::Return)
        enter(person, DutyMode::Station, Activity::Desk);
    const Activity a = decide(person, true, false);
    enter(person, mind(person).mode, a);
    const SimTime length = static_cast<SimTime>(duty::hours(a) * mind(person).rng.range(0.7, 1.3) * kHour);
    mind(person).until = w.now + length;
    think(person, length);
}

/// Next step for a crew once the routine of the shift leaves it a choice. The member in charge decides, the others come along.
void Simulation::leadNext(Unit& u) {
    const Id unit = u.id, lead = u.crew[0];
    const bool home = u.status == UnitStatus::Station;
    if (home && mind(lead).mode == DutyMode::Aftercare && mind(lead).activity != Activity::Return)
        enter(lead, DutyMode::Station, Activity::Desk);
    const Activity a = decide(lead, home, patrols(at(w.vehicles, u.vehicle).kind));
    if (a == Activity::Patrol) {
        for (Id p : u.crew) ++mind(p).chain, enter(p, DutyMode::Field, a);
        const Id node = choosePatrol(lead, u);
        setDuty(u, Duty::Patrol);
        sendUnit(unit, node, UnitStatus::Patrolling);
        return;
    }
    if (a == Activity::Return) {
        for (Id p : u.crew) enter(p, mind(p).mode, a);
        setDuty(u, Duty::Standby);
        sendUnit(unit, homeNode(at(w.vehicles, u.vehicle)), UnitStatus::Returning);
        return;
    }
    setDuty(u, a == Activity::Contact  ? Duty::Community
               : a == Activity::Report ? Duty::Reports
               : a == Activity::Rest   ? Duty::Break
                                       : Duty::Administration);
    leadWork(u, a, static_cast<int>(duty::hours(a) * mind(lead).rng.range(0.7, 1.3) * 60));
}

/// The member in charge spends some time on one activity, but not so long that the handover suffers.
void Simulation::leadWork(const Unit& u, Activity a, int minutes) {
    Officer& o = mind(u.crew[0]);
    enter(u.crew[0], o.mode, a);
    minutes = std::min(minutes, std::max(1, static_cast<int>((u.shiftEnds - w.now) / kMinute) - 25));
    o.until = w.now + minutes * kMinute;
    planPatrol(u.id, minutes, minutes);
}

Id Simulation::choosePatrol(Id person, const Unit& u) {
    Officer& o = mind(person);
    const bool vessel = isVessel(at(w.vehicles, u.vehicle).kind);
    const Id home = at(w.buildings, at(w.vehicles, u.vehicle).home).district;
    Id best = kNone;
    double score = 0;
    for (const auto& d : w.districts) {
        if (vessel && d.waterNodes.empty()) continue;
        const Watch& k = at(o.watch, d.id);
        // Places not seen for a while are uncertain, and looking there is worth something in itself.
        const double unseen = w.officerModel.uncertainty
                                  ? 0.25 * std::sqrt(clamp01(static_cast<double>(w.now - k.seen) / static_cast<double>(3 * kDay)))
                                  : 0;
        double v = 0.9 * k.concern + unseen + (d.id == home ? 0.3 : 0) + o.rng.normal(0, 0.12);
        for (const auto& e : o.memories) // bad experiences keep people away, unless they are steady
            if (e.district == d.id && e.valence < 0) v += 0.15 * e.valence * e.salience * o.trait(Trait::Neuroticism);
        if (best == kNone || v > score) score = v, best = d.id;
    }
    const District& d = at(w.districts, best == kNone ? home : best);
    const auto& nodes = vessel && !d.waterNodes.empty() ? d.waterNodes : d.roadNodes;
    return at(nodes, o.rng.index(sizeOf(nodes)));
}

void Simulation::finishActivity(Id person) {
    Officer& o = mind(person);
    Person& p = at(w.people, person);
    const Activity a = o.activity;
    if (o.until > w.now || o.last[idx(a)] == w.now) return;
    o.last[idx(a)] = w.now;
    ++w.officerStats.done[idx(a)];

    // Every spell of duty is also a chance to shirk it.
    if (a == Activity::Patrol || a == Activity::Desk) {
        const bool shirks = o.rng.chance(0.035 * temptation(person, 0.2 + 0.5 * p.fatigue));
        ruleCheck(Rule::Diligence, !shirks);
        if (shirks) {
            std::vector<Id> crew;
            if (p.unit != kNone) crew = at(w.units, p.unit).crew;
            witness(lapse(person, ConductKind::NeglectOfDuty, mind(person).rng.range(0.15, 0.55), kNone), crew);
            return;
        }
    }
    switch (a) {
    case Activity::Patrol: {
        if (p.unit == kNone) break;
        const Id place = at(w.nodes, at(w.units, p.unit).node).district;
        const District& d = at(w.districts, place);
        int busy = 0;
        for (Id i : w.activeIncidents)
            busy += at(w.incidents, i).district == place && at(w.incidents, i).status != IncidentStatus::Undetected;
        const double seen =
            clamp01(1 - d.confidence + 0.1 * std::min(busy, 3) + o.rng.normal(0, 0.25 * (1.1 - o.skill(Craft::Awareness))));
        Watch& k = at(o.watch, place);
        k = {lerp(k.concern, seen, 0.4), w.now};
        o.craft[idx(Craft::Awareness)] = clamp01(o.skill(Craft::Awareness) + 0.0002 * (1 - o.skill(Craft::Awareness)));
        break;
    }
    case Activity::Contact:
        contactResident(person);
        break;
    case Activity::Report:
        fileReport(person);
        break;
    case Activity::Rest:
        p.fatigue = std::max(0.0, p.fatigue - 0.04);
        o.stress = clamp01(o.stress - 0.03);
        break;
    case Activity::Study: {
        // Train the weakest craft; those who seek promotion prefer judgement.
        size_t c = 0;
        for (size_t i = 1; i < kCraftCount; ++i) {
            const auto value = [&](size_t j) {
                return o.craft[j] - (o.goal == CareerGoal::Promotion && j == idx(Craft::Judgement) ? 0.15 : 0);
            };
            if (value(i) < value(c)) c = i;
        }
        o.craft[c] = clamp01(o.craft[c] + 0.004 * (1 - o.craft[c]) * (0.6 + 0.8 * o.trait(Trait::Openness)));
        break;
    }
    case Activity::Peer:
        talkToColleague(person);
        break;
    case Activity::CheckIn:
        checkIn(person);
        break;
    case Activity::Desk:
        o.craft[idx(Craft::Procedure)] = clamp01(o.skill(Craft::Procedure) + 0.0002 * (1 - o.skill(Craft::Procedure)));
        break;
    default:
        break;
    }
}

void Simulation::contactResident(Id person) {
    Officer& o = mind(person);
    const Person& p = at(w.people, person);
    if (p.unit == kNone || w.civilians.empty()) return;
    const Id place = at(w.nodes, at(w.units, p.unit).node).district;
    Id met = kNone;
    for (int k = 0; k < 24 && met == kNone; ++k) {
        const Civilian& c = at(w.civilians, o.rng.index(sizeOf(w.civilians)));
        if (c.state == CivilianState::Hospital || c.state >= CivilianState::Errand || at(w.nodes, c.node).district != place)
            continue;
        met = c.id;
    }
    if (met == kNone) return; // nobody about
    Civilian& c = at(w.civilians, met);
    double known = 0;
    for (const auto& e : o.memories)
        if ((e.kind == MemoryKind::Thanked || e.kind == MemoryKind::Rebuffed) && e.other == met) known += 0.15 * e.valence;
    const double manner = 0.45 * o.skill(Craft::Communication) + 0.2 * o.trait(Trait::Agreeableness) +
                          0.1 * o.trait(Trait::Extraversion) + 0.1 * o.mood - 0.15 * o.stress - 0.1 * p.fatigue;
    const bool good = manner + 0.35 * c.trust + known + o.rng.normal(0, 0.1) > 0.42;
    const bool striking = !good || c.trust < 0.45; // a friendly word from a friend is pleasant but soon forgotten
    c.trust = sway(c.trust, good ? 0.03 : -0.03);  // the district's view of the visit is up to meetCommunity
    const District& d = at(w.districts, place);
    ++o.contacts;
    ++w.officerStats.contacts;
    w.officerStats.contactsGood += good;
    o.craft[idx(Craft::Communication)] = clamp01(o.skill(Craft::Communication) + 0.0004 * (1 - o.skill(Craft::Communication)));
    // Residents who trust an officer say what is going on.
    Watch& k = at(o.watch, place);
    if (good) k = {lerp(k.concern, clamp01(1 - d.confidence), 0.3), w.now};
    if (striking) remember(person, good ? MemoryKind::Thanked : MemoryKind::Rebuffed, good ? 0.25 : -0.25, 0.25, met, place);

    const bool favour = mind(person).rng.chance(0.02 * temptation(person, 0.25));
    ruleCheck(Rule::Impartial, !favour);
    if (favour)
        witness(lapse(person, ConductKind::ImproperFavour, mind(person).rng.range(0.3, 0.9), kNone), at(w.units, p.unit).crew);
}

bool Simulation::send(MessageKind kind, Id from, Id to, Id incident) {
    Officer& o = mind(from);
    const double clarity = 0.8 + 0.28 * o.skill(Craft::Communication) - 0.15 * at(w.people, from).fatigue - 0.12 * o.stress;
    const bool understood = o.rng.chance(clarity);
    w.messages.push_back({w.now, from, to, kind, incident, understood});
    if (w.messages.size() > 240) w.messages.erase(w.messages.begin(), w.messages.begin() + 120);
    ++w.officerStats.messages;
    w.officerStats.garbled += !understood;
    return understood;
}

void Simulation::checkIn(Id person) {
    Officer& o = mind(person);
    if (!send(MessageKind::CheckIn, person, o.supervisor) || o.supervisor == kNone) return;
    Officer& boss = mind(o.supervisor);
    // Both leave with whichever picture of each district is the more recent.
    for (size_t d = 0; d < o.watch.size() && d < boss.watch.size(); ++d) {
        if (o.watch[d].seen > boss.watch[d].seen)
            boss.watch[d] = o.watch[d];
        else
            o.watch[d] = boss.watch[d];
    }
    if (o.stress > 0.55 && trustIn(o, o.supervisor) > -0.2) { // a supervisor who listens lightens the load
        o.stress = clamp01(o.stress - 0.05 - 0.05 * boss.skill(Craft::Communication));
        remember(person, MemoryKind::Supported, 0.3, 0.35, o.supervisor);
        bond(person, o.supervisor, 0.03);
    }
}

void Simulation::talkToColleague(Id person) {
    Officer& o = mind(person);
    const Person& p = at(w.people, person);
    const auto free = [&](Id x) {
        return x != person && at(w.people, x).agency == p.agency &&
               (mind(x).mode == DutyMode::Station || mind(x).mode == DutyMode::Aftercare);
    };
    Id best = kNone;
    double score = 0;
    const auto consider = [&](Id x) {
        if (!free(x)) return;
        const double v = trustIn(o, x) + 0.25 * o.rng.uniform();
        if (best == kNone || v > score) score = v, best = x;
    };
    if (p.unit != kNone)
        for (Id x : at(w.units, p.unit).crew) consider(x);
    for (const auto& b : o.bonds) consider(b.other);
    for (int k = 0; k < 8; ++k) consider(o.rng.index(sizeOf(w.people)));
    if (best == kNone) return;
    Officer& other = mind(best);
    const double trust = trustIn(o, best);
    const double rapport =
        0.5 * (o.trait(Trait::Agreeableness) + other.trait(Trait::Agreeableness)) - 0.45 + 0.1 * (o.mood + other.mood);
    bond(person, best, 0.06 * rapport + 0.01);
    bond(best, person, 0.06 * rapport + 0.01);
    if (o.stress > 0.5 && rapport > 0) remember(person, MemoryKind::Supported, 0.3, 0.3, best);
    o.stress = clamp01(o.stress - 0.05 * (0.6 + trust));
    send(MessageKind::Debrief, person, best);

    // Experience passes from whoever has more of it, as far as they are trusted.
    if (!w.officerModel.learning) return;
    const size_t s = static_cast<size_t>(o.rng.index(static_cast<int>(kSituationCount)));
    Officer& teacher = o.practice[s] > other.practice[s] ? o : other;
    Officer& pupil = &teacher == &o ? other : o;
    const double share = 0.08 * (teacher.practice[s] - pupil.practice[s]) * (1 + trust) / 2;
    for (size_t k = s * kApproachCount; k < (s + 1) * kApproachCount; ++k)
        pupil.lessons[k] = lerp(pupil.lessons[k], teacher.lessons[k], share);
}

} // namespace metro
