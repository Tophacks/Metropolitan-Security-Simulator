// SPDX-License-Identifier: Apache-2.0
// Watches everybody in the street, second by second, and counts what should not be seen: somebody who jumps from one place to
// another, who walks without getting on, who stands in somebody else, or whose action changes back
// and forth. Every viewer shows the positions that are checked here.
//
//   metrosim_character_audit Simulation/Data [hours] [seeds] [examples]
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

using namespace metro;

namespace {
std::string slurp(const std::string& name) {
    std::ifstream f(name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
struct Was {
    EntityView e;
    std::string does;
    SimTime t = 0, still = 0, changed[3] = {0, 0, 0};
};
struct Tally {
    std::map<std::string, int> by;
    int all = 0;
    void add(const std::string& what) { ++by[what], ++all; }
};
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string folder = argv[1];
    const int hours = argc > 2 ? std::atoi(argv[2]) : 6, seeds = argc > 3 ? std::atoi(argv[3]) : 2;
    const int examples = argc > 4 ? std::atoi(argv[4]) : 0;
    Scenario plan;
    if (!loadScenario(slurp(folder + "/town12.json"), slurp(folder + "/incident_types.json"), plan).empty()) return 2;
    if (!attachMap(slurp(folder + "/maps/town12.json"), plan).empty()) return 2;
    EntityBudget everything;
    everything.radius = 1e9, everything.maxVehicles = 0, everything.maxPeople = 1 << 30;
    constexpr const char* names[] = {"jumps", "walks on the spot", "stands in somebody", "flickers"};
    std::array<Tally, 4> found;
    double seconds = 0;
    for (int seed = 1; seed <= seeds; ++seed) {
        Simulation sim;
        Scenario s = plan;
        s.civilians *= 3, s.tuning.incidentRate *= 2; // enough going on
        if (!sim.create(s, static_cast<uint64_t>(seed)).empty()) return 2;
        sim.advanceTo((seed % 2 ? 10 : 19) * kHour);
        std::unordered_map<int64_t, Was> was;
        for (int n = 0; n < hours * 3600; ++n) {
            sim.advance(1);
            const auto now = visibleEntities(sim, 0, 0, everything);
            const auto what = doings(sim.w);
            seconds += static_cast<double>(now.size());
            std::map<std::pair<int, int>, std::vector<const EntityView*>> squares;
            for (const auto& e : now) {
                if (!e.person) continue;
                const auto d = what.find(e.key);
                const std::string does = d != what.end() ? d->second : e.moving ? "walks" : "nothing";
                const std::string who = std::string(e.officer ? "officer " : "resident ") + does;
                const auto note = [&](int k, const std::string& label, const std::string& more) {
                    Tally& t = found[static_cast<size_t>(k)];
                    t.add(label);
                    if (t.by[label] <= examples)
                        std::printf("  %s: %s %lld at %lld (%.1f, %.1f) %s\n", names[k], label.c_str(),
                                    static_cast<long long>(e.key), static_cast<long long>(sim.w.now), e.x, e.y, more.c_str());
                };
                squares[{static_cast<int>(std::floor(e.x)), static_cast<int>(std::floor(e.y))}].push_back(&e);
                const auto old = was.find(e.key);
                Was q;
                q.e = e, q.does = does, q.t = sim.w.now, q.still = sim.w.now;
                if (old != was.end() && old->second.t == sim.w.now - 1) {
                    const Was& o = old->second;
                    const double far = std::hypot(e.x - o.e.x, e.y - o.e.y);
                    std::copy(std::begin(o.changed), std::end(o.changed), std::begin(q.changed));
                    char more[120];
                    std::snprintf(more, sizeof more, "from (%.1f, %.1f) %s", o.e.x, o.e.y, o.does.c_str());
                    if (far > 9.5) note(0, who, more);
                    if (far < 0.02) q.still = o.still;
                    if (e.moving && far < 0.02 && sim.w.now - q.still == 20) note(1, who, more);
                    if (does != o.does && does != "talk" && does != "listen") {
                        if (q.changed[2] && sim.w.now - q.changed[1] <= 4) note(3, who, more);
                        q.changed[2] = q.changed[1], q.changed[1] = q.changed[0], q.changed[0] = sim.w.now;
                    }
                }
                was[e.key] = q;
            }
            for (const auto& [at_, here] : squares)
                for (int dx = 0; dx <= 1; ++dx)
                    for (int dy = -1; dy <= 1; ++dy) {
                        if (dx == 0 && dy < 0) continue;
                        const auto there = squares.find({at_.first + dx, at_.second + dy});
                        if (there == squares.end()) continue;
                        for (const EntityView* a : here)
                            for (const EntityView* b : there->second) {
                                if (a == b || (!dx && !dy && a->key >= b->key) || std::abs(a->z - b->z) > 1) continue;
                                if (std::hypot(a->x - b->x, a->y - b->y) > 0.3) continue;
                                std::string x = was[a->key].does, y = was[b->key].does;
                                if (x > y) std::swap(x, y);
                                found[2].add(x + " + " + y);
                                if (found[2].by[x + " + " + y] <= examples)
                                    std::printf("  in somebody: %s + %s %lld %lld at %lld\n", x.c_str(), y.c_str(),
                                                static_cast<long long>(a->key), static_cast<long long>(b->key),
                                                static_cast<long long>(sim.w.now));
                            }
                    }
        }
    }
    std::printf("%.0f person-hours seen\n", seconds / 3600);
    for (size_t k = 0; k < found.size(); ++k) {
        std::printf("%s: %d, %.3f in an hour of one person\n", names[k], found[k].all, found[k].all / (seconds / 3600));
        std::vector<std::pair<int, std::string>> order;
        for (const auto& [name, n] : found[k].by) order.push_back({n, name});
        std::sort(order.rbegin(), order.rend());
        for (size_t i = 0; i < order.size() && i < 14; ++i) std::printf("    %6d %s\n", order[i].first, order[i].second.c_str());
    }
    // As a test: clearly better than before these were counted (0.6 jumps, 1935 and 13 in a thousand hours), with room for other
    // days than these.
    constexpr double most[] = {1.5, 1, 500, 25};
    bool fine = seconds > 0;
    for (size_t k = 0; k < found.size(); ++k) fine &= found[k].all <= most[k] * seconds / 3.6e6 + 1;
    std::puts(fine ? "within the limits" : "TOO MANY");
    return fine ? 0 : 1;
}
