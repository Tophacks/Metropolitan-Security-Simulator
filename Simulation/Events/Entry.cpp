// SPDX-License-Identifier: Apache-2.0
// Crews inside a building: they go from room to room until they find the person, what happens there happens in that room, and the
// person is led out the way they came in. Ways and rooms are those of the plan, see World/Interior.h.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "World/Interior.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kLook = 3, kLongestSearch = 15 * kMinute; ///< in one room; in all of them
constexpr int kRoomsOfFlat = 6;

/// The rooms in which the person may be: a whole house, or one flat of a block.
std::vector<int> dwelling(const Interior& plan, const Building& b, Id resident) {
    std::vector<int> rooms;
    const int floor = b.kind == BuildingKind::Apartment ? resident % plan.floors : -1;
    for (size_t i = 0; i < plan.rooms.size(); ++i) {
        const Room& r = plan.rooms[i];
        if (r.kind == RoomKind::Hall || r.kind == RoomKind::Stairs || (floor >= 0 && r.floor != floor)) continue;
        rooms.push_back(static_cast<int>(i));
    }
    if (floor >= 0 && sizeOf(rooms) > kRoomsOfFlat) {
        const auto first = (resident / plan.floors) % (sizeOf(rooms) - kRoomsOfFlat + 1);
        rooms = {rooms.begin() + first, rooms.begin() + first + kRoomsOfFlat};
    }
    return rooms;
}
} // namespace

Stay* Simulation::stayOf(int64_t who) {
    auto& all = w.society.stays;
    const auto i = std::lower_bound(all.begin(), all.end(), who, [](const Stay& a, int64_t k) { return a.who < k; });
    return i != all.end() && i->who == who ? &*i : nullptr;
}

/// Goes in at the main door; where they were in there before no longer counts.
void Simulation::enter(Id person, Id building) {
    auto& all = w.society.stays;
    all.erase(std::remove_if(all.begin(), all.end(), [&](const Stay& s) { return s.who == 4 * int64_t{person} + 2; }), all.end());
    at(w.people, person).body.at = {PlaceKind::Building, building};
    for (const Operation& op : w.society.operations)
        if (op.inside && op.building == building && op.contact == kNone && op.stage != OpStage::Over) followsIn(op, person);
}

/// Whoever has just come through the door goes after the rest of the crew, to the room where they look now.
void Simulation::followsIn(const Operation& op, Id person) {
    const auto& crew = at(w.units, op.entrant).crew;
    const auto mine = std::find(crew.begin(), crew.end(), person);
    const Stay* s = stayOf(4 * int64_t{person} + 2);
    if (mine == crew.end() || op.room == kNone || (s && s->building == op.building)) return;
    if (at(w.people, person).body.at.is(PlaceKind::Building, op.building))
        walkInside(4 * int64_t{person} + 2, op.building, op.room, static_cast<int>(mine - crew.begin()) + 1, w.now);
}

/// Sends somebody to a room, from where they are inside or from the main door.
void Simulation::walkInside(int64_t who, Id building, int room, int spot, SimTime from) {
    const Interior& plan = interior(building);
    Stay n;
    n.who = who, n.building = building, n.room = room, n.since = from;
    n.act = who % 4 == 2 ? 12 : 0; // searches, or waits
    const int spots = sizeOf(plan.rooms[static_cast<size_t>(room)].spots);
    n.spot = spots ? spot % spots : -1;
    n.p = plan.entry, n.q = 0.3;
    if (Stay* old = stayOf(who)) {
        if (old->building == building) {
            const IndoorSpot here = indoorAt(plan, *old, w.now);
            n.floor = here.floor, n.p = here.p, n.q = here.q;
        }
        *old = n;
        return;
    }
    auto& all = w.society.stays;
    all.insert(std::lower_bound(all.begin(), all.end(), who, [](const Stay& a, int64_t k) { return a.who < k; }), n);
}

/// The place in the world of somebody inside.
Place Simulation::placeInside(Id building, const IndoorSpot& at_) const {
    const Interior& plan = interior(building);
    Place p = doorstep(building);
    plan.toWorld(at_.p, at_.q, p.x, p.y);
    const double c = std::cos(at_.heading), s = std::sin(at_.heading);
    p.heading = std::atan2(c * plan.py + s * plan.qy, c * plan.px + s * plan.qx);
    return p;
}

/// The crew goes to the main door. The search begins when the first of them is through it.
void Simulation::goIn(Operation& op, Id unit) {
    op.entrant = unit;
    noteOn(op, "the crews go in");
    for (Id c : at(w.units, unit).crew)
        if (const Person& q = at(w.people, c); q.status == PersonStatus::Active && q.body.at.kind == PlaceKind::Point)
            walkIn(c, op.building);
}

bool Simulation::startsSearch(Operation& op) {
    const auto& crew = at(w.units, op.entrant).crew;
    if (std::none_of(crew.begin(), crew.end(),
                     [&](Id c) { return at(w.people, c).body.at.is(PlaceKind::Building, op.building); }))
        return std::any_of(w.society.beats.begin(), w.society.beats.end(),
                           [&](const Beat& b) { return b.unit == op.entrant && b.in.building == op.building && b.in.from < 0; });
    const Building& b = at(w.buildings, op.building);
    const Interior& plan = interior(op.building);
    const std::vector<int> rooms = dwelling(plan, b, op.suspect);
    Rng& r = w.society.rng;
    const Character& p = soul(op.suspect);
    op.inside = true, op.entered = w.now, op.reached = 0;
    op.hides = kNone, op.room = kNone;
    if (rooms.empty()) return true;
    // Who is frightened or angry looks for a corner; the others stay where people usually are.
    const bool hides = r.chance(0.25 + 0.5 * p.impulse);
    const Id any = r.between(0, sizeOf(rooms) - 1);
    op.hides = rooms[static_cast<size_t>(any)];
    if (!hides)
        for (int k : rooms)
            if (plan.rooms[static_cast<size_t>(k)].kind == RoomKind::Living) op.hides = k;
    walkInside(4 * int64_t{op.suspect} + 1, op.building, op.hides, 0, w.now - kHour); // is there already
    nextRoom(op);
    return true;
}

/// The nearest room that nobody has looked into. False when there is none left.
bool Simulation::nextRoom(Operation& op) {
    const Interior& plan = interior(op.building);
    const auto& crew = at(w.units, op.entrant).crew;
    int floor = 0;
    double p = plan.entry, q = 0;
    for (Id c : crew)
        if (const Stay* s = stayOf(4 * int64_t{c} + 2); s && s->building == op.building) {
            const IndoorSpot here = indoorAt(plan, *s, w.now);
            floor = here.floor, p = here.p, q = here.q;
            break;
        }
    double least = 1e9;
    op.room = kNone;
    for (int k : dwelling(plan, at(w.buildings, op.building), op.suspect)) {
        const Room& x = plan.rooms[static_cast<size_t>(k)];
        const double away = 20 * std::abs(x.floor - floor) + std::abs(x.doorP - p) + std::abs(x.doorQ - q);
        if (std::count(op.looked.begin(), op.looked.end(), k) || away >= least) continue;
        least = away, op.room = k;
    }
    if (op.room == kNone) return false;
    int n = 0;
    for (Id c : crew) // one after the other through the doors
        if (at(w.people, c).body.at.is(PlaceKind::Building, op.building))
            walkInside(4 * int64_t{c} + 2, op.building, op.room, n + 1, w.now + n), ++n;
    op.reached = 0;
    return n > 0;
}

/// Everybody of the crew walks out of the house again.
void Simulation::crewOut(Id unit, Id building) {
    int n = 0;
    for (Id c : at(w.units, unit).crew)
        if (at(w.people, c).body.at.is(PlaceKind::Building, building)) walkOut(c, building, 0, 2 * n++);
}

/// One second in the house, while nobody has been found.
void Simulation::entryStep(Operation& op, const std::vector<Id>& there) {
    Rng& r = w.society.rng;
    const Id id = op.id;
    const auto again = [&] { operationNext(at(w.society.operations, id), w.now + 1); };
    const Civilian& c = at(w.civilians, op.suspect);
    Id lead = kNone;
    const Unit& u = at(w.units, op.entrant);
    for (Id q : u.crew) followsIn(op, q);
    for (Id q : u.crew)
        if (lead == kNone && at(w.people, q).status == PersonStatus::Active &&
            at(w.people, q).body.at.is(PlaceKind::Building, op.building) && stayOf(4 * int64_t{q} + 2))
            lead = q;
    if (lead == kNone || !std::count(there.begin(), there.end(), op.entrant) || op.room == kNone)
        return operationEnds(op, OpResult::BrokenOff, "the crews come out again");
    if (w.now - op.entered > kLongestSearch) return operationEnds(op, OpResult::BrokenOff, "the search takes too long");
    if (c.inside != op.building || !atLarge(c)) return operationEnds(op, OpResult::NobodyThere, "the person is gone");
    const Interior& plan = interior(op.building);
    if (indoorAt(plan, *stayOf(4 * int64_t{lead} + 2), w.now).moving) return again();
    if (!op.reached) op.reached = w.now;
    if (w.now - op.reached < kLook) return again();

    const bool found = op.room == op.hides;
    const double u1 = r.uniform();
    const bool bolts = u1 < (found ? 0.2 : 0.08) * soul(op.suspect).impulse;
    if (!found && !bolts) {
        op.looked.push_back(op.room);
        if (!nextRoom(op)) return operationEnds(op, OpResult::NobodyThere, "nobody is found");
        return again();
    }
    const IndoorSpot who = indoorAt(plan, *stayOf(4 * int64_t{op.suspect} + 1), w.now);
    const Id contact = startContact(op.entrant, op.suspect, Purpose::Arrest, op.incident, kNone, op.file);
    Operation& o = at(w.society.operations, id);
    o.contact = contact;
    if (contact == kNone) return operationEnds(o, OpResult::BrokenOff, "nobody there can carry it out");
    auto& stays = w.society.stays;
    stays.erase(std::remove_if(stays.begin(), stays.end(), [&](const Stay& s) { return s.who == 4 * int64_t{o.suspect} + 1; }),
                stays.end());
    PoliceContact& k = at(w.society.contacts, contact);
    k.officer = lead;
    if (bolts) {
        noteOn(o, "the person gets out of the house");
        slipOut(o, k, there);
        return again();
    }
    noteOn(o, "the person is found inside");
    k.building = o.building, k.floor = who.floor;
    at(w.civilians, o.suspect).body.at = placeInside(o.building, who);
    int n = 0;
    const bool armed = k.shown = k.carries == Carries::Weapon && r.chance(k.nerve);
    for (Id x : u.crew) // the one who found them and a second, or everybody if there is a weapon
        if (const Stay* s = stayOf(4 * int64_t{x} + 2);
            s && (n < 2 || armed) && at(w.people, x).body.at.is(PlaceKind::Building, o.building) && (x == lead || n > 0)) {
            const Place here = placeInside(o.building, indoorAt(plan, *s, w.now));
            at(w.people, x).body.at = here, ++n;
        }
    moment(k, MomentKind::Call, lead, false);
    if (armed) noteOn(o, "the person has a weapon; the officers hold at the door of the room");
    again();
}

/// The first moment in the room.
void Simulation::foundInside(PoliceContact& k) {
    Rng& r = w.society.rng;
    const Civilian& c = at(w.civilians, k.civilian);
    const Unit& u = at(w.units, k.unit);
    const Id lead = k.officer;
    if (k.shown) { // they stop at the door of the room and talk
        k.stance = Stance::Holding;
        k.stage = ContactStage::Standoff, k.standoff = true, k.since = w.now;
        ++w.society.stats.standoffs;
        moment(k, MomentKind::Show, lead, true);
        perceive(k);
        for (auto& v : k.views) // it is in front of them
            v.armed = std::max(v.armed, 0.9), v.danger = std::max(v.danger, 0.5), v.seen = true, v.response = Response::Shelter,
            v.next = w.now + 2;
        return;
    }
    const Person& q = at(w.people, lead);
    const Officer* mind_ = minds() ? &officer(lead) : nullptr;
    const double tact = mind_ ? 0.5 * mind_->skill(Craft::DeEscalation) + 0.5 * mind_->skill(Craft::Communication) : 0.5;
    const Character& p = soul(k.civilian);
    k.resistance = clamp01(0.45 * p.impulse + 0.4 * p.anger + 0.25 * (1 - c.trust) + 0.2 - 0.5 * tact -
                           0.06 * std::min(4, sizeOf(u.crew)) + r.normal(0.02, 0.13) - 0.05 * q.rank);
    k.since = w.now;
    if (k.resistance > 0.3) {
        k.stage = ContactStage::Struggle, k.until = w.now + r.between(6, 20);
    } else {
        moment(k, MomentKind::GiveUp, lead, true);
        k.stage = ContactStage::Restrain, k.until = w.now + r.between(8, 16);
    }
}

/// Along the corridors to the main door. True while they are still inside.
bool Simulation::leadOut(PoliceContact& k) {
    const Interior& plan = interior(k.building);
    const int hall = plan.find(RoomKind::Hall, 0);
    Place &them = at(w.civilians, k.civilian).body.at, &me = at(w.people, k.officer).body.at;
    if (hall < 0) return leaveHouse(k), false;
    if (!k.wayAt) {
        for (Id x : at(w.units, k.unit).crew) // those who look through other rooms come after
            if (at(w.people, x).body.at.is(PlaceKind::Building, k.building)) walkOut(x, k.building, k.floor, 3);
        k.wayAt = w.now, k.wayFloor = k.floor;
        plan.toPlan(them.x, them.y, k.wayP, k.wayQ);
    }
    Stay way;
    way.building = k.building, way.floor = k.wayFloor, way.room = hall, way.p = k.wayP, way.q = k.wayQ, way.since = k.wayAt;
    way.spot = kFrontDoor;
    const IndoorSpot now = indoorAt(plan, way, w.now);
    if (!now.moving) return leaveHouse(k), false;
    k.floor = now.floor;
    them = placeInside(k.building, now);
    me = placeInside(k.building, indoorAt(plan, way, w.now - 1));
    SimTime behind = 1;
    for (Id x : at(w.units, k.unit).crew)
        if (Place& b = at(w.people, x).body.at; x != k.officer && b.kind == PlaceKind::Point && !walkingOut(x) && !inCare(x)) {
            const Place line = placeInside(k.building, indoorAt(plan, way, w.now - ++behind));
            if (std::hypot(line.x - b.x, line.y - b.y) > 2.5) // catches up
                strideInside(k.building, now.floor, b, line.x, line.y, 2.5);
            else
                b = line;
        }
    return true;
}

/// Whoever belongs to it leaves the house. Those who are not at the door yet walk there first; the injured wait for help.
void Simulation::leaveHouse(PoliceContact& k) {
    if (k.building == kNone) return;
    const Id building = k.building;
    const bool atHall = k.wayAt != 0;
    const Place door = doorstep(building);
    k.building = kNone;
    const bool lies = std::any_of(w.society.patients.rbegin(), w.society.patients.rend(), [&](const Patient& p) {
        return p.civilian == k.civilian && p.stage != CareStage::Over && p.in.building != kNone;
    });
    if (Body& b = at(w.civilians, k.civilian).body; b.at.kind == PlaceKind::Point && !lies) b.at = doorstep(building);
    int n = 0;
    std::vector<Id> crews{k.unit};
    crews.insert(crews.end(), k.helpers.begin(), k.helpers.end());
    for (Id u : at(w.incidents, k.incident).units) // and those who were on the way to the room
        if (!std::count(crews.begin(), crews.end(), u)) crews.push_back(u);
    for (Id u : crews)
        for (Id x : at(w.units, u).crew) {
            Place& here = at(w.people, x).body.at;
            const bool within =
                here.is(PlaceKind::Building, building) || (here.kind == PlaceKind::Point && houseAt(here.x, here.y) == building);
            if (inCare(x) || walkingOut(x) || !within) continue;
            if (atHall && u == k.unit && std::hypot(here.x - door.x, here.y - door.y) < 3.5)
                here = doorstep(building, n % 2 ? -0.9 : 0.9);
            else
                walkOut(x, building, k.floor, 2 * n);
            ++n;
        }
}

bool Simulation::walkingOut(Id person) const {
    return std::any_of(w.society.beats.begin(), w.society.beats.end(),
                       [&](const Beat& b) { return b.person == person && b.in.building != kNone && b.in.from >= 0; });
}

bool Simulation::comesOut(Id officer) {
    const Place here = at(w.people, officer).body.at;
    const Id unit = at(w.people, officer).unit;
    if (here.kind == PlaceKind::Building && unit != kNone && at(w.units, unit).vehicle != kNone &&
        at(w.vehicles, at(w.units, unit).vehicle).home != here.id)
        if (const Stay* s = stayOf(4 * int64_t{officer} + 2); s && s->building == here.id) walkOut(officer, here.id, 0, 0);
    return walkingOut(officer);
}

Id Simulation::houseAt(double x, double y) const {
    if (outside(x, y)) return kNone;
    for (const auto& b : w.buildings) {
        const double dx = x - b.x, dy = y - b.y, c = std::cos(b.heading), s = std::sin(b.heading);
        if (std::abs(dx * c + dy * s) < b.width / 2 && std::abs(dy * c - dx * s) < b.depth / 2) return b.id;
    }
    return kNone;
}

namespace {
int roomAround(const Interior& plan, int floor, double p, double q) {
    for (size_t i = 0; i < plan.rooms.size(); ++i)
        if (const Room& r = plan.rooms[i];
            r.floor == floor && p >= r.p0 - 0.05 && p <= r.p1 + 0.05 && q >= r.q0 - 0.05 && q <= r.q1 + 0.05)
            return static_cast<int>(i);
    return -1;
}
} // namespace

double Simulation::wallBehind(Id building, int floor, double x, double y, double way, double metres) const {
    const Interior& plan = interior(building);
    const auto room = [&](double u) { // -2: outside the house
        double p, q;
        plan.toPlan(x + u * std::cos(way), y + u * std::sin(way), p, q);
        return p < 0 || q < 0 || p > plan.length || q > plan.depth ? -2 : roomAround(plan, floor, p, q);
    };
    double end = std::max(1.5, metres);
    const int here = room(end);
    while (here != -2 && end < metres + 40 && room(end + 0.1) == here) end += 0.1;
    return end;
}

/// Through doors and along corridors of one floor. Returns the distance that is left, as the crow flies.
double Simulation::strideInside(Id building, int floor, Place& me, double x, double y, double metres) const {
    const Interior& plan = interior(building);
    double p, q, gp, gq;
    plan.toPlan(me.x, me.y, p, q), plan.toPlan(x, y, gp, gq);
    const int goal = roomAround(plan, floor, gp, gq);
    for (int turn = 0; turn < 6 && metres > 1e-3; ++turn) {
        const int mine = roomAround(plan, floor, p, q);
        double tp = gp, tq = gq;
        const double lane = goal >= 0 ? plan.rooms[static_cast<size_t>(goal)].aisle : gq;
        // Halls in the middle lead from one corridor to the next: straight on, and not back out of the door one came in by.
        const bool across = mine >= 0 && plan.rooms[static_cast<size_t>(mine)].kind == RoomKind::Hall &&
                            std::abs(p - plan.entry) < 0.3 && std::abs(q - lane) > 1.4;
        if (mine != goal && mine >= 0 && !across) { // out of this room first
            const Room& r = plan.rooms[static_cast<size_t>(mine)];
            tp = r.doorP, tq = r.doorQ;
            if (std::hypot(tp - p, tq - q) < 0.12) tq = r.aisle;
        } else if (mine != goal || goal < 0) { // in a corridor
            const double along = goal >= 0 ? plan.rooms[static_cast<size_t>(goal)].doorP : gp;
            if (std::abs(q - lane) > 1.4 && std::abs(p - plan.entry) > 0.2)
                tp = plan.entry, tq = q;
            else if (std::abs(q - lane) > 1.4)
                tp = p, tq = lane;
            else if (goal >= 0 && std::abs(p - along) > 0.12)
                tp = along, tq = lane;
            else if (goal >= 0)
                tp = along, tq = plan.rooms[static_cast<size_t>(goal)].doorQ;
        }
        const double dp = tp - p, dq = tq - q, left = std::hypot(dp, dq), step = std::min(left, metres);
        if (left < 1e-6) break;
        p += dp / left * step, q += dq / left * step, metres -= step;
        me.heading = std::atan2(dp * plan.py + dq * plan.qy, dp * plan.px + dq * plan.qx);
        if (tp == gp && tq == gq) break;
    }
    plan.toWorld(p, q, me.x, me.y);
    return std::hypot(gp - p, gq - q);
}

/// Along the corridors and down the stairs to the main door, the others a second behind. True while the first is inside.
bool Simulation::goOut(Indoors& in, std::initializer_list<Place*> line) const {
    const Interior& plan = interior(in.building);
    const int hall = plan.find(RoomKind::Hall, 0);
    if (hall < 0) return in.building = kNone, false;
    if (!in.at) {
        in.at = w.now, in.from = in.floor;
        in.p = plan.entry, in.q = 0.3;
    }
    Stay way;
    way.building = in.building, way.floor = in.from, way.room = hall, way.p = in.p, way.q = in.q, way.since = in.at;
    way.spot = kFrontDoor;
    const IndoorSpot now = indoorAt(plan, way, w.now);
    if (!now.moving) return in.building = kNone, false;
    in.floor = now.floor;
    SimTime behind = 0;
    for (Place* p : line) *p = placeInside(in.building, indoorAt(plan, way, w.now - behind++));
    return true;
}

/// To the main door and in. Who stands there already is inside at once.
void Simulation::walkIn(Id person, Id building) {
    Person& p = at(w.people, person);
    const Place door = doorstep(building);
    auto& beats = w.society.beats;
    beats.erase(std::remove_if(beats.begin(), beats.end(), [&](const Beat& b) { return b.person == person; }), beats.end());
    if (p.unit == kNone || std::hypot(p.body.at.x - door.x, p.body.at.y - door.y) < 3) {
        return enter(person, building);
    }
    Beat b;
    b.person = person, b.unit = p.unit, b.goal = door, b.chore = Chore::Look;
    b.in.building = building, b.in.from = -1;
    b.until = w.now + 5 * kMinute, b.next = w.now + 1;
    beats.push_back(b);
    schedule(b.next, EventType::BeatStep, person);
}

/// An officer goes back to the main door on foot. The work outside waits until then.
void Simulation::walkOut(Id person, Id building, int floor, SimTime wait) {
    Person& p = at(w.people, person);
    const Interior& plan = interior(building);
    Place& here = p.body.at;
    if (here.is(PlaceKind::Building, building)) {
        IndoorSpot spot;
        spot.p = plan.entry, spot.q = 0.6;
        if (const Stay* s = stayOf(4 * int64_t{person} + 2); s && s->building == building) spot = indoorAt(plan, *s, w.now);
        here = placeInside(building, spot), floor = spot.floor;
    }
    if (here.kind != PlaceKind::Point || p.unit == kNone) return;
    auto& beats = w.society.beats;
    beats.erase(std::remove_if(beats.begin(), beats.end(), [&](const Beat& b) { return b.person == person; }), beats.end());
    Beat b;
    b.person = person, b.unit = p.unit, b.goal = doorstep(building, 0.9 * (person % 3 - 1));
    b.chore = Chore::Look;
    b.in.building = building, b.in.floor = b.in.from = floor, b.in.at = w.now + wait;
    plan.toPlan(here.x, here.y, b.in.p, b.in.q);
    b.until = w.now + 6, b.next = w.now + 1;
    beats.push_back(b);
    schedule(b.next, EventType::BeatStep, person);
}

bool Simulation::seesPerson(const PoliceContact& k, double x, double y) const {
    const Place& them = at(w.civilians, k.civilian).body.at;
    if (k.building == kNone) {
        double a, b, h;
        bodyPosition(at(w.civilians, k.civilian).body, a, b, h);
        return inSight(x, y, a, b);
    }
    const Interior& plan = interior(k.building);
    double p, q, tp, tq;
    plan.toPlan(x, y, p, q), plan.toPlan(them.x, them.y, tp, tq);
    const int room = roomAround(plan, k.floor, tp, tq);
    if (room < 0 || roomAround(plan, k.floor, p, q) == room) return true;
    const Room& r = plan.rooms[static_cast<size_t>(room)];
    return std::hypot(p - r.doorP, q - r.doorQ) < 1.3;
}

/// What an officer does at a room with somebody dangerous in it: beside the door, the wall between them. True when they give it
/// up.
bool Simulation::indoorMoves(PoliceContact& k, Impression& v, size_t n, Id hurt) {
    const Interior& plan = interior(k.building);
    Place& me = at(w.people, v.officer).body.at;
    const Place& them = at(w.civilians, k.civilian).body.at;
    double tp, tq, x = me.x, y = me.y, pace = 1.8;
    plan.toPlan(them.x, them.y, tp, tq);
    const int inside = roomAround(plan, k.floor, tp, tq);
    v.covers = v.chosen = false;
    if (inside >= 0) {
        const Room& r = plan.rooms[static_cast<size_t>(inside)];
        const double side = n % 2 ? 1 : -1, row = static_cast<double>(n / 2);
        plan.toWorld(r.doorP + side * (0.75 + 0.8 * row), r.doorQ + (r.aisle > r.doorQ ? 0.55 : -0.55), x, y);
    }
    if (v.response == Response::Aid && hurt != kNone) {
        const Place& mate = at(w.people, hurt).body.at;
        x = mate.x + 0.7, y = mate.y, pace = 3;
    } else if (v.response == Response::Apprehend && v.officer == k.officer) {
        const double away = std::max(0.1, std::hypot(me.x - them.x, me.y - them.y));
        x = them.x + 1.1 * (me.x - them.x) / away, y = them.y + 1.1 * (me.y - them.y) / away;
    }
    const double left = strideInside(k.building, k.floor, me, x, y, pace);
    if (left < 1.2) me.heading = std::atan2(them.y - me.y, them.x - me.x);
    v.sheltered = left < 0.3 && v.response != Response::Apprehend && v.response != Response::Aid;
    return v.response == Response::Withdraw;
}

/// Crews that were called come to the room as well.
void Simulation::comeInside(PoliceContact& k) {
    const Place& them = at(w.civilians, k.civilian).body.at;
    const Interior& plan = interior(k.building);
    double p, q;
    plan.toPlan(them.x, them.y, p, q);
    const int room = roomAround(plan, k.floor, p, q);
    if (room < 0) return;
    for (Id u : at(w.incidents, k.incident).units) {
        const Unit& other = at(w.units, u);
        if (u == k.unit || other.status != UnitStatus::OnScene || engaged(u) || other.crew.empty() ||
            !at(w.agencies, other.agency).can[idx(Capability::Patrol)] ||
            provides(at(w.vehicles, other.vehicle).kind, Capability::Medical))
            continue;
        bool all = true;
        int n = 0;
        for (Id x : other.crew) {
            Person& o = at(w.people, x);
            Place& me = o.body.at;
            if (o.status != PersonStatus::Active) continue;
            if (me.is(PlaceKind::Building, k.building)) {
                const Stay* s = stayOf(4 * int64_t{x} + 2);
                const IndoorSpot spot = s ? indoorAt(plan, *s, w.now) : IndoorSpot{};
                if (s && (spot.moving && !(spot.floor == k.floor && std::hypot(spot.p - p, spot.q - q) < 5)))
                    all = false;
                else
                    me = placeInside(k.building, spot);
            } else if (me.kind == PlaceKind::Point && outside(me.x, me.y)) {
                all = false;
                auto& beats = w.society.beats;
                beats.erase(std::remove_if(beats.begin(), beats.end(), [&](const Beat& b) { return b.person == x; }),
                            beats.end());
                const Place door = doorstep(k.building, 0.8 * (n % 3 - 1));
                if (std::hypot(me.x - door.x, me.y - door.y) > 1) {
                    walkTo(me, door, 3);
                } else {
                    enter(x, k.building);
                    walkInside(4 * int64_t{x} + 2, k.building, room, n, w.now + n);
                }
            } else if (me.kind != PlaceKind::Point) {
                all = false;
            }
            ++n;
        }
        if (all && n) k.helpers.push_back(u), ++w.society.stats.joined;
    }
}

/// Somebody of an ambulance crew on the way to a patient in a room. True once they are there.
bool Simulation::reachInside(Patient& p, Id person, double side) {
    Place& me = at(w.people, person).body.at;
    const Place& them = p.officer != kNone ? at(w.people, p.officer).body.at : at(w.civilians, p.civilian).body.at;
    const Interior& plan = interior(p.in.building);
    if (me.is(PlaceKind::Building, p.in.building)) {
        const Stay* s = stayOf(4 * int64_t{person} + 2);
        const IndoorSpot spot = s ? indoorAt(plan, *s, w.now) : IndoorSpot{};
        if (s && spot.moving) return false;
        me = placeInside(p.in.building, spot);
    }
    if (outside(me.x, me.y)) {
        const Place door = doorstep(p.in.building, 0.8 * side);
        if (std::hypot(me.x - door.x, me.y - door.y) > 1) return walkTo(me, door, 1.9), false;
        double a, b;
        plan.toPlan(them.x, them.y, a, b);
        const int room = roomAround(plan, p.in.floor, a, b);
        auto& beats = w.society.beats;
        beats.erase(std::remove_if(beats.begin(), beats.end(), [&](const Beat& o) { return o.person == person; }), beats.end());
        enter(person, p.in.building);
        walkInside(4 * int64_t{person} + 2, p.in.building, room >= 0 ? room : plan.find(RoomKind::Hall, 0), side > 0 ? 0 : 1,
                   w.now + (side > 0 ? 0 : 1));
        return false;
    }
    const double left = strideInside(p.in.building, p.in.floor, me, them.x + 0.75 * side * std::cos(them.heading + 0.4),
                                     them.y + 0.75 * side * std::sin(them.heading + 0.4), 1.8);
    if (left < 0.4) me.heading = std::atan2(them.y - me.y, them.x - me.x);
    return left < 0.2;
}

/// Out of the nearest window. Whoever is after them and in the house follows that way; the others take the door.
void Simulation::throughBack(PoliceContact& k) {
    const Building& b = at(w.buildings, k.building);
    Place& them = at(w.civilians, k.civilian).body.at;
    if (them.kind != PlaceKind::Point)
        if (const Stay* s = stayOf(4 * int64_t{k.civilian} + 1); s && s->building == b.id)
            them = placeInside(b.id, indoorAt(interior(b.id), *s, w.now));
    if (them.kind != PlaceKind::Point) { // at the side away from the main door
        them = doorstep(b.id);
        them.x = b.x - 0.8 * (them.x - b.x), them.y = b.y - 0.8 * (them.y - b.y);
    }
    const double c = std::cos(b.heading), s = std::sin(b.heading), dx = them.x - b.x, dy = them.y - b.y;
    const double u = dx * c + dy * s, v = dy * c - dx * s;
    Place out = doorstep(b.id);
    double least = 1e9;
    for (int side = 0; side < 4; ++side) {
        const bool along = side < 2;
        const double sign = side % 2 ? 1 : -1;
        const double a = along ? sign * (b.width / 2 + 0.9) : u, d = along ? v : sign * (b.depth / 2 + 0.9);
        const double x = b.x + a * c - d * s, y = b.y + a * s + d * c, far = std::hypot(a - u, d - v);
        if (far >= least || !outside(x, y) || !clearOfCars(x, y)) continue;
        least = far, out.x = x, out.y = y, out.heading = std::atan2(y - them.y, x - them.x);
    }
    them = out;
    int n = 0;
    for (Id x : at(w.units, k.unit).crew) { // the first two climb out as well
        Place& me = at(w.people, x).body.at;
        const Stay* z = stayOf(4 * int64_t{x} + 2);
        if (me.is(PlaceKind::Building, b.id) && z && z->building == b.id)
            me = placeInside(b.id, indoorAt(interior(b.id), *z, w.now));
        if (n < 2 && !inCare(x) && me.kind == PlaceKind::Point && houseAt(me.x, me.y) == b.id &&
            std::hypot(me.x - out.x, me.y - out.y) < 5.5) {
            const double gap = 1.1 * (n ? -1 : 1);
            const Place side{PlaceKind::Point, b.node, out.x - gap * std::sin(out.heading), out.y + gap * std::cos(out.heading),
                             out.heading};
            me = outside(side.x, side.y) ? side : out;
            if (!outside(side.x, side.y))
                me.x += (n + 1) * 0.7 * std::cos(out.heading + 3), me.y += (n + 1) * 0.7 * std::sin(out.heading + 3);
            ++n;
        }
    }
    k.wayAt = 0;
    const Place gone = them;
    leaveHouse(k);
    them = gone;
}

/// Through the back or over the wall. Whoever stands nearest runs after them.
void Simulation::slipOut(const Operation& op, PoliceContact& k, const std::vector<Id>& there) {
    k.building = op.building;
    throughBack(k);
    const Place& them = at(w.civilians, k.civilian).body.at;
    k.ran = true;
    k.stage = ContactStage::Chase, k.since = w.now, k.until = w.now + 4 * kMinute;
    double least = 1e9;
    for (Id x : there)
        if (const Place& a = at(w.people, at(w.units, x).crew[0]).body.at; std::hypot(a.x - them.x, a.y - them.y) < least)
            least = std::hypot(a.x - them.x, a.y - them.y), k.unit = x, k.officer = at(w.units, x).crew[0];
}

} // namespace metro
