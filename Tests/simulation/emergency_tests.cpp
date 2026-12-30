// SPDX-License-Identifier: Apache-2.0
// Vehicles as physical things, drivers who mind each other, and what the emergency services do. The city is watched second by
// second, as a camera would see it.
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
        if (isVessel(kind)) continue;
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
    std::atomic<long> yields = 0, passed = 0, walkers = 0, overtakings = 0, reroutes = 0;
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
                blue += m.priority && !m.swerves.empty();
                double x, y, h;
                s.vehiclePosition(v, x, y, h);
                const auto before = was.find(v.id);
                double speed = 0;
                if (before != was.end() && before->second[3] == v.mover * 1e6 + m.path.size() * 0.0) {
                    speed = std::hypot(x - before->second[0], y - before->second[1]);
                    ++looks;
                    jumps += speed > 45;
                    // Nothing on wheels gains or loses more than its tyres allow. A second is a coarse sample, so leave some
                    // room.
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
    std::printf("  made way %ld, red lights passed %ld, stops for people on foot %ld, overtakings %ld, queues avoided %ld\n",
                +yields, +passed, +walkers, +overtakings, +reroutes);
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

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::string group = argv[2];
    const std::map<std::string, void (*)()> groups{
        {"dynamics", dynamics}, {"impacts", impacts}, {"driving", driving}, {"crashes", crashes}};
    const auto found = groups.find(group);
    if (found == groups.end()) return 2;
    found->second();
    std::printf("%s: %d checks, %d failures\n", group.c_str(), checks.load(), failures.load());
    return failures ? 1 : 0;
}
