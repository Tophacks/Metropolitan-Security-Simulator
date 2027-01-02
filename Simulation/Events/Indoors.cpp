// SPDX-License-Identifier: Apache-2.0
// Who is in which room. The room follows from what somebody is really doing: the duty of the crew, the branch at a desk, the file
// that holds them, the bed they need. Nobody is put into a building to fill it, and nothing here changes what anybody does.
#include "Establishment/View.h"
#include "World/Identity.h"
#include "World/Interior.h"
#include "World/JsonView.h"
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace metro {

namespace {
enum Act { Wait, Listen, Brief, Equip, Record, Radio, Rest, Investigate, Study, Held, Lie, Guard, Search, Prepare, Arrive, Meet };
bool service(BuildingKind k) {
    switch (k) {
    case BuildingKind::PoliceStation:
    case BuildingKind::PoliceHeadquarters:
    case BuildingKind::OperationsCentre:
    case BuildingKind::IntelligenceHeadquarters:
    case BuildingKind::GovernmentBuilding:
    case BuildingKind::MarineFacility:
    case BuildingKind::FireStation:
    case BuildingKind::Prison:
    case BuildingKind::Hospital:
        return true;
    default:
        return false;
    }
}
bool home(BuildingKind k) { return k == BuildingKind::House || k == BuildingKind::Apartment; }
int roomFor(const Interior& plan, RoomKind kind, int choice) {
    for (const RoomKind k : {kind, RoomKind::Office, RoomKind::Reception, RoomKind::Staff, RoomKind::Living, RoomKind::Hall})
        if (const int r = plan.find(k, choice); r >= 0) return r;
    return 0;
}
} // namespace

const Interior& Simulation::interior(Id building) const {
    const auto found = plans_.find(building);
    return found != plans_.end() ? found->second : plans_.emplace(building, interiorOf(at(w.buildings, building))).first->second;
}

/// What a member of a service does inside. False when they have nothing to do in a room of their own.
bool Simulation::indoorWish(const Person& p, RoomKind& room, int& choice, int& act) const {
    const auto want = [&](RoomKind r, int a, int c) { room = r, act = a, choice = c; };
    choice = p.id;
    for (const auto& o : w.society.operations)
        if (o.stage == OpStage::Briefing && (o.commander == p.id || std::count(o.units.begin(), o.units.end(), p.unit)))
            return want(RoomKind::Briefing, o.commander == p.id ? Brief : Listen, 0), true;
    if (!p.onDuty) return want(RoomKind::Staff, Rest, 0), true;
    if (p.unit != kNone) {
        const Unit& u = at(w.units, p.unit);
        if (u.status == UnitStatus::Responding) return want(RoomKind::Garage, Prepare, u.id), true;
        switch (u.duty) {
        case Duty::Briefing:
            want(RoomKind::Briefing, Listen, 0);
            break;
        case Duty::Equipment:
            if (w.now - u.dutySince < 3 * kMinute)
                want(RoomKind::Equipment, Equip, 0);
            else
                want(RoomKind::Garage, Prepare, u.id);
            break;
        case Duty::Handover:
            want(RoomKind::Briefing, Meet, 0);
            break;
        case Duty::Reports:
            want(RoomKind::Office, Record, u.id);
            break;
        case Duty::Casework:
            want(RoomKind::Investigation, Investigate, u.id);
            break;
        case Duty::Break:
            want(RoomKind::Staff, Rest, 0);
            break;
        default:
            want(RoomKind::Office, Wait, u.id);
            break;
        }
        return true;
    }
    if (!p.equipped && p.branch == Branch::Patrol) return want(RoomKind::Equipment, Equip, 0), true;
    if (minds()) {
        const Activity a = officer(p.id).activity;
        if (a == Activity::Rest) return want(RoomKind::Staff, Rest, 0), true;
        if (a == Activity::Study) return want(RoomKind::Briefing, Study, 0), true;
        if (a == Activity::Peer) return want(RoomKind::Staff, Meet, 0), true;
    }
    if (holdsPost(p)) return want(RoomKind::Command, Record, p.id), true;
    switch (p.branch) {
    case Branch::Investigation:
        want(RoomKind::Investigation, Investigate, p.id);
        break;
    case Branch::Communications:
        want(RoomKind::Dispatch, Radio, 0);
        break;
    case Branch::Training:
        want(RoomKind::Briefing, Study, 0);
        break;
    default:
        want(RoomKind::Office, Record, p.id);
        break;
    }
    return true;
}

/// Once a minute. Whoever has something else to do walks there from where they are.
void Simulation::indoorStep() {
    Society& s = w.society;
    if (!s.enabled) return;
    s.indoors = w.now;
    std::vector<Stay> next;
    std::map<std::pair<Id, int>, std::set<int>> taken;
    std::vector<std::pair<size_t, bool>> seeking; ///< still without a place, and whether they lead a briefing
    const auto was = [&](int64_t who) -> const Stay* {
        const auto i = std::lower_bound(s.stays.begin(), s.stays.end(), who, [](const Stay& a, int64_t k) { return a.who < k; });
        return i != s.stays.end() && i->who == who ? &*i : nullptr;
    };
    const auto go = [&](int64_t who, Id building, int room, int act, bool fromCar) {
        const Interior& plan = interior(building);
        const Stay* old = was(who);
        Stay n;
        if (old && old->building == building) {
            n = *old;
            n.act = act;
            const bool same = plan.rooms[static_cast<size_t>(old->room)].kind == plan.rooms[static_cast<size_t>(room)].kind;
            if (old->room == room || (same && act != Search)) {
                taken[{building, old->room}].insert(old->spot);
                next.push_back(n);
                return;
            }
            const IndoorSpot here = indoorAt(plan, *old, w.now);
            n.floor = here.floor, n.p = here.p, n.q = here.q;
        } else {
            n.who = who, n.building = building, n.act = act;
            n.floor = 0, n.p = plan.entry, n.q = 0.3;
            if (const int g = fromCar ? plan.find(RoomKind::Garage, 0) : -1; g >= 0) {
                const Room& r = plan.rooms[static_cast<size_t>(g)];
                n.floor = r.floor, n.p = (r.p0 + r.p1) / 2, n.q = (r.q0 + r.q1) / 2;
            }
        }
        n.room = room, n.spot = -1, n.since = w.now;
        next.push_back(n);
        seeking.push_back({next.size() - 1, act == Brief});
    };
    // In the order of `who`: residents and officers share the numbers.
    std::vector<std::pair<int64_t, std::array<int, 4>>> all; // building, room, act, by car
    all.reserve(w.people.size());
    const auto put = [&](int64_t who, std::array<int, 4> x) { all.emplace_back(who, x); };
    for (const auto& c : s.custody)
        if (c.stage != CustodyStage::Over && c.building != kNone && at(w.civilians, c.civilian).state == CivilianState::Custody)
            put(4 * int64_t{c.civilian} + 1, {c.building, roomFor(interior(c.building), RoomKind::Custody, c.civilian), Held, 0});
    for (const auto& c : w.civilians)
        if (c.state == CivilianState::Hospital && c.body.at.kind == PlaceKind::Building)
            put(4 * int64_t{c.id} + 1, {c.body.at.id, roomFor(interior(c.body.at.id), RoomKind::Ward, c.id), Lie, 0});
    for (const auto& p : s.patients) // officers, too
        if (p.officer != kNone && p.stage == CareStage::Over && p.until > w.now)
            if (const Place& ward = at(w.people, p.officer).body.at; ward.kind == PlaceKind::Building)
                put(4 * int64_t{p.officer} + 2, {ward.id, roomFor(interior(ward.id), RoomKind::Ward, p.officer), Lie, 0});
    for (const auto& o : s.operations)
        if (operationInside(o.entrant) == &o) put(4 * int64_t{o.suspect} + 1, {o.building, o.hides, Wait, 0});
    for (const auto& p : w.people) {
        if (p.body.mover != kNone || p.body.at.kind != PlaceKind::Building || p.status != PersonStatus::Active) continue;
        const Id b = p.body.at.id;
        RoomKind kind = RoomKind::Office;
        int choice = 0, act = Wait;
        if (const Operation* op = p.unit == kNone ? nullptr : operationSearching(p.unit); op && op->building == b) {
            const Interior& plan = interior(b); // from room to room
            const auto turn = static_cast<size_t>((w.now - op->since) / (3 * kMinute) + p.id);
            std::vector<int> rooms;
            for (size_t i = 0; i < plan.rooms.size(); ++i)
                if (plan.rooms[i].floor < 2 && plan.rooms[i].kind != RoomKind::Hall && plan.rooms[i].kind != RoomKind::Stairs)
                    rooms.push_back(static_cast<int>(i));
            if (!rooms.empty()) put(4 * int64_t{p.id} + 2, {b, rooms[turn % rooms.size()], Search, 0});
            continue;
        }
        if (const Operation* op = p.unit == kNone ? nullptr : operationInside(p.unit); op && op->building == b) {
            put(4 * int64_t{p.id} + 2, {b, op->room, Search, 0});
            continue;
        }
        if (const Stay* old = was(4 * int64_t{p.id} + 2); old && p.unit != kNone && !service(at(w.buildings, b).kind)) {
            if (old->building == b) put(4 * int64_t{p.id} + 2, {b, old->room, old->act, 0}); // on the way to help somebody
            continue;
        }
        if (!service(at(w.buildings, b).kind) || !indoorWish(p, kind, choice, act)) continue;
        put(4 * int64_t{p.id} + 2, {b, roomFor(interior(b), kind, choice), act, p.unit != kNone});
    }
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (size_t i = 0; i < all.size(); ++i) { // the last word counts
        if (i + 1 < all.size() && all[i + 1].first == all[i].first) continue;
        const auto& [who, x] = all[i];
        go(who, x[0], x[1], x[2], x[3] != 0);
    }
    for (const auto& [i, leads] : seeking) {
        Stay& n = next[i];
        const auto& rooms = interior(n.building).rooms;
        const auto full = [&](int room) {
            return taken[{n.building, room}].size() >= rooms[static_cast<size_t>(room)].spots.size();
        };
        for (int k = 0; full(n.room) && !leads && k < sizeOf(rooms); ++k) // the next one of its kind
            if (rooms[static_cast<size_t>(k)].kind == rooms[static_cast<size_t>(n.room)].kind && !full(k)) n.room = k;
        const int spots = static_cast<int>(interior(n.building).rooms[static_cast<size_t>(n.room)].spots.size());
        auto& used = taken[{n.building, n.room}];
        if (!spots) continue;
        n.spot = leads ? spots - 1 : static_cast<int>(n.who % spots);
        for (int k = 0; k < spots && !leads && used.count(n.spot); ++k) n.spot = (n.spot + 1) % spots;
        used.insert(n.spot);
    }
    s.stays = std::move(next);
    schedule(w.now + kMinute, EventType::IndoorStep);
}

/// The entry in which a crew looks for somebody at the moment.
const Operation* Simulation::operationInside(Id unit) const {
    if (unit == kNone) return nullptr;
    for (const auto& o : w.society.operations)
        if (o.entrant == unit && o.inside && o.stage == OpStage::Encounter && o.contact == kNone && o.room != kNone) return &o;
    return nullptr;
}

const Operation* Simulation::operationSearching(Id unit) const {
    const Id incident = at(w.units, unit).incident;
    if (incident == kNone) return nullptr;
    for (const auto& o : w.society.operations)
        if (o.incident == incident && o.stage == OpStage::Searching) return &o;
    return nullptr;
}

/// What a camera inside shows. Homes stay private: their rooms can be seen, the people in them only while the police are there.
std::string interiorJson(const Simulation& sim, Id building, bool whole) {
    const World& w = sim.w;
    const Building& b = at(w.buildings, building);
    const Interior& plan = sim.interior(building);
    struct Seen {
        int64_t who;
        IndoorSpot spot;
        const char* act;
        const char* pose;
    };
    std::vector<Seen> people;
    std::set<int64_t> known;
    bool police = false;
    const auto poseOf = [&](const Stay& s) {
        const auto& spots = plan.rooms[static_cast<size_t>(s.room)].spots;
        return s.spot < 0 || spots.empty() ? "stand" : spots[static_cast<size_t>(s.spot)].pose;
    };
    for (const auto& s : w.society.stays) {
        if (s.building != building) continue;
        // Those who left within the last minute are outside already.
        const bool officer = s.who % 4 == 2;
        const Id id = static_cast<Id>(s.who / 4);
        const Body& body = officer ? at(w.people, id).body : at(w.civilians, id).body;
        if (officer && (body.mover != kNone || body.at.kind != PlaceKind::Building || body.at.id != building)) continue;
        known.insert(s.who);
        police |= officer;
        const bool sweeps = officer && s.act == Search && home(b.kind); // from room to room, nobody sits down
        people.push_back(
            {s.who, indoorAt(plan, s, w.now), sweeps ? "sweep" : kIndoorActNames[s.act], sweeps ? "stand" : poseOf(s)});
    }
    // An encounter in one of the rooms.
    std::vector<const Moment*> lately;
    const auto busy = doings(w);
    const auto show = [&](int64_t who, const Place& there, int floor, const char* act, bool moving) {
        if (there.kind != PlaceKind::Point || !known.insert(who).second) return;
        IndoorSpot spot;
        spot.floor = floor;
        plan.toPlan(there.x, there.y, spot.p, spot.q);
        const double c = std::cos(there.heading), v = std::sin(there.heading);
        spot.heading = std::atan2(c * plan.qx + v * plan.qy, c * plan.px + v * plan.py);
        spot.moving = moving;
        people.push_back({who, spot, act, "stand"});
    };
    const auto does = [&](int64_t who, const char* otherwise) {
        const auto i = busy.find(who);
        return i == busy.end() ? otherwise : i->second;
    };
    if (const Engagement* e = sim.engagementNow(); e && e->building == building)
        for (const auto& f : e->battle.fighters) {
            if (f.at.building != building || (!f.able() && f.activity != combat::Activity::Surrendered)) continue;
            if (!e->fighting && f.activity != combat::Activity::Surrendered) continue;
            const Id id = static_cast<Id>(f.key / 4);
            show(f.key, f.key % 4 == 2 ? at(w.people, id).body.at : at(w.civilians, id).body.at, f.at.floor, does(f.key, "stand"),
                 f.activity == combat::Activity::Walking || f.activity == combat::Activity::Running ||
                     f.activity == combat::Activity::FallingBack);
            police |= f.key % 4 == 2;
        }
    for (const auto& p : w.society.patients) {
        if (p.in.building != building || p.stage == CareStage::Over) continue;
        const bool carried = p.stage == CareStage::Loading;
        const int64_t who = p.officer != kNone ? 4 * int64_t{p.officer} + 2 : 4 * int64_t{p.civilian} + 1;
        show(who, p.officer != kNone ? at(w.people, p.officer).body.at : at(w.civilians, p.civilian).body.at, p.in.floor,
             does(who, "lie"), carried);
        if (p.unit != kNone)
            for (Id c : at(w.units, p.unit).crew)
                if (const Place& a = at(w.people, c).body.at; a.kind == PlaceKind::Point && sim.houseAt(a.x, a.y) == building)
                    show(4 * int64_t{c} + 2, a, p.in.floor, does(4 * int64_t{c} + 2, carried ? "carry" : "treat"), carried);
        police = true;
    }
    for (const auto& b_ : w.society.beats)
        if (b_.in.building == building && b_.in.from >= 0)
            show(4 * int64_t{b_.person} + 2, at(w.people, b_.person).body.at, b_.in.floor, "guard", true), police = true;
    for (const auto& k : w.society.contacts) {
        if (k.building != building || k.stage == ContactStage::Over) continue;
        const bool fight = k.stage == ContactStage::Struggle, led = k.stage == ContactStage::Escort;
        const bool armed = k.stage == ContactStage::Standoff || k.stage == ContactStage::Aid;
        const int64_t they = 4 * int64_t{k.civilian} + 1;
        show(they, at(w.civilians, k.civilian).body.at, k.floor, fight ? "struggle" : armed ? does(they, "stand") : "held", led);
        for (Id x : at(w.units, k.unit).crew)
            show(4 * int64_t{x} + 2, at(w.people, x).body.at, k.floor,
                 armed                               ? does(4 * int64_t{x} + 2, "guard")
                 : x != k.officer                    ? "guard"
                 : fight                             ? "struggle"
                 : k.stage == ContactStage::Restrain ? "handcuff"
                                                     : "escort",
                 led);
        for (const auto& v : k.views)
            if (const Place& a = at(w.people, v.officer).body.at; a.kind == PlaceKind::Point && sim.houseAt(a.x, a.y) == building)
                show(4 * int64_t{v.officer} + 2, a, k.floor, does(4 * int64_t{v.officer} + 2, "guard"), false);
        police = true;
        for (auto m = w.society.moments.rbegin(); m != w.society.moments.rend() && w.now - m->t < 60; ++m)
            if (m->contact == k.id) lately.insert(lately.begin(), &*m);
    }
    const bool closed = home(b.kind) && !police;
    if (!closed)
        for (const auto& c : w.civilians) {
            if (c.inside != building || c.mover != kNone || c.state == CivilianState::Deceased ||
                known.count(4 * int64_t{c.id} + 1))
                continue;
            // They change places now and then. Nothing depends on it, so it is worked out only for whoever looks.
            constexpr SimTime kWhile = 15 * kMinute;
            const SimTime own = w.now + c.id * 97, turn = own / kWhile;
            const bool works = c.state == CivilianState::Working;
            const int hour = static_cast<int>(w.now % kDay / kHour);
            const auto choose = [&](SimTime k, int& room, int& spot) {
                const uint64_t h =
                    (static_cast<uint64_t>(k) * 0x9e3779b97f4a7c15ull) ^ (static_cast<uint64_t>(c.id) * 0xbf58476d1ce4e5b9ull);
                const uint64_t mix = (h ^ (h >> 29)) * 0x94d049bb133111ebull;
                const int pick = static_cast<int>((mix >> 33) & 0xffff);
                RoomKind kind = RoomKind::Reception;
                if (home(b.kind))
                    kind = hour < 7 || hour > 22 ? RoomKind::Bedroom : pick % 3 ? RoomKind::Living : RoomKind::Kitchen;
                else if (b.kind == BuildingKind::Shop)
                    kind = works && pick % 4 == 0 ? RoomKind::Store : RoomKind::Sales;
                else if (b.kind == BuildingKind::School)
                    kind = pick % 6 ? RoomKind::Classroom : RoomKind::Staff;
                else if (b.kind == BuildingKind::Factory || b.kind == BuildingKind::MaintenanceDepot)
                    kind = pick % 6 ? RoomKind::Workshop : RoomKind::Staff;
                else if (b.kind == BuildingKind::Warehouse)
                    kind = RoomKind::Store;
                else if (works)
                    kind = pick % 6 ? RoomKind::Office : RoomKind::Staff;
                room = roomFor(plan, kind, home(b.kind) || !works ? c.id : c.id + pick % 2);
                const auto& spots = plan.rooms[static_cast<size_t>(room)].spots;
                spot = spots.empty()
                           ? -1
                           : static_cast<int>((static_cast<size_t>(c.id) * 7 + static_cast<size_t>(pick)) % spots.size());
            };
            Stay before, s;
            choose(turn - 1, before.room, before.spot);
            choose(turn, s.room, s.spot);
            const IndoorSpot from = indoorAt(plan, before, before.since + kDay);
            s.floor = from.floor, s.p = from.p, s.q = from.q;
            s.since = turn * kWhile - c.id * 97;
            people.push_back({4 * int64_t{c.id} + 1, indoorAt(plan, s, w.now), "wait", poseOf(s)});
        }

    std::string out;
    {
        Obj j(out);
        j.integer("now", w.now);
        j.integer("building", building);
        if (whole) {
            j.str("name", b.name);
            j.str("kind", nameOf(kBuildingKindNames, b.kind));
            j.integer("floors", plan.floors);
            j.num("height", kFloorHeight, 2);
            j.num("length", plan.length, 2);
            j.num("depth", plan.depth, 2);
            j.num("x", plan.x, 3);
            j.num("y", plan.y, 3);
            j.num("z", plan.z, 3);
            j.num("px", plan.px, 5);
            j.num("py", plan.py, 5);
            j.num("qx", plan.qx, 5);
            j.num("qy", plan.qy, 5);
            j.num("entry", plan.entry, 2);
            j.num("aisle_width", kAisleWidth, 2);
            list(j.key("aisles"), plan.aisles, [&](double q) { appendNumber(out, std::round(q * 100) / 100); });
            if (closed) j.integer("private", 1);
            list(j.key("rooms"), plan.rooms, [&](const Room& r) {
                Obj o(out);
                o.str("kind", nameOf(kRoomKindNames, r.kind));
                o.integer("floor", r.floor);
                o.num("p0", r.p0, 2);
                o.num("q0", r.q0, 2);
                o.num("p1", r.p1, 2);
                o.num("q1", r.q1, 2);
                o.num("door_p", r.doorP, 2);
                o.num("door_q", r.doorQ, 2);
                std::vector<const Seat*> things;
                for (const auto& s : r.spots)
                    if (*s.item) things.push_back(&s);
                list(o.key("items"), things, [&](const Seat* s) {
                    Obj i(out);
                    i.str("kind", s->item);
                    i.num("p", s->ip, 2);
                    i.num("q", s->iq, 2);
                    i.num("h", s->heading, 3);
                    i.num("w", s->iw, 2);
                    i.num("d", s->id, 2);
                });
            });
        }
        list(j.key("moments"), lately, [&](const Moment* m) {
            Obj o(out);
            o.integer("t", m->t);
            o.integer("contact", m->contact);
            o.str("kind", kMomentNames[idx(m->kind)]);
            o.integer("who", m->who);
            o.integer("target", m->target);
            double p, q;
            plan.toPlan(m->x, m->y, p, q);
            o.num("x", p, 2), o.num("y", q, 2);
            plan.toPlan(m->tx, m->ty, p, q);
            o.num("tx", p, 2), o.num("ty", q, 2);
            o.flag("effect", m->effect);
            if (!m->tool.empty()) o.str("tool", m->tool);
        });
        list(j.key("people"), people, [&](const Seen& s) {
            const bool officer = s.who % 4 == 2;
            const Id id = static_cast<Id>(s.who / 4);
            const Body& body = officer ? at(w.people, id).body : at(w.civilians, id).body;
            const Identity look = identityOf(body.look);
            Obj o(out);
            o.integer("key", s.who);
            o.integer("floor", s.spot.floor);
            o.num("p", s.spot.p, 2);
            o.num("q", s.spot.q, 2);
            o.num("h", s.spot.heading, 3);
            if (s.spot.moving) o.integer("moving", 1);
            if (s.spot.climb != 0) o.num("climb", s.spot.climb, 2);
            o.str("act", s.act);
            o.str("pose", s.spot.moving ? "stand" : s.pose);
            o.integer("build", look.build);
            o.integer("clothes", look.clothes);
            if (body.health < 1) o.num("health", body.health, 2);
            est::writeDrawn(sim, s.who, o);
            if (!officer)
                for (const auto& k : w.society.contacts)
                    if (k.civilian == id && k.building == building && k.shown && k.stage != ContactStage::Over)
                        o.str("holds", k.carries != Carries::Weapon ? "phone" : k.distant ? "sidearm" : "bar");
            if (!officer) return;
            const Person& p = at(w.people, id);
            o.integer("id", id);
            o.str("name", p.name);
            o.integer("agency", p.agency);
            if (p.equipped || p.onDuty) o.str("uniform", est::uniformOf(sim, p.id));
            if (p.unit != kNone) o.integer("unit", p.unit);
        });
    }
    return out;
}

} // namespace metro
