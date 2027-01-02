// SPDX-License-Identifier: Apache-2.0
// Planned arrests: a case names a person, a magistrate decides, a commander plans with the people and vehicles there are, crews
// are briefed, drive there and meet somebody who has a will of their own. Every step rests on what people believe at that moment.
// The address can be wrong, the person can be out, innocent or dangerous, and the plan can be overtaken by events. What crews do
// at the door is a set of abstract behaviours: take positions, call, talk, wait, go in or leave.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "Intelligence/Threat.h"
#include "World/Identity.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kBriefing = 40 * kMinute;  ///< from calling the crews together until they leave
constexpr SimTime kLatecomers = 6 * kMinute; ///< how long the first crew waits for the others
constexpr SimTime kNoAnswer = 4 * kMinute;   ///< before a silent door counts as nobody at home
constexpr SimTime kPatience = 45 * kMinute;  ///< of the most patient commander with somebody who will not come out
constexpr int kStep = 2;                     ///< seconds
bool settled(OpStage s) { return s == OpStage::Over; }
} // namespace

Operation* Simulation::operationAt(Id incident) {
    if (incident == kNone) return nullptr;
    auto& all = w.society.operations;
    for (size_t i = all.size(); i-- > 0;)
        if (all[i].incident == incident && !settled(all[i].stage)) return &all[i];
    return nullptr;
}

/// The investigators ask a magistrate. Not all of them present their case as weak as it is.
void Simulation::applyForArrest(Case& f) {
    Rng& r = w.society.rng;
    Operation op;
    op.id = sizeOf(w.society.operations);
    op.file = f.id;
    op.agency = f.agency;
    const auto patrols = [&](Id a) { return a != kNone && at(w.agencies, a).can[idx(Capability::Patrol)]; };
    if (!patrols(f.agency)) { // investigators without crews of their own work with a police service of the same level
        if (!patrols(f.partner)) {
            const bool federal = section("federal_offence", "", &at(w.agencies, f.agency)) != nullptr;
            for (const auto& a : w.agencies)
                if (a.can[idx(Capability::Patrol)] && a.can[idx(Capability::Investigation)] &&
                    (section("federal_offence", "", &a) != nullptr) == federal) {
                    f.partner = a.id;
                    break;
                }
        }
        if (patrols(f.partner)) op.agency = f.partner;
    }
    op.suspect = f.suspect;
    op.investigator = at(w.investigations, f.investigation).investigator;
    op.evidence = weightOf(f, f.suspect);
    op.asked = op.since = w.now;
    ++f.attempts;
    f.stage = CaseStage::WarrantSought;
    const double least = lawful("arrest_evidence", 0);
    const Agency& ag = at(w.agencies, f.agency);
    const double honest = 0.4 * ag.culture + 0.6 * (op.investigator == kNone ? 0.6 : at(w.people, op.investigator).integrity);
    const double pull = r.uniform(), more = r.range(0.08, 0.25);
    if (op.evidence < least + 0.1 && pull < 0.6 * (1.05 - honest)) {
        op.overstated = true;
        op.evidence = clamp01(op.evidence + more);
        breach("arrest_evidence", f.agency, op.investigator, f.incident, "made a case look stronger than it was to a magistrate");
    }
    // Magistrates sit during the day.
    SimTime heard = w.now + r.between(60, 5 * 60) * kMinute;
    const SimTime clock = heard % kDay;
    if (clock < 8 * kHour) heard += 8 * kHour - clock + r.between(5, 90) * kMinute;
    if (clock > 19 * kHour) heard += kDay - clock + 8 * kHour + r.between(5, 90) * kMinute;
    noteOn(op, "authorisation requested");
    schedule(heard, EventType::OperationStep, op.id);
    w.society.operations.push_back(std::move(op));
}

void Simulation::operationStep(Id id) {
    Operation& op = at(w.society.operations, id);
    switch (op.stage) {
    case OpStage::Applied: {
        Case& f = at(w.society.cases, op.file);
        const double reads = op.evidence + w.society.rng.normal(0, 0.05); // a magistrate can err too
        if (reads < lawful("arrest_evidence", 0)) {
            f.next = w.now + 2 * kDay;
            return operationEnds(op, OpResult::Refused, "the magistrate finds the evidence too weak");
        }
        op.granted = w.now;
        noteOn(op, "authorised");
        return operationPlanned(op);
    }
    case OpStage::Preparing:
        return operationBriefing(op);
    case OpStage::Briefing:
        return operationDeparts(op);
    case OpStage::Travel:
    case OpStage::Encounter:
    case OpStage::Searching:
        if (op.next && op.next != w.now) return; // something else was arranged since
        op.next = 0;
        return operationEncounter(op);
    default:
        return;
    }
}

/// Each crew that arrives hurries the operation along. There is still only one next step, or everybody would move once for each
/// crew.
void Simulation::operationNext(Operation& op, SimTime t) {
    if (op.next > w.now && op.next <= t) return;
    op.next = t;
    schedule(t, EventType::OperationStep, op.id);
}

/// Somebody answers for it. They judge the risk from the file, choose the hour and say how many crews it takes.
void Simulation::operationPlanned(Operation& op, SimTime leaves, double leastRisk) {
    Rng& r = w.society.rng;
    const Case& f = at(w.society.cases, op.file);
    const Offence* o = nullptr;
    for (const auto& x : w.society.offences)
        if (x.incident == f.incident) o = &x;
    double best = -1e9;
    op.commander = op.investigator;
    for (const auto& p : w.people) {
        if (p.agency != op.agency || p.status != PersonStatus::Active || p.rank < 1 || p.official != kNone) continue;
        int busy = 0;
        for (const auto& x : w.society.operations) busy += !settled(x.stage) && x.commander == p.id;
        if (const double x = p.skill + 0.1 * p.rank + 0.2 * (p.branch == Branch::Investigation) - 0.5 * busy; x > best)
            best = x, op.commander = p.id;
    }
    const double skill = op.commander == kNone ? 0.4 : at(w.people, op.commander).skill;
    const Character& p = soul(op.suspect);
    double risk = !o                                                                     ? 0.2
                  : o->kind == OffenceKind::Robbery || o->kind == OffenceKind::Extortion ? 0.35 + 0.35 * o->severity
                  : o->kind == OffenceKind::Assault                                      ? 0.2 + 0.4 * o->severity
                                                                                         : 0.1 + 0.15 * o->severity;
    bool group = false;
    for (const auto& a : w.society.assessments) group |= a.network != kNone && a.network == p.network && sharedWith(a, f);
    risk += 0.18 * group + 0.07 * std::min(3, p.arrests);
    op.risk = std::max(leastRisk, clamp01(risk + r.normal(0, 0.14 * (1.3 - skill))));
    op.crews = 1 + (op.risk > 0.22) + (op.risk > 0.45) + (op.risk > 0.7);
    op.specialists = op.risk > 0.5;

    // The address comes from registers and from what people said. Careful investigators check it.
    op.building = at(w.civilians, op.suspect).home;
    const double care =
        op.investigator == kNone ? 0.4 : 0.5 * at(w.people, op.investigator).skill + 0.5 * observerOf(op.investigator).duty;
    const double slip = r.uniform();
    if (slip < 0.012 + 0.07 * (1 - care)) {
        const Building& real = at(w.buildings, op.building);
        double least = 250;
        for (const auto& c : w.civilians)
            if (c.home != op.building)
                if (const double d = std::hypot(at(w.buildings, c.home).x - real.x, at(w.buildings, c.home).y - real.y);
                    d < least)
                    least = d, op.building = c.home, op.wrongAddress = true;
    }

    if (leaves > 0) {
        op.planned = leaves, op.stage = OpStage::Preparing, op.since = w.now;
        return operationBriefing(op);
    }
    // Early, once the new shift is there, or in the evening, when people are at home.
    op.planned = w.now - w.now % kDay + (f.attempts % 2 ? 6 * kHour + 45 * kMinute : 19 * kHour) + r.between(0, 30) * kMinute;
    while (op.planned < w.now + 2 * kHour) op.planned += kDay;
    op.stage = OpStage::Preparing;
    op.since = w.now;
    schedule(op.planned - kBriefing, EventType::OperationStep, op.id);
}

void Simulation::postpone(Operation& op, const std::string& why) {
    ++op.delays;
    noteOn(op, "postponed: " + why);
    op.stage = OpStage::Preparing;
    op.since = w.now;
    for (Id u : op.units)
        if (at(w.units, u).incident == kNone && at(w.units, u).duty == Duty::Briefing) setDuty(at(w.units, u), Duty::Standby);
    op.units.clear();
    const SimTime later = (op.delays == 1 ? 3 : 13) * kHour;
    op.planned += later;
    while (op.planned < w.now + 2 * kHour) op.planned += 3 * kHour;
    if (op.delays > 3) return operationEnds(op, OpResult::Cancelled, "given up after several delays");
    schedule(op.planned - kBriefing, EventType::OperationStep, op.id);
}

/// Shortly before: is everything still as it was, and who is there to do it?
void Simulation::operationBriefing(Operation& op) {
    Rng& r = w.society.rng;
    const Case& f = at(w.society.cases, op.file);
    if (w.now - op.granted > static_cast<SimTime>(lawful("authorisation_days", 1e6) * kDay))
        return operationEnds(op, OpResult::Cancelled, "the authorisation has expired");
    const Civilian& c = at(w.civilians, op.suspect);
    if (c.state == CivilianState::Deceased || c.state == CivilianState::Custody || c.state == CivilianState::Hospital)
        return operationEnds(op, OpResult::Cancelled,
                             c.state == CivilianState::Custody    ? "the person is already in custody"
                             : c.state == CivilianState::Hospital ? "the person is in hospital"
                                                                  : "the person has died");
    // New evidence may speak for somebody. Whoever is in a hurry does not read the file again.
    double other = 0;
    for (const auto& k : f.clues)
        if (k.points != op.suspect) other = std::max(other, weightOf(f, k.points));
    const double now = weightOf(f, op.suspect), reads = r.uniform();
    const double careful = op.commander == kNone ? 0.4 : observerOf(op.commander).judgement;
    if ((now < 0.75 * lawful("arrest_evidence", 0) || other > now + 0.1) && reads < 0.4 + 0.6 * careful)
        return operationEnds(op, OpResult::Cancelled, "new evidence casts doubt on it");

    // Crews who are free and whose shift is long enough. The city needs some of them, too.
    std::vector<std::pair<double, Id>> free;
    int onDuty = 0, late = 0;
    for (const auto& u : w.units) {
        if (u.agency != op.agency || u.status == UnitStatus::OffDuty || u.crew.empty()) continue;
        if (!provides(at(w.vehicles, u.vehicle).kind, Capability::Patrol)) continue;
        ++onDuty, late += u.shiftEnds - w.now < 2 * kHour;
        if (u.incident != kNone || u.ending || u.shiftEnds - w.now < 2 * kHour || engaged(u.id) || heldBack(u) ||
            (u.status != UnitStatus::Station && u.status != UnitStatus::Patrolling && u.status != UnitStatus::Returning))
            continue;
        double skill = 0;
        for (Id p : u.crew) skill += at(w.people, p).skill / static_cast<double>(u.crew.size());
        free.push_back({skill + 0.3 * (u.status == UnitStatus::Station), u.id});
    }
    if (free.empty() || (sizeOf(free) <= op.crews && onDuty > 2 * sizeOf(free) && op.delays < 2))
        return postpone(op, 2 * late > onDuty ? "the shift is about to end" : "the crews are needed elsewhere");
    std::sort(free.begin(), free.end(),
              [](const auto& a, const auto& b) { return a.first > b.first || (a.first == b.first && a.second < b.second); });
    const double skill = op.commander == kNone ? 0.4 : at(w.people, op.commander).skill;
    for (const auto& [_, id] : free) {
        if (sizeOf(op.units) >= op.crews) break;
        Unit& u = at(w.units, id);
        if (u.status == UnitStatus::Patrolling) sendUnit(id, homeNode(at(w.vehicles, u.vehicle)), UnitStatus::Returning);
        ++u.chain; // nothing else until then
        setDuty(u, Duty::Briefing);
        u.briefing = clamp01(lerp(u.briefing, 0.4 + 0.6 * skill, 0.6));
        op.units.push_back(id);
    }
    op.stage = OpStage::Briefing;
    op.since = w.now;
    noteOn(op, std::to_string(op.units.size()) + (op.units.size() == 1 ? " crew is" : " crews are") + " briefed");
    schedule(op.planned, EventType::OperationStep, op.id);
}

void Simulation::operationDeparts(Operation& op) {
    std::vector<Id> ready;
    for (Id u : op.units)
        if (at(w.units, u).incident == kNone && at(w.units, u).status != UnitStatus::OffDuty && !at(w.units, u).crew.empty() &&
            at(w.units, u).agency == op.agency)
            ready.push_back(u);
    op.units = ready;
    if (ready.empty()) return postpone(op, "the crews were called to something else");
    const Civilian& c = at(w.civilians, op.suspect);
    if (c.state == CivilianState::Custody || c.state == CivilianState::Deceased)
        return operationEnds(op, OpResult::Cancelled, "overtaken by events");
    if (sizeOf(ready) < op.crews && op.risk > 0.5 && op.delays < 2) return postpone(op, "too few crews for the risk");
    const Case& f = at(w.society.cases, op.file);
    const Building& b = at(w.buildings, op.building);
    const Id type = typeIndex("arrest_operation"), id = op.id;
    op.stage = OpStage::Travel;
    op.since = w.now;
    noteOn(op, "the crews leave");
    call_ = {};
    call_.active = true;
    call_.place = doorstep(op.building);
    call_.agency = op.agency;
    const Id incident =
        createIncident(type, b.district, clamp01(0.15 + 0.6 * op.risk), f.incident, streetInFront(b), op.building);
    call_ = {};
    at(w.society.operations, id).incident = incident;
    at(w.society.cases, at(w.society.operations, id).file).operation = incident;
}

/// One crew goes to the door; the others stand where they can see the sides and the back of the house.
void Simulation::operationPositions(Operation& op, const std::vector<Id>& crews) {
    const Building& b = at(w.buildings, op.building);
    const Place door = doorstep(op.building);
    int corner = 0;
    for (size_t n = 0; n < crews.size(); ++n)
        for (size_t m = 0; m < at(w.units, crews[n]).crew.size(); ++m) {
            const Id person = at(w.units, crews[n]).crew[m];
            Place& me = at(w.people, person).body.at;
            if (me.kind != PlaceKind::Point || at(w.people, person).status != PersonStatus::Active) continue;
            me.id = door.id;
            Place goal = door;
            if (n == 0) { // beside the door, not in front of it
                const double side = m ? -1.3 : 1.0, out = m ? 1.4 : 0.6;
                goal.x += out * std::cos(door.heading) - side * std::sin(door.heading);
                goal.y += out * std::sin(door.heading) + side * std::cos(door.heading);
            } else {
                static constexpr double along[] = {1, -1, 1, -1}, deep[] = {-1, -1, 1, 1};
                const int k = corner++ % 4;
                const double u = along[k] * (b.width / 2 + 2.5), v = deep[k] * (b.depth / 2 + 2.5);
                goal.x = b.x + u * std::cos(b.heading) - v * std::sin(b.heading);
                goal.y = b.y + u * std::sin(b.heading) + v * std::cos(b.heading);
            }
            if (std::hypot(goal.x - me.x, goal.y - me.y) > 0.4)
                walkTo(me, goal, (n ? 2.2 : 1.6) * kStep);
            else
                me.heading = std::atan2(b.y - me.y, b.x - me.x);
        }
}

void Simulation::operationEncounter(Operation& op) {
    Rng& r = w.society.rng;
    Incident& inc = at(w.incidents, op.incident);
    if (inc.closed) return;
    std::vector<Id> there, coming;
    for (Id u : inc.units) {
        const Unit& k = at(w.units, u);
        if (k.crew.empty() || standsBack(k) || provides(at(w.vehicles, k.vehicle).kind, Capability::Medical)) continue;
        (k.status == UnitStatus::OnScene ? there : coming).push_back(u);
    }
    if (op.stage == OpStage::Travel) {
        if (there.empty() || (!coming.empty() && w.now - inc.arrived < kLatecomers)) {
            if (!there.empty()) operationNext(op, w.now + 10);
            return;
        }
        op.stage = OpStage::Encounter;
        op.since = w.now;
        noteOn(op, "at the address with " + std::to_string(there.size()) + (there.size() == 1 ? " crew" : " crews"));
        for (Id u : there) takeUpWork(u);
    }
    Case& f = at(w.society.cases, op.file);
    Civilian& c = at(w.civilians, op.suspect);

    if (op.stage == OpStage::Searching) {
        if (w.now - op.since < 60) return;
        // What the home shows. The right person has more to hide, though little proves everything.
        const bool did = std::any_of(w.society.offences.begin(), w.society.offences.end(),
                                     [&](const Offence& o) { return o.incident == f.incident && o.offender == op.suspect; });
        double eye = 0.3;
        for (Id u : there)
            for (Id p : at(w.units, u).crew) eye = std::max(eye, observerOf(p).awareness);
        const double luck = r.uniform(), weight = r.range(0.25, 0.6);
        if (luck < (did ? 0.2 + 0.4 * eye : 0.03)) {
            ++op.found;
            f.clues.push_back({ClueKind::Trace, op.suspect, weight, w.now});
            noteOn(op, "evidence is secured");
        }
        return;
    }

    if (op.contact != kNone) { // somebody has come out; from here on it is between them and the officers
        const PoliceContact& k = at(w.society.contacts, op.contact);
        if (k.stage != ContactStage::Transport && k.stage != ContactStage::Over && k.stage != ContactStage::Aid)
            return operationNext(op, w.now + 5);
        const bool detained = k.stage == ContactStage::Transport || c.state == CivilianState::Custody;
        const bool hurt = k.stage == ContactStage::Aid || (k.stage == ContactStage::Over && k.hurt && !detained);
        op.result = detained ? (k.force == 0 && !k.ran ? OpResult::Surrendered : OpResult::Arrested)
                    : hurt   ? OpResult::PersonHurt
                             : OpResult::Escaped;
        noteOn(op, detained ? (op.result == OpResult::Surrendered ? "the person comes along without resistance"
                                                                  : "the person is detained after resistance")
                   : hurt   ? "the person is hurt"
                            : "the person is not detained: " + k.outcome);
        // Whoever is still there looks through the home.
        bool others = false;
        for (Id u : there) others |= u != k.unit;
        if (!others || (!detained && !hurt)) {
            for (double& left : inc.work) left = std::min(left, 1.0);
            return operationEnds(op, op.result, "");
        }
        op.stage = OpStage::Searching;
        op.since = w.now;
        inc.work[0] = 25 + 10 * op.risk;
        for (Id u : there)
            if (u != k.unit && !provides(at(w.vehicles, at(w.units, u).vehicle).kind, Capability::Medical))
                for (Id p : at(w.units, u).crew)
                    if (at(w.people, p).body.at.kind == PlaceKind::Point) walkIn(p, op.building);
        return operationNext(op, w.now + r.between(6, 14) * kMinute);
    }

    if (op.inside) return entryStep(op, there);
    if (op.entrant != kNone && op.contact == kNone) {
        if (!startsSearch(op)) return operationEnds(op, OpResult::BrokenOff, "the crews come out again");
        return operationNext(op, w.now + 1);
    }
    if (there.empty()) return operationNext(op, w.now + 30);
    std::stable_partition(there.begin(), there.end(),
                          [&](Id u) { return provides(at(w.vehicles, at(w.units, u).vehicle).kind, Capability::Patrol); });
    operationPositions(op, there);
    const SimTime waited = w.now - op.since;
    const Unit& first = at(w.units, there[0]);
    const Place door = doorstep(op.building);
    const Place& lead = at(w.people, first.crew[0]).body.at;
    const auto again = [&] { operationNext(op, w.now + kStep); };
    if (std::hypot(lead.x - door.x, lead.y - door.y) > 2.5 && waited < 4 * kMinute) return again();
    if (waited % 4 > 1) return again(); // calls, and listens

    const auto isIn = [&](const Civilian& x) {
        return x.mover == kNone &&
               (x.inside == op.building || (x.body.at.kind == PlaceKind::Building && x.body.at.id == op.building));
    };
    // Somebody else's door.
    if (op.wrongAddress) {
        Id resident = kNone;
        for (const auto& x : w.civilians)
            if (x.home == op.building && isIn(x) && atLarge(x) && x.state != CivilianState::Deceased) resident = x.id;
        if (resident == kNone) {
            if (waited < kNoAnswer) return again();
            return operationEnds(op, OpResult::NobodyThere, "nobody opens");
        }
        Civilian& x = at(w.civilians, resident);
        const double firm = 0.3 + 0.5 * op.risk;
        x.trust = clamp01(x.trust - 0.25 * firm - 0.1);
        soul(resident).fear = clamp01(soul(resident).fear + 0.5 * firm);
        soul(resident).anger = clamp01(soul(resident).anger + 0.4 * firm);
        recallPerson(resident, RecallKind::Quarrel, kNone, 0.8);
        const Id person = op.investigator != kNone ? op.investigator : first.crew[0], incident = op.incident, id = op.id;
        const double felt = r.uniform();
        if (felt < 0.35 + 0.4 * firm) {
            Inquiry q;
            q.about = About::Entry;
            q.officer = person, q.civilian = resident, q.incident = incident;
            q.truth = natureOfError(person);
            q.harm = 0.12 + 0.3 * firm;
            q.complaint = true;
            openInquiry(std::move(q), nullptr);
        }
        return operationEnds(at(w.society.operations, id), OpResult::WrongAddress, "it is the wrong address");
    }

    const bool home = isIn(c) && atLarge(c);
    if (!home) {
        const double reach = std::hypot(c.body.at.x - door.x, c.body.at.y - door.y);
        if (c.body.at.kind == PlaceKind::Point && reach < 60 && atLarge(c)) {
            op.contact = startContact(there[0], op.suspect, Purpose::Arrest, op.incident, kNone, op.file);
            if (op.contact != kNone) return again();
        }
        if (waited < kNoAnswer) return again();
        return operationEnds(op, OpResult::NobodyThere, "nobody is at home");
    }

    // The person hears them. What they do comes from who they are and from how they are spoken to.
    const Character& p = soul(op.suspect);
    double tact = 0;
    for (Id q : first.crew) tact = std::max(tact, observerOf(q).tact);
    int behind = 0;
    for (size_t n = 1; n < there.size(); ++n) behind += sizeOf(at(w.units, there[n]).crew);
    const double nerve = clamp01(0.3 + 0.35 * p.impulse + 0.3 * p.anger + 0.15 * (1 - c.trust) - 0.2 * p.conscience);
    // The more somebody has against it, the longer they stay where they are; some never open.
    const double opens = 0.0002 + 0.12 * (1 - nerve) * (0.5 + tact) * std::exp(-22 * std::max(0.0, nerve - 0.42)),
                 bolts = 0.012 * p.impulse *
                         (behind == 0  ? 1.0
                          : behind < 3 ? 0.25
                                       : 0.05);
    const double u = r.uniform(), v = r.uniform();
    const auto out = [&](const char* what) {
        noteOn(op, what);
        const Id unit = there[0], id = op.id;
        const Id contact = startContact(unit, op.suspect, Purpose::Arrest, op.incident, kNone, op.file);
        at(w.society.operations, id).contact = contact;
        if (contact == kNone) operationEnds(at(w.society.operations, id), OpResult::BrokenOff, "nobody there can carry it out");
        return contact;
    };
    if (u < opens) {
        if (out("the person opens the door") != kNone) again();
        return;
    }
    if (u > 1 - bolts) { // through the back
        const Id contact = out("the person tries to get away");
        if (contact != kNone) {
            slipOut(op, at(w.society.contacts, contact), there);
            again();
        }
        return;
    }
    if (!op.answered && v < 0.05) {
        op.answered = true;
        noteOn(op, "the person answers but does not come out");
    }
    // The commander waits, goes in, or leaves it for another day.
    const double calm = op.commander == kNone ? 0.4 : observerOf(op.commander).judgement;
    const double restraint = effectOf(at(w.agencies, op.agency), Policy::ForceRestraint);
    // In Operations Mode the player waits as well, so nobody waits longer than this.
    const double longest = static_cast<double>(w.campaign.on ? 7 * kMinute : kPatience);
    const auto patience = static_cast<SimTime>(longest * (0.15 + 0.5 * calm + 0.35 * restraint) * (op.answered ? 1 : 0.4));
    if (waited < patience) return again();
    if (there.size() == 1 && op.risk > 0.45) return operationEnds(op, OpResult::BrokenOff, "too dangerous for one crew");
    Id unit = there[0]; // a response team, if there is one
    for (Id x : there)
        if (provides(at(w.vehicles, at(w.units, x).vehicle).kind, Capability::Tactical)) unit = x;
    goIn(op, unit);
    again();
}

/// An operation keeps its incident open for as long as somebody is at the door.
bool Simulation::operationHolds(Incident& inc) {
    const Operation* op = operationAt(inc.id);
    if (!op || (op->stage != OpStage::Encounter && op->stage != OpStage::Travel)) return false;
    if (op->contact != kNone && at(w.society.contacts, op->contact).stage == ContactStage::Over) return false;
    inc.work[0] = std::max(inc.work[0], 20.0);
    if (inc.work.size() > 1)
        for (Id u : inc.units)
            if (provides(at(w.vehicles, at(w.units, u).vehicle).kind, Capability::Tactical))
                inc.work[1] = std::max(inc.work[1], 20.0);
    return true;
}

void Simulation::operationEnds(Operation& op, OpResult result, const std::string& note) {
    if (settled(op.stage)) return;
    if (!note.empty()) noteOn(op, note);
    const bool went = op.incident != kNone;
    if (went) // out of the house again
        for (Id u : at(w.incidents, op.incident).units)
            for (Id p : at(w.units, u).crew)
                if (at(w.people, p).body.at.is(PlaceKind::Building, op.building)) walkOut(p, op.building, 0, 2 * (p % 3));
    op.stage = OpStage::Over;
    op.result = result;
    op.closed = w.now;
    for (Id u : op.units)
        if (Unit& k = at(w.units, u); !went && k.incident == kNone && k.duty == Duty::Briefing && k.status != UnitStatus::OffDuty)
            setDuty(k, Duty::Standby), planPatrol(u, 3, 8);
    if (went)
        for (double& left : at(w.incidents, op.incident).work) left = std::min(left, 1.0);
    Case& f = at(w.society.cases, op.file);
    if (f.stage == CaseStage::WarrantSought && result != OpResult::Arrested && result != OpResult::Surrendered) {
        f.stage = CaseStage::Open;
        f.next = std::max(f.next, w.now + (result == OpResult::Cancelled ? 2 : 1) * kDay);
    }
    if (result == OpResult::Refused || result == OpResult::None) return;
    static constexpr const char* said[] = {"",
                                           "a person is detained",
                                           "a person gives themselves up",
                                           "the person got away",
                                           "nobody was at home",
                                           "it was the wrong address",
                                           "it is called off",
                                           "",
                                           "it is broken off",
                                           "a person is hurt"};
    log(LogCategory::Incident, op.risk > 0.5 || result == OpResult::WrongAddress || result == OpResult::PersonHurt ? 1 : 0,
        "Planned arrest by the " + at(w.agencies, op.agency).shortName + " in " +
            at(w.districts, at(w.buildings, op.building == kNone ? at(w.civilians, op.suspect).home : op.building).district)
                .name +
            ": " + said[idx(result)] + ".",
        op.agency, op.incident);
}

} // namespace metro
