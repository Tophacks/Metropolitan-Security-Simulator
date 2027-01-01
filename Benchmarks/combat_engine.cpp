// SPDX-License-Identifier: Apache-2.0
// What one second of a fight costs in the combat core alone, with 10, 25, 50 and 100 people who take part, on a field with
// shelter. Processor time of the simulation only: nothing is drawn. Usage: metrosim_combat_benchmark [fights per size]
#include "Combat/Engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace metro;
using namespace metro::combat;

int main(int argc, char** argv) {
    const int fights = argc > 1 ? std::max(1, std::atoi(argv[1])) : 12;
    std::printf("{\"fights_per_size\":%d,\"sizes\":[", fights);
    for (const int people : {10, 25, 50, 100, 250, 500}) {
        std::vector<double> cost; // microseconds of each simulated second with at least three quarters of them able
        long shots = 0;
        for (int n = 0; n < fights; ++n) {
            Rng rng{static_cast<uint64_t>(n + 1) * 7919};
            Field field;
            for (int i = 0; i < 90; ++i) {
                Box k;
                k.x = rng.range(-80, 80), k.y = rng.range(-80, 80), k.w = rng.range(1.5, 6), k.d = rng.range(1.5, 6);
                k.high = rng.chance(0.5);
                field.boxes.push_back(k);
            }
            Battle b;
            b.tuning.accuracy = 0.3, b.tuning.endurance = 2; // they stay on their feet, so the number stays what it says
            const auto roles = commonRoles();
            b.sides.resize(2);
            for (int side = 0; side < 2; ++side) {
                Side& s = b.sides[static_cast<size_t>(side)];
                s.name = side ? "B" : "A", s.objective = side ? Objective::Hold : Objective::Take, s.hostile = side ? 1u : 2u;
            }
            for (int i = 0; i < people; ++i) {
                const int side = i % 2;
                if (i % 10 < 2) {
                    Squad q;
                    q.side = side, q.start.x = side ? 80 : -80;
                    b.squads.push_back(q);
                }
                Spot p;
                p.x = (side ? 45 : -45) + rng.range(-8, 8), p.y = rng.range(-35, 35);
                for (int k = 0; !field.free(p) && k < 200; ++k) p.x += 0.5;
                const int squad = static_cast<int>(b.squads.size()) - (i % 10 == 0 ? 1 : 2) + (i % 10 ? side : 0);
                join(b, roles, i, squad, i % static_cast<int>(roles.size()), p, rng.uniform(), rng.uniform());
            }
            std::vector<Event> events;
            for (SimTime now = 1; now < 600 && !b.over(); ++now) {
                events.clear();
                const auto t = std::chrono::steady_clock::now();
                step(b, roles, field, rng, now, events);
                const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count();
                for (const Event& e : events) shots += e.kind == EventKind::Shot;
                if (4 * (ableOf(b, 0) + ableOf(b, 1)) < 3 * people) break;
                cost.push_back(us);
            }
        }
        std::sort(cost.begin(), cost.end());
        const auto part = [&](double p) {
            return cost.empty() ? 0 : cost[static_cast<size_t>(p * static_cast<double>(cost.size() - 1))];
        };
        std::printf("%s{\"people\":%d,\"seconds\":%zu,\"shots\":%ld,\"median_us\":%.1f,\"p95_us\":%.1f,\"max_us\":%.1f}",
                    people == 10 ? "" : ",", people, cost.size(), shots, part(0.5), part(0.95), part(1));
    }
    std::printf("]}\n");
}
