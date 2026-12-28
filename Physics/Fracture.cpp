// SPDX-License-Identifier: Apache-2.0
#include "Physics/Fracture.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace metro::physics {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kStep = 1.0 / 30, kGravity = 9.81;
constexpr double kPileCell = 0.75; ///< metres; pieces that land in the same square lie on top of each other
constexpr double kWallGap = 0.3;
} // namespace

Facade facadeOf(double width, double depth, int floors) {
    const auto columns = [](double metres) { return std::clamp(static_cast<int>(std::lround(metres / 7)), 1, kMaxColumns); };
    return {columns(width), columns(depth), std::clamp((floors + 1) / 2, 1, kMaxLevels)};
}

void columnsOf(const Facade& f, int side, int& first, int& count) {
    count = side % 2 ? f.alongY : f.alongX;
    first = side == 0 ? 0 : side == 1 ? f.alongX : side == 2 ? f.alongX + f.alongY : 2 * f.alongX + f.alongY;
}

Panel panelOf(const Facade& f, int cell) {
    const int around = f.grid().around, column = cell % around, level = cell / around;
    Panel p;
    int first = 0, count = 1;
    for (int side = 0; side < 4; ++side) {
        columnsOf(f, side, first, count);
        if (column < first + count) {
            p.side = side;
            break;
        }
    }
    p.u0 = static_cast<double>(column - first) / count;
    p.u1 = static_cast<double>(column - first + 1) / count;
    p.v0 = static_cast<double>(level) / f.levels;
    p.v1 = static_cast<double>(level + 1) / f.levels;
    return p;
}

std::vector<Loss> fracture(const Grid& g, const Strike& s, const Toughness& skin, const Toughness& body, Rng random) {
    std::vector<Loss> out;
    for (int cell = 0; cell < g.cells(); ++cell) {
        const double uneven = random.range(0.7, 1.15); // drawn for every component, so the pattern does not shift with the reach
        int across = std::abs(cell % g.around - s.cell % g.around);
        if (g.ring) across = std::min(across, g.around - across);
        double up = cell / g.around - s.cell / g.around;
        if (s.rises && up > 0) up *= 0.5;
        const double distance = std::sqrt(across * across + up * up);
        double local = s.impulse;
        if (cell != s.cell) {
            if (distance >= s.reach) continue;
            local *= (1 - distance / s.reach) * uneven;
        }
        Loss loss{cell, 0, severity(body, local)};
        loss.skin = std::max(severity(skin, local), loss.body);
        if (loss.skin > 0.05 || loss.body > 0.02) out.push_back(loss);
    }
    return out;
}

std::vector<Piece> settleDebris(const std::vector<DebrisSource>& sources, int cap) {
    int wanted = 0;
    for (const auto& s : sources) wanted += s.pieces;
    std::vector<Piece> out;
    std::map<std::pair<int, int>, double> pile;
    int seen = 0;
    for (const auto& s : sources) {
        // Rounding the running total shares the cap out exactly.
        int count = s.pieces;
        if (wanted > cap && cap >= 0)
            count = static_cast<int>(static_cast<int64_t>(seen + s.pieces) * cap / wanted -
                                     static_cast<int64_t>(seen) * cap / wanted);
        seen += s.pieces;
        Rng r{s.seed};
        const bool wall = s.nx != 0 || s.ny != 0;
        for (int i = 0; i < count; ++i) {
            Piece p;
            p.material = s.material;
            p.size = s.size * r.range(0.45, 1.2);
            const double along = (r.uniform() - 0.5) * s.width;
            p.x0 = p.x = s.x + (wall ? -s.ny * along + s.nx * kWallGap : along);
            p.y0 = p.y = s.y + (wall ? s.nx * along + s.ny * kWallGap : (r.uniform() - 0.5) * s.width);
            p.z0 = p.z = s.z + (wall ? r.range(-0.5, 0.5) : 0.1);
            const double heading = r.range(0, 2 * kPi), push = r.range(0.2, 1.4), out_ = r.range(0.5, 2.8);
            double vx = std::cos(heading) * push + s.nx * out_, vy = std::sin(heading) * push + s.ny * out_;
            double vz = r.range(0.2, 2.2);
            int step = 0;
            double floor = 0;
            for (; step < kDebrisSteps; ++step) {
                p.x += vx * kStep;
                p.y += vy * kStep;
                vz -= kGravity * kStep;
                p.z += vz * kStep;
                const double off = (p.x - s.x) * s.nx + (p.y - s.y) * s.ny;
                if (wall && off < kWallGap) { // pieces do not fall back into the building
                    p.x += (kWallGap - off) * s.nx;
                    p.y += (kWallGap - off) * s.ny;
                }
                const auto square =
                    std::pair{static_cast<int>(std::floor(p.x / kPileCell)), static_cast<int>(std::floor(p.y / kPileCell))};
                const auto under = pile.find(square);
                floor = (under == pile.end() ? 0 : under->second) + 0.3 * p.size;
                if (p.z > floor) continue;
                p.z = floor;
                if (vz > -0.6 && vx * vx + vy * vy < 0.05) break;
                vz *= -0.28;
                vx *= 0.5;
                vy *= 0.5;
            }
            p.z = floor;
            // Lying pieces spread sideways, so a square rises by only part of a piece's height.
            pile[{static_cast<int>(std::floor(p.x / kPileCell)), static_cast<int>(std::floor(p.y / kPileCell))}] = floor;
            p.yaw = r.range(0, 2 * kPi);
            p.tilt = r.range(-0.5, 0.5);
            p.seconds = step * kStep;
            out.push_back(p);
        }
    }
    return out;
}

} // namespace metro::physics
