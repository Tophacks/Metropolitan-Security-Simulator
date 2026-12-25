// SPDX-License-Identifier: Apache-2.0
// Paired career-policy probe. Compile against either the v4 baseline core or the traffic trial core.
#include "World/Simulation.h"
#include "World/View.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

using namespace metro;

std::string readFile(const std::string& path) {
    std::ifstream f(path);
    return {std::istreambuf_iterator<char>(f), {}};
}

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const std::string dir = argv[1];
    const auto seed = static_cast<uint64_t>(std::strtoull(argv[2], nullptr, 10));
    Scenario sc;
    const auto error = loadScenario(readFile(dir + "/prototype_district.json"), readFile(dir + "/incident_types.json"), sc);
    if (!error.empty()) return 1;
    sc.tuning.incidentRate = 0;
    sc.civilians = 30;
    for (Policy p : {Policy::TrainingInvestment, Policy::StaffWelfare}) {
        double value[2]{}, spent[2]{};
        for (int level = 0; level < 2; ++level) {
            Simulation x;
            if (!x.create(sc, seed).empty() ||
                !x.apply({0, CommandType::SetPolicy, 0, static_cast<Id>(p), kNone, static_cast<double>(level)}).empty())
                return 1;
            for (auto& o : x.w.officials) o.loyalty = o.directorTrust = 1, o.preferences.fill(0);
            x.advanceTo(360 * kDay);
            const auto result = measure(x, 0);
            value[level] = p == Policy::TrainingInvestment ? result.skill : result.morale;
            spent[level] = p == Policy::TrainingInvestment ? x.w.agencies[0].spentTraining : x.w.agencies[0].spentWelfare;
        }
        std::printf("%llu %s low %.6f high %.6f diff %.6f spend_delta %.2f\n", static_cast<unsigned long long>(seed),
                    p == Policy::TrainingInvestment ? "training" : "welfare", value[0], value[1], value[1] - value[0],
                    spent[1] - spent[0]);
    }
}
