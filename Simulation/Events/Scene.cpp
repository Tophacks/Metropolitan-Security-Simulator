// SPDX-License-Identifier: Apache-2.0
// What can be seen of ordinary police work: somebody waits for the crew and tells what happened, the officers walk around the
// parked cars to the pavement, look, examine, write down, secure the road or search, and walk back before the vehicle leaves.
#include "Institutions/Fleet.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kPavement = 1.3; ///< metres from the kerb
/// A street as a strip: metres along it, and metres to the right of its middle.
struct Strip {
    double along = 0, right = 0, away = 1e18;
};
Strip onStrip(double x, double y, const RoadSpot& mid, double along) {
    return {along, -(x - mid.x) * std::sin(mid.heading) + (y - mid.y) * std::cos(mid.heading), std::hypot(x - mid.x, y - mid.y)};
}
} // namespace

/// Where to walk first to get from one place in a street to another without climbing over the cars between them.
Point2 Simulation::aroundCars(const Place& from, const Place& to) const {
    const Point2 goal{to.x, to.y};
    const Id node = nodeOf(to);
    if (node == kNone || std::hypot(to.x - from.x, to.y - from.y) > 150) return goal;
    Id street = kNone;
    double least = 14;
    for (Id e : at(w.nodes, node).edges)
        if (at(w.edges, e).kind != RoadKind::Water) {
            const double d =
                std::max(roadFoot(w, at(w.edges, e), to.x, to.y).away, roadFoot(w, at(w.edges, e), from.x, from.y).away);
            if (d < least) least = d, street = e;
        }
    if (street == kNone) return goal;
    const Edge& e = at(w.edges, street);
    const auto strip = [&](double x, double y) {
        const RoadFoot f = roadFoot(w, e, x, y);
        return onStrip(x, y, streetSpot(street, f.along, 0), f.along);
    };
    const Strip a = strip(from.x, from.y), b = strip(to.x, to.y);
    if (std::abs(a.right - b.right) < 0.8) return goal;
    const double low = std::min(a.right, b.right) - 0.4, high = std::max(a.right, b.right) + 0.4;
    struct Car {
        double along, half;
    };
    std::vector<Car> cars;
    const auto consider = [&](double x, double y, double length) {
        if (std::hypot(x - from.x, y - from.y) > 45 && std::hypot(x - to.x, y - to.y) > 45) return;
        const Strip c = strip(x, y);
        if (c.away < 14 && c.right > low && c.right < high) cars.push_back({c.along, length / 2 + 0.35});
    };
    for (Id v : standing_) consider(at(w.vehicles, v).place.x, at(w.vehicles, v).place.y, vehicleLength(at(w.vehicles, v).kind));
    for (Id s : at(parking_->ofEdge, street))
        if (const Id v = at(taken_, s); v != kNone && at(w.vehicles, v).mover == kNone)
            consider(at(parking_->spaces, s).x, at(parking_->spaces, s).y, vehicleLength(at(w.vehicles, v).kind));
    const auto open = [&](double g) {
        return std::none_of(cars.begin(), cars.end(), [&](const Car& c) { return std::abs(c.along - g) < c.half; });
    };
    const double first = std::min(a.along, b.along), last = std::max(a.along, b.along);
    if (std::none_of(cars.begin(), cars.end(), [&](const Car& c) { return c.along + c.half > first && c.along - c.half < last; }))
        return goal;
    double best = 1e18, gap = a.along;
    const auto option = [&](double g) {
        const double cost = std::abs(g - a.along) + std::abs(g - b.along);
        if (g > 0 && g < e.length && open(g) && cost < best - 1e-6) best = cost, gap = g;
    };
    option(a.along);
    for (const Car& c : cars) option(c.along - c.half - 0.02), option(c.along + c.half + 0.02);
    if (best > 1e17) return goal;
    const RoadSpot p = streetSpot(street, gap, std::abs(gap - a.along) > 0.15 ? a.right : b.right);
    return {p.x, p.y, p.z};
}

/// The vehicles that stand within `reach` metres of a place in either direction, give or take their own length.
void Simulation::carsAround(double x, double y, double reach, std::vector<StandingCar>& out) const {
    constexpr double kLongest = 8; // no vehicle reaches further from its middle
    const double far = reach + kLongest;
    const auto take = [&](Id vehicle) {
        const Vehicle& v = at(w.vehicles, vehicle);
        if (v.mover != kNone) return;
        double a, b, h;
        vehiclePosition(v, a, b, h);
        const double half = vehicleLength(v.kind) / 2 + 0.1;
        if (std::abs(a - x) < reach + half + 1.05 && std::abs(b - y) < reach + half + 1.05)
            out.push_back({vehicle, a, b, std::cos(h), std::sin(h), half});
    };
    for (Id v : standing_)
        if (const Place& p = at(w.vehicles, v).place; std::abs(p.x - x) < far && std::abs(p.y - y) < far) take(v);
    const auto line = [](double v) { return static_cast<int>(std::floor(v / Parking::kSquare)); };
    for (int a = line(x - far); a <= line(x + far); ++a)
        for (int b = line(y - far); b <= line(y + far); ++b)
            if (const auto near = parking_->by.find(Parking::square((a + 0.5) * Parking::kSquare, (b + 0.5) * Parking::kSquare));
                near != parking_->by.end())
                for (Id k : near->second)
                    if (const Space& q = at(parking_->spaces, k);
                        at(taken_, k) != kNone && std::abs(q.x - x) < far && std::abs(q.y - y) < far)
                        take(at(taken_, k));
}

Id Simulation::carAt(double x, double y) const {
    static thread_local std::vector<StandingCar> cars;
    cars.clear();
    carsAround(x, y, 0, cars);
    for (const auto& c : cars)
        if (c.covers(x, y)) return c.vehicle;
    return kNone;
}

namespace {
constexpr double kBody = 0.55;         ///< metres between the middles of two people who stand side by side
constexpr SimTime kTriesToReach = 150; ///< before somebody makes do with being close
constexpr double kBesideCar = 4.5;     ///< from the middle of the largest vehicle to somebody at its end
constexpr size_t kRecent = 200;        ///< whoever is still in the street is among the last ones
/// Calls `each` with the place of everybody who takes part in something in the street. True as soon as `each` is.
template <class Each> bool anybodyOutside(const World& w, Each each) {
    const Society& s = w.society;
    const auto here = [&](const Place& p) { return p.kind == PlaceKind::Point && each(p); };
    for (const auto& b : s.beats)
        if (here(at(w.people, b.person).body.at)) return true;
    for (const auto& m : s.meetings)
        if (!m.over)
            for (const Id c : {m.a, m.b})
                if (const auto& q = at(w.civilians, c); q.mover == kNone && here(q.body.at)) return true;
    for (const auto& a : s.assemblies)
        if (a.phase != AssemblyPhase::Over)
            for (const auto& m : a.members)
                if (m.presence == Presence::Here && here(at(w.civilians, m.civilian).body.at)) return true;
    for (size_t i = s.contacts.size(); i > 0 && i + kRecent > s.contacts.size(); --i)
        if (const auto& k = s.contacts[i - 1]; k.stage != ContactStage::Over && k.stage != ContactStage::Transport &&
                                               k.building == kNone && here(at(w.civilians, k.civilian).body.at))
            return true;
    for (size_t i = s.patients.size(); i > 0 && i + kRecent > s.patients.size(); --i)
        if (const auto& p = s.patients[i - 1];
            p.stage == CareStage::Waiting || p.stage == CareStage::Reaching || p.stage == CareStage::Treating)
            if (here(p.officer != kNone ? at(w.people, p.officer).body.at : at(w.civilians, p.civilian).body.at)) return true;
    for (const auto& c : s.clashes)
        if (c.stage == ClashStage::Open)
            for (const auto& f : c.fighters)
                if (const auto& q = at(w.civilians, f.civilian); q.mover == kNone && here(q.body.at)) return true;
    if (w.campaign.on && !w.campaign.engagements.empty())
        if (const Engagement& e = w.campaign.engagements.back(); e.fighting)
            for (const auto& f : e.battle.fighters)
                if (f.activity != combat::Activity::Gone && f.at.building == kNone &&
                    here(f.key % 4 == 2 ? at(w.people, static_cast<Id>(f.key / 4)).body.at
                                        : at(w.civilians, static_cast<Id>(f.key / 4)).body.at))
                    return true;
    return false;
}
} // namespace

bool Simulation::roomAt(double x, double y, const Place& me, double nearest) const {
    return clearOfCars(x, y) &&
           !anybodyOutside(w, [&](const Place& p) { return &p != &me && std::hypot(p.x - x, p.y - y) < nearest; });
}

Place Simulation::freeSpot(Place wanted, const Place& me, double gap) const {
    if (wanted.kind != PlaceKind::Point || !w.society.enabled) return wanted;
    constexpr double kFar = 4;
    std::vector<Point2> others;
    const auto note = [&](const Body& b) {
        if (&b.at == &me || b.mover != kNone || b.at.kind != PlaceKind::Point) return;
        if (std::hypot(b.at.x - wanted.x, b.at.y - wanted.y) < kFar + gap) others.push_back({b.at.x, b.at.y});
    };
    for (const auto& c : w.civilians) note(c.body);
    for (const auto& p : w.people) note(p.body);
    const auto taken = [&](double x, double y) {
        return std::any_of(others.begin(), others.end(), [&](const Point2& o) { return std::hypot(o.x - x, o.y - y) < gap; });
    };
    if (!taken(wanted.x, wanted.y)) return wanted;
    const bool open = outside(wanted.x, wanted.y);
    for (int k = 1; 0.4 * std::sqrt(k) < kFar; ++k) { // further and further out, all around
        const double r = 0.4 * std::sqrt(k), x = wanted.x + r * std::cos(2.4 * k), y = wanted.y + r * std::sin(2.4 * k);
        if (taken(x, y) || !clearOfCars(x, y) || (open && !inSight(wanted.x, wanted.y, x, y))) continue;
        return wanted.x = x, wanted.y = y, wanted;
    }
    return wanted;
}

double Simulation::stride(Place& me, double x, double y, double metres) const {
    const double left = std::hypot(x - me.x, y - me.y);
    if (left < 1e-6) return 0;
    // Whatever stands as far as somebody looks ahead is gathered once; dozens of points are then tried against it.
    constexpr double kAhead = 8;
    static thread_local std::vector<StandingCar> cars;
    cars.clear();
    carsAround(me.x, me.y, kAhead, cars);
    const auto carOn = [&](double a, double b) {
        for (const auto& c : cars)
            if (c.covers(a, b)) return c.vehicle;
        return kNone;
    };
    const bool wedged = carOn(me.x, me.y) != kNone; // out of there first
    Point2 aim{x, y};
    const auto blocks = [&](double a, double b) { // the first car on the straight way there
        const double far = std::min(kAhead, std::hypot(a - me.x, b - me.y)), way = std::atan2(b - me.y, a - me.x);
        if (cars.empty()) return kNone;
        const double ux = std::cos(way), uy = std::sin(way);
        for (double d = 0.3; d < far; d += 0.4)
            if (const Id v = carOn(me.x + d * ux, me.y + d * uy); v != kNone) return v;
        return kNone;
    };
    if (const Id car = wedged ? kNone : blocks(x, y); car != kNone) { // by way of one of its corners
        double cx, cy, h, best = 1e18;
        vehiclePosition(at(w.vehicles, car), cx, cy, h);
        const double u = vehicleLength(at(w.vehicles, car).kind) / 2 + 0.4;
        for (const double front : {-1.0, 1.0})
            for (const double side : {-1.4, 1.4}) {
                const Point2 c{cx + front * u * std::cos(h) - side * std::sin(h),
                               cy + front * u * std::sin(h) + side * std::cos(h)};
                const double there = std::hypot(c.x - me.x, c.y - me.y), cost = there + std::hypot(x - c.x, y - c.y);
                if (there < 0.25 || cost >= best || !clearOfCars(c.x, c.y) || blocks(c.x, c.y) != kNone) continue;
                best = cost, aim = c;
            }
    }
    const double step = std::min(metres, std::hypot(aim.x - me.x, aim.y - me.y)), ahead = std::atan2(aim.y - me.y, aim.x - me.x);
    std::vector<Point2> others; // those within reach of this step
    anybodyOutside(w, [&](const Place& p) {
        if (&p != &me && std::hypot(p.x - me.x, p.y - me.y) < step + kBody) others.push_back({p.x, p.y});
        return false;
    });
    const bool within = !outside(me.x, me.y);
    const auto open = [&](double a, double b) {
        for (const double part : {0.5, 1.0}) {
            const double px = lerp(me.x, a, part), py = lerp(me.y, b, part);
            if ((!wedged && carOn(px, py) != kNone) || (!within && !outside(px, py))) return false;
            for (const auto& o : others)
                if (const double gap = std::hypot(o.x - px, o.y - py); gap < kBody && gap < std::hypot(o.x - me.x, o.y - me.y))
                    return false;
        }
        return true;
    };
    for (const double part : {1.0, 0.5})
        for (const double turn : {0.0, 0.5, -0.5, 1.0, -1.0, 1.5, -1.5}) {
            const double a = me.x + part * step * std::cos(ahead + turn), b = me.y + part * step * std::sin(ahead + turn);
            if (!open(a, b)) continue;
            me.x = a, me.y = b, me.heading = ahead + turn;
            return std::hypot(x - a, y - b);
        }
    me.heading = ahead;
    const Point2 squeezed{me.x + 0.4 * step * std::cos(ahead), me.y + 0.4 * step * std::sin(ahead)};
    if (others.empty() && (within || outside(squeezed.x, squeezed.y)))
        me.x = squeezed.x, me.y = squeezed.y; // between two bumpers
    return std::hypot(x - me.x, y - me.y);
}

Point2 Simulation::beside(const Place& them, double angle, double reach) const {
    for (const double r : {reach, reach + 0.6, reach + 1.2})
        for (int n = 0; n < 12; ++n) {
            const double turn = angle + (n % 2 ? -1 : 1) * 0.5235987755982988 * ((n + 1) / 2);
            const Point2 spot{them.x + r * std::cos(turn), them.y + r * std::sin(turn)};
            if (clearOfCars(spot.x, spot.y)) return spot;
        }
    return {them.x + reach * std::cos(angle), them.y + reach * std::sin(angle)};
}

/// Somebody has called the police and waits for them: the driver of the car, or a resident who comes out for it.
void Simulation::callerWaits(const Incident& inc) {
    Society& s = w.society;
    const std::string& key = at(w.scenario.incidentTypes, inc.type).key;
    if (key != "traffic_collision" && key != "property_crime" && key != "missing_person" && key != "lost_hiker" &&
        key != "missing_child" && key != "security_threat" && key != "storm_damage" && key != "infrastructure_failure" &&
        key != "violent_crime")
        return;
    for (const auto& p : s.people)
        if (p.errand == Errand::Report && p.task == inc.id) return;
    for (const auto& p : s.patients)
        if (p.incident == inc.id) return;
    for (const auto& o : s.offences)
        if (o.incident == inc.id && (o.kind == OffenceKind::FalseReport || o.kind == OffenceKind::Disorder)) return;
    Place spot;
    if (const Place* known = spotOf(inc.id)) {
        spot = *known;
    } else if (inc.building != kNone) {
        spot = doorstep(inc.building, 1);
    } else if (inc.edge != kNone && at(w.edges, inc.edge).kind != RoadKind::Water) {
        const Edge& e = at(w.edges, inc.edge);
        const double along = e.from == inc.node ? std::min(25.0, e.length / 2) : std::max(e.length - 25, e.length / 2);
        const RoadSpot p = streetSpot(inc.edge, along, kPavement, true);
        spot = {PlaceKind::Point, inc.node, p.x, p.y, p.heading};
    } else {
        return;
    }
    if (!spotOf(inc.id)) s.spots.push_back({inc.id, spot});
    // Whoever saw it, or else the resident who is nearest and has time.
    Id caller = kNone;
    double least = 500;
    for (const auto& o : s.offences)
        if (o.incident == inc.id)
            for (const auto& k : o.witnesses)
                if (k.civilian != o.offender && caller == kNone && idle(at(w.civilians, k.civilian)))
                    caller = k.civilian, least = 0;
    if (least > 0)
        for (const auto& c : w.civilians) {
            if (!idle(c) || c.mover != kNone) continue;
            double x, y, h;
            bodyPosition(c.body, x, y, h);
            const double d = std::hypot(x - spot.x, y - spot.y);
            const bool offender = std::any_of(s.offences.begin(), s.offences.end(),
                                              [&](const Offence& o) { return o.incident == inc.id && o.offender == c.id; });
            if (d < least && !offender) least = d, caller = c.id;
        }
    if (caller == kNone) return;
    ++s.stats.callers;
    Place wait = spot;
    if (inc.building == kNone && spotOf(inc.id) != nullptr)
        wait.x += 0.8 * std::cos(spot.heading), wait.y += 0.8 * std::sin(spot.heading);
    setOut(caller, wait, Errand::Report, inc.id);
}

/// The crew goes to whoever waits for it. True when somebody is there.
bool Simulation::callerHeard(Id unit) {
    const Unit& u = at(w.units, unit);
    if (engaged(unit) || u.incident == kNone) return false;
    double x, y, h;
    vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
    for (const auto& c : w.civilians) {
        if (soul(c.id).errand != Errand::Report || soul(c.id).task != u.incident || c.mover != kNone || inContact(c.id)) continue;
        double a, b, d;
        bodyPosition(c.body, a, b, d);
        if (std::hypot(a - x, b - y) < 150) {
            Id offence = kNone;
            for (const auto& o : w.society.offences)
                if (o.incident == u.incident) offence = o.id;
            return startContact(unit, c.id, Purpose::Interview, u.incident, offence, caseOf(u.incident)) != kNone;
        }
    }
    return false;
}

/// The crew has got out in the street: everybody has something to do there.
void Simulation::takeUpWork(Id unit) {
    const Unit& u = at(w.units, unit);
    if (u.crew.empty() || atBase(at(w.vehicles, u.vehicle)) || isVessel(at(w.vehicles, u.vehicle).kind)) return;
    auto& beats = w.society.beats;
    for (Id p : u.crew) {
        beats.erase(std::remove_if(beats.begin(), beats.end(), [&](const Beat& b) { return b.person == p; }), beats.end());
        const Place here = at(w.people, p).body.at;
        if (here.kind != PlaceKind::Point) continue;
        Beat b;
        b.person = p, b.unit = unit, b.goal = here;
        b.there = p == u.crew[0]; // reports the arrival first
        b.until = w.now + 6;
        b.next = std::max(w.now + 1, outOfDoor(4 * int64_t{p} + 2));
        beats.push_back(b);
        schedule(b.next, EventType::BeatStep, p);
    }
}

/// The next thing to do, and where. It follows from the kind of incident and from who does what in the crew.
void Simulation::nextChore(Beat& b) {
    if (supportChore(b) || sceneChore(b)) return;
    Rng& r = w.society.rng;
    const Unit& u = at(w.units, b.unit);
    const Vehicle& v = at(w.vehicles, u.vehicle);
    int member = static_cast<int>(std::find(u.crew.begin(), u.crew.end(), b.person) - u.crew.begin());
    if (u.incident != kNone) { // crews share the work
        const auto& units = at(w.incidents, u.incident).units;
        member += static_cast<int>(std::find(units.begin(), units.end(), b.unit) - units.begin());
    }
    const int step = ++b.step;
    const bool patrol = u.incident == kNone;
    const std::string key = patrol ? "" : at(w.scenario.incidentTypes, at(w.incidents, u.incident).reportedType).key;
    const Place* spot = patrol ? nullptr : spotOf(u.incident);
    Place centre = v.place;
    if (spot && std::hypot(spot->x - v.place.x, spot->y - v.place.y) < 80) centre = *spot;
    b.there = false;
    const auto goalTaken = [&](const Place& p) {
        for (const auto& o : w.society.beats)
            if (o.person != b.person && o.goal.kind == PlaceKind::Point && std::hypot(o.goal.x - p.x, o.goal.y - p.y) < 0.8)
                return true;
        return false;
    };
    const double u1 = r.uniform(), u2 = r.uniform();
    b.lasts = static_cast<SimTime>(20 + 40 * u1); // how long it takes once there
    double reach = 5, onRoad = 0;
    if (patrol) {
        b.chore = step % 5 == 4 && member == 0 ? Chore::Radio : Chore::Look;
        reach = 70, b.lasts = static_cast<SimTime>(6 + 16 * u1);
    } else if (key == "missing_person" || key == "lost_hiker" || key == "missing_child") {
        b.chore = step % 6 == 5 ? Chore::Radio : Chore::Search;
        reach = 90, b.lasts = static_cast<SimTime>(5 + 9 * u1);
    } else if (key == "traffic_collision" && (member == 1 || step % 4 == 1) && does(u, Capability::Patrol) &&
               std::none_of(w.society.beats.begin(), w.society.beats.end(), [&](const Beat& o) {
                   return o.chore == Chore::Direct && o.person != b.person && at(w.units, o.unit).incident == u.incident;
               })) {
        b.chore = Chore::Direct; // before the vehicle, where the drivers see it
        b.lasts = static_cast<SimTime>(120 + 120 * u1), onRoad = 1;
    } else if (member == 1 && step % 3) {
        b.chore = Chore::Look;
        reach = 9;
    } else {
        static constexpr Chore round[] = {Chore::Look, Chore::Examine, Chore::Record, Chore::Radio};
        b.chore = round[(step + member) % 4];
    }
    if (patrol && member == 0) // a word with people who stand in the street
        for (const auto& m : w.society.meetings)
            if (!m.over && m.since && m.since < w.now && std::hypot(m.place.x - v.place.x, m.place.y - v.place.y) < 80 &&
                u2 < 0.6) {
                Place me = m.place;
                me.x += 1.3 * std::cos(m.place.heading), me.y += 1.3 * std::sin(m.place.heading);
                me.heading = m.place.heading + 3.14159265358979;
                if (goalTaken(me)) break;
                b.chore = Chore::Chat, b.goal = me, b.lasts = static_cast<SimTime>(40 + 60 * u1);
                return;
            }
    // Along the pavement on the side where the vehicle stands.
    const Id node = nodeOf(centre);
    Id street = kNone;
    double least = 30;
    for (Id e : at(w.nodes, node).edges)
        if (at(w.edges, e).kind != RoadKind::Water)
            if (const double d = roadFoot(w, at(w.edges, e), centre.x, centre.y).away; d < least) least = d, street = e;
    const Place& here = at(w.people, b.person).body.at;
    if (street == kNone) { // the middle of a junction
        b.goal = here;
        return;
    }
    const Edge& e = at(w.edges, street);
    const RoadFoot f = roadFoot(w, e, centre.x, centre.y);
    const Strip c = onStrip(centre.x, centre.y, streetSpot(street, f.along, 0), f.along);
    const double side = c.right < 0 ? -1 : 1;
    const double kerb = e.points.empty() ? roadWidth(e.kind) / 2 : roadColumn(e, f.along, true, side < 0 ? 1 : 0);
    double along = f.along;
    if (onRoad > 0)
        along -= side * 9; // traffic on this side comes from behind
    else if (b.chore == Chore::Search || patrol)
        along += (member % 2 ? -1 : 1) * reach * (0.5 - 0.5 * std::cos(0.7 * step)) + 4 * (u2 - 0.5);
    else
        along += reach * (2 * u2 - 1);
    along = std::clamp(along, std::min(5.0, e.length / 2), std::max(e.length - 5, e.length / 2));
    double aside = onRoad > 0 ? -0.5 : kPavement + 0.5 * (member % 3);
    double across = side;
    if (key == "lost_hiker") { // across the open country, each on a line of their own
        if (b.chore == Chore::Search) aside += 45 + 40 * std::cos(0.9 * step + 1.7 * member);
        if (member % 4 > 1) across = -side;
    }
    RoadSpot p;
    for (int n = 0; n < 8; ++n) { // a little further where a colleague stands or goes already
        const double to = std::clamp(along + 0.9 * ((n + 1) / 2) * (n % 2 ? 1 : -1), 0.5, std::max(0.5, e.length - 0.5));
        p = streetSpot(street, to, across * (kerb + aside));
        b.goal = {PlaceKind::Point, node, p.x, p.y, 0};
        if (!goalTaken(b.goal)) break;
    }
    if (onRoad > 0)
        b.goal.heading = p.heading + (side > 0 ? 3.14159265358979 : 0);
    else if (b.chore == Chore::Examine || (b.chore == Chore::Look && !patrol))
        b.goal.heading = std::atan2(centre.y - p.y, centre.x - p.x);
    else
        b.goal.heading = p.heading + 6.28318530717959 * u2;
    giveRoom(b);
}

/// Nobody stands where somebody else already stands or is about to.
void Simulation::giveRoom(Beat& b) const {
    const double ux = -std::sin(b.goal.heading), uy = std::cos(b.goal.heading), x = b.goal.x, y = b.goal.y;
    for (int k = 1; k < 9; ++k) {
        const bool taken = std::any_of(w.society.beats.begin(), w.society.beats.end(), [&](const Beat& o) {
            return o.person != b.person && o.chore != Chore::Return && std::hypot(o.goal.x - b.goal.x, o.goal.y - b.goal.y) < 0.7;
        });
        if (!taken && clearOfCars(b.goal.x, b.goal.y)) return; // nor into a parked car
        const double aside = 0.8 * ((k + 1) / 2) * (k % 2 ? 1 : -1);
        b.goal.x = x + ux * aside, b.goal.y = y + uy * aside;
    }
}

void Simulation::beatStep(Id person) {
    auto& beats = w.society.beats;
    const auto found = std::find_if(beats.begin(), beats.end(), [&](const Beat& b) { return b.person == person; });
    if (found == beats.end() || found->next != w.now) return;
    Beat& b = *found;
    const Unit& u = at(w.units, b.unit);
    Person& p = at(w.people, person);
    Place& me = p.body.at;
    const bool back = b.chore == Chore::Return;
    if (inCare(person) || p.unit != b.unit || p.status != PersonStatus::Active || me.kind != PlaceKind::Point ||
        u.vehicle == kNone ||
        (!back && (u.mover != kNone || (u.status != UnitStatus::OnScene && u.status != UnitStatus::Patrolling)))) {
        beats.erase(found);
        return;
    }
    SimTime again = 1;
    if (b.in.building != kNone && b.in.from < 0) {
        const Id house = b.in.building;
        const double left = walkTo(me, b.goal, 2);
        if (left < 1.2 || w.now >= b.until) { // whoever finds no way to the door stays outside
            beats.erase(found);
            if (left < 3) enter(person, house);
            return;
        }
    } else if (b.in.building != kNone) {
        const Id house = b.in.building;
        if (!goOut(b.in, {&me})) me = doorstep(house, 0.9 * (person % 3 - 1));
    } else if (back) {
        if (w.now >= b.until || walkTo(me, b.goal, 2.4) < 0.3) {
            me = {PlaceKind::Vehicle, u.vehicle};
            throughDoor(4 * int64_t{person} + 2, u.vehicle, seatOf(u.vehicle, 4 * int64_t{person} + 2), false);
            beats.erase(found);
            return;
        }
    } else if (atDoor(b.unit) || facesSomebody(person) ||
               (engaged(b.unit) && (person == u.crew[0] || (u.crew.size() > 1 && person == u.crew[1])))) {
        again = 4; // with somebody; afterwards the work goes on from there
        b.there = true, b.goal = me, b.until = w.now;
        b.chore = Chore::Look;
    } else if (b.there) {
        if (w.now >= b.until)
            nextChore(b);
        else
            again = std::min<SimTime>(5, b.until - w.now);
    } else if (std::hypot(b.goal.x - me.x, b.goal.y - me.y) < 0.05) {
        b.there = true;
        b.until = w.now + b.lasts;
        me.heading = b.goal.heading;
        if (b.chore == Chore::Chat)
            for (const auto& m : w.society.meetings)
                if (!m.over && m.since && std::hypot(m.place.x - me.x, m.place.y - me.y) < 2) {
                    ++w.society.stats.chats;
                    for (Id c : {m.a, m.b}) at(w.civilians, c).trust = clamp01(at(w.civilians, c).trust + 0.03 * (p.skill - 0.3));
                }
    } else {
        const double left = std::hypot(b.goal.x - me.x, b.goal.y - me.y);
        const bool taken = !clearOfCars(b.goal.x, b.goal.y) && clearOfCars(me.x, me.y);
        if (b.chore != Chore::Carry && left < kBesideCar && (taken || w.now - b.until > kTriesToReach))
            b.goal.x = me.x, b.goal.y = me.y; // a vehicle or something else is in the way: from beside it, not round it for ever
        else if (walkTo(me, b.goal, 1.35), left < 1.5 && left - std::hypot(b.goal.x - me.x, b.goal.y - me.y) < 0.05)
            b.goal.x = me.x, b.goal.y = me.y; // somebody stands there: near enough
        me.id = b.goal.id;
        if (b.chore == Chore::Carry) carried(b);
    }
    b.next = w.now + again;
    schedule(b.next, EventType::BeatStep, person);
}

SimTime Simulation::walkBack(Id unit) {
    const std::vector<Id> all = at(w.units, unit).crew;
    for (Id p : all) // whoever is hurt stays where they lie, for the ambulance
        if (sizeOf(at(w.units, unit).crew) > 1 && inCare(p)) takenFromCrew(p);
    const Unit& u = at(w.units, unit);
    const Vehicle& v = at(w.vehicles, u.vehicle);
    double x, y, h;
    vehiclePosition(v, x, y, h);
    std::vector<std::pair<Id, Place>> out;
    double furthest = 0;
    SimTime slow = 0;
    for (Id p : u.crew) {
        const Place here = at(w.people, p).body.at;
        if (here.kind != PlaceKind::Point || (atBase(v) && !isAircraft(v.kind))) continue;
        const double away = std::hypot(here.x - x, here.y - y);
        if (away < 2 || away > 600) continue;
        if (!outside(here.x, here.y))
            slow = std::max<SimTime>(slow, 45); // still in a building
        else if (!inSight(here.x, here.y, x, y))
            slow = std::max(slow, static_cast<SimTime>(15 + 0.8 * away)); // has to go round it
        out.push_back({p, here});
        furthest = std::max(furthest, away);
    }
    board(u);
    if (out.empty()) return 0;
    const SimTime time = static_cast<SimTime>(furthest / 1.9) + 7 + slow; // and through the doors
    auto& beats = w.society.beats;
    for (const auto& [p, here] : out) {
        Indoors in;
        for (const auto& b : beats)
            if (b.person == p && b.in.from >= 0) in = b.in;
        if (const Id house = in.building == kNone ? houseAt(here.x, here.y) : kNone; house != kNone) {
            in.building = house, in.at = w.now;
            interior(house).toPlan(here.x, here.y, in.p, in.q);
            for (const auto& patient : w.society.patients)
                if (patient.unit == unit && patient.in.building == house) in.floor = in.from = patient.in.floor;
        }
        beats.erase(std::remove_if(beats.begin(), beats.end(), [&, who = p](const Beat& b) { return b.person == who; }),
                    beats.end());
        Beat b;
        b.person = p, b.unit = unit, b.chore = Chore::Return, b.in = in;
        const DoorPlace door = vehicleDoor(v.kind, seatOf(v.id, 4 * int64_t{p} + 2)); // their own
        b.goal = {PlaceKind::Point, nodeOf(v.place), x + door.x * std::cos(h) - door.y * std::sin(h),
                  y + door.x * std::sin(h) + door.y * std::cos(h), h};
        b.until = w.now + time - 3;
        b.next = w.now + 1;
        at(w.people, p).body.at = here;
        beats.push_back(b);
        schedule(b.next, EventType::BeatStep, p);
    }
    return time;
}

} // namespace metro
