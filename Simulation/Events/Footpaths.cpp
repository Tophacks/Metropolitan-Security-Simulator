// SPDX-License-Identifier: Apache-2.0
// Ways on foot where no street helps: round the corners of the houses, through gaps and across yards. What stands for ever is
// worked out once for each corner; a way depends on nothing but where it begins and ends.
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <set>

namespace metro {

namespace {
constexpr double kOffWall = 0.75;   ///< metres between somebody who turns a corner and the wall
constexpr double kStraight = 70;    ///< the longest straight piece
constexpr int kCornersTried = 2500; ///< corners looked at for one way
} // namespace

Point2 Simulation::freeGround(double x, double y) const {
    for (int k = 0; k < 600; ++k)
        if (const Point2 p{x + 0.05 * k * std::cos(2.4 * k), y + 0.05 * k * std::sin(2.4 * k)}; outside(p.x, p.y)) return p;
    return {x, y};
}

/// One of the four places from which somebody can see along two walls of a house. False where another house stands.
bool Simulation::cornerOf(int64_t corner, Point2& at_) const {
    const Building& b = at(w.buildings, static_cast<Id>(corner / 4));
    const double u = (corner & 1 ? 1 : -1) * (b.width / 2 + kOffWall), v = (corner & 2 ? 1 : -1) * (b.depth / 2 + kOffWall);
    const double c = std::cos(b.heading), s = std::sin(b.heading);
    at_ = {b.x + u * c - v * s, b.y + u * s + v * c};
    return outside(at_.x, at_.y);
}

/// The corners in view of a place, with their distances.
std::vector<std::pair<int64_t, double>> Simulation::cornersFrom(double x, double y) const {
    std::vector<std::pair<int64_t, double>> out;
    std::set<Id> near;
    buildingsAround(x, y, kStraight, near);
    for (Id b : near)
        for (int k = 0; k < 4; ++k) {
            Point2 p;
            const int64_t corner = 4 * int64_t{b} + k;
            if (!cornerOf(corner, p)) continue;
            const double away = std::hypot(p.x - x, p.y - y);
            if (away <= kStraight && away > 1e-6 && inSight(x, y, p.x, p.y)) out.push_back({corner, away});
        }
    return out;
}

/// Where to go first on the shortest way round the houses. False when there is none nearby.
bool Simulation::footpath(const Place& me, double x, double y, Point2& first) const {
    struct Open {
        double cost, gone;
        int64_t corner;
        bool operator<(const Open& o) const { return cost != o.cost ? cost > o.cost : corner > o.corner; }
    };
    std::priority_queue<Open> open;
    std::unordered_map<int64_t, double> best;
    const double longest = 200 + 3 * std::hypot(me.x - x, me.y - y);
    const auto reach = [&](int64_t corner, double gone) {
        const auto [it, fresh] = best.try_emplace(corner, gone);
        if (!fresh && it->second <= gone + 1e-9) return;
        it->second = gone;
        Point2 p;
        cornerOf(corner, p);
        if (const double cost = gone + std::hypot(p.x - me.x, p.y - me.y); cost < longest) open.push({cost, gone, corner});
    };
    // From the end backwards: the first corner in view is the one to go to.
    for (const auto& [corner, away] : cornersFrom(x, y)) reach(corner, away);
    for (int n = 0; !open.empty() && n < kCornersTried; ++n) {
        const Open o = open.top();
        open.pop();
        if (o.gone > best[o.corner] + 1e-9) continue;
        cornerOf(o.corner, first);
        if (std::hypot(first.x - me.x, first.y - me.y) > 0.3 && inSight(me.x, me.y, first.x, first.y)) return true;
        auto known = corners_.find(o.corner);
        if (known == corners_.end()) known = corners_.emplace(o.corner, cornersFrom(first.x, first.y)).first;
        for (const auto& [corner, away] : known->second) reach(corner, o.gone + away);
    }
    return false;
}

} // namespace metro
