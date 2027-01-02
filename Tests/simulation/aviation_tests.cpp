// SPDX-License-Identifier: Apache-2.0
// Helicopters: how they fly, and that a city runs them like its other vehicles. The flights are watched second by second.
#include "Institutions/Fleet.h"
#include "Physics/FlightDynamics.h"
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

using namespace metro;

namespace {

int failures = 0, checks = 0;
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
Scenario plan(const char* file = "town12.json") {
    Scenario s;
    CHECK(loadScenario(slurp(file), slurp("incident_types.json"), s).empty());
    if (!s.map.empty()) CHECK(attachMap(slurp("maps/" + s.map + ".json"), s).empty());
    return s;
}
Command order(CommandType type, Id a, Id b = kNone, double x = 0) {
    Command c;
    c.type = type, c.a = a, c.b = b, c.x = x;
    return c;
}
Id agency(const Simulation& s, const char* key) {
    for (const auto& a : s.w.agencies)
        if (a.key == key) return a.id;
    return kNone;
}
Simulation city(uint64_t seed, double rate = 1) {
    Scenario plan_ = plan();
    plan_.tuning.incidentRate *= rate;
    Simulation s;
    CHECK(s.create(plan_, seed).empty());
    for (const char* key : {"metropolitan_police", "fire_ems"})
        CHECK(s.apply(order(CommandType::EstablishAirService, agency(s, key), 1)).empty());
    return s;
}
const Vehicle& machine(const Simulation& s, VehicleKind k) {
    for (const auto& a : s.w.aviation.fleet)
        if (at(s.w.vehicles, a.vehicle).kind == k) return at(s.w.vehicles, a.vehicle);
    CHECK(false);
    return s.w.vehicles[0];
}

// --- The machine ----------------------------------------------------------------------------------------------------------

void dynamics() {
    using namespace physics;
    for (const VehicleKind kind : {VehicleKind::PoliceHelicopter, VehicleKind::RescueHelicopter}) {
        const RotorSpec s = rotorSpec(kind);
        FlightBody b;
        FlightControls c;
        const auto fly = [&](double seconds, Wind wind, const auto& watch) {
            for (int k = 0; k < seconds * 10; ++k) watch(stepFlight(s, b, c, wind, 0, 0.1));
        };
        const auto nothing = [](double) {};
        // It does not leave the ground before the rotor turns, and not without being asked to.
        c.vz = 5;
        fly(s.spool * 0.8, {}, nothing);
        CHECK(b.ground && b.z == 0);
        fly(s.spool * 0.2 + 20, {}, nothing);
        CHECK(!b.ground && b.z > 60 && std::abs(b.vz - 5) < 0.3);
        CHECK(std::abs(b.x) < 0.01 && std::abs(b.y) < 0.01);

        // A hover holds the place in a wind by leaning into it.
        c.vz = 0;
        fly(10, {}, nothing);
        const double z = b.z;
        fly(60, {12, 0}, nothing);
        CHECK(b.speed() < 1.2 && std::abs(b.z - z) < 2);
        CHECK(std::abs(b.pitch) > 0.005);

        // To go somewhere it puts the nose down; the speed stays below what the lean allows, and it never leans further.
        double lean = 0, fastest = 0, first = 0;
        c.vx = s.cruise;
        int n = 0;
        fly(90, {}, [&](double) {
            if (++n == 15) first = b.pitch;
            lean = std::max({lean, std::abs(b.pitch), std::abs(b.roll)}), fastest = std::max(fastest, b.speed());
        });
        CHECK(first < -0.1);
        CHECK(lean <= s.tilt + 0.01);
        CHECK(fastest > 0.9 * s.cruise && fastest < 1.05 * s.cruise);

        // A turn rolls it to the right side, and heading, roll and course follow each other.
        c.vx = 0, c.vy = 30, c.yaw = 1.5707963;
        double roll = 0;
        fly(4, {}, [&](double) { roll = std::max(roll, b.roll); });
        CHECK(roll > 0.1);
        fly(30, {}, nothing);
        CHECK(std::abs(b.yaw - 1.5707963) < 0.02 && std::abs(b.vy - 30) < 1 && std::abs(b.vx) < 1);

        // It stops within the distance that the crew reckons with.
        const double from = b.y, speed = b.speed();
        double need = 1;
        while (arrivalSpeed(s, need) < speed) need += 1;
        const double to = from + need;
        for (int k = 0; k < 900; ++k) {
            const double d = to - b.y;
            c.vx = 0, c.vy = (d < 0 ? -1 : 1) * arrivalSpeed(s, std::abs(d));
            stepFlight(s, b, c, {}, 0, 0.1);
            CHECK(b.y < to + 4);
        }
        CHECK(std::abs(b.y - to) < 1.5);

        // Down, gently, and the rotor runs out.
        c.vy = 0;
        double impact = 0;
        for (int k = 0; k < 6000 && !b.ground; ++k) {
            c.vz = -std::clamp(0.3 * b.z, 0.7, s.sink);
            impact = std::max(impact, stepFlight(s, b, c, {}, 0, 0.1));
        }
        CHECK(b.ground && impact > 0 && impact < 1.2);
        c.power = false, c.vz = 0;
        fly(60, {}, nothing);
        CHECK(b.rotor == 0 && b.z == 0 && fuelFlow(s, b) == 0);
        // The same steps give the same bits.
        FlightBody p, q;
        FlightControls same;
        same.vz = 3, same.vx = 20;
        for (int k = 0; k < 900; ++k) stepFlight(s, p, same, {3, -2}, 0, 0.1), stepFlight(s, q, same, {3, -2}, 0, 0.1);
        CHECK(p.x == q.x && p.z == q.z && p.roll == q.roll);
    }
}

// --- In the city ----------------------------------------------------------------------------------------------------------

/// What holds at every second, whatever a helicopter is doing.
struct Watcher {
    std::map<Id, physics::FlightBody> last;
    std::map<FlightPhase, int> phases;
    double highest = 0, fastest = 0;
    int64_t seconds = 0;
    void look(const Simulation& s) {
        for (const auto& a : s.w.aviation.fleet) {
            const Vehicle& v = at(s.w.vehicles, a.vehicle);
            const physics::RotorSpec spec = rotorSpec(v.kind);
            ++phases[a.phase];
            if (const auto k = last.find(a.vehicle); k != last.end()) { // moves like something with a mass
                const auto& b = k->second;
                const double metres = std::sqrt(std::pow(a.body.x - b.x, 2) + std::pow(a.body.y - b.y, 2));
                CHECK(metres < 1.25 * spec.cruise);
                CHECK(std::abs(a.body.z - b.z) < 1.8 * spec.climb);
                CHECK(std::abs(std::remainder(a.body.yaw - b.yaw, 6.283185307179586)) < 1.2 * spec.turn);
                fastest = std::max(fastest, metres);
            }
            last[a.vehicle] = a.body;
            highest = std::max(highest, a.body.z - a.floor);
            CHECK(a.fuel > 0.04 * spec.capacity);
            CHECK(std::abs(a.body.roll) < spec.tilt + 0.02 && std::abs(a.body.pitch) < spec.tilt + 0.02);
            if (!a.body.ground) {
                ++seconds;
                CHECK(v.place.kind == PlaceKind::None && v.unit != kNone);
                if (v.unit != kNone) {
                    const Unit& u = at(s.w.units, v.unit);
                    for (Id p : u.crew) CHECK(at(s.w.people, p).body.at.is(PlaceKind::Vehicle, v.id));
                }
                if (a.phase == FlightPhase::Cruising || a.phase == FlightPhase::Orbiting) // no roof in the way
                    for (const auto& b : s.w.buildings)
                        if (std::abs(b.x - a.body.x) < b.width / 2 && std::abs(b.y - a.body.y) < b.width / 2)
                            CHECK(a.body.z > b.z + 3.5 * b.floors + 5);
            } else if (a.phase == FlightPhase::Parked) {
                CHECK(v.place.kind == PlaceKind::Point && v.place.x == a.body.x && v.place.y == a.body.y);
            }
        }
    }
};

/// Somebody is badly hurt far from a hospital: the helicopter goes there, lands, and brings them in.
void rescue() {
    int landed = 0, lifted = 0;
    for (uint64_t seed = 1; seed <= 4 && lifted < 2; ++seed) {
        Simulation s = city(seed);
        s.advance(9 * kHour);
        const Vehicle& v = machine(s, VehicleKind::RescueHelicopter);
        const Id id = v.id;
        for (int k = 0; k < 300 && (at(s.w.vehicles, id).unit == kNone || !s.flyable()); ++k) s.advance(10 * kMinute);
        CHECK(s.atBase(at(s.w.vehicles, id)));
        const double money = at(s.w.agencies, agency(s, "fire_ems")).spentFleet;
        // Residents who are out on foot, one after the other, until a helicopter is called.
        Watcher watch;
        int hurt = 0;
        const AviationStats begun = s.w.aviation.stats; // it has been out before
        for (int k = 0; k < 12 && s.w.aviation.stats.rescues == begun.rescues; ++k) {
            for (const auto& c : s.w.civilians)
                if (c.mover != kNone && at(s.w.movers, c.mover).mode == TravelMode::Walk && c.id % 12 == k &&
                    s.apply(order(CommandType::ReportInjury, 4 * c.id + 1, kNone, 0.8)).empty()) {
                    ++hurt;
                    break;
                }
            for (int t = 0; t < 600; ++t) s.advance(1), watch.look(s);
        }
        CHECK(hurt > 0);
        if (s.w.aviation.stats.rescues == begun.rescues) continue;
        for (int t = 0; t < 2 * kHour && s.w.aviation.stats.landings < begun.landings + 2; ++t) {
            s.advance(1), watch.look(s);
        }
        for (int t = 0; t < 2 * kHour && !s.atBase(at(s.w.vehicles, id)); ++t) s.advance(1), watch.look(s);
        CHECK(watch.seconds > 120);
        CHECK(s.atBase(at(s.w.vehicles, id)));
        CHECK(watch.highest > 80 && watch.fastest > 20);
        CHECK(s.w.aviation.stats.hardest < 1.5);
        CHECK(at(s.w.agencies, agency(s, "fire_ems")).spentFleet > money); // somebody pays for the fuel
        landed += s.w.aviation.stats.landings - begun.landings, lifted += s.w.aviation.stats.airlifts - begun.airlifts;
        std::printf(
            "  seed %d: %d hurt, %d flights, %d landings, %d airlifted, %.0f kg of fuel, top %.0f m/s, %.0f m up, %.2f m/s "
            "down\n",
            static_cast<int>(seed), hurt, s.w.aviation.stats.flights, s.w.aviation.stats.landings, s.w.aviation.stats.airlifts,
            s.w.aviation.stats.fuel, watch.fastest, watch.highest, s.w.aviation.stats.hardest);
    }
    CHECK(landed >= 4);
    CHECK(lifted >= 1);
}

/// A week of ordinary work, saved and loaded in the air, and run again from its commands.
void week() {
    Simulation s = city(3, 2);
    Watcher watch;
    bool saved = false;
    Simulation copy;
    for (int64_t t = 0; t < 7 * kDay; ++t) {
        s.advance(1);
        if (copy.w.now > 0 && t % 600 == 0) copy.advanceTo(s.w.now);
        if (t % 1 == 0 && s.w.aviation.enabled) watch.look(s);
        if (!saved && t > kDay && std::any_of(s.w.aviation.fleet.begin(), s.w.aviation.fleet.end(), [](const Aircraft& a) {
                return a.phase == FlightPhase::Cruising;
            })) {
            saved = true;
            CHECK(copy.load(s.save()).empty());
            CHECK(copy.stateHash() == s.stateHash());
        }
    }
    CHECK(saved);
    copy.advanceTo(s.w.now);
    CHECK(copy.stateHash() == s.stateHash());
    const AviationStats& k = s.w.aviation.stats;
    std::printf(
        "  %d flights, %d landings, %d patrols, %d overwatches, %d rescues, %d airlifts, %d grounded, %d without a site, %d "
        "diverted, %d seen, %d low on fuel, %.1f h, %.0f km, hardest %.2f m/s\n",
        k.flights, k.landings, k.patrols, k.overwatches, k.rescues, k.airlifts, k.grounded, k.noSite, k.diverted, k.spotted,
        k.lowFuel, k.hours, k.metres / 1000, k.hardest);
    CHECK(k.flights >= 7 && std::abs(k.flights - k.landings) <= 2);
    CHECK(k.patrols > 0 && k.rescues > 0);
    CHECK(k.hardest < 1.6);
    for (const auto& a : s.w.aviation.fleet) {
        CHECK(a.hours > 0);
        CHECK(at(s.w.vehicles, a.vehicle).home != kNone);
    }

    Simulation again;
    Scenario plan_ = plan();
    plan_.tuning.incidentRate *= 2;
    World from = s.w;
    from.scenario.layout = plan_.layout;
    CHECK(again.rebuild(from).empty());
    CHECK(again.stateHash() == s.stateHash());
}

/// Ordering one later costs money and takes time, and a city without one is left exactly as it was.
void service() {
    Scenario small = plan(); // months go by
    small.civilians /= 4;
    Simulation without, plainly;
    CHECK(without.create(small, 2).empty());
    CHECK(plainly.create(small, 2).empty());
    const Id police = agency(without, "metropolitan_police"), fire = agency(without, "fire_ems");
    const auto refused = [&](Simulation& s, Id a, Id b) {
        return !s.apply(order(CommandType::EstablishAirService, a, b)).empty();
    };
    CHECK(refused(without, -3, 1) && refused(without, 999, 1));
    CHECK(refused(without, police, 0)); // it has not the money for one on the first day
    CHECK(!without.w.aviation.enabled);
    without.advance(3 * kDay), plainly.advance(3 * kDay);
    CHECK(without.stateHash() == plainly.stateHash()); // what was refused has left nothing behind
    CHECK(without.save().find("\"aviation\"") == std::string::npos);
    CHECK(refused(plainly, fire, 1)); // not on the third day

    at(plainly.w.agencies, fire).balance += 1e8;
    const double before = at(plainly.w.agencies, fire).balance;
    CHECK(!refused(plainly, fire, 0));
    CHECK(before - at(plainly.w.agencies, fire).balance > vehiclePrice(VehicleKind::RescueHelicopter));
    CHECK(refused(plainly, fire, 0)); // it is on order
    CHECK(plainly.w.aviation.fleet.empty());
    plainly.advance(92 * kDay);
    CHECK(plainly.w.aviation.fleet.size() == 1);
    CHECK(refused(plainly, fire, 0)); // it has one
    plainly.advance(40 * kDay);
    int trained = 0;
    for (const auto& d : plainly.w.establishment.divisions)
        if (d.agency == fire && d.kind == est::DivisionKind::AirSupport) trained = sizeOf(d.members);
    CHECK(trained >= 8);
    CHECK(plainly.w.aviation.stats.flights > 0);
    const std::string seen = entitiesJson(plainly, plainly.w.aviation.fleet[0].body.x, plainly.w.aviation.fleet[0].body.y, {});
    CHECK(seen.find("\"rescue_helicopter\"") != std::string::npos && seen.find("\"rotor\"") != std::string::npos);
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::string group = argv[2];
    const std::map<std::string, void (*)()> groups{
        {"dynamics", dynamics}, {"rescue", rescue}, {"week", week}, {"service", service}};
    const auto found = groups.find(group);
    if (found == groups.end()) return 2;
    found->second();
    std::printf("%s: %d checks, %d failures\n", group.c_str(), checks, failures);
    return failures ? 1 : 0;
}
