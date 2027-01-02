// SPDX-License-Identifier: Apache-2.0
// The persistent physical world: every person and vehicle is somewhere, keeps its identity, and gets from place to place by
// moving.
#include "Institutions/Fleet.h"
#include "Physics/VehicleSweep.h"
#include "Physics/Braking.h"
#include "World/Identity.h"
#include "World/Simulation.h"
#include "World/Street.h"
#include "Transportation/LaneMotion.h"
#include "World/View.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

using namespace metro;

namespace {

int failures = 0, checks = 0;
std::string dataFolder;
#define CHECK(cond)                                                                                                              \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(cond)) ++failures, std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);                                 \
    } while (0)

std::string slurp(const std::string& name) {
    std::ifstream f(dataFolder + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
Scenario scenario(const char* name = "prototype_district.json") {
    Scenario s;
    const std::string problem = loadScenario(slurp(name), slurp("incident_types.json"), s);
    if (!problem.empty()) std::printf("  %s\n", problem.c_str());
    CHECK(problem.empty());
    return s;
}
Scenario quiet() {
    Scenario s = scenario();
    s.tuning.incidentRate = 0;
    return s;
}
Command cmd(CommandType t, Id a = kNone, Id b = kNone, Id c = kNone, double x = 0) { return {0, t, a, b, c, x}; }
struct Spot {
    double x = 0, y = 0, h = 0;
};
Spot where(const Simulation& s, const Vehicle& v) {
    Spot p;
    s.vehiclePosition(v, p.x, p.y, p.h);
    return p;
}
Spot where(const Simulation& s, const Body& b) {
    Spot p;
    s.bodyPosition(b, p.x, p.y, p.h);
    return p;
}
double apart(const Spot& a, const Spot& b) { return std::hypot(a.x - b.x, a.y - b.y); }

/// Everything has exactly one place, and all records of it agree.
void consistent(const Simulation& s) {
    int homeless = 0, unplaced = 0, doubled = 0, mismatched = 0;
    std::set<Id> spaces;
    for (const auto& v : s.w.vehicles) {
        if (v.mover != kNone) {
            const Mover& m = at(s.w.movers, v.mover);
            mismatched += !m.active || m.vehicle != v.id;
            continue;
        }
        unplaced += v.place.kind == PlaceKind::None && v.status != VehicleStatus::WrittenOff;
        if (v.place.kind != PlaceKind::Space) continue;
        const bool alone = spaces.insert(v.place.id).second, known = s.parkedIn(v.place.id) == v.id;
        if (alone && known) continue;
        ++doubled;
        std::printf("  %s: %s %d is in space %d, which holds %d (status %d, stood since %s)\n", clockText(s.w.now).c_str(),
                    nameOf(kVehicleKindNames, v.kind), v.id, v.place.id, s.parkedIn(v.place.id), static_cast<int>(v.status),
                    clockText(v.stood).c_str());
    }
    for (Id k = 0; k < sizeOf(s.parking().spaces); ++k)
        if (const Id v = s.parkedIn(k); v != kNone && !spaces.count(k)) mismatched += at(s.w.vehicles, v).mover == kNone;
    const auto body = [&](const Body& b, MoverKind kind, Id id) {
        homeless += b.mover == kNone && b.at.kind == PlaceKind::None;
        if (b.mover != kNone) {
            const Mover& m = at(s.w.movers, b.mover);
            mismatched += !m.active || m.kind != kind || m.owner != id;
        }
        if (b.car != kNone) {
            const Vehicle& c = at(s.w.vehicles, b.car);
            mismatched += (kind == MoverKind::Civilian ? c.owner : c.ownerOfficer) != id;
        }
    };
    for (const auto& c : s.w.civilians) {
        body(c.body, MoverKind::Civilian, c.id);
        mismatched += c.body.mover != c.mover;
        if (c.inside != kNone) mismatched += !c.body.at.is(PlaceKind::Building, c.inside);
    }
    for (const auto& p : s.w.people) {
        body(p.body, MoverKind::Officer, p.id);
        if (p.unit != kNone) { // out with the vehicle, or on the way to it
            const Unit& u = at(s.w.units, p.unit);
            const Vehicle& v = at(s.w.vehicles, u.vehicle);
            if (u.mover != kNone) mismatched += !p.body.at.is(PlaceKind::Vehicle, v.id);
            if (u.status == UnitStatus::OnScene) mismatched += apart(where(s, p.body), where(s, v)) > 8;
        }
    }
    CHECK(homeless == 0);
    CHECK(unplaced == 0);
    CHECK(doubled == 0);
    CHECK(mismatched == 0);
}

/// Acceptance tests 1, 2 and 4: a resident's working day, door to door, in one and the same car.
void commute() {
    Simulation s;
    CHECK(s.create(quiet(), 21).empty());
    consistent(s);
    int complete = 0, watched = 0;
    struct Day {
        std::vector<Leg> legs;
        std::vector<PlaceKind> places;
        Id car = kNone, space = kNone;
        bool parkedAtWork = false, back = false;
    };
    std::map<Id, Day> days;
    for (const auto& c : s.w.civilians)
        if (c.work != kNone && c.body.car != kNone) days[c.id].car = c.body.car;
    CHECK(days.size() > 60);
    const auto vehicles = s.w.vehicles.size();
    while (s.w.now < 30 * kHour) {
        s.advance(5);
        for (auto& [id, d] : days) {
            const Civilian& c = at(s.w.civilians, id);
            if (d.legs.empty() ? c.body.leg != Leg::None : c.body.leg != d.legs.back()) d.legs.push_back(c.body.leg);
            const Vehicle& car = at(s.w.vehicles, d.car);
            if (c.body.leg == Leg::Driving) {
                if (car.mover != c.mover || !c.body.at.is(PlaceKind::Vehicle, d.car) || car.driver != id) ++failures;
            }
            if (c.state == CivilianState::Working && car.mover == kNone && d.legs.size() > 3 && !s.atBase(car)) {
                d.parkedAtWork = true;
                d.space = car.place.id;
                if (c.body.at.id != c.work) ++failures;
            }
            if (d.parkedAtWork && c.state == CivilianState::Home && s.atBase(car)) d.back = true;
        }
    }
    for (const auto& [id, d] : days) {
        const std::vector<Leg> toWork{Leg::ToCar, Leg::Driving, Leg::FromCar, Leg::None};
        const bool drove = d.legs.size() >= 4 && std::equal(toWork.begin(), toWork.end(), d.legs.begin());
        watched += drove;
        complete += drove && d.parkedAtWork && d.back;
        CHECK(at(s.w.civilians, id).body.car == d.car);
    }
    std::printf("  %d of %d drivers went to work and came home in the same car\n", complete, watched);
    CHECK(watched > 25 && complete > watched * 7 / 10);
    CHECK(s.w.vehicles.size() == vehicles); // travelling neither makes nor removes a vehicle
    consistent(s);
    int parked = 0, owned = 0;
    for (const auto& v : s.w.vehicles)
        if (v.owner != kNone) ++owned, parked += v.mover == kNone && v.place.kind == PlaceKind::Space;
    CHECK(parked > owned * 8 / 10);
}

/// Nothing jumps. Every vehicle and person is followed through a day at short intervals.
void continuity() {
    Simulation s;
    CHECK(s.create(scenario(), 5).empty());
    s.advanceTo(5 * kHour + 30 * kMinute);
    std::map<Id, Spot> cars, folk, crew;
    std::map<Id, bool> admitted;
    int jumps = 0;
    const SimTime step = 3;
    const auto follow = [&](std::map<Id, Spot>& last, Id id, const Spot& now, const char* what, double fastest) {
        const auto old = last.find(id);
        if (old != last.end() && apart(old->second, now) > fastest * step + 7 && jumps++ < 12)
            std::printf("  %s %d jumps %.0f m at %s\n", what, id, apart(old->second, now), clockText(s.w.now).c_str());
        last[id] = now;
    };
    const auto lost = s.w.strandedTrips;
    while (s.w.now < 24 * kHour) {
        s.advance(step);
        for (const auto& v : s.w.vehicles)
            if (v.place.kind != PlaceKind::None && !isVessel(v.kind))
                follow(cars, v.id, where(s, v), kVehicleKindNames[idx(v.kind)], 35);
        for (const auto& c : s.w.civilians) {
            const bool ill = c.state == CivilianState::Hospital;
            if (ill != admitted[c.id]) folk.erase(c.id);
            admitted[c.id] = ill;
            follow(folk, c.id, where(s, c.body), "resident", 30);
        }
        for (const auto& p : s.w.people) follow(crew, p.id, where(s, p.body), "officer", 35);
    }
    CHECK(s.w.strandedTrips == lost); // nobody had to be sent round outside the network, which would hide a jump
    CHECK(jumps == 0);
    consistent(s);
}

/// Acceptance test 3: an officer comes in, is equipped, drives an assigned vehicle and brings it back.
void shift() {
    Simulation s;
    CHECK(s.create(scenario(), 11).empty());
    s.advanceTo(4 * kHour);
    struct Seen {
        bool home = false, travelled = false, station = false, unarmed = false, equipped = false, rode = false, returned = false,
             left = false;
        Id vehicle = kNone;
    };
    std::map<Id, Seen> seen;
    for (const auto& p : s.w.people)
        if (s.rostered(p, 6 * kHour) && p.body.at.is(PlaceKind::Building, p.home)) seen[p.id].home = true;
    CHECK(seen.size() > 10);
    while (s.w.now < 17 * kHour) {
        s.advance(20);
        for (auto& [id, k] : seen) {
            const Person& p = at(s.w.people, id);
            const bool inside = p.body.mover == kNone && p.body.at.kind == PlaceKind::Building && p.body.at.id != p.home;
            k.travelled |= p.body.mover != kNone;
            k.station |= k.travelled && inside;
            k.unarmed |= k.station && !p.equipped && p.onDuty;
            k.equipped |= k.unarmed && p.equipped;
            if (p.unit != kNone && p.body.at.kind == PlaceKind::Vehicle && k.equipped)
                k.rode = true, k.vehicle = at(s.w.units, p.unit).vehicle;
            if (k.rode && inside && s.w.now > 13 * kHour) k.returned = true;
            k.left |= k.returned && !p.equipped && p.body.at.is(PlaceKind::Building, p.home) && p.body.mover == kNone;
        }
    }
    int crews = 0, whole = 0;
    for (const auto& [id, k] : seen) {
        crews += k.rode;
        whole += k.rode && k.returned && k.left;
        if (k.rode) CHECK(k.travelled && k.station);
        if (k.left && k.vehicle != kNone) {
            const Vehicle& v = at(s.w.vehicles, k.vehicle);
            CHECK(v.place.kind != PlaceKind::None);
        }
    }
    std::printf("  %d of %d crew members completed the whole shift, home to home\n", whole, crews);
    CHECK(crews > 5 && whole > crews / 2);
    consistent(s);
}

/// Acceptance test 10 for the physical world.
void persistence() {
    Simulation a, b;
    CHECK(a.create(scenario(), 31).empty());
    a.advanceTo(3 * kDay + 8 * kHour + 7 * kMinute + 11);
    int moving = 0;
    for (const auto& v : a.w.vehicles) moving += v.mover != kNone;
    CHECK(moving > 1);
    CHECK(b.load(a.save()).empty());
    CHECK(a.stateHash() == b.stateHash());
    double drift = 0;
    for (const auto& v : a.w.vehicles) drift += apart(where(a, v), where(b, at(b.w.vehicles, v.id)));
    for (const auto& c : a.w.civilians) drift += apart(where(a, c.body), where(b, at(b.w.civilians, c.id).body));
    for (const auto& p : a.w.people) drift += apart(where(a, p.body), where(b, at(b.w.people, p.id).body));
    CHECK(drift == 0);
    for (Id k = 0; k < sizeOf(a.parking().spaces); ++k) CHECK(a.parkedIn(k) == b.parkedIn(k));
    a.advance(2 * kDay), b.advance(2 * kDay);
    CHECK(a.stateHash() == b.stateHash());
    consistent(b);
    // Loading at any moment of the rush hour, with cars halfway in or out of a space, gives the same city.
    for (int k = 0; k < 40; ++k) {
        a.advance(97);
        Simulation c;
        CHECK(c.load(a.save()).empty());
        int different = 0;
        for (Id s = 0; s < sizeOf(a.parking().spaces); ++s) different += a.parkedIn(s) != c.parkedIn(s);
        CHECK(different == 0);
    }
    // Identity follows from the save as well.
    CHECK(identityOf(a.w.civilians[3].body.look).name == identityOf(b.w.civilians[3].body.look).name);
}

/// A vehicle that breaks down stays where it is until it is fetched, and is mended only at its base.
void breakdown() {
    Simulation s;
    CHECK(s.create(quiet(), 17).empty());
    s.advanceTo(9 * kHour);
    Id out = kNone;
    while (out == kNone && s.w.now < 13 * kHour) {
        s.advance(kMinute);
        for (const auto& u : s.w.units) {
            if (u.status != UnitStatus::Patrolling || u.mover == kNone) continue;
            const auto& m = at(s.w.movers, u.mover);
            if (m.stage != Stage::Network || m.trafficMotion.empty() || m.step >= sizeOf(m.path)) continue;
            const auto& edge = at(s.w.edges, at(m.path, m.step));
            const double usable = edge.length - 2 * std::min(9.0, edge.length * 0.3);
            const double remaining =
                m.trafficMotion.back().metres - trafficDistance(m.trafficMotion, static_cast<double>(s.w.now));
            if (remaining > 0.1 && remaining < usable - 0.1) out = u.vehicle;
        }
    }
    CHECK(out != kNone);
    if (out == kNone) return;
    const Spot before = where(s, at(s.w.vehicles, out));
    // An interrupted route charges exactly the part already travelled, not its
    // remaining network edges. Restored current and older trips must not double charge.
    const auto& travelling = at(s.w.movers, at(s.w.vehicles, out).mover);
    CHECK(!travelling.distancePrepaid && !travelling.trafficMotion.empty());
    const double travelled = trafficDistance(travelling.trafficMotion, static_cast<double>(s.w.now));
    const double previousMetres = at(s.w.vehicles, out).metres;
    const Id edge = at(travelling.path, travelling.step), from = travelling.node;
    const int beforeObstructions = s.stationaryObstructions(edge, from);
    CHECK(travelled >= 0 && travelled <= travelling.trafficMotion.back().metres);
    Simulation restored, legacy;
    CHECK(restored.load(s.save()).empty());
    restored.w.saveVersion = 7;
    CHECK(legacy.load(restored.save()).empty() && legacy.w.migratedFrom == 7);
    CHECK(at(legacy.w.movers, at(legacy.w.vehicles, out).mover).distancePrepaid);
    const std::vector<Id> crew = at(s.w.units, at(s.w.vehicles, out).unit).crew;
    CHECK(s.apply(cmd(CommandType::ReportPhysicalDamage, static_cast<Id>(TargetKind::Vehicle), out, kNone, 0.6)).empty());
    const Vehicle& v = at(s.w.vehicles, out);
    CHECK(std::abs(v.metres - previousMetres - travelled) < 1e-7);
    CHECK(s.stationaryObstructions(edge, from) == beforeObstructions + 1);
    CHECK(legacy.apply(cmd(CommandType::ReportPhysicalDamage, static_cast<Id>(TargetKind::Vehicle), out, kNone, 0.6)).empty());
    CHECK(at(legacy.w.vehicles, out).metres == previousMetres);
    CHECK(v.mover == kNone && v.place.kind == PlaceKind::Point && v.status == VehicleStatus::AwaitingRepair && v.unit == kNone);
    CHECK(apart(before, where(s, v)) < 1);
    for (Id p : crew) CHECK(apart(before, where(s, at(s.w.people, p).body)) < 6);
    const double stoppedMetres = v.metres;
    s.advance(3 * kMinute);
    CHECK(apart(before, where(s, v)) < 1 && v.metres == stoppedMetres);
    bool carried = false;
    for (int k = 0; k < 24 * 60 && !s.atBase(v); ++k) s.advance(kMinute), carried |= v.place.kind == PlaceKind::Vehicle;
    CHECK(carried && s.atBase(v));
    Simulation indexed;
    CHECK(indexed.load(s.save()).empty());
    CHECK(s.stationaryObstructions(edge, from) == indexed.stationaryObstructions(edge, from));
    CHECK(v.status == VehicleStatus::AwaitingRepair && v.condition < 0.5);
    s.advance(40 * kDay);
    CHECK(v.status != VehicleStatus::AwaitingRepair && v.condition > 0.5);
    bool noted = false;
    for (const auto& h : v.history) noted |= h.find("recovered by") != std::string::npos;
    CHECK(noted);
    consistent(s);
}

/// A city saved by version 3, which knew only junctions, gets its places, cars and spaces, and its trips go on.
void migration() {
    const std::string old = slurp("../../Tests/simulation/saves/version_3.json");
    CHECK(old.find("\"save_version\":3") != std::string::npos);
    Simulation s, again;
    const std::string problem = s.load(old);
    if (!problem.empty()) std::printf("  %s\n", problem.c_str());
    CHECK(problem.empty() && again.load(old).empty());
    if (!problem.empty()) return;
    CHECK(s.w.saveVersion == kSaveVersion && s.w.migratedFrom == 3);
    int trips = 0, cars = 0, homes = 0;
    for (const auto& m : s.w.movers) trips += m.active;
    for (const auto& v : s.w.vehicles) cars += isPrivate(v.kind);
    for (const auto& p : s.w.people) homes += p.home != kNone;
    CHECK(trips > 0 && cars > 20 && homes == sizeOf(s.w.people));
    consistent(s);
    Simulation copy;
    CHECK(copy.load(s.save()).empty() && copy.stateHash() == s.stateHash());
    for (int d = 0; d < 20; ++d) s.advance(kDay), consistent(s);
    again.advanceTo(s.w.now);
    CHECK(s.stateHash() == again.stateHash());
}

/// Acceptance tests 4 and 11: whoever looks away and back, near or far, finds the same individuals where they belong.
void observers() {
    Simulation watched, alone;
    CHECK(watched.create(scenario(), 9).empty() && alone.create(scenario(), 9).empty());
    Rng eye{4};
    std::map<int64_t, Id> known;
    int parked = 0, people = 0, misplaced = 0, doubled = 0, renamed = 0, hidden = 0;
    for (int k = 0; k < 200; ++k) {
        watched.advance(11 * kMinute);
        EntityBudget near{60 + 40.0 * eye.index(8), 20 + eye.index(200), 5 + eye.index(60)}, far{1e6, 1000000, 1000000};
        const double x = eye.range(0, 900), y = eye.range(0, 700);
        const auto few = visibleEntities(watched, x, y, near), all = visibleEntities(watched, x, y, far);
        std::map<int64_t, EntityView> whole;
        for (const auto& e : all) {
            doubled += !whole.emplace(e.key, e).second;
            const auto [was, fresh] = known.emplace(e.key, e.id);
            renamed += !fresh && was->second != e.id;
            people += e.person;
            if (e.person) continue;
            const Vehicle& v = at(watched.w.vehicles, e.id);
            const Spot p = where(watched, v);
            misplaced += p.x != e.x || p.y != e.y;
            parked += v.mover == kNone && v.place.kind == PlaceKind::Space;
        }
        for (const auto& e : few) { // the same ones in the same places, only fewer
            const auto f = whole.find(e.key);
            misplaced += f == whole.end() || f->second.x != e.x || f->second.y != e.y;
        }
        // Every vehicle that stands in the open is in the full view.
        for (const auto& v : watched.w.vehicles)
            if (v.mover == kNone && v.place.kind == PlaceKind::Point) hidden += !whole.count(4 * int64_t{v.id});
    }
    CHECK(doubled == 0 && misplaced == 0 && renamed == 0 && hidden == 0);
    CHECK(parked > 200 * 50 && people > 200);
    alone.advanceTo(watched.w.now);
    CHECK(alone.stateHash() == watched.stateHash()); // watching changes nothing
}

void liveTraffic(int population, uint64_t seed, SimTime sample);

/// Junction releases are deterministic, FIFO on a directed lane and green for that approach.
void traffic() {
    // Real parking diagonal from the regional seed-1 odometer regression.
    // Require the exact same binary64 length on all supported compilers.
    constexpr double diagonal = 0x1.e999999999a00p+2;
    CHECK(trackSegmentLength(diagonal, -diagonal) == 0x1.5a331120344abp+3);
    CHECK(trackSegmentLength(-diagonal, diagonal) == 0x1.5a331120344abp+3);
    CHECK(trackSegmentLength(-3, 4) == 5);
    CHECK(trackSegmentLength(-diagonal, 0) == diagonal && trackSegmentLength(0, -diagonal) == diagonal);
    CHECK(trackSegmentLength(0, 0) == 0);
    World tiny;
    tiny.nodes = {{0, 0, 0, {0, 1, 2}}, {-100, 0, 0, {0}}, {0, -100, 0, {1}}, {100, 0, 0, {2}}};
    Edge road;
    road.from = 1;
    road.to = 0;
    road.kind = RoadKind::Arterial;
    tiny.edges.push_back(road);
    road.from = 2;
    tiny.edges.push_back(road);
    road.from = 3;
    tiny.edges.push_back(road);
    CHECK(signalised(tiny, 0) && !signalised(tiny, 1));
    CHECK(nextSignalGreen(0, 0, 16) == 16 && nextSignalGreen(0, 0, 17) == 40);
    CHECK(nextSignalGreen(0, 1, 17) == 20 && nextSignalGreen(0, 1, 37) == 60);
    const SimTime first = reserveTrafficRelease(tiny, 0, 1, 17); // red
    const SimTime second = reserveTrafficRelease(tiny, 0, 1, 18);
    const SimTime opposite = reserveTrafficRelease(tiny, 2, 3, 18);
    const SimTime perpendicular = reserveTrafficRelease(tiny, 1, 2, 18);
    CHECK(first == 40 && second == 43 && opposite == 46 && perpendicular == 20);
    CHECK(reserveTrafficRelease(tiny, 0, 0, 19) == 19); // other direction: independent lane
    tiny.edges[1].kind = RoadKind::Water;
    CHECK(reserveTrafficRelease(tiny, 1, 2, 19) == 19);

    // A red approach must actually stop, and a queued follower must not share
    // the lead's position. Different connector lengths are accounted for.
    const auto leader = freeTrafficMotion(0, 17, 40, 100);
    const auto follower = followTrafficMotion(freeTrafficMotion(3, 18, 43, 105), leader, 9);
    const auto third = followTrafficMotion(freeTrafficMotion(6, 19, 46, 90), follower, 12);
    CHECK(trafficDistance(leader, 20) == 100 && trafficDistance(leader, 39) == 100);
    CHECK(trafficDistance(follower, 25) == 96 && trafficDistance(follower, 39) == 96);
    CHECK(trafficDistance(third, 25) == 69 && trafficDistance(third, 39) == 69);
    CHECK(trafficDistance(follower, 43) == 105 && trafficDistance(third, 46) == 90);
    CHECK(trafficDistance(leader, 16.5) - trafficDistance(leader, 16) >
          trafficDistance(leader, 17.5) - trafficDistance(leader, 17));
    for (double t = 6; t < 46; t += 0.125) {
        const double a = trafficDistance(leader, t), b = trafficDistance(follower, t), c = trafficDistance(third, t);
        if (t < 40 && b > 0) CHECK((105 - b) - (100 - a) >= 9 - 1e-7);
        if (t < 43 && c > 0) CHECK((90 - c) - (105 - b) >= 12 - 1e-7);
        CHECK(b >= trafficDistance(follower, t - 0.125) - 1e-7);
        CHECK(c >= trafficDistance(third, t - 0.125) - 1e-7);
    }
    // A free-flow vehicle does not gain a red wait; a long bus in a queue
    // requires more space than a sedan. Reservation timing stays the same.
    const auto free = freeTrafficMotion(2, 9, 9, 70);
    CHECK(free.size() == 2 && trafficDistance(free, 5.5) == 35);
    const auto bus = followTrafficMotion(freeTrafficMotion(4, 18, 43, 105), leader, 14);
    CHECK(trafficDistance(bus, 30) == 91 && trafficDistance(bus, 43) == 105);
    // Behind a faster vehicle nobody goes faster than their own can; they arrive later and never get closer than allowed.
    const std::vector<TrafficKnot> quick{{0, 0}, {4, 40}, {14, 390}, {20, 400}};
    auto slow = quick;
    CHECK(limitTrafficSpeed(slow, 25) && slow.back().metres == 400 && slow.back().time > 20 - 1e-9);
    for (double t = 0.25; t < 30; t += 0.25) {
        CHECK(trafficDistance(slow, t) - trafficDistance(slow, t - 0.25) <= 25 * 0.25 + 1e-6);
        CHECK(trafficDistance(slow, t) <= trafficDistance(quick, t) + 1e-6);
    }
    auto same = quick;
    CHECK(!limitTrafficSpeed(same, 36) && same.size() == quick.size());
    liveTraffic(500, 21, 5);
}

void trafficStress() { liveTraffic(2000, 43, 1); }

/// Use actual world journeys, not a synthetic convoy alone.
void liveTraffic(int population, uint64_t seed, SimTime sample) {
    Simulation s, copy;
    Scenario sc = quiet();
    sc.civilians = population;
    CHECK(s.create(sc, seed).empty());
    int delayed = 0, seen = 0, stationary = 0, queuePairs = 0, overlaps = 0, entryBlocked = 0;
    size_t largestPlan = 0;
    bool saved = false;
    s.advanceTo(5 * kHour);
    while (s.w.now < 11 * kHour) {
        s.advance(sample);
        std::map<std::pair<Id, Id>, std::set<SimTime>> slots;
        std::map<std::pair<Id, Id>, std::vector<const Mover*>> lanes;
        for (const auto& m : s.w.movers) {
            if (!m.active || m.stage != Stage::Network || m.step >= sizeOf(m.path)) continue;
            const Id edge = at(m.path, m.step);
            const Edge& e = at(s.w.edges, edge);
            if (m.mode != TravelMode::Drive || e.kind == RoadKind::Water) {
                CHECK(m.trafficDelay == 0 && m.trafficMotion.empty());
                continue;
            }
            ++seen;
            delayed += m.trafficDelay > 0;
            CHECK(m.trafficMotion.size() >= 2);
            if (!m.trafficMotion.empty()) {
                const auto& p = m.trafficMotion;
                largestPlan = std::max(largestPlan, p.size());
                CHECK(p.front().time == m.entered && p.front().metres == 0 && p.back().time == m.leaves);
                for (size_t i = 1; i < p.size(); ++i) CHECK(p[i].time > p[i - 1].time && p[i].metres >= p[i - 1].metres - 1e-7);
                const double now = static_cast<double>(s.w.now);
                const double pos = trafficDistance(p, now);
                if (s.w.now + 1 < m.leaves && pos > 0 && std::abs(pos - trafficDistance(p, now + 1)) < 1e-8) {
                    ++stationary;
                    double x, y, h, x2, y2, h2;
                    s.moverPosition(m, x, y, h);
                    ++s.w.now; // inspect the same immutable stretch a second later, without processing events
                    s.moverPosition(m, x2, y2, h2);
                    --s.w.now;
                    CHECK(std::hypot(x - x2, y - y2) < 1e-7);
                }
                lanes[{edge, m.node}].push_back(&m);
            }
            const Id to = e.from == m.node ? e.to : e.from;
            if ((e.kind == RoadKind::Street || e.kind == RoadKind::Arterial) && signalised(s.w, to)) {
                const int axis = signalAxis(at(s.w.nodes, m.node), at(s.w.nodes, to));
                CHECK(nextSignalGreen(to, axis, m.leaves) == m.leaves);
            }
            auto& lane = slots[{edge, m.node}];
            const auto next = lane.lower_bound(m.leaves);
            CHECK(next == lane.end() || *next - m.leaves >= kTrafficHeadway);
            CHECK(next == lane.begin() || m.leaves - *std::prev(next) >= kTrafficHeadway);
            lane.insert(m.leaves);
        }
        for (auto& [key, lane] : lanes) {
            const Edge& e = at(s.w.edges, key.first);
            const double usable = e.length - 2 * std::min(9.0, e.length * 0.3);
            const auto remaining = [&](const Mover* m) {
                return m->trafficMotion.back().metres - trafficDistance(m->trafficMotion, static_cast<double>(s.w.now));
            };
            const auto length = [&](const Mover* m) {
                return m->vehicle == kNone ? 4.7 : vehicleLength(at(s.w.vehicles, m->vehicle).kind);
            };
            std::sort(lane.begin(), lane.end(), [](const Mover* a, const Mover* b) { return a->leaves < b->leaves; });
            for (size_t i = 1; i < lane.size(); ++i) {
                const double lead = remaining(lane[i - 1]), follow = remaining(lane[i]);
                if (follow >= usable || lead >= usable) {
                    ++entryBlocked;
                    continue;
                } // connectors/overflow aren't solved
                ++queuePairs;
                double x1, y1, h1, x2, y2, h2;
                s.moverPosition(*lane[i - 1], x1, y1, h1);
                s.moverPosition(*lane[i], x2, y2, h2);
                CHECK(std::abs(std::hypot(x2 - x1, y2 - y1) - std::abs(follow - lead)) < 1e-6);
                overlaps += follow - lead < (length(lane[i - 1]) + length(lane[i])) / 2.0 + 2.0 - 1e-6;
            }
        }
        if (!saved && stationary > 0) {
            CHECK(copy.load(s.save()).empty() && copy.stateHash() == s.stateHash());
            if (sample == 5) {
                // A v6-shaped snapshot has no trajectory data; inflight journeys
                // retain their old position function, and financial history is intact.
                Simulation v6, migrated;
                CHECK(v6.load(s.save()).empty());
                v6.w.saveVersion = 6;
                for (auto& m : v6.w.movers) m.trafficMotion.clear();
                for (auto& e : v6.w.edges) e.trafficTail = {kNone, kNone};
                v6.w.agencies[0].spentTraining = 1234.5;
                v6.w.agencies[0].legacyTrainingLedger = 4321.5;
                std::string prior = v6.save();
                for (const std::string field : {",\"traffic_motion\":[]", ",\"traffic_tail\":[-1,-1]"}) {
                    size_t pos;
                    while ((pos = prior.find(field)) != std::string::npos) prior.erase(pos, field.size());
                }
                CHECK(migrated.load(prior).empty() && migrated.w.saveVersion == kSaveVersion && migrated.w.migratedFrom == 6);
                CHECK(migrated.w.agencies[0].spentTraining == 1234.5 && migrated.w.agencies[0].legacyTrainingLedger == 4321.5);
                for (Id id = 0; id < sizeOf(v6.w.movers); ++id) {
                    const auto& m = at(v6.w.movers, id);
                    if (!m.active) continue;
                    double x, y, h, x2, y2, h2;
                    v6.moverPosition(m, x, y, h);
                    migrated.moverPosition(at(migrated.w.movers, id), x2, y2, h2);
                    CHECK(x == x2 && y == y2 && h == h2);
                }
                CHECK(v6.w.edges.size() == migrated.w.edges.size());
                for (size_t i = 0; i < v6.w.edges.size(); ++i)
                    CHECK(v6.w.edges[i].trafficNext == migrated.w.edges[i].trafficNext);
                // A present-format save of the migrated world is stable.
                Simulation reloaded;
                CHECK(reloaded.load(migrated.save()).empty() && reloaded.stateHash() == migrated.stateHash());
            }
            saved = true;
        }
    }
    CHECK(seen > 100 && delayed > 50 && stationary > 50 && queuePairs > 0 && overlaps == 0 && saved);
    const uint64_t beforeView = s.stateHash();
    Json layout, state;
    std::string error;
    CHECK(parseJson(mapJson(s), layout, error) && parseJson(stateJson(s), state, error));
    const Json* locations = layout.find("traffic_signals");
    const Json* phases = state.find("traffic_signals");
    CHECK(locations && phases && !locations->items.empty() && locations->items.size() == phases->items.size());
    if (locations && phases && locations->items.size() == phases->items.size())
        for (size_t i = 0; i < locations->items.size(); ++i) {
            const Id node = static_cast<Id>(locations->items[i].find("node")->asInt());
            const auto& phase = phases->items[i];
            const int green = nextSignalGreen(node, 0, s.w.now) == s.w.now   ? 0
                              : nextSignalGreen(node, 1, s.w.now) == s.w.now ? 1
                                                                             : -1;
            CHECK(phase.find("node")->asInt() == node && phase.find("green_axis")->asInt() == green);
        }
    CHECK(s.stateHash() == beforeView);
    if (saved) {
        copy.advanceTo(s.w.now);
        CHECK(copy.stateHash() == s.stateHash());
    }
    std::printf("  %d delayed of %d network driver observations; %d stationary; %d in-lane pairs, %d gap violations; %d "
                "connector/overflow pairs excluded; max %zu knots\n",
                delayed, seen, stationary, queuePairs, overlaps, entryBlocked, largestPlan);
    consistent(s);
}

// A directional obstruction affects land vehicles without closing the road,
// touching the opposite lane, walk routing, or depending on observer state.
// Geometry is verified separately from the legacy directional delay costs.
void clearance() {
    using physics::Footprint;
    using physics::sweepVehicle;
    const auto stop = physics::forecastBraking(12, 40, 3, 1, 1);
    CHECK(stop && stop->canStop && stop->stoppingDistance == 36 && stop->stoppingSeconds == 5);
    const auto close = physics::forecastBraking(12, 30, 3, 1, 1);
    CHECK(close && !close->canStop);
    const auto overlap = physics::forecastBraking(0, 0, 3, 0, 1);
    CHECK(overlap && !overlap->canStop);
    CHECK(!physics::forecastBraking(10, 20, 0, 1, 1));
    CHECK(!physics::forecastBraking(-1, 20, 3, 1, 1));
    CHECK(!physics::forecastBraking(10, -1, 3, 1, 1));
    const Footprint car{0, 0, 0, 2.35, 0.95};
    const auto near = [](const std::optional<double>& hit, double expected) { return hit && std::abs(*hit - expected) < 0.003; };
    std::printf("  backend: %s\n", physics::vehicleSweepBackend());
    if (std::getenv("METRO_EXPECT_JOLT")) CHECK(std::string(physics::vehicleSweepBackend()) == "jolt-native-5.3.0");
    CHECK(near(sweepVehicle(car, 20, 0, {10, 0, 0, 2.35, 0.95}), (10 - 4.7) / 20));
    CHECK(!sweepVehicle(car, 20, 0, {10, 4, 0, 2.35, 0.95}));
    CHECK(near(sweepVehicle(car, 20, 0, {10, 0, 1.5707963268, 2.35, 0.95}), (10 - 3.3) / 20));
    CHECK(!sweepVehicle(car, 4, 0, {10, 0, 0, 2.35, 0.95}));
    CHECK(near(sweepVehicle(car, -10, 0, {1, 0, 0, 2.35, 0.95}), 0));
    CHECK(!sweepVehicle(car, 0, 0, {10, 0, 0, 2.35, 0.95}));
    CHECK(!sweepVehicle(car, 20, 0, {10, 0, 0, -1, 0.95}));
    // Independent analytical swept separating axes vs native narrow phase:
    // rotated original boxes, hit/miss and large world coordinates.
    for (int k = 0; k < 128; ++k) {
        const double heading = k * 0.11;
        const Footprint a{50000, -60000, heading, 2.35, 0.95};
        const double ux = std::cos(heading), uy = std::sin(heading), side = k % 2 ? 0.1 : 8;
        const Footprint b{a.x + ux * 12 - uy * side, a.y + uy * 12 + ux * side, heading + k * 0.37, 3.1, 1.2};
        const auto ref = physics::sweepReference(a, ux * 30, uy * 30, b);
        const auto hit = sweepVehicle(a, ux * 30, uy * 30, b);
        CHECK(bool(ref) == bool(hit));
        if (ref && hit) CHECK(std::abs(*ref - *hit) < 0.003);
    }

    Simulation base, s, copy;
    CHECK(base.create(quiet(), 21).empty());
    Id edge = kNone;
    for (Id i = 0; i < sizeOf(base.w.edges); ++i) {
        const auto& e = at(base.w.edges, i);
        if (e.kind == RoadKind::Street && e.length > 40) {
            edge = i;
            break;
        }
    }
    CHECK(edge != kNone);
    if (edge == kNone) return;
    const auto& e = at(base.w.edges, edge);
    const auto& a = at(base.w.nodes, e.from);
    const auto& b = at(base.w.nodes, e.to);
    const double ux = (b.x - a.x) / e.length, uy = (b.y - a.y) / e.length;
    const double offset = laneOffset(e.kind), h = std::atan2(uy, ux);
    // Remove unrelated unparked test fixtures and place two real private
    // vehicle identities at distinct positions in the authoritative save.
    for (auto& v : base.w.vehicles)
        if (v.place.kind == PlaceKind::Point && v.mover == kNone) v.place = {PlaceKind::Node, v.place.id};
    std::vector<Id> ids;
    for (auto& v : base.w.vehicles) {
        if (ids.size() == 2) break;
        if (v.kind != VehicleKind::Sedan || v.mover != kNone || v.place.kind != PlaceKind::Space) continue;
        const double t = ids.empty() ? e.length * 0.35 : e.length * 0.65;
        const double lateral = ids.empty() ? offset : 0;
        // Second car is across both lanes, not assigned to either lane centre.
        v.place = {PlaceKind::Point, t < e.length / 2 ? e.from : e.to, a.x + ux * t - uy * lateral, a.y + uy * t + ux * lateral,
                   h + (ids.empty() ? 0 : 1.5707963267948966)};
        ids.push_back(v.id);
    }
    CHECK(ids.size() == 2);
    if (ids.size() != 2) return;
    CHECK(s.load(base.save()).empty());
    const auto before = s.stateHash();
    auto forward = s.roadClearance(edge, e.from);
    auto reverse = s.roadClearance(edge, e.to);
    CHECK(forward.valid && reverse.valid);
    CHECK(forward.contacts.size() == 2 && reverse.contacts.size() == 1);
    CHECK(s.stationaryObstructions(edge, e.from) == 2 && s.stationaryObstructions(edge, e.to) == 1);
    CHECK(s.obstructionDelay(edge, e.from) == 40 && s.obstructionDelay(edge, e.to) == 20);
    if (forward.contacts.size() == 2 && reverse.contacts.size() == 1) {
        CHECK(forward.contacts[0].vehicle == ids[0] && forward.contacts[1].vehicle == ids[1]);
        CHECK(forward.contacts[0].distance < forward.contacts[1].distance);
        CHECK(reverse.contacts[0].vehicle == ids[1]);
        CHECK(forward.contacts[0].distance >= 0 && forward.contacts[1].distance <= forward.length);
    }
    auto excluded = s.roadClearance(edge, e.from, VehicleKind::Sedan, ids[0]);
    CHECK(excluded.contacts.size() == 1 && excluded.contacts[0].vehicle == ids[1]);
    CHECK(!s.roadClearance(-1, e.from).valid && !s.roadClearance(edge, -1).valid);
    CHECK(!s.roadClearance(edge, e.from, VehicleKind::PatrolBoat).valid);
    Json view;
    std::string error;
    CHECK(parseJson(detailJson(s, "road_clearance", edge), view, error));
    const auto* directions = view.find("directions");
    CHECK(directions && directions->items.size() == 2);
    if (directions && !directions->items.empty()) {
        const Json* contacts = directions->items[0].find("contacts");
        CHECK(contacts && !contacts->items.empty());
        if (contacts && !contacts->items.empty()) {
            const Json* forecast = contacts->items[0].find("braking_forecast");
            CHECK(forecast && forecast->find("can_stop") && forecast->find("stopping_distance_m"));
        }
    }
    CHECK(view.find("backend") && view.find("backend")->asString() == physics::vehicleSweepBackend());
    CHECK(s.stateHash() == before);
    CHECK(copy.load(s.save()).empty() && copy.stateHash() == before);
    CHECK(detailJson(copy, "road_clearance", edge) == detailJson(s, "road_clearance", edge));
    // A live city is read without mutating or advancing the clock.
    copy.advanceTo(8 * kHour);
    const auto liveHash = copy.stateHash();
    int hits = 0;
    for (Id i = 0; i < sizeOf(copy.w.edges); ++i) {
        const auto& road = at(copy.w.edges, i);
        for (Id from : {road.from, road.to}) {
            const auto scan = copy.roadClearance(i, from);
            if (road.kind == RoadKind::Water) CHECK(!scan.valid);
            CHECK(static_cast<int>(scan.contacts.size()) == copy.stationaryObstructions(i, from));
            for (const auto& hit : scan.contacts) {
                ++hits;
                CHECK(hit.distance >= 0 && hit.distance <= scan.length);
                CHECK(at(copy.w.vehicles, hit.vehicle).mover == kNone);
                CHECK(at(copy.w.vehicles, hit.vehicle).place.kind == PlaceKind::Point);
            }
        }
    }
    CHECK(copy.stateHash() == liveHash);
    std::printf("  live snapshot: %d contact observations across directed roads\n", hits);
}

void obstructions() {
    Simulation base;
    CHECK(base.create(quiet(), 21).empty());
    const auto initialHash = base.stateHash();
    Id selected = kNone;
    std::vector<Id> alternate;
    for (Id id = 0; id < sizeOf(base.w.edges); ++id) {
        const auto& e = at(base.w.edges, id);
        if (e.kind > RoadKind::Arterial || e.length < 65 || base.stationaryObstructions(id, e.from) ||
            base.stationaryObstructions(id, e.to))
            continue;
        if (base.findPath(e.from, e.to, false, false, true) != std::vector<Id>{id}) continue;
        base.closeEdge(id);
        auto alt = base.findPath(e.from, e.to, false, false, true);
        base.openEdge(id);
        if (!alt.empty() && base.pathSeconds(alt, false) < base.edgeSeconds(e) + 80) {
            selected = id;
            alternate = std::move(alt);
            break;
        }
    }
    CHECK(selected != kNone);
    if (selected == kNone) return;
    const auto& e = at(base.w.edges, selected);
    const Id from = e.from, to = e.to;
    const auto& a = at(base.w.nodes, from);
    const auto& b = at(base.w.nodes, to);
    const double ux = (b.x - a.x) / e.length, uy = (b.y - a.y) / e.length, off = laneOffset(e.kind);
    const auto walk = base.findPath(from, to, false, false);
    const auto reverse = base.findPath(to, from, false, false, true);
    int placed = 0;
    std::vector<Id> stopped;
    for (auto& v : base.w.vehicles) {
        if (placed == 6) break;
        if (!isPrivate(v.kind) || v.place.kind != PlaceKind::Space || v.mover != kNone) continue;
        const double t = 12 + (e.length - 24) * placed / 5.0;
        v.place = {PlaceKind::Point, t < e.length / 2 ? from : to, a.x + ux * t - uy * off, a.y + uy * t + ux * off,
                   std::atan2(uy, ux)};
        v.status = VehicleStatus::AwaitingRepair;
        stopped.push_back(v.id);
        ++placed;
    }
    CHECK(placed == 6);
    Simulation blocked;
    CHECK(blocked.load(base.save()).empty());
    CHECK(blocked.stationaryObstructions(selected, from) == placed);
    CHECK(blocked.stationaryObstructions(selected, to) == 0);
    CHECK(blocked.obstructionDelay(selected, from) == 120 && blocked.obstructionDelay(selected, to) == 0);
    CHECK(blocked.findPath(from, to, false, false, true) == alternate);
    CHECK(blocked.findPath(from, to, false, false) == walk);
    CHECK(blocked.findPath(to, from, false, false, true) == reverse);
    CHECK(at(blocked.w.edges, selected).closures == 0);
    Json state;
    std::string error;
    const auto hash = blocked.stateHash();
    CHECK(parseJson(stateJson(blocked), state, error));
    const auto* roads = state.find("road_obstructions");
    CHECK(roads && roads->items.size() == blocked.w.edges.size());
    if (roads && roads->items.size() == blocked.w.edges.size()) {
        const auto& lane = at(roads->items, selected);
        CHECK(lane.items.size() == 2 && lane.items[0].asInt() == 6 && lane.items[1].asInt() == 0);
    }
    CHECK(blocked.stateHash() == hash);
    // Earlier saves regenerate exactly the same derived road occupancy.
    base.w.saveVersion = 8;
    Simulation migrated;
    CHECK(migrated.load(base.save()).empty() && migrated.w.migratedFrom == 8);
    CHECK(migrated.stationaryObstructions(selected, from) == placed);
    // Test a removal using the same load path as the normal save round trip.
    for (Id v : stopped) at(base.w.vehicles, v).place = {PlaceKind::Node, from};
    Simulation clear;
    CHECK(clear.load(base.save()).empty() && clear.stationaryObstructions(selected, from) == 0);
    CHECK(clear.findPath(from, to, false, false, true) == std::vector<Id>{selected});
    CHECK(blocked.create(quiet(), 21).empty() && blocked.stateHash() == initialHash);

    // Also exercise the live city: ordinary service stops and departures
    // update the index. The saved world is an independent index rebuild.
    Simulation live, copy;
    CHECK(live.create(quiet(), 43).empty());
    live.advanceTo(5 * kHour);
    int delayed = 0, moving = 0, indexed = 0;
    bool saved = false;
    while (live.w.now < 11 * kHour) {
        live.advance(5);
        for (const auto& m : live.w.movers) {
            if (!m.active || m.stage != Stage::Network || m.step >= sizeOf(m.path)) continue;
            if (m.mode != TravelMode::Drive || at(live.w.edges, at(m.path, m.step)).kind == RoadKind::Water) {
                CHECK(m.obstructionDelay == 0);
                continue;
            }
            ++moving;
            if (!m.obstructionDelay) continue;
            ++delayed;
            CHECK(m.obstructionDelay > 0 && m.obstructionDelay <= 120 && m.obstructionDelay % 20 == 0);
            CHECK(m.leaves - m.entered > m.obstructionDelay);
            if (!saved) {
                CHECK(copy.load(live.save()).empty() && copy.stateHash() == live.stateHash());
                saved = true;
            }
        }
        if (live.w.now % (30 * kMinute) == 0) {
            Simulation rebuilt;
            CHECK(rebuilt.load(live.save()).empty());
            for (Id id = 0; id < sizeOf(live.w.edges); ++id) {
                const auto& way = at(live.w.edges, id);
                for (Id end : {way.from, way.to}) {
                    const int n = live.stationaryObstructions(id, end);
                    CHECK(n >= 0 && n == rebuilt.stationaryObstructions(id, end));
                    indexed += n;
                }
            }
        }
    }
    CHECK(saved && moving > 100 && delayed > 0 && indexed > 0);
    if (saved) {
        copy.advanceTo(live.w.now);
        CHECK(copy.stateHash() == live.stateHash());
    }
    std::printf("  %d delayed of %d land-driver observations; %d indexed stops across snapshots\n", delayed, moving, indexed);
    consistent(live);
}

/// A natural regional week must preserve the same physical identities and state across accelerated advances.
void regionalLife() {
    Simulation live, restored;
    CHECK(live.create(scenario("metropolitan_region.json"), 9).empty());
    CHECK(live.w.regional.enabled && live.w.regional.networks.size() >= 2);
    for (int day = 0; day < 7; ++day) {
        live.advance(kDay);
        consistent(live);
        if (day == 2) CHECK(restored.load(live.save()).empty());
    }
    restored.advance(4 * kDay);
    CHECK(live.save() == restored.save());
    CHECK(!live.w.regional.gatherings.empty());
    CHECK(!live.w.regional.collisions.empty());
    CHECK(!live.w.regional.reports.empty());
    CHECK(live.w.regional.brief.at == live.w.now);
    for (const auto& collision : live.w.regional.collisions) {
        CHECK(at(live.w.vehicles, collision.vehicle).owner == collision.driver);
        CHECK(collision.incident >= 0 && collision.incident < sizeOf(live.w.incidents));
        if (collision.injured) CHECK(at(live.w.civilians, collision.driver).injuries > 0);
        if (collision.admitted) CHECK(collision.treated >= at(live.w.incidents, collision.incident).created);
    }
    for (const auto& gathering : live.w.regional.gatherings) {
        CHECK(at(live.w.scenario.incidentTypes, at(live.w.incidents, gathering.incident).type).lawful);
        std::set<Id> unique;
        for (const auto& member : gathering.members) {
            CHECK(unique.insert(member.civilian).second);
            CHECK(member.agitation >= 0 && member.agitation <= 1);
            if (gathering.closed) CHECK(member.departed);
        }
    }

    // An isolated, lawful gathering is not reclassified by time or by the mere presence of different intentions.
    // Inject one observed individual disorder event as a test fixture, and require a separate incident.
    Scenario quietRegion = scenario("metropolitan_region.json");
    quietRegion.tuning.incidentRate = 0;
    Simulation assembly;
    CHECK(assembly.create(quietRegion, 9).empty());
    const Id protest = assembly.typeIndex("peaceful_demonstration");
    const Id incident = assembly.createIncident(protest, 0, 0.5);
    assembly.advance(30 * kMinute);
    CHECK(assembly.w.incidents.size() == 1);
    auto& crowd = assembly.w.regional.gatherings.front();
    const auto participant = std::find_if(crowd.members.begin(), crowd.members.end(), [&](const CrowdMember& m) {
        return !m.departed && at(assembly.w.civilians, m.civilian).state == CivilianState::Gathering;
    });
    CHECK(participant != crowd.members.end());
    if (participant != crowd.members.end()) {
        participant->disorder = true;
        assembly.advance(10 * kMinute);
        CHECK(at(assembly.w.incidents, incident).type == protest);
        CHECK(std::count_if(assembly.w.incidents.begin(), assembly.w.incidents.end(), [&](const Incident& i) {
                  return i.parent == incident && i.type == assembly.typeIndex("civil_disturbance");
              }) == 1);
        assembly.advance(20 * kMinute);
        CHECK(std::count_if(assembly.w.incidents.begin(), assembly.w.incidents.end(), [&](const Incident& i) {
                  return i.parent == incident && i.type == assembly.typeIndex("civil_disturbance");
              }) == 1);
    }
}

/// Months of ordinary life leave nothing lost, doubled or stuck.
void endurance() {
    Simulation s;
    CHECK(s.create(scenario(), 3).empty());
    for (int d = 0; d < 60; ++d) {
        s.advance(kDay);
        if (d % 5 == 0) consistent(s);
    }
    consistent(s);
    int abandoned = 0;
    for (const auto& v : s.w.vehicles)
        abandoned += v.mover == kNone && v.place.kind == PlaceKind::Point && v.agency != kNone && !isVessel(v.kind) &&
                     v.unit == kNone && s.w.now - v.stood > 2 * kDay;
    CHECK(abandoned == 0);
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::map<std::string, void (*)()> groups{{"commute", commute},
                                                   {"continuity", continuity},
                                                   {"shift", shift},
                                                   {"persistence", persistence},
                                                   {"breakdown", breakdown},
                                                   {"observers", observers},
                                                   {"migration", migration},
                                                   {"endurance", endurance},
                                                   {"traffic", traffic},
                                                   {"traffic_stress", trafficStress},
                                                   {"obstructions", obstructions},
                                                   {"clearance", clearance},
                                                   {"regional_life", regionalLife}};
    const auto g = groups.find(argv[2]);
    if (g == groups.end()) return 2;
    g->second();
    std::printf("%s: %d checks, %d failed\n", argv[2], checks, failures);
    return failures ? 1 : 0;
}
