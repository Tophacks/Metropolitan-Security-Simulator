// SPDX-License-Identifier: Apache-2.0
// How well the people of the fights of Operations Mode behave in the streets and buildings of the city (Benchmarks/behaviour.h).
// Usage: metrosim_operations_behaviour <Simulation/Data> [first seed] [last seed] [operations per city]
#include "Benchmarks/behaviour.h"
#include "World/Simulation.h"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

using namespace metro;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string folder = argv[1];
    const auto number = [&](int i, int other) { return argc > i ? std::atoi(argv[i]) : other; };
    const auto text = [&](const std::string& name) {
        std::ifstream in(folder + "/" + name, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    std::map<std::string, audit::Count> sums;
    std::map<std::string, int> fights, won;
    for (int seed = number(2, 1); seed <= number(3, 6); ++seed) {
        Scenario plan;
        if (!loadScenario(text("town12.json"), text("incident_types.json"), plan).empty()) return 1;
        if (!attachMap(text("maps/town12.json"), plan).empty()) return 1;
        Simulation s;
        if (!s.create(plan, static_cast<uint64_t>(seed)).empty()) return 1;
        Command c;
        c.type = CommandType::BeginCampaign;
        if (!s.apply(c).empty()) return 1;
        const size_t wanted = static_cast<size_t>(number(4, 8));
        size_t known = 0;
        audit::Watch watch;
        for (long n = 0; n < 5 * kDay && s.w.campaign.engagements.size() <= wanted; ++n) {
            auto& all = s.w.campaign.engagements;
            const bool on = !all.empty() && all.back().fighting;
            s.advance(on ? 1 : 15);
            if (all.size() > known) known = all.size(), watch = {};
            if (on && known == all.size()) {
                watch.second(all.back().battle, s.w.now);
                if (!all.back().fighting) {
                    const auto& e = all.back();
                    const std::string where = e.building != kNone  ? "building"
                                              : e.rival != kNone   ? "three_sides"
                                              : e.shelters.empty() ? "street"
                                                                   : "open_ground";
                    sums[where].add(watch.sum), ++fights[where], won[where] += e.battle.winner == 0, watch = {};
                }
            }
        }
    }
    std::printf("{");
    bool first = true;
    for (const auto& [where, sum] : sums) {
        std::printf("%s\n\"%s\":{\"fights\":%d,\"won\":%d,", first ? "" : ",", where.c_str(), fights[where], won[where]);
        sum.print(), std::printf("}"), first = false;
    }
    std::printf("\n}\n");
}
