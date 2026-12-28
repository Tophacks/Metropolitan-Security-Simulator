// SPDX-License-Identifier: Apache-2.0
// Paired 365-day finance diagnostic; mirrors the effects_365 leadership intervention.
// No model or acceptance thresholds are changed by this observer.
#include "World/Simulation.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <numeric>

using namespace metro;

static std::string read(const std::string& name) {
    std::ifstream f(name);
    return {std::istreambuf_iterator<char>(f), {}};
}

static void report(const Simulation& s, uint64_t seed, bool able) {
    const auto& a = s.w.agencies[0];
    const auto& i = s.w.establishment.agencies[0];
    double metres = 0;
    for (Id id : a.vehicles) metres += at(s.w.vehicles, id).metres;
    std::printf("%llu,%d,%lld,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d\n",
                static_cast<unsigned long long>(seed), able, static_cast<long long>(s.w.now/kDay),
                a.balance, std::accumulate(i.funds.begin(), i.funds.end(), 0.0),
                a.spentPayroll, a.spentFleet, a.spentTraining, a.spentWelfare, a.spentEquipment,
                a.spentRecruitment, a.spentOutreach, a.spentJointOperations, a.spentOverhead,
                i.losses, i.overheads, i.turnover, std::accumulate(i.spent.begin(), i.spent.end(), 0.0),
                metres, s.headcount(a), static_cast<int>(a.vehicles.size()));
}

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const std::string folder = argv[1];
    const uint64_t seed = std::strtoull(argv[2], nullptr, 10);
    Scenario sc;
    if (!loadScenario(read(folder + "/prototype_district.json"), read(folder + "/incident_types.json"), sc).empty()) return 1;
    sc.civilians = 30;
    std::puts("seed,able,day,balance,earmarked_funds,payroll,fleet,training,welfare,equipment,recruitment,outreach,joint_operations,administrative_overhead,losses,division_overhead,turnover,account_spending,fleet_metres,staff,fleet_size");
    for (bool able : {true, false}) {
        Simulation s;
        if (!s.create(sc, seed).empty()) return 1;
        s.advanceTo(10 * kDay);
        Id successor = kNone;
        for (const auto& o : s.w.officials)
            if (o.agency == 0 && o.available && !s.postOf(at(s.w.people, o.person))) { successor = o.id; break; }
        if (successor == kNone) return 1;
        auto& o = at(s.w.officials, successor);
        o.leadership = o.communication = o.crisis = o.integrity = o.traits[1] = able ? 0.9 : 0.2;
        at(s.w.people, o.person).ageYears = 45;
        if (!s.apply({0, CommandType::AppointLeader, 0, 0, successor, 0}).empty()) return 1;
        report(s, seed, able);
        for (int d = 0; d < 365; d += 30) {
            s.advance(std::min(30, 365 - d) * kDay);
            report(s, seed, able);
        }
    }
}
