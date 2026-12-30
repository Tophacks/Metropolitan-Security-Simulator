// SPDX-License-Identifier: Apache-2.0
// Crews inside a building: they go from room to room until they find the person, what happens there happens in that room, and the
// person is led out the way they came in. Ways and rooms are those of the plan, see World/Interior.h.
#include "Establishment/Establishment.h"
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

void Simulation::goIn(Operation& op, Id unit) {
    const Building& b = at(w.buildings, op.building);
    const Interior& plan = interior(op.building);
    const std::vector<int> rooms = dwelling(plan, b, op.suspect);
    Rng& r = w.society.rng;
    const Character& p = soul(op.suspect);
    op.inside = true, op.entrant = unit, op.entered = w.now, op.reached = 0;
    op.hides = kNone, op.room = kNone;
    noteOn(op, "the crews go in");
    if (rooms.empty()) return;
    // Who is frightened or angry looks for a corner; the others stay where people usually are.
    const bool hides = r.chance(0.25 + 0.5 * p.impulse);
    const Id any = r.between(0, sizeOf(rooms) - 1);
    op.hides = rooms[static_cast<size_t>(any)];
    if (!hides)
        for (int k : rooms)
            if (plan.rooms[static_cast<size_t>(k)].kind == RoomKind::Living) op.hides = k;
    walkInside(4 * int64_t{op.suspect} + 1, op.building, op.hides, 0, w.now - kHour); // is there already
    for (Id c : at(w.units, unit).crew)
        if (Person& q = at(w.people, c); q.status == PersonStatus::Active && q.body.at.kind == PlaceKind::Point)
            q.body.at = {PlaceKind::Building, op.building};
    nextRoom(op);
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

/// Everybody of the crew stands in front of the house again.
void Simulation::crewOut(Id unit, Id building) {
    int n = 0;
    for (Id c : at(w.units, unit).crew)
        if (Place& here = at(w.people, c).body.at; here.is(PlaceKind::Building, building))
            here = doorstep(building, 0.9 * (n++ - 1));
}

/// One second in the house, while nobody has been found.
void Simulation::entryStep(Operation& op, const std::vector<Id>& there) {
    Rng& r = w.society.rng;
    const Id id = op.id;
    const auto again = [&] { schedule(w.now + 1, EventType::OperationStep, id); };
    const Civilian& c = at(w.civilians, op.suspect);
    Id lead = kNone;
    const Unit& u = at(w.units, op.entrant);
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
        slipOut(o, k, there, r.uniform());
        return again();
    }
    if (k.carries == Carries::Weapon && r.chance(k.nerve)) { // no room is worth it: outside there is cover and time
        noteOn(o, "the person has a weapon, and the crews go back outside");
        k.shown = true, k.stance = Stance::Holding;
        crewOut(o.entrant, o.building);
        return again();
    }
    noteOn(o, "the person is found inside");
    const Person& q = at(w.people, lead);
    const Officer* mind_ = minds() ? &officer(lead) : nullptr;
    const double tact = mind_ ? 0.5 * mind_->skill(Craft::DeEscalation) + 0.5 * mind_->skill(Craft::Communication) : 0.5;
    k.building = o.building, k.floor = who.floor;
    at(w.civilians, o.suspect).body.at = placeInside(o.building, who);
    int n = 0;
    for (Id x : u.crew) // the one who found them, and a second
        if (const Stay* s = stayOf(4 * int64_t{x} + 2);
            s && n < 2 && at(w.people, x).body.at.is(PlaceKind::Building, o.building) && (x == lead || n > 0)) {
            const Place here = placeInside(o.building, indoorAt(plan, *s, w.now));
            at(w.people, x).body.at = here, ++n;
        }
    moment(k, MomentKind::Call, lead, false);
    const Character& p = soul(o.suspect);
    k.resistance = clamp01(0.45 * p.impulse + 0.4 * p.anger + 0.25 * (1 - c.trust) + 0.2 - 0.5 * tact -
                           0.06 * std::min(4, sizeOf(u.crew)) + r.normal(0.02, 0.13) - 0.05 * q.rank);
    k.since = w.now;
    if (k.resistance > 0.3) {
        k.stage = ContactStage::Struggle, k.until = w.now + r.between(6, 20);
    } else {
        moment(k, MomentKind::GiveUp, lead, true);
        k.stage = ContactStage::Restrain, k.until = w.now + r.between(8, 16);
    }
    again();
}

/// Along the corridors to the main door. True while they are still inside.
bool Simulation::leadOut(PoliceContact& k) {
    const Interior& plan = interior(k.building);
    const int hall = plan.find(RoomKind::Hall, 0);
    Place &them = at(w.civilians, k.civilian).body.at, &me = at(w.people, k.officer).body.at;
    if (hall < 0) return leaveHouse(k), false;
    if (!k.wayAt) {
        k.wayAt = w.now, k.wayFloor = k.floor;
        plan.toPlan(them.x, them.y, k.wayP, k.wayQ);
    }
    Stay way;
    way.building = k.building, way.floor = k.wayFloor, way.room = hall, way.p = k.wayP, way.q = k.wayQ, way.since = k.wayAt;
    const IndoorSpot now = indoorAt(plan, way, w.now);
    if (!now.moving) return leaveHouse(k), false;
    k.floor = now.floor;
    them = placeInside(k.building, now);
    me = placeInside(k.building, indoorAt(plan, way, w.now - 1));
    for (Id x : at(w.units, k.unit).crew)
        if (Place& b = at(w.people, x).body.at; x != k.officer && b.kind == PlaceKind::Point)
            b = placeInside(k.building, indoorAt(plan, way, w.now - 2));
    return true;
}

/// Whoever belongs to it is outside from now on.
void Simulation::leaveHouse(PoliceContact& k) {
    if (k.building == kNone) return;
    const Id building = k.building;
    k.building = kNone;
    if (Body& b = at(w.civilians, k.civilian).body; b.at.kind == PlaceKind::Point) b.at = doorstep(building);
    int n = 0;
    for (Id x : at(w.units, k.unit).crew) {
        Place& here = at(w.people, x).body.at;
        if (here.kind == PlaceKind::Point || here.is(PlaceKind::Building, building))
            here = doorstep(building, n++ % 2 ? -0.9 : 0.9);
    }
}

/// Through the back or over the wall. Whoever stands nearest runs after them.
void Simulation::slipOut(const Operation& op, PoliceContact& k, const std::vector<Id>& there, double luck) {
    if (op.entrant != kNone) crewOut(op.entrant, op.building);
    const Building& b = at(w.buildings, op.building);
    Place& them = at(w.civilians, k.civilian).body.at;
    const double side = luck < 0.5 ? 1 : -1;
    them.x = b.x + side * (b.width / 2 + 1) * std::cos(b.heading) + (b.depth / 2 + 1) * std::sin(b.heading);
    them.y = b.y + side * (b.width / 2 + 1) * std::sin(b.heading) - (b.depth / 2 + 1) * std::cos(b.heading);
    k.ran = true;
    k.stage = ContactStage::Chase, k.since = w.now, k.until = w.now + 4 * kMinute;
    double least = 1e9;
    for (Id x : there)
        if (const Place& a = at(w.people, at(w.units, x).crew[0]).body.at; std::hypot(a.x - them.x, a.y - them.y) < least)
            least = std::hypot(a.x - them.x, a.y - them.y), k.unit = x, k.officer = at(w.units, x).crew[0];
}

} // namespace metro
