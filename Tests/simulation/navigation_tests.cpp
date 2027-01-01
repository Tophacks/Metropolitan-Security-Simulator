// SPDX-License-Identifier: Apache-2.0
// The finder of ways on foot by itself, in towns made of nothing but boxes and lines. It links to the engine library alone, like
// a game that is not Metropolitan would.
#include "Core/Rng.h"
#include "Navigation/OnFoot.h"

#include <cmath>
#include <cstdio>

using namespace metro;
using namespace metro::nav;

namespace {
int failures = 0, checks = 0;
#define CHECK(cond)                                                                                                              \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(cond)) ++failures, failures < 30 ? std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond) : 0;             \
    } while (0)

double apart(Spot a, Spot b) { return std::hypot(a.x - b.x, a.y - b.y); }

/// Walks there step by step. Returns the metres, or below zero when it does not get there.
double walk(const OnFoot& ways, Spot me, Spot goal, double longest) {
    double gone = 0;
    while (apart(me, goal) > 0.5 && gone < longest) {
        const Next n = ways.next(me, goal);
        if (n.kind == Next::Kind::Beside && apart(me, n.to) < 0.01) return gone;
        const double left = apart(me, n.to), step = std::min(1.4, left);
        if (left < 1e-9) return -1;
        const Spot to{me.x + (n.to.x - me.x) / left * step, me.y + (n.to.y - me.y) / left * step};
        CHECK(apart(me, goal) < 3 || ways.sight(me.x, me.y, to.x, to.y)); // never through a wall; the last steps are to a door
        me = to, gone += step;
    }
    return gone < longest ? gone : -1;
}

void walls() {
    OnFoot ways;
    CHECK(ways.next({0, 0}, {500, 0}).kind == Next::Kind::Goal); // an empty world has no obstacles
    ways.setBoxes({{50, 0, 0, 20, 40}});
    CHECK(!ways.sight(0, 0, 100, 0) && ways.sight(0, 30, 100, 30) && !ways.outside(50, 0) && ways.outside(50, 25));
    const Spot out = ways.freeGround(50, 0);
    CHECK(ways.outside(out.x, out.y) && apart(out, {50, 0}) < 14);
    const double way = walk(ways, {0, 0}, {100, 0}, 1000);
    CHECK(way > 105 && way < 116);                // round the end of the wall: 2 * hypot(40, 20.75) + 21.5
    CHECK(walk(ways, {0, 0}, {50, 0}, 1000) > 0); // to somebody inside: as close as one gets
    std::set<int> near;
    ways.around(50, 30, 15, near);
    CHECK(near.count(0) == 1);
}

/// A yard with one gap, a wall between two towns, and a road that leads round it.
void yards() {
    std::vector<Box> boxes{{0, 30, 0, 62, 2}, {0, -30, 0, 62, 2}, {-30, 0, 0, 2, 62}, {30, 17, 0, 2, 26}, {30, -17, 0, 2, 26}};
    OnFoot ways;
    ways.setBoxes(boxes);
    const double out = walk(ways, {-20, 20}, {-50, 20}, 1000);
    CHECK(out > 100 && out < 190);         // out by the gap in the east and round
    boxes.push_back({400, 0, 0, 2, 3000}); // too long to go round without the road
    ways.setBoxes(boxes);
    ways.setStreets({{100, 0}, {100, 1600}, {700, 1600}, {700, 0}}, {{0, 1, {}}, {1, 2, {}}, {2, 3, {}}});
    double far = walk(ways, {110, 10}, {690, 10}, 5000);
    CHECK(far < 0 || far > 3000); // junctions 1.6 km apart are out of view
    std::vector<Street> streets{{0, 1, {}}, {1, 2, {}}, {2, 3, {}}};
    for (int k = 1; k < 64; ++k)
        streets[0].between.push_back({100, 25.0 * k}), streets[2].between.push_back({700, 1600 - 25.0 * k});
    for (int k = 1; k < 24; ++k) streets[1].between.push_back({100 + 25.0 * k, 1600});
    ways.setStreets({{100, 0}, {100, 1600}, {700, 1600}, {700, 0}}, streets);
    far = walk(ways, {110, 10}, {690, 10}, 6000);
    CHECK(far > 3000 && far < 3900);
}

/// Towns of random houses: everybody arrives, by a way that is not much longer than it has to be, and the same way each time.
void towns() {
    Rng r{11};
    int walked = 0, arrived = 0;
    double most = 0;
    for (int town = 0; town < 6; ++town) {
        std::vector<Box> boxes;
        for (int x = 0; x < 12; ++x)
            for (int y = 0; y < 12; ++y)
                if (r.chance(0.8))
                    boxes.push_back(
                        {40.0 * x + r.range(-5, 5), 40.0 * y + r.range(-5, 5), r.range(0, 3), r.range(8, 26), r.range(8, 26)});
        OnFoot ways, again;
        ways.setBoxes(boxes), again.setBoxes(boxes);
        for (int k = 0; k < 40; ++k) {
            const Spot from = ways.freeGround(r.range(0, 440), r.range(0, 440)),
                       to = ways.freeGround(r.range(0, 440), r.range(0, 440));
            if (apart(from, to) > 390) continue;
            const double straight = apart(from, to), way = walk(ways, from, to, 4 * straight + 200);
            ++walked, arrived += way >= 0;
            if (straight > 60) most = std::max(most, way / straight);
            const Next a = ways.next(from, to), b = again.next(from, to); // what was worked out before changes nothing
            CHECK(a.kind == b.kind && a.to.x == b.to.x && a.to.y == b.to.y);
        }
    }
    std::printf("  %d of %d arrived between random houses, at most %.2f times the straight line\n", arrived, walked, most);
    CHECK(walked > 150 && arrived == walked && most < 2);
}
} // namespace

int main() {
    walls(), yards(), towns();
    std::printf("navigation: %d checks, %d failures\n", checks, failures);
    return failures > 0;
}
