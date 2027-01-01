// SPDX-License-Identifier: Apache-2.0
// Vehicles as physical things, drivers who mind each other, and what the emergency services do. The city is watched second by
// second, as a camera would see it.
#include "Emergency/Demonstration.h"
#include "Physics/Angle.h"
#include "Institutions/Fleet.h"
#include "Physics/VehicleDynamics.h"
#include "Transportation/LaneMotion.h"
#include "World/Simulation.h"
#include "World/Street.h"
#include "World/View.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace metro;

namespace {

std::atomic<int> failures = 0, checks = 0;
std::string dataFolder;
#define CHECK(cond)                                                                                                              \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(cond)) ++failures, failures < 30 ? std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond) : 0;             \
    } while (0)

std::string slurp(const std::string& name) {
    std::ifstream f(dataFolder + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
Simulation city(uint64_t seed, int vans = 0) {
    Scenario s;
    CHECK(loadScenario(slurp("town12.json"), slurp("incident_types.json"), s).empty());
    CHECK(attachMap(slurp("maps/town12.json"), s).empty());
    if (vans) s.tuning.deliveryVans = vans; // a busier afternoon
    Simulation sim;
    CHECK(sim.create(s, seed).empty());
    return sim;
}
Command order(CommandType type, Id a, Id b, double x) {
    Command c;
    c.type = type, c.a = a, c.b = b, c.x = x;
    return c;
}
bool same(const Simulation& a, const Simulation& b) { return a.stateHash() == b.stateHash(); }

/// Runs `body(seed)` for every seed, on a few threads.
void each(std::vector<uint64_t> seeds, const auto& body) {
    std::atomic<size_t> next = 0;
    std::vector<std::thread> all;
    for (int n = 0; n < 3; ++n)
        all.emplace_back([&] {
            for (size_t i; (i = next++) < seeds.size();) body(seeds[i]);
        });
    for (auto& t : all) t.join();
}

// --- Vehicles -------------------------------------------------------------------------------------------------------------

void dynamics() {
    using namespace physics;
    // Angle, cosine and sine, rounded correctly: every compiler has to find these very bits.
    constexpr double kAngles[][3] = {
        {0x0p+0, 0x1p+0, 0x0p+0},
        {0x1.999999999999ap-4, 0x1.fd712f9a817c1p-1, 0x1.98eaecb8bcb2cp-4},
        {-0x1.921fb54442d18p-1, 0x1.6a09e667f3bcdp-1, -0x1.6a09e667f3bccp-1},
        {0x1.921fb54442d18p+0, 0x1.1a62633145c07p-54, 0x1p+0},
        {0x1.921fb54442d18p+1, -0x1p+0, 0x1.1a62633145c07p-53},
        {-0x1.4p+1, -0x1.9a2f7ef858b7dp-1, -0x1.326af0dcfcab1p-1},
        {0x1.42p+5, -0x1.a93da7c8e5a41p-1, 0x1.1d281012357f2p-1},
        {-0x1.849p+9, -0x1.a0c81113b6624p-2, 0x1.d3ac15c06e916p-1},
        {0x1.81cd6c8b43958p+13, 0x1.6b94c3bbe24b8p-1, -0x1.687d5890974a5p-1},
    };
    for (const auto& [angle, c, s] : kAngles) CHECK(headingOf(angle).cos == c && headingOf(angle).sin == s);
    std::printf("  %-18s %7s %8s %9s %9s %8s %7s\n", "class", "kg", "0-50 s", "50-0 m", "turning m", "corner", "roll");
    const double dt = 0.01, fast = 50 / 3.6;
    std::map<VehicleKind, double> away, braking, circle;
    for (int i = 0; i < static_cast<int>(VehicleKind::Count); ++i) {
        const auto kind = static_cast<VehicleKind>(i);
        if (isVessel(kind) || isAircraft(kind)) continue; // not on wheels; see aviation_tests
        const VehicleSpec s = vehicleSpec(kind);
        VehicleBody b;
        VehicleControls go;
        go.throttle = 1;
        double t = 0;
        for (; b.forward() < fast && t < 60; t += dt) stepVehicle(s, b, go, 1, dt);
        CHECK(t < 60 && std::abs(b.y) < 1e-9);
        away[kind] = t;
        CHECK(b.pitch < 0); // the nose rises
        VehicleControls stop;
        stop.brake = 1;
        const double from = b.x;
        double dive = 0;
        for (double k = 0; b.speed() > 0.01 && k < 20; k += dt) stepVehicle(s, b, stop, 1, dt), dive = std::max(dive, b.pitch);
        braking[kind] = b.x - from;
        CHECK(dive > 0.002 && std::abs(braking[kind] - fast * fast / (2 * s.emergency)) < 1.5);
        // On snow the same stop takes more than twice as far.
        VehicleBody ice;
        ice.vx = fast;
        for (double k = 0; ice.speed() > 0.01 && k < 40; k += dt) stepVehicle(s, ice, stop, 0.4, dt);
        CHECK(ice.x > 2 * braking[kind]);
        // Full lock at walking pace: the circle it drives.
        VehicleBody c;
        VehicleControls turn;
        turn.steer = 1, turn.throttle = 0.12;
        double lowest = 1e9, highest = -1e9;
        for (double k = 0; k < 90; k += dt) {
            turn.throttle = c.forward() < 1.5 ? 0.3 : 0;
            stepVehicle(s, c, turn, 1, dt);
            if (k > 45) lowest = std::min(lowest, c.x), highest = std::max(highest, c.x);
        }
        circle[kind] = (highest - lowest) / 2;
        CHECK(std::abs(circle[kind] - s.turn) < 0.3);
        // The same wheel angle at speed: the tyres cannot hold it, and the body leans out of the curve.
        VehicleBody slide;
        slide.vx = 20;
        double most = 0;
        for (double k = 0; k < 1.5; k += dt) stepVehicle(s, slide, turn, 1, dt), most = std::max(most, slide.roll);
        CHECK(std::abs(slide.spin) * slide.speed() < s.grip * 1.3 && most > 0.005);
        // Backwards.
        VehicleBody back;
        VehicleControls reverse;
        reverse.throttle = -1;
        for (double k = 0; k < 3; k += dt) stepVehicle(s, back, reverse, 1, dt);
        CHECK(back.x < -0.5 && back.forward() < 0 && back.forward() > -6);
        std::printf("  %-18s %7.0f %8.1f %9.1f %9.1f %8.1f %7.3f\n", kVehicleKindNames[i], s.mass, away[kind], braking[kind],
                    circle[kind], cornerSpeed(s, 12), most);
    }
    CHECK(away[VehicleKind::PatrolCar] < away[VehicleKind::Sedan] && away[VehicleKind::Sedan] < away[VehicleKind::Ambulance] &&
          away[VehicleKind::Ambulance] < away[VehicleKind::FireEngine]);
    CHECK(braking[VehicleKind::PatrolCar] < braking[VehicleKind::FireEngine]);
    CHECK(circle[VehicleKind::Hatchback] < circle[VehicleKind::CityBus]);
}

void impacts() {
    using namespace physics;
    Rng r{12345};
    const auto energy = [](const VehicleSpec& s, const VehicleBody& b) {
        const double turn = s.mass * (s.length * s.length + s.width * s.width) / 12;
        return 0.5 * s.mass * (b.vx * b.vx + b.vy * b.vy) + 0.5 * turn * b.spin * b.spin;
    };
    int hits = 0;
    double worst = 0, sum = 0;
    int compared = 0;
    for (int n = 0; n < 4000; ++n) {
        const VehicleSpec sa = vehicleSpec(static_cast<VehicleKind>(r.between(0, 5)));
        const VehicleSpec sb = vehicleSpec(static_cast<VehicleKind>(r.between(8, 13)));
        VehicleBody a, b;
        a.heading = r.range(-3, 3);
        a.vx = r.range(-20, 20);
        a.vy = r.range(-20, 20);
        b.x = r.range(-6, 6);
        b.y = r.range(-6, 6);
        b.heading = r.range(-3, 3);
        b.vx = r.range(-20, 20);
        b.vy = r.range(-20, 20);
        const VehicleBody a0 = a, b0 = b;
        const Impact c = collideVehicles(sa, a, sb, b);
        if (!c.hit) {
            CHECK(a.vx == a0.vx && b.vx == b0.vx);
            continue;
        }
        ++hits;
        // Momentum stays, energy does not grow, and they no longer overlap.
        CHECK(std::abs(sa.mass * (a.vx - a0.vx) + sb.mass * (b.vx - b0.vx)) < 1e-5);
        CHECK(std::abs(sa.mass * (a.vy - a0.vy) + sb.mass * (b.vy - b0.vy)) < 1e-5);
        CHECK(energy(sa, a) + energy(sb, b) <= energy(sa, a0) + energy(sb, b0) + 1e-3);
        VehicleBody apart = b;
        apart.x += c.nx * 1e-6, apart.y += c.ny * 1e-6;
        CHECK(!collideVehicles(sa, a, sb, apart).hit);
        // The lighter one is thrown about more.
        if (c.closing > 0) CHECK((c.changeA < c.changeB) == (sa.mass > sb.mass) || std::abs(sa.mass - sb.mass) < 1);
#ifdef METRO_NATIVE_JOLT
        if (c.closing > 2 && c.depth < 0.12) {
            VehicleBody p = a0, q = b0;
            collideWithJolt(sa, p, sb, q);
            const double off = std::hypot(p.vx - a.vx, p.vy - a.vy), size = std::max(1.0, c.changeA);
            worst = std::max(worst, off / size), sum += off / size, ++compared;
        }
#endif
    }
    CHECK(hits > 500);
    // A car against something that cannot move.
    const VehicleSpec s = vehicleSpec(VehicleKind::Sedan);
    VehicleBody car, wall;
    car.vx = 14;
    wall.x = s.length - 0.1;
    collideVehicles(s, car, s, wall, true);
    CHECK(car.vx < 0 && car.vx > -4 && wall.vx == 0);
    std::printf("  %d impacts", hits);
    if (compared) {
        std::printf(", %d compared with Jolt: mean difference %.1f%%, largest %.0f%%", compared, 100 * sum / compared,
                    100 * worst);
        CHECK(sum / compared < 0.25);
    }
    std::printf("\n");
}

// --- Traffic --------------------------------------------------------------------------------------------------------------

/// Two boxes overlap by more than a touch.
bool overlapping(const Simulation& s, const Vehicle& a, const Vehicle& b, double slack) {
    physics::VehicleBody p, q;
    s.vehiclePosition(a, p.x, p.y, p.heading);
    s.vehiclePosition(b, q.x, q.y, q.heading);
    physics::VehicleSpec sa = vehicleSpec(a.kind), sb = vehicleSpec(b.kind);
    sa.length -= slack, sa.width -= slack, sb.length -= slack, sb.width -= slack;
    return physics::collideVehicles(sa, p, sb, q).hit;
}

void driving() {
    std::atomic<int> jumps = 0, sharp = 0, looks = 0, responses = 0;
    std::atomic<int64_t> yields = 0, passed = 0, walkers = 0, overtakings = 0, reroutes = 0;
    each({7, 21, 43}, [&](uint64_t seed) {
        Simulation s = city(seed, 160);
        s.advanceTo(kDay + 7 * kHour);
        const Id type = s.typeIndex("fire");
        std::map<Id, std::array<double, 4>> was; // x, y, speed, and the trip it belongs to
        bool saved = false;
        for (int n = 0; n < 80 * 60; ++n) {
            if (n % 900 == 60)
                CHECK(s.apply(order(CommandType::TriggerIncident, type, n / 900 % sizeOf(s.w.districts), 0.6)).empty());
            s.advance(1);
            int blue = 0;
            for (const auto& v : s.w.vehicles) {
                if (v.mover == kNone || isVessel(v.kind)) {
                    was.erase(v.id);
                    continue;
                }
                const Mover& m = at(s.w.movers, v.mover);
                if (m.stage == Stage::Network && m.path.empty()) { // cut off: on a detour outside the town, and not to be seen
                    CHECK(m.kind != MoverKind::Unit);
                    was.erase(v.id);
                    continue;
                }
                blue += m.priority && !m.swerves.empty();
                double x, y, h;
                s.vehiclePosition(v, x, y, h);
                const auto before = was.find(v.id);
                double speed = 0;
                if (before != was.end() && before->second[3] == v.mover * 1e6 + m.path.size() * 0.0) {
                    speed = std::hypot(x - before->second[0], y - before->second[1]);
                    ++looks;
                    jumps += speed > 1.02 * vehicleSpec(v.kind).top;
                    sharp += speed - before->second[2] > 9 || before->second[2] - speed > 14;
                } else if (before == was.end()) {
                    speed = 0;
                }
                was[v.id] = {x, y, speed, v.mover * 1e6};
            }
            responses += blue > 0;
            if (blue && !saved) { // in the middle of a response
                saved = true;
                Simulation copy;
                CHECK(copy.load(s.save()).empty() && same(copy, s));
                Simulation steps;
                CHECK(steps.load(s.save()).empty());
                copy.advance(20 * kMinute);
                for (int k = 0; k < 20 * 60; ++k) steps.advance(1);
                CHECK(same(copy, steps));
            }
        }
        const EmergencyStats& e = s.w.emergency.stats;
        yields += e.yields, passed += e.priorityCrossings, walkers += e.pedestrianStops, overtakings += e.overtakings;
        reroutes += e.queueReroutes;
        // Nobody waits for ever: every trip that began an hour ago has moved on.
        for (const auto& m : s.w.movers)
            if (m.active && m.stage == Stage::Network) CHECK(m.leaves - s.w.now < 20 * kMinute || m.path.empty());
    });
    std::printf("  %d observations: %d jumps, %d changes of speed beyond the tyres; seconds with a crew passing traffic %d\n",
                +looks, +jumps, +sharp, +responses);
    std::printf("  made way %d, red lights passed %d, stops for people on foot %d, overtakings %d, queues avoided %d\n",
                static_cast<int>(yields), static_cast<int>(passed), static_cast<int>(walkers), static_cast<int>(overtakings),
                static_cast<int>(reroutes));
    CHECK(looks > 10000 && jumps == 0 && sharp < looks / 200);
    CHECK(yields > 0 && passed > 0 && walkers > 0 && responses > 0);
}

void crashes() {
    std::atomic<int> total = 0, two = 0, hurt = 0, unhurt = 0, resting = 0, towed = 0, kinds[5] = {};
    each({3, 7, 11, 19, 23, 42}, [&](uint64_t seed) {
        Simulation s = city(seed, 120);
        s.advanceTo(kDay + 8 * kHour);
        const Id type = s.typeIndex("traffic_collision");
        size_t seen = s.w.emergency.crashes.size();
        std::map<Id, std::array<double, 3>> was;
        for (int n = 0; n < 3 * 3600; ++n) {
            if (n % 600 == 0 && n < 7200)
                CHECK(s.apply(order(CommandType::TriggerIncident, type, n / 600 % sizeOf(s.w.districts), 0.2 + 0.07 * (n / 600)))
                          .empty());
            const auto& all = s.w.emergency.crashes;
            for (; seen < all.size(); ++seen) {
                const Crash& c = all[seen];
                ++total, two += c.parties.size() > 1, ++kinds[idx(c.kind)];
                CHECK(c.seconds > 0 && c.seconds < 25 && !c.settled);
                std::set<Id> cars, people;
                for (const auto& p : c.parties) {
                    CHECK(cars.insert(p.vehicle).second);
                    CHECK(at(s.w.vehicles, p.vehicle).condition < 1);
                    p.harm > 0 ? ++hurt : ++unhurt;
                    if (p.civilian != kNone)
                        CHECK(people.insert(p.civilian).second &&
                              at(s.w.civilians, p.civilian).body.at.is(PlaceKind::Vehicle, p.vehicle));
                }
                if (total == 1) { // saved while they are still sliding
                    Simulation copy;
                    CHECK(copy.load(s.save()).empty() && same(copy, s));
                    Simulation steps;
                    CHECK(steps.load(s.save()).empty());
                    copy.advance(5 * kMinute);
                    for (int k = 0; k < 300; ++k) steps.advance(1);
                    CHECK(same(copy, steps));
                }
            }
            for (const auto& c : all)
                for (const auto& p : c.parties) {
                    if (s.w.now - c.t > 40) continue;
                    double x, y, h;
                    s.vehiclePosition(at(s.w.vehicles, p.vehicle), x, y, h);
                    const auto before = was.find(p.vehicle);
                    if (before != was.end() && before->second[2] == static_cast<double>(s.w.now - 1))
                        CHECK(std::hypot(x - before->second[0], y - before->second[1]) < 40);
                    was[p.vehicle] = {x, y, static_cast<double>(s.w.now)};
                }
            s.advance(1);
            for (const auto& c : all)
                if (c.settled && s.w.now - c.t == static_cast<SimTime>(std::ceil(c.seconds)) + 3 && c.parties.size() > 1) {
                    ++resting;
                    CHECK(!overlapping(s, at(s.w.vehicles, c.parties[0].vehicle), at(s.w.vehicles, c.parties[1].vehicle), 0.1));
                }
        }
        for (const auto& c : s.w.emergency.crashes)
            for (const auto& p : c.parties)
                for (const auto& line : at(s.w.vehicles, p.vehicle).history)
                    towed += line.find("recovered by") != std::string::npos;
    });
    std::printf("  %d collisions: %d rear end, %d opposing, %d with a parked car, %d alone, %d at a junction; %d hurt, %d "
                "unhurt; %d towed\n",
                +total, +kinds[0], +kinds[1], +kinds[2], +kinds[3], +kinds[4], +hurt, +unhurt, +towed);
    CHECK(total > 20 && two > 8 && hurt > 5 && unhurt > 5 && resting > 5 && towed > 5);
}

// --- Scenes, rescue and searches ----------------------------------------------------------------------------------------------

Id typeOf(const Simulation& sim, const std::string& key) {
    for (Id i = 0; i < sizeOf(sim.w.scenario.incidentTypes); ++i)
        if (at(sim.w.scenario.incidentTypes, i).key == key) return i;
    return kNone;
}
Id trigger(Simulation& sim, const std::string& key, double severity) {
    const Id made = sizeOf(sim.w.incidents), type = typeOf(sim, key);
    Id where = static_cast<Id>(sim.w.seed % sim.w.districts.size());
    const auto& kinds = at(sim.w.scenario.incidentTypes, type).districtKinds;
    for (const auto& d : sim.w.districts)
        if (std::count(kinds.begin(), kinds.end(), kDistrictKindNames[idx(d.kind)])) where = d.id;
    CHECK(sim.apply(order(CommandType::TriggerIncident, type, where, severity)).empty());
    return made;
}
const ControlledScene* sceneOf(const Simulation& sim, Id incident) {
    for (const auto& s : sim.w.emergency.scenes)
        if (s.incident == incident) return &s;
    return nullptr;
}

/// Every demonstration reaches its moment, is saved in the middle of the work, and ends the same way in both cities.
void demonstrate(const std::vector<std::string>& keys) {
    std::vector<uint64_t> numbers;
    for (size_t i = 0; i < keys.size(); ++i) numbers.push_back(i);
    each(numbers, [&](uint64_t i) {
        const Demonstration& d = *demonstration(keys[i]);
        Scenario s;
        CHECK(loadScenario(slurp("town12.json"), slurp("incident_types.json"), s).empty());
        CHECK(attachMap(slurp("maps/town12.json"), s).empty());
        prepareDemonstration(d, s);
        Simulation sim, again;
        CHECK(sim.create(s, 7).empty());
        const Staged stage = stageDemonstration(sim, d);
        CHECK(stage.reached && stage.incident != kNone);
        const double waited = static_cast<double>(sim.w.now - at(sim.w.incidents, stage.incident).created) / 60;
        CHECK(again.load(sim.save()).empty() && same(sim, again));
        CHECK(entitiesJson(sim, stage.x, stage.y, {}) == entitiesJson(again, stage.x, stage.y, {}));
        bool equal = true;
        for (int k = 0; k < 20 && equal; ++k) sim.advance(30 * kMinute), again.advance(30 * kMinute), equal = same(sim, again);
        CHECK(equal);
        const Incident& inc = at(sim.w.incidents, stage.incident);
        CHECK(inc.closed > 0);
        const ControlledScene* q = sceneOf(sim, stage.incident);
        CHECK(!q || q->stage == SceneStage::Over);
        std::printf("  %-16s %3.0f min to the moment, closed after %4.0f min%s\n", d.key, waited,
                    static_cast<double>(inc.closed - inc.created) / 60, equal ? "" : "; DIFFERENT after loading");
    });
}
void demos_a() { demonstrate({"response", "collision", "crime_scene", "missing_person"}); }
void demos_b() { demonstrate({"fire", "medical", "recovery", "rescue"}); }
void demos_air() { demonstrate({"air_rescue", "air_search"}); }

void scenes() {
    std::atomic<int> total = 0, secured = 0, stayed = 0, over = 0, notRecorded = 0, recorded = 0, lost = 0, filed = 0,
                     services = 0, several = 0, trapped = 0, freed = 0;
    each({1, 2, 3, 4, 5, 6}, [&](uint64_t seed) {
        Simulation base = city(seed, 120);
        base.advanceTo(33 * kHour + static_cast<SimTime>(seed) * 700);
        for (const char* key :
             {"traffic_collision", "homicide", "fire", "building_collapse", "industrial_accident", "flooding"}) {
            Simulation sim = base;
            const Id made = trigger(sim, key, 0.7);
            bool wasSecured = false, wasClosed = false, workAfter = false;
            for (const SimTime end = sim.w.now + 14 * kHour; sim.w.now < end;) {
                sim.advance(60);
                const ControlledScene* s = sceneOf(sim, made);
                if (!s) continue;
                wasSecured |= s->secured, wasClosed |= s->closed;
                workAfter |= at(sim.w.incidents, made).closed > 0 && s->stage != SceneStage::Over;
                if (s->stage == SceneStage::Over) break;
            }
            const ControlledScene* s = sceneOf(sim, made);
            CHECK(s != nullptr);
            if (!s) continue;
            ++total, secured += wasSecured, stayed += workAfter, over += s->stage == SceneStage::Over;
            CHECK(s->cost > 0 && !s->notes.empty() && !s->services.empty());
            if (s->stage == SceneStage::Over) { // everything has been taken away and the road is open
                for (const auto& i : s->items) CHECK(!i.there);
                CHECK(s->units.empty());
            }
            std::set<Id> agencies;
            for (const auto& k : s->services) {
                agencies.insert(k.agency);
                CHECK(k.leader != kNone);
            }
            services += sizeOf(s->services), several += agencies.size() > 1;
            int mine = 0;
            for (const auto& f : s->findings) {
                recorded += f.recorded, notRecorded += !f.recorded, lost += f.lost, mine += f.recorded;
                CHECK(!f.recorded || (f.found && f.by != kNone && !f.lost));
            }
            if (mine && std::string(key) == "homicide")
                for (const auto& v : sim.w.investigations) filed += v.incident == made && v.evidence > 0.2;
            for (const auto& k : sim.w.emergency.trapped)
                if (k.incident == made) ++trapped, freed += k.freed > 0;
        }
    });
    std::printf(
        "  %d scenes: %d secured, %d still worked at after the incident was closed, %d over; %d findings recorded, %d not, %d "
        "lost; %d with several agencies; %d trapped, %d freed; %d files with evidence\n",
        +total, +secured, +stayed, +over, +recorded, +notRecorded, +lost, +several, +trapped, +freed, +filed);
    CHECK(total == 36 && secured > 30 && over > 33 && stayed > 12 && several > 15 && filed >= 4);
    CHECK(recorded > 40 && notRecorded > 8); // investigators miss things
    CHECK(trapped > 8 && freed > trapped * 0.8);
}

void search() {
    std::atomic<int> total = 0, found = 0, alone = 0, suspended = 0, active = 0, clues = 0, wrong = 0;
    std::atomic<int64_t> minutes = 0, effort = 0;
    each({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, [&](uint64_t seed) {
        Simulation base = city(seed);
        base.advanceTo(33 * kHour + static_cast<SimTime>(seed) * 700);
        for (const char* key : {"missing_person", "lost_hiker", "missing_child"}) {
            Simulation sim = base;
            const Id made = trigger(sim, key, 0.6);
            for (const SimTime end = sim.w.now + 30 * kHour; sim.w.now < end;) {
                sim.advance(5 * kMinute);
                if (at(sim.w.incidents, made).closed) break;
            }
            const SearchEffort* s = nullptr;
            for (const auto& q : sim.w.emergency.searches)
                if (q.incident == made) s = &q;
            CHECK(s != nullptr);
            if (!s) continue;
            ++total;
            found += s->stage == SearchStage::Found, alone += s->stage == SearchStage::Returned;
            suspended += s->stage == SearchStage::Suspended, active += s->stage == SearchStage::Active;
            for (const auto& c : s->clues) ++clues, wrong += c.wrong;
            if (s->stage == SearchStage::Found) {
                CHECK(s->unitMinutes > 0 && s->ended > s->t);
                minutes += (s->ended - s->t) / 60;
            }
            effort += static_cast<int64_t>(s->unitMinutes);
        }
    });
    std::printf(
        "  %d searches: %d found after %.0f min on average, %d came back alone, %d suspended, %d still going on; %.1f crew "
        "hours each; %d reports, %d of them wrong\n",
        +total, +found, static_cast<double>(minutes) / std::max(1, +found), +alone, +suspended, +active,
        static_cast<double>(effort) / 60 / total, +clues, +wrong);
    CHECK(total == 36 && found > 18 && found < 36 && suspended > 0 && clues > 10 && wrong > 0 && minutes > 5 * found);
}

/// Second by second beside a crew: people leave by a door, walk, and never appear out of nothing or inside a vehicle.
void boarding() {
    std::atomic<int64_t> seen = 0, jumps = 0, through = 0, shared = 0, doors = 0, vanish = 0, seats = 0;
    each({1, 2, 3, 4, 5, 6}, [&](uint64_t seed) {
        Simulation sim = city(seed, 120);
        sim.advanceTo(33 * kHour + static_cast<SimTime>(seed) * 700);
        const char* kinds[] = {"traffic_collision", "homicide", "fire"};
        const Id made = trigger(sim, kinds[seed % 3], 0.7);
        std::map<int64_t, std::array<double, 2>> last;
        for (int second = 0; second < 40 * 60; ++second) {
            sim.advance(1);
            const ControlledScene* s = sceneOf(sim, made);
            if (!s) {
                last.clear();
                continue;
            }
            Json root;
            std::string error;
            CHECK(parseJson(entitiesJson(sim, s->x, s->y, {}), root, error));
            struct Car {
                double x, y, h, length, width;
                Id id;
            };
            std::vector<Car> cars;
            for (const auto& v : root.find("vehicles")->items) {
                const Vehicle& car = at(sim.w.vehicles, static_cast<Id>(v.find("id")->asInt()));
                doors += v.find("doors") != nullptr;
                if (car.place.kind == PlaceKind::Vehicle) continue;
                cars.push_back({v.find("x")->asDouble(), v.find("y")->asDouble(), v.find("h")->asDouble(),
                                vehicleLength(car.kind), vehicleWidth(car.kind), car.id});
            }
            std::map<int64_t, std::array<double, 2>> now;
            for (const auto& p : root.find("people")->items) {
                const int64_t key = p.find("key")->asInt();
                if (key % 4 != 2) continue; // officers
                const std::array<double, 2> me{p.find("x")->asDouble(), p.find("y")->asDouble()};
                if (std::hypot(me[0] - s->x, me[1] - s->y) > 90) continue;
                ++seen;
                bool boardingNow = false;
                for (const auto& b : sim.w.emergency.boardings) boardingNow |= b.who == key && sim.w.now <= b.to;
                if (const auto was = last.find(key); was != last.end())
                    jumps += std::hypot(me[0] - was->second[0], me[1] - was->second[1]) > 7;
                if (!boardingNow)
                    for (const auto& c : cars) {
                        const double dx = me[0] - c.x, dy = me[1] - c.y, a = dx * std::cos(c.h) + dy * std::sin(c.h),
                                     b = dy * std::cos(c.h) - dx * std::sin(c.h);
                        if (std::abs(a) < c.length / 2 - 0.3 && std::abs(b) < c.width / 2 - 0.25) {
                            ++through;
                            break;
                        }
                    }
                for (const auto& [other, place] : now)
                    shared += !boardingNow && std::hypot(me[0] - place[0], me[1] - place[1]) < 0.2;
                now[key] = me;
            }
            last = std::move(now);
            for (const auto& u : sim.w.units) { // one seat for one person
                if (u.incident != made || u.vehicle == kNone) continue;
                std::set<int> taken;
                for (Id p : u.crew) seats += !taken.insert(sim.seatOf(u.vehicle, 4 * int64_t{p} + 2)).second;
            }
        }
    });
    std::printf(
        "  %lld seconds of officers on foot: %lld jumps, %lld inside a vehicle, %lld on the same spot; doors open for %lld s\n",
        static_cast<long long>(seen), static_cast<long long>(jumps), static_cast<long long>(through),
        static_cast<long long>(shared), static_cast<long long>(doors));
    CHECK(seen > 5000 && doors > 50 && seats == 0);
    CHECK(jumps * 2000 <= seen && through * 200 <= seen && shared * 200 <= seen);
}

/// New vehicles belong to agencies, breakdowns are dealt with, and nothing waits for ever.
void upkeep() {
    std::atomic<int> breakdowns = 0, scenesOpen = 0, old = 0;
    each({1, 2, 3}, [&](uint64_t seed) {
        Simulation sim = city(seed, 120);
        for (const VehicleKind k : {VehicleKind::CommandVehicle, VehicleKind::ForensicVan, VehicleKind::RescueTruck}) {
            int n = 0;
            for (const auto& v : sim.w.vehicles)
                if (v.kind == k) {
                    ++n;
                    CHECK(v.agency != kNone && v.home != kNone);
                }
            CHECK(n > 0);
        }
        sim.advanceTo(12 * kDay);
        breakdowns += sim.w.emergency.stats.breakdowns;
        for (const auto& s : sim.w.emergency.scenes)
            if (s.stage != SceneStage::Over) ++scenesOpen, old += sim.w.now - s.t > 3 * kDay;
        for (const auto& u : sim.w.units) CHECK(u.incident == kNone || u.incident < sizeOf(sim.w.incidents));
    });
    std::printf("  36 days: %d breakdowns, %d scenes open at the end, %d of them for more than three days\n", +breakdowns,
                +scenesOpen, +old);
    CHECK(breakdowns > 0 && old == 0);
}

// --- What a player on foot sees of the city and leaves behind in it -----------------------------------------------------------

/// Everybody whom a camera can see is in one place: in a seat of their own or outside, never both.
void occupants() {
    int drivers = 0, officers = 0, several = 0;
    each({3, 11, 29}, [&](uint64_t seed) {
        Simulation s = city(seed);
        s.advance(7 * kHour + 40 * kMinute);
        EntityBudget all;
        all.radius = 1e6, all.maxPeople = all.maxVehicles = 100000;
        for (int k = 0; k < 20; ++k) {
            s.advance(7 * kMinute + 13);
            Json root;
            std::string error;
            CHECK(parseJson(entitiesJson(s, 0, 0, all), root, error));
            std::set<int64_t> seen;
            for (const auto& p : root.find("people")->items) CHECK(seen.insert(p.find("key")->asInt()).second);
            for (const auto& v : root.find("vehicles")->items) {
                const Json* in = v.find("aboard");
                if (!in) continue;
                std::set<int64_t> seats;
                several += in->items.size() > 1;
                for (const auto& p : in->items) {
                    const int64_t key = p.find("key")->asInt();
                    CHECK(seen.insert(key).second);
                    CHECK(seats.insert(p.find("seat")->asInt()).second);
                    const Id vehicle = static_cast<Id>(v.find("id")->asInt());
                    CHECK(s.seatOf(vehicle, key) == p.find("seat")->asInt());
                    key % 4 == 2 ? ++officers : ++drivers;
                }
            }
        }
    });
    std::printf("  seen in their seats: %d residents, %d officers; %d times more than one in a vehicle\n", drivers, officers,
                several);
    CHECK(drivers > 50 && officers > 50 && several > 20);
}

/// Somebody hurt by a player on foot is hurt in the city as well: an ambulance comes, a save keeps it, a replay repeats it.
void onFoot() {
    Simulation s = city(5);
    s.advance(9 * kHour);
    const auto report = [](int64_t who, double x) { return order(CommandType::ReportInjury, static_cast<Id>(who), kNone, x); };
    Id resident = kNone, officer = kNone, driver = kNone;
    for (int k = 0; k < 600 && (resident == kNone || officer == kNone || driver == kNone); ++k) {
        s.advance(kMinute);
        for (const auto& c : s.w.civilians) {
            if (c.body.mover == kNone) continue;
            const Mover& m = at(s.w.movers, c.body.mover);
            if (m.mode == TravelMode::Walk && s.w.now >= m.entered && resident == kNone) resident = c.id;
            if (m.mode == TravelMode::Drive && s.w.now >= m.entered) driver = c.id;
        }
        for (const auto& p : s.w.people)
            if (p.status == PersonStatus::Active && p.body.at.kind == PlaceKind::Point && p.body.mover == kNone) officer = p.id;
        if (resident != kNone) break;
    }
    CHECK(resident != kNone);
    if (resident == kNone) return;
    const uint64_t before = s.stateHash();
    const double nan = std::nan("");
    for (const auto& [who, x] : std::vector<std::pair<int64_t, double>>{{4 * int64_t{resident} + 1, nan},
                                                                        {4 * int64_t{resident} + 1, 1.5},
                                                                        {4 * int64_t{resident} + 1, 0.05},
                                                                        {4 * int64_t{resident}, 0.5},
                                                                        {4 * int64_t{resident} + 3, 0.5},
                                                                        {-3, 0.5},
                                                                        {4 * int64_t{sizeOf(s.w.civilians)} + 1, 0.5},
                                                                        {4 * int64_t{sizeOf(s.w.people)} + 2, 0.5}})
        CHECK(!s.apply(report(who, x)).empty());
    CHECK(driver == kNone || !s.apply(report(4 * int64_t{driver} + 1, 0.5)).empty()); // at the wheel
    CHECK(s.stateHash() == before);                                                   // whatever is refused changes nothing

    const size_t patients = s.w.society.patients.size();
    CHECK(s.apply(report(4 * int64_t{resident} + 1, 0.5)).empty());
    CHECK(s.w.society.patients.size() == patients + 1 && s.w.society.patients.back().civilian == resident);
    CHECK(at(s.w.civilians, resident).body.health <= 0.5 && at(s.w.civilians, resident).state == CivilianState::AwaitingCare);
    CHECK(!s.apply(report(4 * int64_t{resident} + 1, 0.5)).empty()); // is being cared for
    Simulation again, replayed;
    CHECK(again.load(s.save()).empty() && same(s, again));
    CHECK(at(again.w.civilians, resident).body.health == at(s.w.civilians, resident).body.health);
    s.advance(6 * kHour), again.advance(6 * kHour);
    CHECK(same(s, again));
    CHECK(at(s.w.society.patients, static_cast<Id>(patients)).stage != CareStage::Waiting); // somebody came
    CHECK(at(s.w.civilians, resident).injuries > 0);

    Id out = kNone; // the same for an officer, whose protection counts
    for (int k = 0; k < 600 && out == kNone; ++k) {
        s.advance(kMinute);
        for (const auto& p : s.w.people)
            if (out == kNone && p.status == PersonStatus::Active && s.apply(report(4 * int64_t{p.id} + 2, 0.9)).empty())
                out = p.id;
    }
    CHECK(out != kNone);
    CHECK(out == kNone || at(s.w.establishment.members, out).health < 1);

    replayed = city(5); // scenario, seed and the list of commands are the whole run
    for (const auto& c : s.w.commands) {
        replayed.advance(c.t - replayed.w.now);
        CHECK(replayed.apply(c).empty());
    }
    replayed.advance(s.w.now - replayed.w.now);
    CHECK(same(s, replayed));
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::string group = argv[2];
    const std::map<std::string, void (*)()> groups{
        {"dynamics", dynamics}, {"impacts", impacts},     {"driving", driving}, {"crashes", crashes},   {"demos_a", demos_a},
        {"demos_b", demos_b},   {"scenes", scenes},       {"search", search},   {"boarding", boarding}, {"demos_air", demos_air},
        {"upkeep", upkeep},     {"occupants", occupants}, {"on_foot", onFoot}};
    const auto found = groups.find(group);
    if (found == groups.end()) return 2;
    found->second();
    std::printf("%s: %d checks, %d failures\n", group.c_str(), checks.load(), failures.load());
    return failures ? 1 : 0;
}
