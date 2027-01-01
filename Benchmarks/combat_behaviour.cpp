// SPDX-License-Identifier: Apache-2.0
// How well the people of a fight behave, and what one second of it costs, with 25 to 1000 of them: the combat core alone, on a
// field with walls, corners and low shelter. Nothing is drawn. Usage: metrosim_combat_behaviour [fights per size] [largest size]
#include "Benchmarks/behaviour.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace metro;
using namespace metro::combat;

int main(int argc, char** argv) {
    const int fights = argc > 1 ? std::max(1, std::atoi(argv[1])) : 12, most = argc > 2 ? std::atoi(argv[2]) : 1000;
    std::printf("{\"fights_per_size\":%d,\"sizes\":[", fights);
    bool first = true;
    for (const int people : {25, 50, 100, 250, 500, 1000}) {
        if (people > most) break;
        std::vector<double> cost;
        audit::Count count;
        long seconds = 0;
        for (int n = 0; n < fights; ++n) {
            Rng rng{static_cast<uint64_t>(n + 1) * 7919};
            Field field;
            const double wide = 40 * std::sqrt(std::max(1.0, people / 50.0)); // the same crowding at every size
            field.half = 60 + wide;
            for (int i = 0; i < static_cast<int>(wide * 2.2); ++i) {
                Box k;
                k.x = rng.range(-36, 36), k.y = rng.range(-wide, wide), k.high = rng.chance(0.5);
                k.w = rng.range(1.5, 6), k.d = rng.range(1.5, 6);
                field.boxes.push_back(k);
                if (i % 6) continue; // a corner of two long walls, open to one side: who walks straight on ends up in it
                Box a = k, c = k;
                const double turn = rng.chance(0.5) ? 1 : -1;
                a.w = 0.6, a.d = 12, a.high = c.high = true, c.w = 9, c.d = 0.6, c.x += turn * 4.5, c.y += 6;
                field.boxes.push_back(a), field.boxes.push_back(c);
            }
            field.arrange();
            Battle b;
            b.tuning.accuracy = 0.3, b.tuning.endurance = 2;
            const auto& roles = commonRoles();
            b.sides.resize(2);
            for (int side = 0; side < 2; ++side) {
                Side& s = b.sides[static_cast<size_t>(side)];
                s.name = side ? "B" : "A", s.objective = side ? Objective::Hold : Objective::Take, s.hostile = side ? 1u : 2u;
                for (int i = 0; i < people / 2; ++i) {
                    const double row = (i / 5 + 0.5) * 5.0 / (people / 2) * 2 - 1;
                    if (i % 5 == 0) {
                        Squad q;
                        q.side = side, q.start.x = side ? 50 + wide / 2 : -50 - wide / 2, q.start.y = row * wide * 0.9;
                        b.squads.push_back(q);
                    }
                    Spot p;
                    p.x = (side ? 45 : -45) + rng.range(-4, 4), p.y = row * wide * 0.9 + rng.range(-5, 5);
                    for (int k = 0; !field.free(p) && k < 400; ++k) p.x += side ? 0.5 : -0.5;
                    join(b, roles, 10000 * side + i, static_cast<int>(b.squads.size()) - 1, i % static_cast<int>(roles.size()), p,
                         rng.uniform(), rng.uniform());
                }
            }
            std::vector<Event> events;
            audit::Watch watch;
            for (SimTime now = 1; now < 400 && !b.over(); ++now) {
                events.clear();
                const auto t = std::chrono::steady_clock::now();
                step(b, roles, field, rng, now, events);
                const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count();
                const int left = ableOf(b, 0) + ableOf(b, 1);
                if (4 * left >= 3 * people) cost.push_back(us);
                ++seconds;
                watch.second(b, now);
            }
            count.add(watch.sum);
        }
        std::sort(cost.begin(), cost.end());
        const auto part = [&](double p) {
            return cost.empty() ? 0 : cost[static_cast<size_t>(p * static_cast<double>(cost.size() - 1))];
        };
        std::printf("%s\n{\"people\":%d,\"median_us\":%.1f,\"p95_us\":%.1f,\"max_us\":%.1f,\"seconds_per_fight\":%.0f,",
                    first ? "" : ",", people, part(0.5), part(0.95), part(1), static_cast<double>(seconds) / fights);
        count.print();
        std::printf("}");
        first = false;
        std::fflush(stdout);
    }
    std::printf("\n]}\n");
}
