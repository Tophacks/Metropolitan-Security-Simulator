// SPDX-License-Identifier: Apache-2.0
// Which persons and vehicles can be seen around a point, and where exactly. Every row is a simulated individual under its
// permanent number, so whoever comes back to a place finds the same ones there.
#include "Events/Forces.h"
#include "Establishment/View.h"
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/JsonView.h"
#include "World/View.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace metro {

namespace {
constexpr double kWash = 250000; ///< metres after which a private car is washed
/// Nearest first; the number of the entity decides between equals.
void cut(std::vector<EntityView>& list, double x, double y, int most) {
    const auto away = [&](const EntityView& e) { return std::hypot(e.x - x, e.y - y); };
    std::sort(list.begin(), list.end(), [&](const EntityView& a, const EntityView& b) {
        const double u = away(a), v = away(b);
        return u != v ? u < v : a.key < b.key;
    });
    if (sizeOf(list) > most) list.resize(static_cast<size_t>(most));
}

constexpr double kElbows = 0.62; ///< metres between the middles of two people who pass or walk side by side
constexpr double kGiveWay = 1.6; ///< how far ahead of somebody else people begin to move over
constexpr double kMostAside = 0.9;

/// People on their way follow one of five tracks along the pavement, all at the same pace. Those who would walk in one another
/// or through a parked car move over. It depends on nothing but where everybody is at this moment, so every viewer sees the same.
void makeRoom(const Simulation& sim, std::vector<EntityView>& people) {
    const auto square = [](double x, double y) {
        return std::pair{static_cast<int>(std::floor(x / kGiveWay)), static_cast<int>(std::floor(y / kGiveWay))};
    };
    std::map<std::pair<int, int>, std::vector<size_t>> squares;
    for (size_t i = 0; i < people.size(); ++i) squares[square(people[i].x, people[i].y)].push_back(i);
    std::vector<std::pair<size_t, Point2>> moved;
    const auto ease = [](double f) { return f = clamp01(f), f * f * (3 - 2 * f); };
    std::vector<Simulation::StandingCar> cars;
    for (size_t i = 0; i < people.size(); ++i) {
        const EntityView& me = people[i];
        if (!me.moving) continue;
        const double c = std::cos(me.heading), s = std::sin(me.heading);
        double aside = 0;
        const auto [a, b] = square(me.x, me.y);
        for (int p = a - 1; p <= a + 1; ++p)
            for (int q = b - 1; q <= b + 1; ++q) {
                const auto found = squares.find({p, q});
                if (found == squares.end()) continue;
                for (const size_t j : found->second) {
                    const EntityView& o = people[j];
                    if (j == i || std::abs(o.z - me.z) > 1.5) continue;
                    const double dx = me.x - o.x, dy = me.y - o.y, side = dy * c - dx * s, ahead = std::abs(dx * c + dy * s);
                    if (ahead >= kGiveWay || std::abs(side) >= kElbows) continue;
                    // Side by side on the same spot: their numbers decide who goes left, seen from the one and from the other.
                    const bool against = o.moving && std::cos(o.heading - me.heading) < 0;
                    const double way = std::abs(side) > 0.02 ? (side > 0 ? 1 : -1) : against ? -1 : me.key < o.key ? 1 : -1;
                    aside += way * (kElbows - std::abs(side)) * (o.moving ? 0.5 : 1) * ease(1.5 * (1 - ahead / kGiveWay));
                }
            }
        cars.clear();
        sim.carsAround(me.x, me.y, kGiveWay, cars);
        for (const auto& v : cars) {
            const double dx = me.x - v.x, dy = me.y - v.y, u = dx * v.c + dy * v.s, side = dy * v.c - dx * v.s;
            if (std::abs(v.c * c + v.s * s) < 0.7 || std::abs(side) >= 1.35) continue; // across it: only around an end
            const double out = (side > 0 ? 1 : -1) * (1.35 - std::abs(side)) * ease(1 + (v.half - std::abs(u)) / kGiveWay);
            aside += v.c * c + v.s * s > 0 ? out : -out;
        }
        if (std::abs(aside) < 0.005) continue;
        aside = std::clamp(aside, -kMostAside, kMostAside);
        const Point2 to{me.x - aside * s, me.y + aside * c};
        if (sim.outside(to.x, to.y) || !sim.outside(me.x, me.y)) moved.push_back({i, to});
    }
    for (const auto& [i, to] : moved) people[i].x = to.x, people[i].y = to.y;
}

} // namespace

std::map<int64_t, const char*> doings(const World& w) {
    std::map<int64_t, const char*> out;
    const Society& s = w.society;
    if (!s.enabled) return out;
    const auto resident = [&](Id id, const char* what) { out[4 * int64_t{id} + 1] = what; };
    const auto officer = [&](Id id, const char* what) { out[4 * int64_t{id} + 2] = what; };
    const auto drawn = [&](Id id) {
        const int64_t who = 4 * int64_t{id} + 2;
        const auto f =
            std::lower_bound(s.firearms.begin(), s.firearms.end(), who, [](const Firearm& a, int64_t k) { return a.who < k; });
        return f != s.firearms.end() && f->who == who && f->drawn;
    };
    for (const auto& m : s.meetings)
        if (!m.over && m.since)
            resident(m.a, w.now / 7 % 2 ? "talk" : "listen"), resident(m.b, w.now / 7 % 2 ? "listen" : "talk");
    for (const auto& a : s.assemblies) {
        if (a.phase == AssemblyPhase::Over) continue;
        for (const auto& m : a.members)
            if (m.presence == Presence::Here)
                resident(m.civilian, a.phase == AssemblyPhase::March ? "march" : m.civilian == a.organiser ? "talk" : "attend");
    }
    for (const auto& o : s.offences) { // whoever stands near enough sees it, and so does a camera
        if (o.stage != OffenceStage::Acting) continue;
        const bool violent = o.kind == OffenceKind::Assault || o.kind == OffenceKind::Robbery;
        const bool handles =
            o.kind == OffenceKind::Vandalism || o.kind == OffenceKind::VehicleTheft || o.kind == OffenceKind::Burglary;
        resident(o.offender, violent ? "strike" : handles ? "work" : o.kind == OffenceKind::Disorder ? "argue" : "stand");
        if (o.victim != kNone && violent) resident(o.victim, "stagger");
        if (o.victim != kNone && o.kind == OffenceKind::Disorder) resident(o.victim, "argue");
    }
    for (const auto& k : s.contacts) {
        if (k.stage == ContactStage::Over || k.stage == ContactStage::Transport) continue;
        if (k.stage == ContactStage::Aid) {
            for (const auto& v : k.views) officer(v.officer, v.officer == k.officer ? "treat" : "guard");
            continue;
        }
        if (k.stage == ContactStage::Standoff) {
            for (const auto& v : k.views) {
                const Response r = v.response;
                officer(v.officer, v.hurt ? "hurt"
                                   : v.unit == k.team && k.teamStage >= TeamStage::Formed && r != Response::Defend &&
                                           r != Response::Aid && r != Response::Withdraw
                                       ? (v.officer == k.teamLead ? "lead" : "column")
                                   : v.sheltered              ? (drawn(v.officer) ? "cover" : "shelter")
                                   : v.covers                 ? "overwatch"
                                   : r == Response::Talk      ? "talk"
                                   : r == Response::Defend    ? "defend"
                                   : r == Response::AskHelp   ? "radio"
                                   : r == Response::Aid       ? "treat"
                                   : r == Response::Apprehend ? "approach"
                                   : v.danger > 0.3           ? "ready"
                                                              : "guard");
            }
            resident(k.civilian, k.hurt ? "lie"
                                 // Those who have just put a weapon down mostly go to their knees; the others raise their hands.
                                 : k.stance == Stance::Yielding
                                     ? (k.carries == Carries::Weapon && k.civilian % 4 ? "kneel" : "surrender")
                                 : k.stance == Stance::Menacing || k.stance == Stance::Attacking ? "threaten"
                                 : k.shown                                                       ? "hold"
                                                                                                 : "stand");
            continue;
        }
        const bool talk = k.stage == ContactStage::Talk, turn = w.now / 6 % 2;
        const bool fight = k.stage == ContactStage::Struggle, restrain = k.stage == ContactStage::Restrain;
        resident(k.civilian, talk                                          ? (turn ? "talk" : "listen")
                             : fight                                       ? "shove"
                             : restrain || k.stage == ContactStage::Escort ? "held"
                                                                           : "stand");
        if (k.stage != ContactStage::Approach)
            officer(k.officer, talk ? (turn ? "listen" : "talk") : fight ? "shove" : restrain ? "work" : "escort");
    }
    std::set<int64_t> down; // in a fight nobody sits up to wait for help, and some are pulled away
    if (w.campaign.on && !w.campaign.engagements.empty() && w.campaign.engagements.back().stage != EngagementStage::Over)
        for (const auto& f : w.campaign.engagements.back().battle.fighters) {
            using enum combat::Activity;
            const bool police = f.key % 4 == 2, low = f.posture == combat::Posture::Crouched || f.sheltered;
            const char* what = nullptr;
            switch (f.activity) {
            case Waiting:
                what = police ? "ready" : f.drawn ? "hold" : "stand";
                break;
            case Walking:
            case Running:
            case FallingBack:
                what = police ? "ready" : "hold";
                break;
            case Aiming:
            case Firing:
            case Reloading:
                what = police ? (low ? "cover" : "overwatch") : "threaten";
                break;
            case Sheltered:
            case Pinned:
                what = police ? "shelter" : "hold";
                break;
            case Treating:
                what = "treat";
                break;
            case Dragging:
                what = "drag";
                break;
            case Surrendered:
                what = f.posture == combat::Posture::Kneeling ? "kneel" : "surrender";
                break;
            case Down:
                if (w.campaign.engagements.back().fighting) down.insert(f.key);
                break;
            default:
                break;
            }
            if (what && (w.campaign.engagements.back().fighting || f.activity == Surrendered)) out[f.key] = what;
        }
    for (const auto& b : s.beats) {
        static constexpr const char* names[] = {"survey", "examine", "record", "radio", "direct", "survey", nullptr,  "talk",
                                                "place",  "guard",   "hose",   "work",  nullptr,  nullptr,  "operate"};
        static_assert(sizeof names / sizeof *names == idx(Chore::Count));
        if (b.there && b.chore == Chore::Radio && drawn(b.person))
            officer(b.person, "cover"); // behind the vehicle, waiting for others
        const char* what = b.chore == Chore::Chat && w.now / 7 % 3 == 0 ? "listen" : names[idx(b.chore)];
        if (!b.there && b.chore == Chore::Carry) officer(b.person, "carry");
        // The next work on the same spot has begun, even if its first second is not over.
        const Place& me = at(w.people, b.person).body.at;
        const bool on = b.there || (me.kind == PlaceKind::Point && std::hypot(b.goal.x - me.x, b.goal.y - me.y) < 0.05);
        if (on && what) out.try_emplace(4 * int64_t{b.person} + 2, what);
    }
    for (const auto& c : s.clashes) {
        if (c.stage == ClashStage::Over || c.stage == ClashStage::Gathering) continue;
        for (const auto& f : c.fighters)
            if (!f.gone && !f.down && !out.count(4 * int64_t{f.civilian} + 1))
                resident(f.civilian, f.cover                                               ? "shelter"
                                     : f.distant && f.shown && c.stage == ClashStage::Open ? "threaten"
                                     : f.shown                                             ? "hold"
                                     : c.stage == ClashStage::Open                         ? "square"
                                                                                           : "argue");
    }
    for (const auto& p : s.patients) {
        if (p.stage == CareStage::Over || p.stage == CareStage::Riding) continue;
        const char* rests = p.harm > 0.3 || p.stage == CareStage::Loading ? "lie" : "sit";
        p.officer != kNone ? officer(p.officer, rests) : resident(p.civilian, rests);
        if (p.stage == CareStage::Treating) officer(p.medic, "treat");
        if (p.stage != CareStage::Loading) continue;
        officer(p.medic, "carry");
        for (Id c : at(w.units, p.unit).crew) // the one at the other end of the stretcher, as in Care.cpp
            if (c != p.medic && at(w.people, c).body.at.kind == PlaceKind::Point) {
                officer(c, "carry");
                break;
            }
    }
    for (const int64_t who : down) out[who] = "lie";
    return out;
}

/// Who sits in which vehicle, by seat. Whoever is on the way through a door is drawn outside.
struct Seated {
    int seat = 0;
    Id id = kNone;
    bool officer = false;
};
std::map<Id, std::vector<Seated>> seated(const Simulation& sim) {
    const World& w = sim.w;
    std::set<int64_t> doors;
    for (const auto& b : w.emergency.boardings)
        if (w.now < b.to && (!b.out || w.now >= b.from)) doors.insert(b.who);
    std::map<Id, std::vector<Seated>> out;
    const auto one = [&](const Body& b, Id id, bool officer) {
        const int64_t key = 4 * int64_t{id} + (officer ? 2 : 1);
        if (b.at.kind != PlaceKind::Vehicle || doors.count(key)) return;
        if (b.mover != kNone && at(w.movers, b.mover).vehicle != b.at.id) return;
        auto& there = out[b.at.id];
        if (there.empty()) there.reserve(6);
        there.push_back({0, id, officer});
    };
    for (const auto& c : w.civilians) one(c.body, c.id, false);
    for (const auto& p : w.people) one(p.body, p.id, true);
    for (auto& [vehicle, all] : out) { // the same order as Simulation::seatOf, without its search for every person
        const Vehicle& v = at(w.vehicles, vehicle);
        int next = 0;
        const std::vector<Id>* crew = v.unit != kNone ? &at(w.units, v.unit).crew : nullptr;
        if (crew) next = std::max(crewSize(v.kind), sizeOf(*crew));
        for (auto& q : all) {
            const auto k = crew && q.officer ? std::find(crew->begin(), crew->end(), q.id) : std::vector<Id>::const_iterator{};
            q.seat = crew && q.officer && k != crew->end() ? static_cast<int>(k - crew->begin()) : next++;
        }
        std::sort(all.begin(), all.end(), [](const Seated& p, const Seated& q) { return p.seat < q.seat; });
    }
    return out;
}

std::vector<EntityView> visibleEntities(const Simulation& sim, double x, double y, const EntityBudget& budget) {
    const World& w = sim.w;
    std::vector<EntityView> vehicles, people;
    const auto near = [&](const EntityView& e) { return std::hypot(e.x - x, e.y - y) <= budget.radius; };
    const auto outside = [](const Mover& m) { return m.stage != Stage::Network || !m.path.empty(); }; // not on a detour elsewhere
    for (const auto& v : w.vehicles) {
        const Place& at_ = v.place;
        const bool driving = v.mover != kNone && w.now >= at(w.movers, v.mover).entered;
        const bool flying = isAircraft(v.kind) && sim.aloft(v.id);
        if (driving ? !outside(at(w.movers, v.mover)) : at_.kind == PlaceKind::None && !flying) continue;
        if (!driving && at_.kind == PlaceKind::Space) { // in the garage below, or behind the doors of the engine house
            const Space& s = at(sim.parking().spaces, at_.id);
            if (s.level < 0 || s.kind == SpaceKind::EngineBay) continue;
        }
        EntityView e;
        e.key = 4 * int64_t{v.id};
        e.id = v.id;
        e.vehicle = v.id;
        e.agency = v.agency;
        sim.vehiclePosition(v, e.x, e.y, e.heading, &e.z);
        if (!near(e) && !(flying && std::hypot(e.x - x, e.y - y) < 3 * budget.radius))
            continue; // in the sky it is seen from far away
        e.moving = driving || flying || (at_.kind == PlaceKind::Vehicle && at(w.vehicles, at_.id).mover != kNone);
        e.unit = v.unit;
        vehicles.push_back(e);
    }
    std::set<int64_t> indoors; // seen by the camera inside, not from the street
    for (const auto& k : w.society.contacts)
        if (k.building != kNone && k.stage != ContactStage::Over) {
            indoors.insert(4 * int64_t{k.civilian} + 1);
            for (Id c : at(w.units, k.unit).crew) indoors.insert(4 * int64_t{c} + 2);
            for (const auto& v : k.views)
                if (const Place& p = at(w.people, v.officer).body.at; !sim.outside(p.x, p.y))
                    indoors.insert(4 * int64_t{v.officer} + 2);
        }
    for (const auto& b : w.society.beats)
        if (b.in.building != kNone && b.in.from >= 0) indoors.insert(4 * int64_t{b.person} + 2);
    for (const auto& p : w.society.patients) {
        if (p.in.building == kNone || p.stage == CareStage::Over) continue;
        indoors.insert(p.officer != kNone ? 4 * int64_t{p.officer} + 2 : 4 * int64_t{p.civilian} + 1);
        if (p.unit != kNone)
            for (Id c : at(w.units, p.unit).crew)
                if (const Place& a = at(w.people, c).body.at; !sim.outside(a.x, a.y)) indoors.insert(4 * int64_t{c} + 2);
    }
    for (const auto& b : w.society.beats) // firefighters inside
        if (b.chore == Chore::Inside && b.there) indoors.insert(4 * int64_t{b.person} + 2);
    for (const auto& k : w.emergency.trapped) // nobody can see them
        if (!k.freed && k.building != kNone && k.kind != TrapKind::Water) {
            const Patient& p = at(w.society.patients, k.patient);
            indoors.insert(p.officer != kNone ? 4 * int64_t{p.officer} + 2 : 4 * int64_t{p.civilian} + 1);
        }
    std::map<int64_t, const Boarding*> doors; // on the way through a door of a vehicle
    for (const auto& b : w.emergency.boardings)
        if (w.now < b.to) doors[b.who] = &b;
    const auto person = [&](const Body& b, int kind, Id id) {
        if (indoors.count(4 * int64_t{id} + kind)) return;
        bool moving = false;
        if (b.mover != kNone) {
            const Mover& m = at(w.movers, b.mover);
            if (m.mode != TravelMode::Walk || w.now < m.entered || !outside(m)) return; // in a vehicle or not out of the door yet
            moving = true;
        } else if (b.at.kind != PlaceKind::Point && b.at.kind != PlaceKind::Node && !doors.count(4 * int64_t{id} + kind)) {
            return;
        }
        EntityView e;
        e.person = true;
        e.officer = kind == 2;
        e.key = 4 * int64_t{id} + kind;
        e.id = id;
        e.moving = moving;
        sim.bodyPosition(b, e.x, e.y, e.heading, &e.z);
        if (const auto d = doors.find(e.key); d != doors.end()) {
            const Boarding& g = *d->second;
            if (w.now < g.from) {
                if (g.out) return; // still in the seat
            } else {
                double vx, vy, vh;
                const Vehicle& v = at(w.vehicles, g.vehicle);
                sim.vehiclePosition(v, vx, vy, vh);
                const DoorPlace out = vehicleDoor(v.kind, g.seat);
                const double part = static_cast<double>(w.now - g.from) / static_cast<double>(g.to - g.from);
                const double beside = g.out ? 0.45 + 0.55 * part : 1 - 0.55 * part; // of the way from the middle to the door
                const bool rear = std::abs(out.x) > vehicleLength(v.kind) / 2;
                const double ax = rear ? out.x + (1 - beside) * 2 : out.x, ay = rear ? out.y : out.y * beside;
                e.x = vx + ax * std::cos(vh) - ay * std::sin(vh), e.y = vy + ax * std::sin(vh) + ay * std::cos(vh);
                e.heading = vh + (rear ? 0 : (out.y > 0 ? 1.5707963 : -1.5707963)) + (g.out ? 0 : 3.14159265358979);
            }
        }
        if (near(e)) people.push_back(e);
    };
    for (const auto& c : w.civilians) person(c.body, 1, c.id);
    for (const auto& p : w.people) {
        const size_t before = people.size();
        person(p.body, 2, p.id);
        if (people.size() > before) people.back().agency = p.agency, people.back().unit = p.unit;
    }
    makeRoom(sim, people);
    cut(vehicles, x, y, budget.maxVehicles);
    cut(people, x, y, budget.maxPeople);
    vehicles.insert(vehicles.end(), people.begin(), people.end());
    return vehicles;
}

std::string entitiesJson(const Simulation& sim, double x, double y, const EntityBudget& budget) {
    const World& w = sim.w;
    const std::vector<EntityView> all = visibleEntities(sim, x, y, budget);
    const std::map<int64_t, const char*> busy = doings(w);
    std::map<Id, const char*> holds; // what a camera would see in somebody's hand
    for (const auto& k : w.society.contacts)
        if (k.stage != ContactStage::Over && k.stage != ContactStage::Transport && k.shown)
            holds[k.civilian] = k.carries != Carries::Weapon                              ? "phone"
                                : k.distant || sim.firearmOf(4 * int64_t{k.civilian} + 1) ? "sidearm"
                                                                                          : "bar";
    for (const auto& c : w.society.clashes)
        if (c.stage != ClashStage::Over)
            for (const auto& f : c.fighters)
                if (f.shown && sim.fights(f)) holds[f.civilian] = f.distant ? "sidearm" : "bar";
    const Engagement* fight = sim.engagementNow();
    std::map<int64_t, const combat::Combatant*> fighters;
    if (fight)
        for (const auto& f : fight->battle.fighters)
            if (f.activity != combat::Activity::Gone && (fight->fighting || !f.able())) {
                fighters[f.key] = &f;
                if (f.key % 4 == 1 && f.able() && f.drawn) holds[static_cast<Id>(f.key / 4)] = "sidearm";
            }
    std::map<Id, const Damage*> hurt;
    for (const auto& d : w.damages)
        if (d.kind == TargetKind::Vehicle && d.stage != RecoveryStage::Reopened) hurt[d.target] = &d;
    const auto aboard = seated(sim);
    std::string out;
    {
        Obj j(out);
        j.integer("now", w.now);
        list(j.key("vehicles"), all, [&](const EntityView& e) {
            if (e.person) return;
            const Vehicle& v = at(w.vehicles, e.id);
            Obj o(out);
            o.integer("id", v.id);
            o.str("kind", nameOf(kVehicleKindNames, v.kind));
            o.num("x", e.x, 2);
            o.num("y", e.y, 2);
            o.num("h", e.heading, 3);
            if (e.z != 0) o.num("z", e.z, 2);
            o.num("condition", v.condition, 2);
            // Road dirt: what was driven since the workshop cleaned it, or since its owner last washed it.
            const double since = isPrivate(v.kind) ? std::fmod(v.metres + v.id * 37000.0, kWash) : v.metres - v.servicedAt;
            o.num("dirt", 1 - std::exp(-2.5 * std::max(0.0, since) / kWash), 2);
            if (e.moving) o.integer("moving", 1);
            if (v.agency != kNone) o.integer("agency", v.agency);
            if (v.place.kind == PlaceKind::Vehicle) o.integer("on", v.place.id);
            if (!isPrivate(v.kind)) o.str("callsign", v.callsign);
            if (e.moving)
                for (const auto& c : w.emergency.crashes) { // it rocks and tips as it is thrown about
                    if (c.settled) continue;
                    for (const auto& p : c.parties)
                        if (const size_t k = static_cast<size_t>(std::max<SimTime>(0, w.now - c.t)) * 50;
                            p.vehicle == v.id && k + 5 <= p.track.size())
                            o.num("roll", p.track[k + 3], 3), o.num("pitch", p.track[k + 4], 3);
                }
            if (const Aircraft* a = isAircraft(v.kind) ? sim.aircraftOf(v.id) : nullptr) {
                o.num("rotor", a->body.rotor, 2);
                o.num("roll", a->body.roll, 3), o.num("pitch", a->body.pitch, 3);
                o.str("flight", nameOf(kFlightPhaseNames, a->phase));
                if (!a->body.ground) o.integer("airborne", 1);
            }
            std::set<int> open; // doors, by seat
            for (const auto& b : w.emergency.boardings)
                if (b.vehicle == v.id && w.now >= b.from - 1 && w.now <= b.to) open.insert(b.seat);
            if (!open.empty())
                list(o.key("doors"), open, [&](int seat) {
                    const DoorPlace d = vehicleDoor(v.kind, seat);
                    out += '[' + std::to_string(seat) + ',', appendNumber(out, d.x), out += ',', appendNumber(out, d.y),
                        out += ']';
                });
            if (const auto in = aboard.find(v.id); in != aboard.end())
                list(o.key("aboard"), in->second, [&](const Seated& q) {
                    const Body& b = q.officer ? at(w.people, q.id).body : at(w.civilians, q.id).body;
                    const Identity who = identityOf(b.look);
                    Obj p(out);
                    p.integer("seat", q.seat);
                    p.integer("key", 4 * int64_t{q.id} + (q.officer ? 2 : 1));
                    p.integer("id", q.id);
                    p.integer("build", who.build);
                    p.integer("clothes", who.clothes);
                    if (b.health < 1) p.num("health", b.health, 2);
                    if (!q.officer) return;
                    p.integer("agency", at(w.people, q.id).agency);
                    if (at(w.people, q.id).equipped) p.str("uniform", est::uniformOf(sim, q.id));
                });
            if (e.moving && v.mover != kNone && at(w.movers, v.mover).priority) o.integer("siren", 1);
            if (v.unit != kNone) {
                o.integer("unit", v.unit);
                o.str("status", nameOf(kUnitStatusNames, at(w.units, v.unit).status));
            }
            if (const auto d = hurt.find(v.id); d != hurt.end())
                list(o.key("dents"), d->second->hits, [&](const Hit& h) {
                    const double left = 1 - hitRepaired(sim, *d->second, static_cast<size_t>(&h - d->second->hits.data()));
                    out += '[' + std::to_string(h.cell) + ',';
                    appendNumber(out, std::round(h.skin * left * 100) / 100);
                    out += ',';
                    appendNumber(out, std::round(h.body * left * 100) / 100);
                    out += ']';
                });
        });
        list(j.key("people"), all, [&](const EntityView& e) {
            if (!e.person) return;
            const Body& b = e.officer ? at(w.people, e.id).body : at(w.civilians, e.id).body;
            const Identity who = identityOf(b.look);
            Obj o(out);
            o.integer("key", e.key);
            o.integer("id", e.id);
            o.num("x", e.x, 2);
            o.num("y", e.y, 2);
            o.num("h", e.heading, 3);
            if (e.z != 0) o.num("z", e.z, 2);
            o.integer("build", who.build);
            o.integer("clothes", who.clothes);
            if (b.health < 1) o.num("health", b.health, 2);
            if (e.moving) o.integer("moving", 1);
            if (const auto what = busy.find(e.key); what != busy.end()) o.str("doing", what->second);
            if (const auto h = holds.find(e.id); !e.officer && h != holds.end()) o.str("holds", h->second);
            if (const auto f = fighters.find(e.key); f != fighters.end()) { // what the combat core makes them do
                static constexpr const char* arms[] = {"none", "sidearm", "carbine", "rifle", "shotgun", "automatic"};
                o.integer("side", f->second->side);
                o.str("posture", combat::kPostureNames[idx(f->second->posture)]);
                o.str("act", combat::kActivityNames[idx(f->second->activity)]);
                o.str("arm", arms[idx(f->second->weapon)]);
                if (f->second->wound > 0.05) o.num("wound", f->second->wound, 2);
                if (f->second->pressure > 0.3) o.num("pressure", f->second->pressure, 1);
            }
            if (!e.officer) return;
            est::writeDrawn(sim, e.key, o);
            const Person& p = at(w.people, e.id);
            o.integer("agency", p.agency);
            if (p.equipped) o.str("uniform", est::uniformOf(sim, p.id)); // off duty they wear their own clothes
            if (p.unit != kNone) {
                o.integer("unit", p.unit);
                o.str("vehicle", nameOf(kVehicleKindNames, at(w.vehicles, at(w.units, p.unit).vehicle).kind));
            }
        });
        // What the crews have put up around the camera, and what they fight.
        std::vector<const ControlledScene*> scenes;
        for (const auto& q : w.emergency.scenes)
            if (q.stage != SceneStage::Over && std::hypot(q.x - x, q.y - y) < budget.radius + 100) scenes.push_back(&q);
        list(j.key("scenes"), scenes, [&](const ControlledScene* q) {
            Obj o(out);
            o.integer("incident", q->incident);
            o.str("kind", kSceneKindNames[idx(q->kind)]);
            o.num("x", q->x, 1), o.num("y", q->y, 1);
            o.num("z", sim.streetSpot(q->edge, (q->low + q->high) / 2, 0).z, 1);
            if (q->building != kNone) o.integer("building", q->building);
            if (const Id n = at(w.incidents, q->incident).node; n != kNone) // a corner that hoses are led round
                o.num("cx", at(w.nodes, n).x, 1), o.num("cy", at(w.nodes, n).y, 1);
            if (q->heat > 0) o.num("heat", q->heat, 2);
            list(o.key("items"), q->items, [&](const SceneItem& i) {
                if (!i.there) return;
                bool used = false; // a hose sprays while somebody holds it
                if (i.kind == ItemKind::Hose && q->heat > 0)
                    for (const auto& b : w.society.beats)
                        used |= b.chore == Chore::Hose && b.there && std::hypot(b.goal.x - i.toX, b.goal.y - i.toY) < 0.5;
                out += "[" + std::to_string(idx(i.kind)) + ",";
                for (const double v : {i.x, i.y, i.toX, i.toY, i.heading})
                    appendNumber(out, std::round(v * 100) / 100), out += ',';
                out += std::to_string(used) + "]";
            });
        });
        std::vector<const Support*> devices; // that technicians have sent ahead
        for (const auto& q : w.society.supports)
            if (q.up && std::hypot(q.x - x, q.y - y) < budget.radius) devices.push_back(&q);
        list(j.key("devices"), devices, [&](const Support* q) {
            const est::State& e = w.establishment;
            const est::ItemModel& m = at(e.models, at(e.items, q->item).model);
            Obj o(out);
            o.integer("id", q->id);
            o.str("kind", est::kCategoryNames[idx(m.category)]);
            o.str("asset", m.asset);
            o.num("x", q->x, 2), o.num("y", q->y, 2), o.num("z", q->z, 2), o.num("h", q->h, 3);
            if (q->building != kNone) o.integer("building", q->building);
            o.integer("operator", 4 * int64_t{q->carrier} + 2);
        });
        std::vector<const Shelter*> shelters;
        if (fight)
            for (const auto& k : fight->shelters) shelters.push_back(&k);
        list(j.key("shelters"), shelters, [&](const Shelter* k) {
            Obj o(out);
            o.str("kind", kShelterNames[k->kind]), o.num("x", k->x, 2), o.num("y", k->y, 2), o.num("h", k->h, 2);
            o.num("half", k->half, 2);
        });
        std::vector<const combat::Smoke*> smokes;
        if (fight)
            for (const auto& k : fight->battle.smokes) smokes.push_back(&k);
        list(j.key("smokes"), smokes, [&](const combat::Smoke* k) {
            Obj o(out);
            o.num("x", k->at.x, 1), o.num("y", k->at.y, 1), o.integer("from", k->from), o.integer("until", k->until);
            if (k->at.building != kNone) o.integer("building", k->at.building), o.integer("floor", k->at.floor);
        });
        std::vector<const SearchEffort*> children; // small, and not among the residents
        for (const auto& q : w.emergency.searches)
            if (q.kind == SearchKind::Child && q.stage == SearchStage::Active &&
                std::hypot(q.childX - x, q.childY - y) < budget.radius)
                children.push_back(&q);
        list(j.key("children"), children, [&](const SearchEffort* q) {
            Obj o(out);
            o.integer("incident", q->incident);
            o.num("x", q->childX, 2), o.num("y", q->childY, 2), o.num("h", q->childHeading, 3);
        });
        std::vector<const Moment*> lately;
        for (auto m = w.society.moments.rbegin(); m != w.society.moments.rend() && w.now - m->t < 60; ++m)
            if (std::hypot(m->x - x, m->y - y) < budget.radius) lately.push_back(&*m);
        std::reverse(lately.begin(), lately.end());
        list(j.key("moments"), lately, [&](const Moment* m) {
            Obj o(out);
            o.integer("t", m->t);
            o.integer("contact", m->contact);
            o.str("kind", kMomentNames[idx(m->kind)]);
            o.integer("who", m->who);
            o.integer("target", m->target);
            o.num("x", m->x, 2), o.num("y", m->y, 2), o.num("tx", m->tx, 2), o.num("ty", m->ty, 2);
            o.flag("effect", m->effect);
            if (!m->tool.empty()) o.str("tool", m->tool);
        });
        std::vector<const PoliceContact*> now;
        for (const auto& k : w.society.contacts)
            if (k.stage != ContactStage::Over && k.stage != ContactStage::Transport && k.purpose != Purpose::Interview)
                now.push_back(&k);
        // The gravest first: a standoff, then a struggle or a chase, then the others.
        const auto grave = [](const PoliceContact* k) {
            return k->stage == ContactStage::Standoff ? 2 : k->stage == ContactStage::Struggle || k->stage == ContactStage::Chase;
        };
        std::stable_sort(now.begin(), now.end(), [&](auto a, auto b) { return grave(a) > grave(b); });
        const auto sides = [&](std::string& text, Obj& o, Id encounter) { // who takes part, into the text that `o` writes to
            list(o.key("forces"), forcesIn(sim, encounter), [&](const Force& f) {
                Obj q(text);
                q.str("kind", kForceKindNames[idx(f.kind)]);
                q.integer("side", f.side);
                if (f.agency != kNone) q.integer("agency", f.agency);
                if (f.leader != kNone) q.integer("leader", f.leader);
                q.str("name", f.name), q.str("doing", f.doing);
                q.integer("strength", f.strength), q.integer("hurt", f.hurt), q.integer("left", f.left);
                q.flag("there", f.there);
            });
        };
        list(j.key("encounters"), now, [&](const PoliceContact* k) {
            static constexpr const char* said[] = {"Officers approach a person",
                                                   "Officers talk with a person",
                                                   "A person runs from officers",
                                                   "A struggle",
                                                   "A person is handcuffed",
                                                   "A person is led away",
                                                   "A person is driven away",
                                                   "Over",
                                                   "A standoff",
                                                   "First aid after an encounter"};
            Obj o(out);
            double a, b, h;
            sim.bodyPosition(at(w.civilians, k->civilian).body, a, b, h);
            o.integer("id", k->id);
            o.integer("person", 4 * int64_t{k->civilian} + 1);
            if (k->officer != kNone) o.integer("officer", 4 * int64_t{k->officer} + 2);
            if (k->building != kNone) o.integer("building", k->building), o.integer("floor", k->floor);
            o.num("x", a, 2), o.num("y", b, 2);
            o.str("words", k->teamStage >= TeamStage::Formed && k->stage == ContactStage::Standoff
                               ? "A standoff with a response team"
                               : said[idx(k->stage)]);
            o.integer("officers", std::max(sizeOf(k->views), sizeOf(at(w.units, k->unit).crew)));
            o.integer("bystanders", k->bystanders);
            if (k->incident != kNone) o.integer("district", at(w.incidents, k->incident).district);
            if (k->standoff) sides(out, o, k->id);
            o.integer("grave", grave(k) + (grave(k) == 2 && k->shown)); // from 2 on it is something for the combat observer
        });
        // Before the closing bracket: crews who look for somebody in a house, with a number of their own.
        std::string searches;
        for (const auto& op : w.society.operations) {
            if (sim.operationInside(op.entrant) != &op) continue;
            const Building& b = at(w.buildings, op.building);
            Id lead = kNone;
            for (Id c : at(w.units, op.entrant).crew)
                if (lead == kNone && at(w.people, c).body.at.is(PlaceKind::Building, op.building)) lead = c;
            {
                Obj o(searches);
                o.integer("id", -1 - op.id);
                o.integer("person", 4 * int64_t{op.suspect} + 1);
                if (lead != kNone) o.integer("officer", 4 * int64_t{lead} + 2);
                o.integer("building", op.building);
                int floor = 0; // where the first of them is now
                for (const auto& s : w.society.stays)
                    if (lead != kNone && s.who == 4 * int64_t{lead} + 2)
                        floor = indoorAt(sim.interior(op.building), s, w.now).floor;
                o.integer("floor", floor);
                o.num("x", b.x, 2), o.num("y", b.y, 2);
                o.str("words", "Officers search a house");
                o.integer("officers", sizeOf(at(w.units, op.entrant).crew));
                o.integer("bystanders", 0);
            }
            searches += ',';
        }
        if (fight && fight->fighting) {
            int officers = 0, able = 0;
            const combat::Combatant *one = nullptr, *other = nullptr; // the two who are closest to each other
            double least = 1e18;
            for (const auto& f : fight->battle.fighters) {
                if (!f.able()) continue;
                ++(f.side ? able : officers);
                for (const auto& g : fight->battle.fighters) {
                    if (!g.able() || g.side <= f.side || g.key % 4 != 1) continue;
                    const double d = std::hypot(f.at.x - g.at.x, f.at.y - g.at.y) + (f.at.building != g.at.building ? 200 : 0) +
                                     9 * std::abs(f.at.floor - g.at.floor);
                    if (d < least) least = d, one = &f, other = &g;
                }
            }
            {
                Obj o(searches);
                o.integer("id", battleKey(fight->id));
                if (other) o.integer("person", other->key);
                if (one) o.integer("officer", one->key);
                if (fight->building != kNone) {
                    int inside = 0;
                    for (const auto& f : fight->battle.fighters) inside += f.side == 0 && f.at.building != kNone;
                    if (inside) o.integer("building", fight->building), o.integer("floor", other ? other->at.floor : 0);
                }
                o.num("x", fight->x, 2), o.num("y", fight->y, 2);
                o.str("words", fight->building != kNone ? "A fight in a building" : "A fight in the street");
                o.integer("district", fight->district);
                sides(searches, o, battleKey(fight->id));
                o.integer("grave", 4);
                o.integer("fighters", able), o.integer("officers", officers), o.integer("bystanders", 0);
            }
            searches += ',';
        }
        for (const auto& c : w.society.clashes) {
            if (c.stage == ClashStage::Over || c.stage == ClashStage::Gathering) continue;
            std::array<Id, 2> first{kNone, kNone};
            int there = 0;
            for (const auto& f : c.fighters)
                if (sim.fights(f)) ++there, first[static_cast<size_t>(f.side)] = f.civilian;
            {
                Obj o(searches);
                o.integer("id", clashKey(c.id));
                if (first[0] != kNone) o.integer("person", 4 * int64_t{first[0]} + 1);
                if (first[1] != kNone) o.integer("officer", 4 * int64_t{first[1]} + 1);
                o.num("x", c.x, 2), o.num("y", c.y, 2);
                o.str("words", c.stage == ClashStage::Open ? "Two groups fight" : "Two groups face each other");
                o.integer("district", c.district);
                sides(searches, o, clashKey(c.id));
                o.integer("grave", c.stage == ClashStage::Open ? 3 : 2);
                o.integer("fighters", there);
                o.integer("officers", 0);
                o.integer("bystanders", 0);
            }
            searches += ',';
        }
        if (!searches.empty()) {
            searches.pop_back();
            out.insert(out.size() - 1, (now.empty() ? "" : ",") + searches);
        }
    }
    return out;
}

} // namespace metro
