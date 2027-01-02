// SPDX-License-Identifier: Apache-2.0
// Two ways of finding the way on foot through Town12, for the same journeys: the one the game uses (from corner to corner of the
// houses, Simulation/Navigation/OnFoot.cpp, and along the streets when it is far), and a search in two levels over squares of a
// metre, as Frontline's hnav.gd does it (tiles of 16 m, entrances where two tiles touch). A search over all squares says how
// short a way can be.
// Usage: metrosim_ways_on_foot <Simulation/Data> [journeys of each length]
#include "Events/BattleGround.h"
#include "World/Simulation.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <queue>
#include <string>

using namespace metro;

namespace {
using Clock = std::chrono::steady_clock;
double since(Clock::time_point t) { return std::chrono::duration<double, std::micro>(Clock::now() - t).count(); }
double share(std::vector<double> v, double part) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, static_cast<size_t>(part * static_cast<double>(v.size())))];
}

struct Squares {
    static constexpr int kTile = 16;
    double x0 = 0, y0 = 0;
    int nx = 0, ny = 0;
    std::vector<char> open;
    std::vector<float> cost; ///< of the search going on
    std::vector<int> round, tileRound;
    int now = 0;

    struct Gate {
        int cell, tile;
        std::vector<std::pair<int, float>> next;
    };
    std::vector<Gate> gates;
    std::vector<std::vector<int>> ofTile;

    bool is(int x, int y) const { return x >= 0 && y >= 0 && x < nx && y < ny && open[static_cast<size_t>(y * nx + x)]; }
    int cell(double x, double y) const { return static_cast<int>(y - y0) * nx + static_cast<int>(x - x0); }
    int tileOf(int c) const { return c / nx / kTile * tilesX() + c % nx / kTile; }
    int tilesX() const { return (nx + kTile - 1) / kTile; }
    double guess(int a, int b) const {
        const double dx = std::abs(a % nx - b % nx), dy = std::abs(a / nx - b / nx);
        return std::max(dx, dy) + 0.41421356 * std::min(dx, dy);
    }
    /// Length of the shortest way, or -1. `tile` >= 0 keeps to one tile.
    double search(int from, int to, int tile = -1) {
        using Entry = std::pair<double, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> todo;
        ++now;
        round[static_cast<size_t>(from)] = now, cost[static_cast<size_t>(from)] = 0;
        todo.push({guess(from, to), from});
        while (!todo.empty()) {
            const auto [f, c] = todo.top();
            todo.pop();
            const double gone = cost[static_cast<size_t>(c)];
            if (c == to) return gone;
            if (f > gone + guess(c, to) + 1e-3) continue;
            const int x = c % nx, y = c / nx;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    if ((!dx && !dy) || !is(x + dx, y + dy) || !is(x + dx, y) || !is(x, y + dy)) continue;
                    const int n = c + dy * nx + dx;
                    if (tile >= 0 && tileOf(n) != tile) continue;
                    const double all = gone + (dx && dy ? 1.41421356 : 1);
                    const size_t i = static_cast<size_t>(n);
                    if (round[i] == now && cost[i] <= all + 1e-4) continue;
                    round[i] = now, cost[i] = static_cast<float>(all);
                    todo.push({all + guess(n, to), n});
                }
        }
        return -1;
    }
    void gate(int a, int b) {
        const int one = static_cast<int>(gates.size());
        gates.push_back({a, tileOf(a), {{one + 1, 1.f}}}), gates.push_back({b, tileOf(b), {{one, 1.f}}});
        ofTile[static_cast<size_t>(tileOf(a))].push_back(one), ofTile[static_cast<size_t>(tileOf(b))].push_back(one + 1);
    }
    void build() {
        ofTile.assign(static_cast<size_t>(tilesX() * ((ny + kTile - 1) / kTile)), {});
        const auto border = [&](auto&& a, auto&& b, int length) { // a gate in the middle of each opening, two in a wide one
            for (int i = 0, first = -1; i <= length; ++i) {
                const bool through = i < length && open[static_cast<size_t>(a(i))] && open[static_cast<size_t>(b(i))];
                if (through && first < 0) first = i;
                if (through || first < 0) continue;
                if (i - first > 6)
                    gate(a(first), b(first)), gate(a(i - 1), b(i - 1));
                else
                    gate(a((first + i) / 2), b((first + i) / 2));
                first = -1;
            }
        };
        for (int ty = 0; ty < ny; ty += kTile)
            for (int tx = 0; tx < nx; tx += kTile) {
                const int w = std::min(kTile, nx - tx), h = std::min(kTile, ny - ty);
                if (const int x = tx + kTile; x < nx)
                    border([&](int i) { return (ty + i) * nx + x - 1; }, [&](int i) { return (ty + i) * nx + x; }, h);
                if (const int y = ty + kTile; y < ny)
                    border([&](int i) { return (y - 1) * nx + tx + i; }, [&](int i) { return y * nx + tx + i; }, w);
            }
        for (size_t t = 0; t < ofTile.size(); ++t)
            for (const int a : ofTile[t])
                for (const int b : ofTile[t])
                    if (a < b)
                        if (const double d = search(gates[static_cast<size_t>(a)].cell, gates[static_cast<size_t>(b)].cell,
                                                    static_cast<int>(t));
                            d >= 0) {
                            gates[static_cast<size_t>(a)].next.push_back({b, static_cast<float>(d)});
                            gates[static_cast<size_t>(b)].next.push_back({a, static_cast<float>(d)});
                        }
    }
    double levels(int from, int to) {
        if (tileOf(from) == tileOf(to))
            if (const double d = search(from, to, tileOf(from)); d >= 0) return d;
        std::map<int, double> last;
        for (const int g : ofTile[static_cast<size_t>(tileOf(to))])
            if (const double d = search(gates[static_cast<size_t>(g)].cell, to, tileOf(to)); d >= 0) last[g] = d;
        std::vector<float> gone(gates.size() + 1, 1e9f);
        using Entry = std::pair<double, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> todo;
        const int end = static_cast<int>(gates.size());
        const auto reach = [&](int g, double d) {
            if (d >= gone[static_cast<size_t>(g)] - 1e-4) return;
            gone[static_cast<size_t>(g)] = static_cast<float>(d);
            todo.push({d + (g == end ? 0 : guess(gates[static_cast<size_t>(g)].cell, to)), g});
        };
        for (const int g : ofTile[static_cast<size_t>(tileOf(from))])
            if (const double d = search(from, gates[static_cast<size_t>(g)].cell, tileOf(from)); d >= 0) reach(g, d);
        while (!todo.empty()) {
            const int g = todo.top().second;
            const double f = todo.top().first;
            todo.pop();
            const double d = gone[static_cast<size_t>(g)];
            if (g == end) return d;
            if (f > d + guess(gates[static_cast<size_t>(g)].cell, to) + 1e-2) continue;
            for (const auto& [n, c] : gates[static_cast<size_t>(g)].next) reach(n, d + c);
            if (const auto it = last.find(g); it != last.end()) reach(end, d + it->second);
        }
        return -1;
    }
};
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const auto text = [&](const std::string& name) {
        std::ifstream in(argv[1] + ("/" + name), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const int each = argc > 2 ? std::atoi(argv[2]) : 200;
    Scenario plan;
    if (!loadScenario(text("town12.json"), text("incident_types.json"), plan).empty()) return 1;
    if (!attachMap(text("maps/town12.json"), plan).empty()) return 1;
    Simulation s;
    if (!s.create(plan, 1).empty()) return 1;

    Squares g;
    double x1 = -1e9, y1 = -1e9;
    g.x0 = g.y0 = 1e9;
    for (const auto& b : s.w.buildings) {
        g.x0 = std::min(g.x0, b.x - 120), g.y0 = std::min(g.y0, b.y - 120);
        x1 = std::max(x1, b.x + 120), y1 = std::max(y1, b.y + 120);
    }
    g.nx = static_cast<int>(x1 - g.x0), g.ny = static_cast<int>(y1 - g.y0);
    const size_t cells = static_cast<size_t>(g.nx) * static_cast<size_t>(g.ny);
    g.open.resize(cells), g.cost.resize(cells), g.round.resize(cells);
    auto t = Clock::now();
    for (int y = 0; y < g.ny; ++y)
        for (int x = 0; x < g.nx; ++x) g.open[static_cast<size_t>(y * g.nx + x)] = s.outside(g.x0 + x + 0.5, g.y0 + y + 0.5);
    const double squares = since(t) / 1e6;
    t = Clock::now();
    g.build();
    size_t links = 0;
    for (const auto& k : g.gates) links += k.next.size();
    const double bytes = static_cast<double>(cells * (sizeof(char) + sizeof(float) + sizeof(int)) +
                                             g.gates.size() * sizeof(Squares::Gate) + links * sizeof(std::pair<int, float>));
    std::printf("{\"squares\":[%d,%d],\"gates\":%zu,\"links\":%zu,\"megabytes\":%.0f,\"seconds_squares\":%.1f,"
                "\"seconds_levels\":%.1f,\"journeys\":[",
                g.nx, g.ny, g.gates.size(), links, bytes / 1e6, squares, since(t) / 1e6);

    Rng r{2024};
    bool first = true;
    for (const auto [low, high] : {std::pair{10.0, 40.0}, {40.0, 110.0}, {110.0, 300.0}, {300.0, 700.0}}) {
        std::vector<double> step, one, two, all, longer, longerTwo;
        int arrived = 0, asked = 0, lost = 0, jumps = 0, inside = 0;
        for (int tries = 0; asked < each && tries < 100000; ++tries) {
            const Building& b = s.w.buildings[static_cast<size_t>(r.index(sizeOf(s.w.buildings)))];
            combat::Spot me, to;
            me.x = b.x + r.range(-60, 60), me.y = b.y + r.range(-60, 60);
            const double way = r.range(0, 6.2831853), far = r.range(low, high);
            to.x = me.x + far * std::cos(way), to.y = me.y + far * std::sin(way);
            if (to.x < g.x0 + 2 || to.y < g.y0 + 2 || to.x > x1 - 3 || to.y > y1 - 3) continue;
            const int from = g.cell(me.x, me.y), goal = g.cell(to.x, to.y);
            if (!s.outside(me.x, me.y) || !s.outside(to.x, to.y) || !g.open[static_cast<size_t>(from)] ||
                !g.open[static_cast<size_t>(goal)] || s.inSight(me.x, me.y, to.x, to.y)) // in view there is nothing to find
                continue;
            t = Clock::now();
            const double best = g.search(from, goal);
            const double flat = since(t);
            if (best < 0) continue; // a yard without a way out
            ++asked, all.push_back(flat);
            t = Clock::now();
            const double coarse = g.levels(from, goal);
            two.push_back(since(t));
            lost += coarse < 0;
            if (coarse >= 0) longerTwo.push_back(coarse / best);
            BattleGround ground(s, me.x, me.y, 1);
            double walked = 0, took = 0;
            bool there = false;
            for (int n = 0; !there && n < 60 + 4 * best; ++n) {
                const combat::Spot was = me;
                t = Clock::now();
                ground.move(0, me, to, 1.5);
                took = since(t), step.push_back(took);
                if (!n) one.push_back(took);
                const double went = std::hypot(me.x - was.x, me.y - was.y);
                walked += went, jumps += went > 2, inside += !s.outside(me.x, me.y);
                there = std::hypot(me.x - to.x, me.y - to.y) < 1;
            }
            arrived += there;
            if (there) longer.push_back(walked / best);
        }
        std::printf("%s{\"metres\":[%.0f,%.0f],\"asked\":%d,\"game\":{\"arrived\":%d,\"jumps\":%d,\"inside_walls\":%d,"
                    "\"length_median\":%.3f,\"length_95\":%.3f,\"first_us\":%.1f,\"first_us_95\":%.1f,\"second_us\":%.1f,"
                    "\"second_us_95\":%.1f},\"two_levels\":{\"arrived\":%d,\"length_median\":%.3f,\"length_95\":%.3f,\"us\":%.1f,"
                    "\"us_95\":%.1f},\"all_squares_us\":%.1f}",
                    first ? "" : ",", low, high, asked, arrived, jumps, inside, share(longer, 0.5), share(longer, 0.95),
                    share(one, 0.5), share(one, 0.95), share(step, 0.5), share(step, 0.95), asked - lost, share(longerTwo, 0.5),
                    share(longerTwo, 0.95), share(two, 0.5), share(two, 0.95), share(all, 0.5));
        std::fflush(stdout);
        first = false;
    }
    std::printf("]}\n");
}
