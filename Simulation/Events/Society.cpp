// SPDX-License-Identifier: Apache-2.0
// Residents as characters: whom they meet, what drives a few of them to offend, and who notices. Offences here are abstract
// events with a place, a time and people; how they are done is not described. Nothing in this file tells the police anything
// except a call.
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr size_t kRecalls = 8;
struct OffenceRule {
    const char* incident;  ///< what the police call it
    double call, later;    ///< chance that the victim reports it at once, or finds it and reports it later
    double least, most;    ///< hours until it is found
    int shortest, longest; ///< seconds that it takes
};
constexpr OffenceRule kRules[kOffenceKinds] = {
    {"property_crime", 0.12, 0.42, 0.4, 5, 60, 180},
    {"property_crime", 0, 0.8, 2, 14, 240, 540},
    {"property_crime", 0, 0.93, 1, 14, 60, 150},
    {"property_crime", 0, 0.5, 1, 16, 30, 100},
    {"violent_crime", 0.6, 0.12, 2, 30, 30, 90},
    {"violent_crime", 0.75, 0.12, 1, 12, 40, 100},
    {"financial_crime", 0, 0.45, 30, 400, 600, 1800},
    {"financial_crime", 0, 0.22, 20, 200, 180, 600},
    {"property_crime", 0, 0.06, 20, 200, 600, 1500},
    {"security_threat", 0, 0.1, 4, 90, 600, 2400},
    {"false_alarm", 1, 0, 0, 0, 20, 40},
    {"public_disturbance", 0.4, 0, 0, 0, 60, 200},
    {"weapons_offence", 0, 0.05, 20, 200, 300, 900},
    {"cyber_incident", 0, 0.9, 1, 20, 900, 3600},
    {"infrastructure_failure", 0, 1, 0.1, 0.6, 300, 900},
    {"threat_to_official", 0, 0.92, 0.2, 5, 60, 240},
    {"security_threat", 0, 0.05, 40, 400, 1200, 3600},
    {"border_incident", 0, 0.08, 1, 60, 600, 1800},
};
const OffenceRule& ruleOf(OffenceKind k) { return kRules[idx(k)]; }
} // namespace

// --- Founding -----------------------------------------------------------------------------------------------------------------

void Simulation::societyFound() {
    Society& s = w.society;
    if (!w.scenario.society || w.civilians.empty()) return;
    s.enabled = true;
    s.rng.state = w.seed ^ 0x736f6369657479ull;
    Rng& r = s.rng;
    s.people.resize(w.civilians.size());
    for (const auto& c : w.civilians) {
        Character& p = at(s.people, c.id);
        const int age = identityOf(c.body.look).age;
        p.need = clamp01(r.normal(c.work == kNone ? 0.42 : 0.28, 0.16));
        p.impulse = clamp01(r.normal(0.42, 0.16) + (age < 27 ? 0.1 : age > 60 ? -0.12 : 0));
        p.conscience = clamp01(r.normal(0.68, 0.16));
        p.civic = clamp01(r.normal(0.4, 0.2));
        p.anger = clamp01(r.normal(0.12, 0.08));
        p.fear = clamp01(r.normal(0.1, 0.06));
    }
    // Friends, neighbours and colleagues. A few of these ties are bad ones.
    std::vector<std::vector<Id>> homes(w.buildings.size()), works(w.buildings.size()), local(w.districts.size());
    for (const auto& c : w.civilians) {
        at(homes, c.home).push_back(c.id);
        if (c.work != kNone) at(works, c.work).push_back(c.id);
        at(local, at(w.buildings, c.home).district).push_back(c.id);
    }
    const auto tie = [&](Id a, Id b, double close) {
        if (a == b) return;
        for (const auto& t : at(s.people, a).ties)
            if (t.other == b) return;
        at(s.people, a).ties.push_back({b, close});
        at(s.people, b).ties.push_back({a, close});
    };
    for (const auto& c : w.civilians) {
        for (const auto* group :
             {&at(homes, c.home), c.work != kNone ? &at(works, c.work) : nullptr, &at(local, at(w.buildings, c.home).district)}) {
            if (!group || group->size() < 2) continue;
            const bool wide = group == &at(local, at(w.buildings, c.home).district);
            const Id other = at(*group, r.index(sizeOf(*group)));
            const double close = r.chance(0.06) ? r.range(-0.8, -0.2) : r.range(0.2, wide ? 0.7 : 0.95);
            tie(c.id, other, close);
        }
    }
    // Members of groups that offend together, and one small group that works for an outside power.
    auto& nets = w.regional.networks;
    if (w.civilians.size() > 200) {
        CrimeNetwork cell;
        for (const auto& d : w.districts)
            if (cell.district == kNone || d.kind == DistrictKind::Civic) cell.district = d.id;
        cell.influence = r.range(0.4, 0.7);
        for (int k = 0; k < 400 && sizeOf(cell.members) < 4; ++k) {
            const Id c = r.index(sizeOf(w.civilians));
            bool taken = false;
            for (const auto& n : nets) taken |= std::count(n.members.begin(), n.members.end(), c) > 0;
            if (!taken && !std::count(cell.members.begin(), cell.members.end(), c)) cell.members.push_back(c);
        }
        s.external = sizeOf(nets);
        nets.push_back(std::move(cell));
    }
    for (Id n = 0; n < sizeOf(nets); ++n)
        for (Id c : at(nets, n).members) {
            Character& p = at(s.people, c);
            p.network = n;
            p.conscience = std::min(p.conscience, r.range(0.15, 0.4));
            for (Id o : at(nets, n).members) tie(c, o, r.range(0.3, 0.8));
        }
    groupsFound();
    if (const double t = std::clamp(w.scenario.tuning.tension, 0.0, 1.0); t > 0) { // a city in which more has gone wrong before
        for (auto& p : s.people)
            p.impulse = lerp(p.impulse, 0.6 + 0.4 * p.impulse, t), p.conscience *= 1 - 0.6 * t,
            p.anger = std::max(p.anger, 0.5 * t);
        for (auto& n : nets) n.arms = std::max(n.arms, static_cast<int>(std::lround(3 * t)));
    }
}

// --- Small tools --------------------------------------------------------------------------------------------------------------

void Simulation::recallPerson(Id civilian, RecallKind kind, Id other, double weight) {
    auto& m = soul(civilian).memories;
    m.push_back({w.now, kind, other, weight});
    if (m.size() > kRecalls) // the faintest one goes
        m.erase(std::min_element(m.begin(), m.end() - 1, [&](const Recall& a, const Recall& b) {
            return a.weight - 1e-9 * static_cast<double>(w.now - a.t) < b.weight - 1e-9 * static_cast<double>(w.now - b.t);
        }));
}

Place Simulation::outdoors(const Body& b) const {
    if (b.mover == kNone && b.at.kind == PlaceKind::Point) return b.at;
    Place p{PlaceKind::Point, b.mover != kNone ? at(w.movers, b.mover).node : nodeOf(b.at)};
    bodyPosition(b, p.x, p.y, p.heading);
    return p;
}

Place Simulation::doorstep(Id building, double aside) const {
    const Building& b = at(w.buildings, building);
    double x, y, h;
    placePosition({PlaceKind::Building, building}, x, y, h);
    const auto spot = [&](double out, double along) {
        return Place{PlaceKind::Point, b.node, x + out * std::cos(h) - along * std::sin(h),
                     y + out * std::sin(h) + along * std::cos(h), h};
    };
    const Place first = spot(1.2, aside);
    if (!w.society.enabled || outside(first.x, first.y)) return first;
    // Some doors lie close to a corner or to the house next door.
    for (const double along : {0.5 * aside, 0.0, -aside})
        for (double out = 1.2; out < 16; out += 1.2)
            if (const Place p = spot(out, along); outside(p.x, p.y)) return p;
    if (b.street != kNone) // no way out in front: on the pavement
        for (const double right : {1.3, -1.3 - 2 * roadWidth(at(w.edges, b.street).kind)}) {
            const RoadSpot p = streetSpot(b.street, roadFoot(w, at(w.edges, b.street), x, y).along, right, true);
            if (outside(p.x, p.y)) return {PlaceKind::Point, b.node, p.x, p.y, h};
        }
    return first;
}

/// A point on any road, `along` metres from its first end and `right` metres to the side: of the middle, or of the kerb.
RoadSpot Simulation::streetSpot(Id edge, double along, double right, bool fromKerb) const {
    const Edge& e = at(w.edges, edge);
    if (!e.points.empty()) return roadSpot(e, along, right + (fromKerb ? roadColumn(e, along, true, 0) : 0));
    const Node &a = at(w.nodes, e.from), &b = at(w.nodes, e.to);
    const double ux = (b.x - a.x) / e.length, uy = (b.y - a.y) / e.length, off = right + (fromKerb ? roadWidth(e.kind) / 2 : 0);
    return {a.x + ux * along - uy * off, a.y + uy * along + ux * off, 0, std::atan2(uy, ux)};
}

/// A free stretch at the side of the street nearest to a place, for a vehicle that comes for it.
Place Simulation::kerbBeside(const Place& p, double size, double clear) const {
    double x, y, h;
    placePosition(p, x, y, h);
    const Id node = nodeOf(p);
    Id street = kNone;
    RoadFoot foot;
    for (Id e : at(w.nodes, node).edges) {
        const Edge& k = at(w.edges, e);
        if (k.kind == RoadKind::Water) continue;
        if (const RoadFoot f = roadFoot(w, k, x, y); f.away < foot.away - 1e-6) foot = f, street = e;
    }
    if (street == kNone) return {PlaceKind::Node, node};
    const Edge& e = at(w.edges, street);
    const auto spot = [&](double along, bool back) {
        RoadSpot q;
        if (!e.points.empty())
            q = roadSpot(e, along, (back ? -1 : 1) * roadColumn(e, along, false, back ? 1 : 0));
        else
            q = streetSpot(street, along, laneOffset(e.kind) * (back ? -1 : 1));
        return Place{PlaceKind::Point, node, q.x, q.y, q.heading + (back ? 3.14159265358979 : 0)};
    };
    for (int k = 0; k < 24; ++k) {
        const double along = foot.along + (k % 4 < 2 ? 1 : -1) * (7.0 * (k / 4) + clear + (k / 4 ? 0 : size / 2 + 1));
        const bool back = k % 2 && !e.oneWay();
        if (along < 6 || along > e.length - 6) continue;
        const Place q = spot(along, back);
        bool free = true;
        for (Id v : standing_) {
            const Place& o = at(w.vehicles, v).place;
            free &= std::hypot(o.x - q.x, o.y - q.y) > (size + vehicleLength(at(w.vehicles, v).kind)) / 2 + 1;
        }
        for (const auto& u : w.units) // or somebody else is on the way to it
            if (u.mover != kNone && at(w.movers, u.mover).to.kind == PlaceKind::Point)
                free &= std::hypot(at(w.movers, u.mover).to.x - q.x, at(w.movers, u.mover).to.y - q.y) > size + 1;
        if (free) return q;
    }
    return {PlaceKind::Node, node};
}

const Place* Simulation::spotOf(Id incident) const {
    for (const auto& s : w.society.spots)
        if (s.incident == incident) return &s.place;
    return nullptr;
}

bool Simulation::atLarge(const Civilian& c) const {
    return c.state != CivilianState::Hospital && c.state != CivilianState::AwaitingCare && c.state != CivilianState::Custody &&
           c.state != CivilianState::Deceased;
}
bool Simulation::idle(const Civilian& c) const {
    const Character& p = at(w.society.people, c.id);
    return (c.state == CivilianState::Home || c.state == CivilianState::Leisure) && p.errand == Errand::None &&
           c.mover == kNone && p.restedUntil <= w.now && c.body.health > 0.5;
}

/// Whoever drove a car that is not theirs is back to their own.
void Simulation::returnCar(Id civilian) {
    Body& b = at(w.civilians, civilian).body;
    if (b.car == kNone || at(w.vehicles, b.car).owner == civilian) return;
    b.car = kNone;
    for (const auto& v : w.vehicles)
        if (v.owner == civilian) b.car = v.id;
}

/// Takes a person out of the daily routine, to stand where they are.
void Simulation::stepOut(Civilian& c, const Place& where) {
    abandonJourney(c.body);
    returnCar(c.id);
    c.mover = kNone;
    ++c.chain;
    civilianLeave(c);
    c.body.at = where;
    c.node = nodeOf(where);
    c.state = c.destinationState = CivilianState::Errand;
    c.destination = kNone;
}

void Simulation::setOut(Id civilian, const Place& goal, Errand errand, Id task) {
    Civilian& c = at(w.civilians, civilian);
    Character& p = soul(civilian);
    p.errand = errand;
    p.task = task;
    ++c.chain;
    abandonJourney(c.body);
    returnCar(civilian);
    c.mover = kNone;
    c.mode = chooseMode(c.body, c.body.at, goal, w.society.rng);
    civilianLeave(c);
    c.state = CivilianState::Travelling;
    c.destinationState = CivilianState::Errand;
    c.destination = kNone;
    ++c.trips;
    ++at(w.tripsByMode, static_cast<Id>(c.mode));
    journey(MoverKind::Civilian, civilian, goal, c.mode);
}

void Simulation::goHome(Id civilian) {
    Civilian& c = at(w.civilians, civilian);
    Character& p = soul(civilian);
    if (!atLarge(c) || inContact(civilian)) return; // whoever is with the police goes when they have finished
    abandonJourney(c.body);
    returnCar(civilian);
    p.errand = Errand::None;
    p.task = kNone;
    c.mover = kNone;
    ++c.chain;
    civilianTravel(c, c.home, CivilianState::Home);
}

void Simulation::errandArrived(Id civilian) {
    const Character p = soul(civilian);
    switch (p.errand) {
    case Errand::Offend:
        return offenceAct(p.task);
    case Errand::Meet:
        return meetingArrived(p.task);
    case Errand::Assemble:
        return assemblyArrived(p.task, civilian);
    case Errand::Missing:
        return; // stays until found
    case Errand::Report:
        return; // waits for the police
    case Errand::Evacuate:
        return; // waits until the fire is out
    case Errand::Fight:
        return; // stands with the others
    default:
        return goHome(civilian);
    }
}

// --- Company ------------------------------------------------------------------------------------------------------------------

void Simulation::societyHour() {
    Society& s = w.society;
    if (!s.enabled) return;
    Rng& r = s.rng;
    const int hour = static_cast<int>(w.now % kDay / kHour);
    if (hour >= 8 && hour < 22 && w.weather != Weather::Storm) {
        const int tries = 1 + sizeOf(w.civilians) / 60;
        for (int k = 0; k < tries; ++k) {
            const Id a = r.index(sizeOf(w.civilians));
            const Character& p = soul(a);
            if (!idle(at(w.civilians, a)) || p.ties.empty()) continue;
            const Tie t = at(p.ties, r.index(sizeOf(p.ties)));
            const Civilian &c = at(w.civilians, a), &d = at(w.civilians, t.other);
            if (t.close < 0 || !idle(d)) continue;
            double x, y, u, v, h;
            bodyPosition(c.body, x, y, h);
            bodyPosition(d.body, u, v, h);
            if (std::hypot(x - u, y - v) > 1500) continue;
            // Somewhere outside a shop in the neighbourhood, or in front of the house of one of them.
            Id place = r.chance(0.5) ? c.home : d.home;
            const auto& near = at(w.districts, at(w.nodes, c.node).district).buildings;
            for (int n = 0; n < 12; ++n)
                if (const Building& b = at(w.buildings, at(near, r.index(sizeOf(near))));
                    b.kind == BuildingKind::Shop && std::hypot(b.x - x, b.y - y) < 900) {
                    place = b.id;
                    break;
                }
            Meeting m;
            m.a = a;
            m.b = t.other;
            m.place = doorstep(place, r.range(-3, 3));
            m.ends = w.now + 70 * kMinute; // nobody waits longer
            // The place of one long past is used again. Its events have all come by then, so none can hit the new one.
            const auto old = std::find_if(s.meetings.begin(), s.meetings.end(),
                                          [&](const Meeting& past) { return past.over && past.ends < w.now - kDay; });
            const Id id = static_cast<Id>(old - s.meetings.begin());
            if (old == s.meetings.end())
                s.meetings.push_back(m);
            else
                *old = m;
            Place beside = m.place;
            beside.x += 1.05 * std::cos(m.place.heading + 1.5707963), beside.y += 1.05 * std::sin(m.place.heading + 1.5707963);
            setOut(a, m.place, Errand::Meet, id);
            setOut(t.other, beside, Errand::Meet, id);
            schedule(m.ends, EventType::MeetingEnd, id);
        }
    }
    // Those who hold positions within a small group act on their own plans; see networksDay.
}

void Simulation::meetingArrived(Id id) {
    Meeting& m = at(w.society.meetings, id);
    if (m.over) return;
    const auto there = [&](Id c) {
        return at(w.civilians, c).state == CivilianState::Errand && soul(c).errand == Errand::Meet && soul(c).task == id;
    };
    if (!there(m.a) || !there(m.b) || m.since) return;
    m.since = w.now;
    m.ends = w.now + w.society.rng.between(8, 40) * kMinute;
    // They face each other.
    Body &a = at(w.civilians, m.a).body, &b = at(w.civilians, m.b).body;
    a.at.heading = std::atan2(b.at.y - a.at.y, b.at.x - a.at.x);
    b.at.heading = std::atan2(a.at.y - b.at.y, a.at.x - b.at.x);
    schedule(m.ends, EventType::MeetingEnd, id);
}

void Simulation::meetingEnd(Id id) {
    Meeting& m = at(w.society.meetings, id);
    if (m.over || m.ends > w.now) return;
    m.over = true;
    Rng& r = w.society.rng;
    if (m.since) {
        ++w.society.stats.meetings;
        Character &a = soul(m.a), &b = soul(m.b);
        // Moods spread in company, and so do stories.
        const double anger = (a.anger + b.anger) / 2, fear = (a.fear + b.fear) / 2;
        a.anger = lerp(a.anger, anger, 0.4) * 0.92, b.anger = lerp(b.anger, anger, 0.4) * 0.92;
        a.fear = lerp(a.fear, fear, 0.4) * 0.95, b.fear = lerp(b.fear, fear, 0.4) * 0.95;
        a.joy = clamp01(a.joy + 0.05), b.joy = clamp01(b.joy + 0.05);
        Civilian &x = at(w.civilians, m.a), &y = at(w.civilians, m.b);
        const double trust = (x.trust + y.trust) / 2;
        x.trust = lerp(x.trust, trust, 0.15), y.trust = lerp(y.trust, trust, 0.15);
        const bool quarrel = r.chance(0.02 + 0.12 * std::max(a.anger, b.anger) * std::max(a.impulse, b.impulse));
        for (auto [me, other] : {std::pair{&a, m.b}, std::pair{&b, m.a}})
            for (auto& t : me->ties)
                if (t.other == other) t.close = std::clamp(t.close + (quarrel ? -0.5 : 0.03), -1.0, 1.0);
        recallPerson(m.a, quarrel ? RecallKind::Quarrel : RecallKind::Friend, m.b, quarrel ? 0.4 : 0.1);
        recallPerson(m.b, quarrel ? RecallKind::Quarrel : RecallKind::Friend, m.a, quarrel ? 0.4 : 0.1);
        if (quarrel) {
            a.anger = clamp01(a.anger + 0.25), b.anger = clamp01(b.anger + 0.25);
            // It gets loud. Most of the time a word from an officer is enough, if anybody calls at all.
            if (r.chance(0.35)) {
                Offence o;
                o.kind = OffenceKind::Disorder;
                o.offender = a.impulse > b.impulse ? m.a : m.b;
                o.victim = o.offender == m.a ? m.b : m.a;
                o.place = outdoors(at(w.civilians, o.offender).body);
                o.district = at(w.nodes, m.place.id).district;
                o.severity = r.range(0.05, 0.3);
                o.id = sizeOf(w.society.offences);
                w.society.offences.push_back(o);
                soul(o.offender).errand = Errand::Offend, soul(o.offender).task = o.id;
                soul(o.victim).errand = Errand::Flee;
                return offenceAct(o.id);
            }
        }
    }
    for (Id c : {m.a, m.b})
        if (soul(c).errand == Errand::Meet && soul(c).task == id) goHome(c);
}

void Simulation::societyDay() {
    Society& s = w.society;
    if (!s.enabled) return;
    const double hardship = std::clamp(1.35 - w.economyIndex, 0.0, 1.0);
    for (auto& c : w.civilians) {
        Character& p = soul(c.id);
        p.fear *= 0.9, p.anger *= 0.9;
        p.joy = lerp(p.joy, 0.5, 0.05);
        p.need = clamp01(p.need + 0.01 * (hardship - 0.35) + (c.work == kNone ? 0.001 : -0.001));
        // Personal trust drifts with the reputation of the district, which is what people hear about it.
        c.trust = lerp(c.trust, at(w.districts, at(w.buildings, c.home).district).confidence, 0.01);
    }
    networksDay();
    firearmsDay();
    feudsDay();
    residentsMove();
    groupsDay();
    assessmentsDay();
    shareAssessments();
    ownEnquiries();
    inquiriesDay();
}

// --- Offences -----------------------------------------------------------------------------------------------------------------

bool Simulation::personal(const IncidentTypeDef& t) const {
    static constexpr const char* mine[] = {"property_crime",  "violent_crime",      "armed_incident", "security_threat",
                                           "financial_crime", "public_disturbance", "false_alarm"};
    return w.society.enabled && std::any_of(std::begin(mine), std::end(mine), [&](const char* k) { return t.key == k; });
}

/// Conditions in a district make offences more or less likely; whether one happens depends on somebody who would do it.
void Simulation::temptationHour(const IncidentTypeDef& t, Id district, double severity) {
    Rng& r = w.society.rng;
    const double u = r.uniform();
    OffenceKind k = OffenceKind::ShopTheft;
    if (t.key == "property_crime")
        k = u < 0.42   ? OffenceKind::ShopTheft
            : u < 0.64 ? OffenceKind::Burglary
            : u < 0.8  ? OffenceKind::VehicleTheft
                       : OffenceKind::Vandalism;
    else if (t.key == "violent_crime")
        k = u < 0.7 ? OffenceKind::Assault : OffenceKind::Robbery;
    else if (t.key == "armed_incident")
        k = OffenceKind::Robbery, severity = std::max(severity, 0.6);
    else if (t.key == "false_alarm")
        k = OffenceKind::FalseReport;
    else if (t.key == "security_threat")
        k = OffenceKind::Surveillance;
    else
        return; // fraud and the like are planned by groups, quarrels begin in company
    offend(k, district, severity, k == OffenceKind::Surveillance ? w.society.external : kNone);
}

Id Simulation::offend(OffenceKind kind, Id district, double severity, Id network, Id victim) {
    Society& s = w.society;
    Rng& r = s.rng;
    const int hour = static_cast<int>(w.now % kDay / kHour);
    const bool violent = kind == OffenceKind::Assault || kind == OffenceKind::Robbery;
    // Who would do it? Need, impulse and anger speak for it; conscience and the fear of being caught against it.
    Id offender = kNone;
    double total = 0;
    for (const auto& c : w.civilians) {
        const Character& p = at(s.people, c.id);
        if (network != kNone && p.network != network) continue;
        if (!idle(c)) continue;
        const double drive = violent ? 0.35 * p.need + 0.55 * p.impulse + 0.5 * p.anger
                             : kind == OffenceKind::Vandalism || kind == OffenceKind::FalseReport
                                 ? 0.1 * p.need + 0.7 * p.impulse + 0.3 * p.anger
                                 : 0.75 * p.need + 0.3 * p.impulse;
        const double worth = network != kNone ? 0.3 + drive : drive - 0.8 * p.conscience - 0.05 * p.arrests - 0.1 * p.fear + 0.08;
        if (worth <= 0) continue;
        const double weight = worth * worth * (at(w.nodes, c.node).district == district ? 4 : 1);
        total += weight;
        if (r.uniform() * total < weight) offender = c.id; // one pass, each with a chance in proportion to the weight
    }
    if (offender == kNone) return kNone;

    Offence o;
    o.kind = kind;
    o.offender = offender;
    o.network = network != kNone ? network : at(s.people, offender).network;
    o.severity = severity;
    o.district = district;
    const auto& local = at(w.districts, district).buildings;
    if (local.empty()) return kNone;
    double x, y, h;
    bodyPosition(at(w.civilians, offender).body, x, y, h);
    const auto building = [&](auto&& fits) {
        Id best = kNone;
        double nearest = 1e18;
        for (int k = 0; k < 30; ++k) {
            const Building& b = at(w.buildings, at(local, r.index(sizeOf(local))));
            const double away = std::hypot(b.x - x, b.y - y);
            if (b.id != at(w.civilians, offender).home && away < nearest && fits(b)) nearest = away, best = b.id;
        }
        return best;
    };
    switch (kind) {
    case OffenceKind::ShopTheft:
    case OffenceKind::Fraud:
    case OffenceKind::Extortion:
        if (hour < 8 || hour >= 22) return kNone; // closed
        o.building = building([](const Building& b) { return b.kind == BuildingKind::Shop || b.kind == BuildingKind::Office; });
        break;
    case OffenceKind::Burglary:
        o.building = building([&](const Building& b) {
            return b.occupants == 0 &&
                   (b.kind == BuildingKind::House || b.kind == BuildingKind::Shop || b.kind == BuildingKind::Office);
        });
        break;
    case OffenceKind::Smuggling:
    case OffenceKind::WeaponsTrade:
    case OffenceKind::BorderViolation:
        o.building = building([](const Building& b) {
            return b.kind == BuildingKind::Warehouse || b.kind == BuildingKind::Factory || b.kind == BuildingKind::Shop;
        });
        break;
    case OffenceKind::Surveillance:
    case OffenceKind::CyberAttack:
    case OffenceKind::Threat:
        for (const auto& b : w.buildings)
            if (b.agency != kNone && r.chance(0.12)) o.building = b.id;
        break;
    case OffenceKind::Sabotage:
        o.building =
            building([](const Building& b) { return b.kind != BuildingKind::House && b.kind != BuildingKind::Apartment; });
        break;
    case OffenceKind::VehicleTheft: {
        double nearest = 1500;
        for (const auto& v : w.vehicles) {
            if (v.owner == kNone || v.owner == offender || v.mover != kNone || v.status != VehicleStatus::Available) continue;
            if (v.place.kind == PlaceKind::Space && at(parking_->spaces, v.place.id).level < 0) continue; // behind a garage door
            if (v.place.kind != PlaceKind::Space && v.place.kind != PlaceKind::Point) continue;
            double u, q;
            placePosition(v.place, u, q, h);
            if (const double away = std::hypot(u - x, q - y) + r.range(0, 400); away < nearest) nearest = away, o.vehicle = v.id;
        }
        if (o.vehicle == kNone) return kNone;
        const Vehicle& v = at(w.vehicles, o.vehicle);
        placePosition(v.place, x, y, h);
        o.place = {PlaceKind::Point, nodeOf(v.place), x - 1.4 * std::sin(h), y + 1.4 * std::cos(h), h};
        o.victim = v.owner;
        break;
    }
    case OffenceKind::Assault:
    case OffenceKind::Robbery: {
        if (victim != kNone && victim != offender && atLarge(at(w.civilians, victim))) o.victim = victim, o.reprisal = true;
        for (const auto& t : at(s.people, offender).ties)
            if (t.close < -0.3 && atLarge(at(w.civilians, t.other)) && at(w.civilians, t.other).inside != kNone &&
                kind == OffenceKind::Assault && !o.reprisal && r.chance(0.5))
                o.victim = t.other;
        if (o.victim == kNone) { // somebody out in the neighbourhood
            double nearest = 1e18;
            for (const auto& c : w.civilians) {
                if (c.state != CivilianState::Leisure || c.id == offender || c.inside == kNone) continue;
                const Building& b = at(w.buildings, c.inside);
                const double away = std::hypot(b.x - x, b.y - y) + (b.district == district ? 0 : 2000) + r.range(0, 800);
                if (away < nearest) nearest = away, o.victim = c.id;
            }
        }
        if (o.victim == kNone) return kNone;
        o.building = at(w.civilians, o.victim).inside;
        break;
    }
    case OffenceKind::FalseReport:
        o.building = at(w.civilians, offender).home;
        break;
    default:
        o.building = building([](const Building& b) { return b.kind != BuildingKind::Warehouse; });
    }
    if (o.building == kNone && o.vehicle == kNone) return kNone;
    if (o.building != kNone)
        o.place = doorstep(o.building, r.range(-1.5, 1.5)), o.district = at(w.buildings, o.building).district;
    o.id = sizeOf(s.offences);
    s.offences.push_back(o);
    if (kind == OffenceKind::FalseReport) { // a call from home
        soul(offender).errand = Errand::Offend, soul(offender).task = o.id;
        offenceAct(o.id);
    } else {
        setOut(offender, o.place, Errand::Offend, o.id);
    }
    return o.id;
}

void Simulation::offenceAct(Id id) {
    Society& s = w.society;
    Rng& r = s.rng;
    Offence& o = at(s.offences, id);
    if (o.stage != OffenceStage::Planned) return;
    const Character& p = soul(o.offender);
    bool possible = true;
    if (o.kind == OffenceKind::Burglary) possible = at(w.buildings, o.building).occupants == 0;
    if (o.kind == OffenceKind::VehicleTheft) {
        const Vehicle& v = at(w.vehicles, o.vehicle);
        double x, y, h;
        placePosition(v.place, x, y, h);
        possible = v.mover == kNone && v.status == VehicleStatus::Available && std::hypot(x - o.place.x, y - o.place.y) < 3;
    }
    if (o.kind == OffenceKind::Assault || o.kind == OffenceKind::Robbery)
        possible =
            o.assembly != kNone || (at(w.civilians, o.victim).inside == o.building && soul(o.victim).errand == Errand::None);
    // A uniform in sight changes many minds.
    if (possible && o.assembly == kNone && o.kind != OffenceKind::FalseReport)
        for (const auto& u : w.units) {
            if (u.status != UnitStatus::Patrolling && u.status != UnitStatus::OnScene) continue;
            double x, y, h;
            vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
            if (std::hypot(x - o.place.x, y - o.place.y) < 120 && r.chance(0.8 - 0.5 * p.impulse)) possible = false;
        }
    if (!possible) {
        o.stage = OffenceStage::Abandoned;
        ++s.stats.abandoned;
        const Id offender = o.offender, other = o.kind == OffenceKind::Disorder && o.assembly == kNone ? o.victim : kNone;
        if (other != kNone) goHome(other);
        return goHome(offender);
    }
    o.stage = OffenceStage::Acting;
    o.t = w.now;
    ++s.stats.committed;
    ++soul(o.offender).offences;
    soul(o.offender).restedUntil = w.now + static_cast<SimTime>(r.range(1, 9) * kDay);
    if (o.kind == OffenceKind::Assault || o.kind == OffenceKind::Robbery) {
        if (o.assembly == kNone) {
            Place beside = o.place;
            beside.x += 0.9 * std::cos(o.place.heading), beside.y += 0.9 * std::sin(o.place.heading);
            beside.heading = o.place.heading + 3.14159265358979;
            stepOut(at(w.civilians, o.victim), beside);
            soul(o.victim).errand = Errand::Flee;
        }
    }
    sightings(o);
    const OffenceRule& rule = ruleOf(o.kind);
    schedule(w.now + r.between(rule.shortest, rule.longest), EventType::OffenceStep, id);
}

/// Who could see it: people outside nearby, and some who look out of a window.
void Simulation::sightings(Offence& o) {
    Rng& r = w.society.rng;
    if (o.kind == OffenceKind::FalseReport || o.kind == OffenceKind::Fraud || o.kind == OffenceKind::CyberAttack) return;
    const int hour = static_cast<int>(w.now % kDay / kHour);
    const double light = hour >= 7 && hour < 20 ? 1 : 0.55;
    const double plain =
        o.kind == OffenceKind::Smuggling || o.kind == OffenceKind::Surveillance || o.kind == OffenceKind::Extortion ? 0.25
        : o.kind > OffenceKind::Disorder                                                                            ? 0.2
                                                                                                                    : 1;
    for (const auto& c : w.civilians) {
        if (c.id == o.offender || !atLarge(c)) continue;
        double x, y, h;
        if (c.inside == kNone) {
            if (c.mover != kNone && at(w.movers, c.mover).mode == TravelMode::Transit) continue;
            bodyPosition(c.body, x, y, h);
        } else {
            x = at(w.buildings, c.inside).x, y = at(w.buildings, c.inside).y;
        }
        const double away = std::hypot(x - o.place.x, y - o.place.y), reach = c.inside == kNone ? 70 : 40;
        const bool victim = c.id == o.victim,
                   staff = c.inside != kNone && c.inside == o.building && c.state == CivilianState::Working;
        if (!victim && away > reach) continue;
        const double sees = victim  ? (o.kind == OffenceKind::VehicleTheft ? 0 : 1)
                            : staff ? 0.3 * plain
                                    : (c.inside == kNone ? 0.95 : 0.12) * plain * light * (1 - away / reach);
        if (!r.chance(sees) || (c.inside == kNone && !victim && !inSight(x, y, o.place.x, o.place.y))) continue;
        double knows = 0;
        for (const auto& t : soul(c.id).ties)
            if (t.other == o.offender) knows = 0.6;
        o.witnesses.push_back(
            {c.id, clamp01(knows + light * (victim ? 0.6 : 0.5) * (1 - away / 140) + r.normal(0, 0.12)), false});
        recallPerson(c.id, victim ? RecallKind::Victim : RecallKind::Witness, kNone, 0.3 + 0.6 * o.severity);
        Character& p = soul(c.id);
        p.fear = clamp01(p.fear + (victim ? 0.45 : 0.15) * o.severity * (1.3 - c.bravery));
        p.anger = clamp01(p.anger + (victim ? 0.2 : 0.05));
        ++w.society.stats.witnessed;
    }
}

void Simulation::offenceStep(Id id) {
    Society& s = w.society;
    Rng& r = s.rng;
    Offence& o = at(s.offences, id);
    if (o.stage != OffenceStage::Acting) return;
    o.stage = OffenceStage::Done;
    const OffenceRule& rule = ruleOf(o.kind);
    Id hurt = kNone;
    double harm = 0;
    switch (o.kind) {
    case OffenceKind::ShopTheft:
        o.loss = r.range(20, 400);
        break;
    case OffenceKind::Burglary:
        o.loss = r.range(300, 6000);
        for (const auto& c : w.civilians) // whoever lives there comes home to it
            if (c.home == o.building) {
                o.victim = c.id;
                break;
            }
        break;
    case OffenceKind::Vandalism:
        o.loss = r.range(100, 1500);
        if (o.building != kNone) {
            const Id street = streetInFront(at(w.buildings, o.building));
            if (street != kNone) addDamage(TargetKind::Prop, street, 0.15 + 0.4 * o.severity, kNone);
        }
        break;
    case OffenceKind::Assault:
    case OffenceKind::Robbery:
        o.loss = o.kind == OffenceKind::Robbery ? r.range(30, 900) : 0;
        hurt = o.victim;
        harm = o.severity * r.range(0.1, 0.8) * (o.kind == OffenceKind::Robbery ? 0.7 : 1);
        break;
    case OffenceKind::Fraud:
    case OffenceKind::Extortion:
        o.loss = r.range(1000, 60000);
        break;
    case OffenceKind::VehicleTheft: {
        Vehicle& v = at(w.vehicles, o.vehicle);
        if (v.mover != kNone || (v.place.kind != PlaceKind::Space && v.place.kind != PlaceKind::Point)) {
            o.stage = OffenceStage::Abandoned; // the owner drove off in the meantime
            --s.stats.committed, ++s.stats.abandoned;
            return goHome(o.offender);
        }
        o.loss = 9000 * v.condition;
        if (!std::count(s.stolen.begin(), s.stolen.end(), v.id)) s.stolen.push_back(v.id);
        break;
    }
    default:
        break;
    }

    offenceBears(o);
    // Does anybody call?
    double soonest = 1e18;
    const auto call = [&](double seconds) { soonest = std::min(soonest, seconds); };
    for (auto& k : o.witnesses) {
        const Civilian& c = at(w.civilians, k.civilian);
        const Character& p = soul(k.civilian);
        double will = k.civilian == o.victim ? rule.call : 0.12 + 0.35 * o.severity + 0.15 * p.civic;
        will *= 0.45 + 0.9 * c.trust;
        if (o.network != kNone) will *= 1 - 0.5 * p.fear; // people are afraid of the group
        if (!r.chance(will)) continue;
        k.heard = true;
        call(r.range(30, 260));
    }
    if (o.kind == OffenceKind::FalseReport) call(1);
    if (soonest > 1e17) {
        double will = rule.later;
        if (o.victim != kNone) will *= 0.6 + 0.6 * at(w.civilians, o.victim).trust;
        const bool tells = r.chance(will);
        const double hours = r.range(rule.least, rule.most);
        if (tells) call(hours * kHour);
    }
    if (soonest < 1e17) schedule(w.now + static_cast<SimTime>(soonest), EventType::OffenceKnown, id);

    const Id offender = o.offender, victim = o.victim, vehicle = o.vehicle;
    if (hurt != kNone) {
        if (harm > 0.12)
            newPatient(hurt, harm, kNone);
        else
            goHome(hurt);
    } else if (o.kind == OffenceKind::Disorder && victim != kNone) {
        goHome(victim);
    }
    // Away from there. Until the offender is home, a crew that comes quickly may still meet them.
    if (at(s.offences, id).assembly != kNone || inContact(offender)) return;
    if (vehicle != kNone) {
        Civilian& c = at(w.civilians, offender);
        c.body.car = vehicle; // their own car is theirs again once they have arrived
        c.mode = TravelMode::Drive;
        ++c.chain;
        c.state = CivilianState::Travelling;
        c.destinationState = CivilianState::Home;
        c.destination = c.home;
        soul(offender).errand = Errand::Flee;
        // Left somewhere else in the city, a walk from home.
        journey(MoverKind::Civilian, offender, {PlaceKind::Building, c.home}, TravelMode::Drive);
        soul(offender).task = kNone;
        return;
    }
    if (at(s.offences, id).kind == OffenceKind::Disorder && soonest < 1e17) { // still arguing when the crew arrives, perhaps
        soul(offender).errand = Errand::Flee;
        return schedule(w.now + r.between(6, 25) * kMinute, EventType::ErrandOver, offender);
    }
    // In a livelier city some who have used violence are too angry, or too sure of themselves, to go at once.
    const OffenceKind did = at(s.offences, id).kind;
    if (const double stays = w.scenario.tuning.frequency().lingers;
        stays > 0 && soonest < 1e17 && (did == OffenceKind::Assault || did == OffenceKind::Robbery) &&
        r.chance(stays * (0.4 + soul(offender).impulse))) {
        soul(offender).errand = Errand::Flee;
        return schedule(w.now + r.between(7, 20) * kMinute, EventType::ErrandOver, offender);
    }
    goHome(offender);
    soul(offender).errand = Errand::Flee;
}

/// The call reaches the control room. From here on there is an incident, and it holds only what the caller said.
/// Somebody reported it, or `finder` came across it in its own work.
void Simulation::offenceKnown(Id id, Id finder) {
    if (at(w.society.offences, id).incident != kNone) return;
    const Offence o = at(w.society.offences, id);
    const char* key = o.fatal ? "homicide"
                      : (o.kind == OffenceKind::Robbery && o.severity > 0.6) ||
                              (o.kind == OffenceKind::Disorder && o.network != kNone && o.severity > 0.8)
                          ? "armed_incident"
                          : ruleOf(o.kind).incident;
    const Id type = typeIndex(key);
    if (type == kNone) return;
    call_ = {};
    call_.offence = id;
    call_.agency = finder;
    call_.place = o.place;
    call_.active = true;
    const Id street = o.building != kNone ? streetInFront(at(w.buildings, o.building)) : kNone;
    const Id parent = o.assembly != kNone ? at(w.society.assemblies, o.assembly).incident : kNone;
    const Id incident = createIncident(type, o.district, o.severity, parent, street, o.building);
    call_ = {};
    Offence& stored = at(w.society.offences, id);
    stored.incident = incident;
    if (finder == kNone) ++w.society.stats.reported;
    if (o.kind == OffenceKind::FalseReport) ++w.society.stats.falseReports;
    if (o.network != kNone) w.regional.links.push_back({incident, o.network});
}

// --- Groups and what is believed about them -----------------------------------------------------------------------------------

void Simulation::networksDay() {
    Society& s = w.society;
    if (w.scenario.tuning.incidentRate <= 0) return;
    for (Id id = 0; id < sizeOf(w.regional.networks); ++id) {
        CrimeNetwork& n = at(w.regional.networks, id);
        int free = 0;
        for (Id c : n.members) free += atLarge(at(w.civilians, c));
        n.influence = clamp01(n.influence + 0.004 * (1 - at(w.districts, n.district).confidence) - 0.004);
        if (!free || !s.rng.chance(0.4 * n.influence * free / std::max(1, sizeOf(n.members)))) continue;
        const double u = s.rng.uniform();
        const OffenceKind k = id == s.external || id == s.radical || (w.law.enabled && u >= 0.78) ? plotOf(id)
                              : u < 0.4                                                           ? OffenceKind::Fraud
                              : u < 0.7                                                           ? OffenceKind::Extortion
                                                                                                  : OffenceKind::Smuggling;
        schedule(w.now + s.rng.between(9 * 60, 20 * 60) * kMinute, EventType::NetworkActs, id, static_cast<Id>(k));
    }
}

void Simulation::assessmentsDay() {
    Society& s = w.society;
    Rng& r = s.rng;
    for (const auto& ag : w.agencies) {
        const bool service = ag.can[idx(Capability::Intelligence)];
        if (!service && !ag.can[idx(Capability::Investigation)]) continue;
        const double reach = (service ? 1.0 : 0.45) * (0.5 + effectOf(ag, Policy::InvestigationFocus)) *
                             (0.5 + commandOf(ag, Branch::Investigation));
        for (Id n = 0; n < sizeOf(w.regional.networks); ++n) {
            const CrimeNetwork& net = at(w.regional.networks, n);
            // Something to go on: recent known offences of the group, findings, and people who talk.
            int recent = 0;
            for (size_t k = s.offences.size() > 400 ? s.offences.size() - 400 : 0; k < s.offences.size(); ++k)
                recent += s.offences[k].network == n && s.offences[k].incident != kNone && w.now - s.offences[k].t < 30 * kDay;
            const bool external = n == s.external || n == s.radical;
            if (external && !service && ag.tier != AgencyTier::Federal) continue;
            const double hint = reach * (0.006 + 0.02 * std::min(4, recent) + 0.03 * std::min(3, net.findings) +
                                         (external && service ? 0.03 : 0));
            if (!r.chance(hint)) continue;
            auto known = std::find_if(s.assessments.begin(), s.assessments.end(),
                                      [&](const Assessment& a) { return a.agency == ag.id && a.network == n; });
            if (known == s.assessments.end()) {
                s.assessments.push_back(
                    {w.now, ag.id, net.district, n, external, 0.2, std::max(2, sizeOf(net.members) + r.between(-2, 3))});
                known = s.assessments.end() - 1;
            }
            known->t = w.now;
            known->confidence = clamp01(known->confidence + r.range(0.08, 0.22));
            known->members = std::max(1, static_cast<int>(std::lround(lerp(known->members, sizeOf(net.members), 0.3))));
        }
        if (r.chance(0.006 * reach)) // a trail that leads nowhere
            s.assessments.push_back(
                {w.now, ag.id, r.index(sizeOf(w.districts)), kNone, r.chance(0.3), r.range(0.15, 0.45), r.between(2, 6)});
    }
    for (auto& a : s.assessments)
        if (w.now - a.t > 10 * kDay) a.confidence *= a.network == kNone ? 0.93 : 0.98;
    s.assessments.erase(
        std::remove_if(s.assessments.begin(), s.assessments.end(), [](const Assessment& a) { return a.confidence < 0.1; }),
        s.assessments.end());
}

} // namespace metro
