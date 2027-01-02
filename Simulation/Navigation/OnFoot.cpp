// SPDX-License-Identifier: Apache-2.0
#include "Navigation/OnFoot.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace metro::nav {

namespace {
constexpr double kBlock = 60;        ///< side of a square in the index of boxes
constexpr double kOffWall = 0.75;    ///< metres between somebody who turns a corner and the wall
constexpr double kStraight = 110;    ///< the longest straight piece
constexpr int kCornersTried = 20000; ///< corners looked at for one way: more than there are within the longest
constexpr double kRoundHouses = 400; ///< up to this length people find the way between the houses, beyond it by the streets
constexpr double kOutOfYards = 600;  ///< the longest way from a yard to the street
constexpr double kStopsInView = 220; ///< the furthest place on a street that somebody makes for

int64_t blockAt(double x, double y) {
    const auto side = [](double v) { return static_cast<int64_t>(std::floor(v / kBlock)) + 100000; };
    return side(x) * 1000000 + side(y);
}
constexpr size_t kGoalsKept = 2048; ///< then they are forgotten and worked out again
size_t of(int i) { return static_cast<size_t>(i); }
} // namespace

/// Whether the segment passes through the box.
bool OnFoot::Shape::crosses(double ax, double ay, double bx, double by) const {
    const double dx = bx - ax, dy = by - ay, all = dx * dx + dy * dy;
    // Most boxes are nowhere near the line. Their circle tells so for less, with a little room so that it never decides a close
    // call.
    const double u = all > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / all, 0.0, 1.0) : 0;
    const double ox = ax + dx * u - x, oy = ay + dy * u - y;
    if (ox * ox + oy * oy > reach * reach) return false;
    const double px = (ax - x) * cos + (ay - y) * sin, py = -(ax - x) * sin + (ay - y) * cos;
    const double qx = (bx - x) * cos + (by - y) * sin, qy = -(bx - x) * sin + (by - y) * cos;
    double from = 0, to = 1;
    const auto cut = [&](double p, double q, double half) {
        const double d = q - p;
        if (std::abs(d) < 1e-9) return std::abs(p) < half;
        const double v = (-half - p) / d, k = (half - p) / d;
        from = std::max(from, std::min(v, k)), to = std::min(to, std::max(v, k));
        return from < to;
    };
    return cut(px, qx, halfWidth) && cut(py, qy, halfDepth);
}

void OnFoot::setBoxes(std::vector<Box> boxes) {
    boxes_ = std::move(boxes);
    squares_.clear(), corners_.clear(), goals_.clear(), shapes_.clear();
    places_.assign(4 * boxes_.size(), {});
    for (const Box& b : boxes_)
        shapes_.push_back({b.x, b.y, std::cos(b.heading), std::sin(b.heading), b.width / 2 - 0.3, b.depth / 2 - 0.3,
                           0.5 * std::hypot(b.width, b.depth) + 0.01});
    for (size_t i = 0; i < boxes_.size(); ++i) {
        const Box& b = boxes_[i];
        const double reach = 0.5 * std::hypot(b.width, b.depth);
        for (double x = b.x - reach; x < b.x + reach + kBlock; x += kBlock)
            for (double y = b.y - reach; y < b.y + reach + kBlock; y += kBlock) {
                auto& list = squares_[blockAt(std::min(x, b.x + reach), std::min(y, b.y + reach))];
                if (list.empty() || list.back() != static_cast<int>(i)) list.push_back(static_cast<int>(i));
            }
    }
}

void OnFoot::setStreets(std::vector<Spot> junctions, std::vector<Street> streets) {
    junctions_ = std::move(junctions), streets_ = std::move(streets);
    stops_.clear(), rests_.clear();
    leaving_.assign(junctions_.size(), {}), lengths_.assign(streets_.size(), 0);
    for (size_t n = 0; n < junctions_.size(); ++n)
        stops_.push_back({junctions_[n].x, junctions_[n].y, static_cast<int>(n), static_cast<int>(n), 0, 0});
    for (size_t e = 0; e < streets_.size(); ++e) {
        const Street& k = streets_[e];
        leaving_[of(k.from)].push_back(static_cast<int>(e));
        if (k.to != k.from) leaving_[of(k.to)].push_back(static_cast<int>(e));
        const size_t first = stops_.size();
        double x = junctions_[of(k.from)].x, y = junctions_[of(k.from)].y, gone = 0;
        for (const Spot& p : k.between) {
            gone += std::hypot(p.x - x, p.y - y), x = p.x, y = p.y;
            stops_.push_back({x, y, k.from, k.to, gone, 0});
        }
        gone += std::hypot(junctions_[of(k.to)].x - x, junctions_[of(k.to)].y - y);
        for (size_t i = first; i < stops_.size(); ++i) stops_[i].on = gone - stops_[i].back;
        lengths_[e] = gone;
    }
}

void OnFoot::around(double x, double y, double reach, std::set<int>& out) const {
    for (double a = x - reach; a < x + reach + kBlock; a += kBlock)
        for (double b = y - reach; b < y + reach + kBlock; b += kBlock)
            if (const auto found = squares_.find(blockAt(std::min(a, x + reach), std::min(b, y + reach)));
                found != squares_.end())
                out.insert(found->second.begin(), found->second.end());
}

bool OnFoot::sight(double ax, double ay, double bx, double by) const {
    const double length = std::hypot(bx - ax, by - ay);
    const int steps = 1 + static_cast<int>(length / (kBlock / 4));
    int64_t last = -1;
    for (int i = 0; i <= steps; ++i) {
        const double u = static_cast<double>(i) / steps;
        const int64_t square = blockAt(ax + (bx - ax) * u, ay + (by - ay) * u);
        if (square == last) continue;
        last = square;
        const auto found = squares_.find(square);
        if (found == squares_.end()) continue;
        for (const int b : found->second)
            if (shapes_[of(b)].crosses(ax, ay, bx, by)) return false;
    }
    return true;
}

Spot OnFoot::freeGround(double x, double y) const {
    for (int k = 0; k < 600; ++k)
        if (const Spot p{x + 0.05 * k * std::cos(2.4 * k), y + 0.05 * k * std::sin(2.4 * k)}; outside(p.x, p.y)) return p;
    return {x, y};
}

bool OnFoot::corner(int64_t number, Spot& at) const {
    Corner& known = places_[static_cast<size_t>(number)];
    if (known.state == Corner::State::Unknown) {
        const Box& b = boxes_[static_cast<size_t>(number / 4)];
        const double c = shapes_[static_cast<size_t>(number / 4)].cos, s = shapes_[static_cast<size_t>(number / 4)].sin;
        known.state = Corner::State::Blocked;
        for (const double off : {kOffWall, 0.4, 0.15}) { // closer to the wall where the next house leaves only a narrow gap
            const double u = (number & 1 ? 1 : -1) * (b.width / 2 + off), v = (number & 2 ? 1 : -1) * (b.depth / 2 + off);
            known.at = {b.x + u * c - v * s, b.y + u * s + v * c};
            if (!outside(known.at.x, known.at.y)) continue;
            known.state = Corner::State::Free;
            break;
        }
    }
    at = known.at;
    return known.state == Corner::State::Free;
}

/// The corners in view of a place, with their distances.
OnFoot::Seen OnFoot::cornersFrom(double x, double y) const {
    Seen out;
    std::set<int> near;
    around(x, y, kStraight, near);
    for (const int b : near)
        for (int k = 0; k < 4; ++k) {
            Spot p;
            const int64_t number = 4 * int64_t{b} + k;
            if (!corner(number, p)) continue;
            const double away = std::hypot(p.x - x, p.y - y);
            if (away <= kStraight && away > 1e-6 && sight(x, y, p.x, p.y)) out.push_back({number, away});
        }
    return out;
}

const OnFoot::Seen& OnFoot::cornersOf(Spot goal) const {
    const std::pair<double, double> key{goal.x, goal.y};
    if (const auto found = goals_.find(key); found != goals_.end()) return found->second;
    if (goals_.size() >= kGoalsKept) goals_.clear();
    return goals_.emplace(key, cornersFrom(goal.x, goal.y)).first->second;
}

bool OnFoot::round(Spot me, Spot goal, Spot& first, double longest) const {
    struct Open {
        double cost, gone;
        int64_t corner;
        bool operator<(const Open& o) const { return cost != o.cost ? cost > o.cost : corner > o.corner; }
    };
    std::priority_queue<Open> open;
    std::unordered_map<int64_t, double> best;
    const auto reach = [&](int64_t number, double gone) {
        const auto [it, fresh] = best.try_emplace(number, gone);
        if (!fresh && it->second <= gone + 1e-9) return;
        it->second = gone;
        Spot p;
        corner(number, p);
        if (const double cost = gone + std::hypot(p.x - me.x, p.y - me.y); cost < longest) open.push({cost, gone, number});
    };
    // From the end backwards: the first corner in view is the one to go to.
    for (const auto& [number, away] : cornersOf(goal)) reach(number, away);
    for (int n = 0; !open.empty() && n < kCornersTried; ++n) {
        const Open o = open.top();
        open.pop();
        if (o.gone > best[o.corner] + 1e-9) continue;
        corner(o.corner, first);
        if (std::hypot(first.x - me.x, first.y - me.y) > 0.3 && sight(me.x, me.y, first.x, first.y)) return true;
        auto known = corners_.find(o.corner);
        if (known == corners_.end()) known = corners_.emplace(o.corner, cornersFrom(first.x, first.y)).first;
        for (const auto& [number, away] : known->second) reach(number, o.gone + away);
    }
    return false;
}

/// How far it is along the streets from each stop to the junction nearest to (x, y).
const std::vector<double>& OnFoot::streetsTo(double x, double y) const {
    int to = -1;
    double least = 1e18;
    for (size_t n = 0; n < junctions_.size(); ++n)
        if (const double d = std::hypot(junctions_[n].x - x, junctions_[n].y - y); d < least && !leaving_[n].empty())
            least = d, to = static_cast<int>(n);
    const auto [found, fresh] = rests_.try_emplace(to);
    std::vector<double>& out = found->second;
    if (!fresh) return out;
    std::vector<double> node(junctions_.size(), 1e18);
    using Entry = std::pair<double, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> todo;
    if (to >= 0) node[of(to)] = 0, todo.push({0, to});
    while (!todo.empty()) {
        const auto [d, n] = todo.top();
        todo.pop();
        if (d > node[of(n)]) continue;
        for (const int e : leaving_[of(n)]) {
            const int next = streets_[of(e)].from == n ? streets_[of(e)].to : streets_[of(e)].from;
            const double all = d + lengths_[of(e)];
            if (all >= node[of(next)]) continue;
            node[of(next)] = all, todo.push({all, next});
        }
    }
    for (const Stop& p : stops_) out.push_back(std::min(node[of(p.from)] + p.back, node[of(p.to)] + p.on));
    return out;
}

Next OnFoot::next(Spot me, Spot goal) const {
    const double left = std::hypot(goal.x - me.x, goal.y - me.y);
    if (left < 3 || sight(me.x, me.y, goal.x, goal.y)) return {Next::Kind::Goal, goal};
    if (left < kRoundHouses && outside(me.x, me.y)) { // the length of this way decides, so nobody changes their mind on it
        const Spot to = freeGround(goal.x, goal.y);
        if (sight(me.x, me.y, to.x, to.y)) return {Next::Kind::Beside, to};
        if (Spot first; round(me, to, first, kRoundHouses)) return {Next::Kind::Round, first};
    }
    // Along the streets. Every place on them has a length of its own to the goal, and people go to the one in view from which it
    // is shortest all in all. So each step leaves less, and nobody turns round on the way.
    const std::vector<double>& rest = streetsTo(goal.x, goal.y);
    std::vector<std::pair<double, size_t>> order;
    size_t closest = 0;
    double away = 1e18;
    for (size_t i = 0; i < stops_.size(); ++i) {
        const double d = std::hypot(stops_[i].x - me.x, stops_[i].y - me.y);
        if (d < away && rest[i] < 1e17) away = d, closest = i;
        if (d < kStopsInView && d > 0.3 && rest[i] < 1e17) order.push_back({d + rest[i], i});
    }
    std::sort(order.begin(), order.end());
    for (const auto& [all, i] : order)
        if (sight(me.x, me.y, stops_[i].x, stops_[i].y)) return {Next::Kind::Round, {stops_[i].x, stops_[i].y}};
    // No street in view, as in a yard: round the houses to the nearest one.
    if (Spot first;
        away < kOutOfYards && outside(me.x, me.y) && round(me, {stops_[closest].x, stops_[closest].y}, first, kOutOfYards))
        return {Next::Kind::Round, first};
    return {Next::Kind::Goal, goal}; // in a yard without a way out: better than standing there for ever
}

} // namespace metro::nav
