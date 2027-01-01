// SPDX-License-Identifier: Apache-2.0
// How much one second of the city costs with 10 to 500 characters who are out and about at the same time, and whether they get
// where they are going. It measures the simulation alone; nothing is drawn. The same file builds against older versions of the
// core, so that before and after can be compared: what those do not have yet is left out.
//
//   metrosim_agent_benchmark Simulation/Data [minutes]
#include "World/Simulation.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

using namespace metro;

namespace {
std::string slurp(const std::string& name) {
    std::ifstream f(name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
long kilobytes() { // in use now; zero where the system does not say
    std::ifstream f("/proc/self/status");
    for (std::string line; std::getline(f, line);)
        if (line.rfind("VmRSS:", 0) == 0) return std::atol(line.c_str() + 6);
    return 0;
}
int outside(const World& w) {
    int n = 0;
    for (const auto& c : w.civilians) n += c.mover != kNone || c.body.at.kind == PlaceKind::Point;
    for (const auto& p : w.people) n += p.unit != kNone || p.body.at.kind == PlaceKind::Point;
    return n;
}
double at_(std::vector<double>& v, double share) {
    const size_t k = std::min(v.size() - 1, static_cast<size_t>(share * static_cast<double>(v.size())));
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
    return v[k];
}
struct Seen {
    double x = 0, y = 0;
    SimTime moved = 0;
    bool stuck = false;
};
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string folder = argv[1];
    const int minutes = argc > 2 ? std::atoi(argv[2]) : 60;
    Scenario plan;
    if (!loadScenario(slurp(folder + "/town12.json"), slurp(folder + "/incident_types.json"), plan).empty()) return 2;
    if (!attachMap(slurp(folder + "/maps/town12.json"), plan).empty()) return 2;
    std::printf("| wanted | out at once | residents | median µs | p95 µs | p99 µs | worst ms | trips ended | stuck of movers | "
                "calls given | reached | "
                "flight s | MB | saved and replayed |\n|---|---|---|---|---|---|---|---|---|---|---|---|---|---|\n");
    for (const int wanted : {10, 25, 50, 100, 250, 500}) {
        Simulation sim;
        int residents = std::max(1, wanted * 5);
        for (int round = 0; round < 3; ++round) { // how many live there so that so many are out after nine
            Scenario s = plan;
            s.civilians = residents;
            if (!sim.create(s, 11).empty()) return 2;
#if __has_include("Command/State.h")
            Command c;
            c.type = CommandType::CommandTogether;
            sim.apply(c);
            for (const Agency& a : sim.w.agencies)
                if (a.key == "metropolitan_police" || a.key == "fire_ems") {
                    c.type = CommandType::EstablishAirService, c.a = a.id, c.b = 1;
                    sim.apply(c);
                }
#endif
            sim.advanceTo(9 * kHour);
            const int crews = [&] {
                int n = 0;
                for (const auto& p : sim.w.people) n += p.unit != kNone;
                return n;
            }();
            const int now = outside(sim.w);
            if (round == 2 || std::abs(now - wanted) * 10 <= wanted) break;
            const double each = static_cast<double>(std::max(1, now - crews)) / residents;
            residents = std::max(1, static_cast<int>((wanted - crews) / std::max(0.01, each)));
        }
        std::vector<double> took;
        std::unordered_map<Id, Seen> seen; // by mover
        int64_t ended = 0, movers = 0, stuck = 0, people = 0, flight = 0;
        for (int second = 0; second < minutes * 60; ++second) {
            const auto begin = std::chrono::steady_clock::now();
            sim.advance(1);
            took.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count());
#if __has_include("Aviation/State.h")
            for (const auto& a : sim.w.aviation.fleet) flight += !a.body.ground;
#endif
            if (second % 10) continue;
            people += outside(sim.w);
            for (Id m = 0; m < sizeOf(sim.w.movers); ++m) {
                const Mover& k = at(sim.w.movers, m);
                const auto old = seen.find(m);
                if (!k.active) {
                    if (old != seen.end()) ++ended, seen.erase(old);
                    continue;
                }
                double x, y, h;
                sim.moverPosition(k, x, y, h);
                if (old == seen.end()) {
                    ++movers, seen[m] = {x, y, sim.w.now};
                    continue;
                }
                Seen& q = old->second;
                if (std::hypot(x - q.x, y - q.y) > 1)
                    q.x = x, q.y = y, q.moved = sim.w.now;
                else if (!q.stuck && sim.w.now - q.moved > 15 * kMinute)
                    q.stuck = true, ++stuck;
            }
        }
        Simulation loaded, again;
        World from = sim.w;
        from.scenario.layout = plan.layout;
        const bool same = loaded.load(sim.save()).empty() && loaded.stateHash() == sim.stateHash() &&
                          again.rebuild(from).empty() && again.stateHash() == sim.stateHash();
        int given = 0, reached = 0;
#if __has_include("Command/State.h")
        given = sim.w.tasking.stats.results[0][0], reached = sim.w.tasking.stats.results[0][1];
#endif
        const double p50 = at_(took, 0.5), p95 = at_(took, 0.95), p99 = at_(took, 0.99), worst = at_(took, 1);
        std::printf("| %d | %.0f | %d | %.0f | %.0f | %.0f | %.1f | %lld | %lld of %lld | %d | %d | %lld | %ld | %s |\n", wanted,
                    static_cast<double>(people) / (minutes * 6), sizeOf(sim.w.civilians), p50, p95, p99, worst / 1000,
                    static_cast<long long>(ended), static_cast<long long>(stuck), static_cast<long long>(movers), given, reached,
                    static_cast<long long>(flight), kilobytes() / 1024, same ? "the same" : "DIFFERENT");
        std::fflush(stdout);
    }
    return 0;
}
