// SPDX-License-Identifier: Apache-2.0
// Tests the engine-free half of the Unreal plugin, built from the same amalgamated source file that Unreal compiles.
#include "MetroCity.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>

using namespace metrobridge;

static int failures = 0;
#define CHECK(cond)                                                                                                              \
    do {                                                                                                                         \
        if (!(cond)) ++failures, std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);                                 \
    } while (0)

static std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

int main(int argc, char** argv) {
    const std::string data = argc > 1 ? argv[1] : "Simulation/Data";
    const std::string scenario = slurp(data + "/prototype_district.json"), types = slurp(data + "/incident_types.json");
    City city, stepped;
    CHECK(!city.create("{", types, 1).empty());
    CHECK(city.create(scenario, types, 9).empty());
    CHECK(stepped.create(scenario, types, 9).empty());

    // Uneven frame times must give the same city as one long step.
    double total = 0;
    for (int i = 0; total < 9 * 3600.0; ++i) {
        const double frame = 7.3 + 5 * std::sin(i);
        stepped.advance(frame);
        total += frame;
    }
    city.advance(static_cast<double>(stepped.now()));
    CHECK(city.now() == stepped.now());
    CHECK(city.hash() == stepped.hash());

    const auto lots = city.lots();
    const auto roads = city.roads();
    CHECK(lots.size() > 50 && roads.size() > 20);
    int landmarks = 0;
    for (const Lot& l : lots) landmarks += !l.stretch;
    CHECK(landmarks >= 3);

    bool people = false, vehicles = false;
    std::set<int64_t> keys;
    for (const Agent& a : city.agents(400, 400)) {
        people |= a.person;
        vehicles |= !a.person;
        CHECK(!a.asset.empty() && std::isfinite(a.x) && std::isfinite(a.heading));
        CHECK(keys.insert(a.key).second);
    }
    CHECK(people && vehicles);

    CHECK(city.command("no_such_order", 0, 0, 0, 0) != "");
    CHECK(city.command("report_physical_damage", 1, 12, -1, 0.8) == "");
    bool found = false;
    for (const Site& s : city.sites()) found |= s.building == 12;
    CHECK(found);
    CHECK(city.lots()[12].condition < 1);

    City copy;
    CHECK(copy.load(city.save()).empty());
    CHECK(copy.hash() == city.hash());
    std::printf(failures ? "%d failed\n" : "bridge tests passed\n", failures);
    return failures ? 1 : 0;
}
