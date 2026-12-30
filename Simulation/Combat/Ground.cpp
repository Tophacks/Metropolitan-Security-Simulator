// SPDX-License-Identifier: Apache-2.0
#include "Combat/Ground.h"
#include "World/Interior.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace metro::combat {

namespace {
constexpr double kDoorHalf = 0.8, kWallHalf = 0.1, kTallWall = 3.0;

double furnitureHeight(const std::string& item) {
    if (item == "locker" || item == "shelf") return 1.75;
    if (item == "crate") return 1.3;
    if (item == "counter" || item == "lectern") return 1.1;
    if (item == "console" || item == "desk") return 1.0;
    if (item == "workbench" || item == "sofa") return 0.9;
    return item == "chair" ? 0.0 : 0.75; // one can push a chair away
}
} // namespace

void Ground::begin(double cx, double cy, double half_) {
    x = cx, y = cy, half = half_;
    solids.clear(), levels.clear(), stairs.clear(), shelters.clear(), places.clear(), doors.clear();
    Level g;
    g.x0 = cx - half, g.y0 = cy - half;
    g.nx = g.ny = static_cast<int>(2 * half / kCell);
    levels.push_back(std::move(g));
}

void Ground::box(SolidKind kind, int level, double px, double py, double heading, double hx, double hy, double height,
                 const char* item) {
    if (hx <= 0.01 || hy <= 0.01) return;
    Solid s;
    s.kind = kind, s.level = level, s.x = px, s.y = py, s.heading = heading, s.hx = hx, s.hy = hy, s.height = height,
    s.item = item;
    s.c = std::cos(heading), s.s = std::sin(heading);
    solids.push_back(s);
}

void Ground::addHouse(const Building& b) {
    box(SolidKind::House, 0, b.x, b.y, b.heading, b.width / 2, b.depth / 2, 3.6 * std::max(1, b.floors));
}

void Ground::addObstacle(const Obstacle& o) {
    box(SolidKind::Vehicle, 0, o.x, o.y, o.heading, o.length / 2, o.width / 2, o.height);
}

void Ground::addInterior(const Building& b, const Interior& p) {
    const double along = std::atan2(p.py, p.px);
    std::vector<int> own;
    for (int f = 0; f < p.floors; ++f) {
        if (f == 0) {
            own.push_back(0);
            continue;
        }
        Level l;
        l.building = b.id, l.floor = f, l.z = kFloorHeight * f;
        const double reach = 0.5 * std::hypot(p.length, p.depth) + 1;
        l.x0 = b.x - reach, l.y0 = b.y - reach;
        l.nx = l.ny = static_cast<int>(2 * reach / kCell) + 1;
        own.push_back(static_cast<int>(levels.size()));
        levels.push_back(std::move(l));
    }
    const int house = b.id;
    // In the frame of the plan: from (p0, q0) to (p1, q1), along one of its axes.
    const auto wall = [&](int level, double p0, double q0, double p1, double q1) {
        if (std::abs(p1 - p0) + std::abs(q1 - q0) < 0.05) return;
        double wx, wy;
        p.toWorld((p0 + p1) / 2, (q0 + q1) / 2, wx, wy);
        box(SolidKind::Wall, level, wx, wy, along, std::abs(p1 - p0) / 2 + kWallHalf, std::abs(q1 - q0) / 2 + kWallHalf,
            kTallWall);
    };
    const auto spot = [&](int level, double u, double v) {
        Spot s;
        s.level = level;
        p.toWorld(u, v, s.x, s.y);
        return s;
    };
    for (int f = 0; f < p.floors; ++f) {
        const int level = own[static_cast<size_t>(f)];
        if (f == 0) {
            wall(level, 0, 0, p.entry - kDoorHalf - 0.1, 0), wall(level, p.entry + kDoorHalf + 0.1, 0, p.length, 0);
            doors.push_back(spot(level, p.entry, 0));
        } else {
            wall(level, 0, 0, p.length, 0);
        }
        wall(level, 0, p.depth, p.length, p.depth);
        wall(level, 0, 0, 0, p.depth), wall(level, p.length, 0, p.length, p.depth);
        for (size_t i = 0; i < p.rooms.size(); ++i) {
            const Room& r = p.rooms[i];
            if (r.floor != f) continue;
            const bool open = r.kind == RoomKind::Hall || r.kind == RoomKind::Stairs;
            if (r.p0 > 0.4) wall(level, r.p0, r.q0, r.p0, r.q1);
            if (r.p1 < p.length - 0.4) wall(level, r.p1, r.q0, r.p1, r.q1);
            if (!open) {
                wall(level, r.p0, r.doorQ, r.doorP - kDoorHalf, r.doorQ),
                    wall(level, r.doorP + kDoorHalf, r.doorQ, r.p1, r.doorQ);
                doors.push_back(spot(level, r.doorP, r.doorQ));
                SearchPlace s;
                const double in = r.doorQ > r.q0 + 0.1 ? -1.1 : 1.1; // from the door one sees most of the room
                s.at = spot(level, r.doorP, r.doorQ + in), s.house = house, s.room = static_cast<int>(i);
                places.push_back(s);
            }
            for (const Seat& t : r.spots) {
                const double high = *t.item ? furnitureHeight(t.item) : 0;
                if (high <= 0) continue;
                const Spot m = spot(level, t.ip, t.iq);
                box(SolidKind::Furniture, level, m.x, m.y, along + t.heading, t.id / 2, t.iw / 2, high, t.item);
            }
            if (r.kind != RoomKind::Stairs || p.floors < 2) continue;
            // Two flights beside each other at one side of the stairwell: the outer one for going up, the inner one for down.
            const double foot = r.q0 + 0.75, top = r.q1 - 0.8, middle = (foot + top) / 2, half_ = (top - foot) / 2 - 0.45;
            if (half_ < 0.2) continue;
            const Spot m = spot(level, p.entry - 0.76, middle);
            box(SolidKind::Steps, level, m.x, m.y, along, 0.66, half_, 1.0);
            if (f + 1 >= p.floors) continue;
            const int above = own[static_cast<size_t>(f + 1)];
            for (const double lane : {-1.06, -0.46}) {
                const bool up = lane < -0.8;
                const Spot a = spot(level, p.entry + lane, foot), z_ = spot(above, p.entry + lane, top);
                stairs.push_back(up ? Stair{level, above, a.x, a.y, z_.x, z_.y} : Stair{above, level, z_.x, z_.y, a.x, a.y});
                doors.push_back(a), doors.push_back(z_);
            }
        }
    }
}

int Ground::levelOf(Id building, int floor) const {
    if (floor <= 0) return 0;
    for (size_t i = 1; i < levels.size(); ++i)
        if (levels[i].building == building && levels[i].floor == floor) return static_cast<int>(i);
    return -1;
}

bool Ground::inside(const Spot& p) const {
    if (p.level > 0) return true;
    int hits = 0; // closed in on both sides along both axes of a wall
    for (const double a : {0.0, 1.5707963, 3.1415927, 4.712389}) hits += reach(p, a + 0.3, 14) < 13.9;
    return hits == 4 && std::any_of(places.begin(), places.end(), [&](const SearchPlace& s) {
               return s.house >= 0 && s.at.level == 0 && std::hypot(s.at.x - p.x, s.at.y - p.y) < 14;
           });
}

double Ground::z(const Actor& a) const {
    const double here = levels[static_cast<size_t>(a.at.level)].z;
    if (a.stair < 0) return here;
    const Stair& s = stairs[static_cast<size_t>(a.stair)];
    const double from = levels[static_cast<size_t>(s.from)].z, to = levels[static_cast<size_t>(s.to)].z;
    return from + (to - from) * std::clamp((a.climbed - 0.12) / 0.76, 0.0, 1.0);
}

double Ground::distanceTo(const Solid& s, double px, double py) const {
    const double dx = px - s.x, dy = py - s.y;
    const double u = std::max(0.0, std::abs(dx * s.c + dy * s.s) - s.hx), v = std::max(0.0, std::abs(dy * s.c - dx * s.s) - s.hy);
    return std::sqrt(u * u + v * v);
}

int Ground::cell(const Level& l, double px, double py) const {
    const int i = static_cast<int>(std::floor((px - l.x0) / kCell)), j = static_cast<int>(std::floor((py - l.y0) / kCell));
    return i < 0 || j < 0 || i >= l.nx || j >= l.ny ? -1 : j * l.nx + i;
}

/// Calls `each` once for every solid whose squares the segment touches, until it returns false.
template <class F> void Ground::near(int level, double ax, double ay, double bx, double by, F&& each) const {
    const Level& l = levels[static_cast<size_t>(level)];
    const int wide = width_[static_cast<size_t>(level)];
    const auto& cells = cells_[static_cast<size_t>(level)];
    const int high = static_cast<int>(cells.size()) / wide;
    ++round_;
    const double length = std::hypot(bx - ax, by - ay);
    const int steps = static_cast<int>(length / (kSquare / 2)) + 1;
    int last = -1;
    for (int k = 0; k <= steps; ++k) {
        const double u = static_cast<double>(k) / steps;
        const int ci = static_cast<int>(std::floor((ax + (bx - ax) * u - l.x0) / kSquare)),
                  cj = static_cast<int>(std::floor((ay + (by - ay) * u - l.y0) / kSquare));
        if (cj * wide + ci == last) continue;
        last = cj * wide + ci;
        // The solids are entered with a margin, so that the squares beside the line are not needed.
        if (ci < 0 || cj < 0 || ci >= wide || cj >= high) continue;
        for (int i : cells[static_cast<size_t>(last)]) {
            uint32_t& seen = stamp_[static_cast<size_t>(i)];
            if (seen == round_) continue;
            seen = round_;
            if (!each(solids[static_cast<size_t>(i)])) return;
        }
    }
}

void Ground::rasterise() {
    cells_.assign(levels.size(), {});
    width_.assign(levels.size(), 1);
    for (size_t k = 0; k < levels.size(); ++k) {
        const int wide = static_cast<int>(levels[k].nx * kCell / kSquare) + 1,
                  high = static_cast<int>(levels[k].ny * kCell / kSquare) + 1;
        width_[k] = wide;
        cells_[k].assign(static_cast<size_t>(wide * high), {});
        levels[k].open.assign(static_cast<size_t>(levels[k].nx * levels[k].ny), k == 0 ? 1 : 0);
    }
    stamp_.assign(solids.size(), 0);
    round_ = 0;
    for (size_t i = 0; i < solids.size(); ++i) {
        const Solid& s = solids[i];
        Level& l = levels[static_cast<size_t>(s.level)];
        const double ex = std::abs(s.c) * s.hx + std::abs(s.s) * s.hy, ey = std::abs(s.s) * s.hx + std::abs(s.c) * s.hy;
        const auto each = [&](double margin, double size, int nx, int ny, auto&& f) {
            const int i0 = std::max(0, static_cast<int>(std::floor((s.x - ex - margin - l.x0) / size))),
                      i1 = std::min(nx - 1, static_cast<int>(std::floor((s.x + ex + margin - l.x0) / size))),
                      j0 = std::max(0, static_cast<int>(std::floor((s.y - ey - margin - l.y0) / size))),
                      j1 = std::min(ny - 1, static_cast<int>(std::floor((s.y + ey + margin - l.y0) / size)));
            for (int j = j0; j <= j1; ++j)
                for (int n = i0; n <= i1; ++n) f(n, j);
        };
        auto& squares = cells_[static_cast<size_t>(s.level)];
        const int wide = width_[static_cast<size_t>(s.level)];
        const double diagonal = kSquare * 0.7072;
        each(1.6, kSquare, wide, static_cast<int>(squares.size()) / wide, [&](int n, int j) {
            if (distanceTo(s, l.x0 + (n + 0.5) * kSquare, l.y0 + (j + 0.5) * kSquare) < diagonal + 1.6)
                squares[static_cast<size_t>(j * wide + n)].push_back(static_cast<int>(i));
        });
        if (s.level == 0)
            each(kClear, kCell, l.nx, l.ny, [&](int n, int j) {
                if (distanceTo(s, l.x0 + (n + 0.5) * kCell, l.y0 + (j + 0.5) * kCell) < kClear)
                    l.open[static_cast<size_t>(j * l.nx + n)] = 0;
            });
    }
}

void Ground::finish() {
    rasterise();
    // Upper floors are free only where one gets to from the steps, and the ground where one gets to from the edge.
    const auto spread = [&](size_t level, std::vector<int> open) {
        Level& l = levels[level];
        const auto free = [&](int c) {
            return clear({l.x0 + (c % l.nx + 0.5) * kCell, l.y0 + (c / l.nx + 0.5) * kCell, static_cast<int>(level)}, kClear);
        };
        for (int c : open) l.open[static_cast<size_t>(c)] = 2;
        while (!open.empty()) {
            const int c = open.back();
            open.pop_back();
            const int i = c % l.nx, j = c / l.nx;
            for (const auto& [di, dj] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                if (i + di < 0 || j + dj < 0 || i + di >= l.nx || j + dj >= l.ny) continue;
                const int n = (j + dj) * l.nx + i + di;
                uint8_t& o = l.open[static_cast<size_t>(n)];
                if (o == 2 || (level == 0 ? o == 0 : !free(n))) continue;
                o = 2;
                open.push_back(n);
            }
        }
    };
    // From the largest open part of the edge.
    std::vector<int> best;
    {
        Level& l = levels[0];
        std::vector<int> run;
        const auto edge = [&](int c) {
            if (l.open[static_cast<size_t>(c)]) {
                run.push_back(c);
                if (run.size() > best.size()) best = run;
            } else {
                run.clear();
            }
        };
        for (int i = 0; i < l.nx; ++i) edge(i);
        for (int j = 1; j < l.ny; ++j) edge(j * l.nx + l.nx - 1);
        for (int i = l.nx - 2; i >= 0; --i) edge((l.ny - 1) * l.nx + i);
        for (int j = l.ny - 2; j > 0; --j) edge(j * l.nx);
    }
    spread(0, best);
    for (const Stair& s : stairs) // both ends of a flight belong to the floor
        for (const auto& [level, px, py] : {std::tuple{s.from, s.x0, s.y0}, {s.to, s.x1, s.y1}})
            if (level > 0)
                if (const int c = cell(levels[static_cast<size_t>(level)], px, py); c >= 0)
                    spread(static_cast<size_t>(level), {c});
    size_t most = 0;
    for (const auto& l : levels) most = std::max(most, l.open.size());
    cost_.assign(most, 0), from_.assign(most, -1), visit_.assign(most, 0), visitRound_ = 0;
    for (int i = -2; i <= 2; ++i) // corners of the open ground
        for (int j = -2; j <= 2; ++j) {
            SearchPlace p;
            p.at = {x + i * half * 0.38, y + j * half * 0.38, 0};
            if (nearestFree(p.at, 5)) places.push_back(p);
        }
    places.erase(std::remove_if(places.begin(), places.end(), [&](SearchPlace& p) { return !nearestFree(p.at, 1.2); }),
                 places.end());
    findShelters();
}

/// Beside everything that is high enough to hide somebody who crouches, and at the ends of walls.
void Ground::findShelters() {
    for (const Solid& s : solids) {
        if (s.height < 0.9 || s.kind == SolidKind::Steps) continue;
        if (s.kind == SolidKind::Furniture && s.hx + s.hy < 0.55) continue;
        const double out = kClear + 0.14;
        const auto put = [&](double u, double v) {
            const Spot p{s.x + u * s.c - v * s.s, s.y + u * s.s + v * s.c, s.level};
            if (!reachable(p) || !clear(p, kBody + 0.02)) return;
            for (const Spot& d : doors)
                if (d.level == p.level && std::hypot(d.x - p.x, d.y - p.y) < 0.75) return;
            for (const Spot& o : shelters)
                if (o.level == p.level && std::hypot(o.x - p.x, o.y - p.y) < 0.7) return;
            shelters.push_back(p);
        };
        if (s.opaque()) { // corners only: along a wall there is nothing to look around
            for (const double a : {-1.0, 1.0})
                for (const double b : {-1.0, 1.0})
                    put(a * (s.hx - 0.25), b * (s.hy + out)), put(a * (s.hx + out), b * std::max(0.0, s.hy - 0.25));
            continue;
        }
        const int n = std::max(1, static_cast<int>(s.hx * 2 / 1.0)), m = std::max(1, static_cast<int>(s.hy * 2 / 1.0));
        for (int i = 0; i < n; ++i)
            for (const double b : {-1.0, 1.0}) put(-s.hx + (i + 0.5) * 2 * s.hx / n, b * (s.hy + out));
        for (int j = 0; j < m; ++j)
            for (const double a : {-1.0, 1.0}) put(a * (s.hx + out), -s.hy + (j + 0.5) * 2 * s.hy / m);
    }
}

bool Ground::clear(const Spot& p, double radius) const {
    const Level& l = levels[static_cast<size_t>(p.level)];
    if (p.x < l.x0 + 0.3 || p.y < l.y0 + 0.3 || p.x > l.x0 + l.nx * kCell - 0.3 || p.y > l.y0 + l.ny * kCell - 0.3) return false;
    bool ok = true;
    near(p.level, p.x, p.y, p.x, p.y, [&](const Solid& s) { return ok = distanceTo(s, p.x, p.y) >= radius; });
    return ok;
}

bool Ground::reachable(const Spot& p) const {
    const Level& l = levels[static_cast<size_t>(p.level)];
    const int c = cell(l, p.x, p.y);
    return c >= 0 && l.open[static_cast<size_t>(c)] == 2;
}

bool Ground::walkable(const Spot& a, const Spot& b) const {
    if (a.level != b.level) return false;
    const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
    if (length < 1e-6) return true;
    bool ok = true;
    near(a.level, a.x, a.y, b.x, b.y, [&](const Solid& s) {
        // The segment against the box grown by the radius of a body, corners taken as square.
        const double grow = kBody + 0.03;
        const double px = (a.x - s.x) * s.c + (a.y - s.y) * s.s, py = (a.y - s.y) * s.c - (a.x - s.x) * s.s;
        const double ux = dx * s.c + dy * s.s, uy = dy * s.c - dx * s.s;
        double from = 0, to = 1;
        for (const auto& [p, u, h] : {std::tuple{px, ux, s.hx + grow}, {py, uy, s.hy + grow}}) {
            if (std::abs(u) < 1e-9) {
                if (std::abs(p) >= h) return true;
                continue;
            }
            const double t0 = (-h - p) / u, t1 = (h - p) / u;
            from = std::max(from, std::min(t0, t1)), to = std::min(to, std::max(t0, t1));
            if (from >= to) return true;
        }
        return ok = false;
    });
    return ok;
}

bool Ground::nearestFree(Spot& p, double within) const {
    if (reachable(p) && clear(p, kClear)) return true;
    const Level& l = levels[static_cast<size_t>(p.level)];
    const int n = static_cast<int>(within / kCell) + 1, ci = static_cast<int>(std::floor((p.x - l.x0) / kCell)),
              cj = static_cast<int>(std::floor((p.y - l.y0) / kCell));
    double least = within;
    Spot best = p;
    bool found = false;
    for (int j = std::max(1, cj - n); j <= std::min(l.ny - 2, cj + n); ++j)
        for (int i = std::max(1, ci - n); i <= std::min(l.nx - 2, ci + n); ++i) {
            if (l.open[static_cast<size_t>(j * l.nx + i)] != 2) continue;
            const Spot q{l.x0 + (i + 0.5) * kCell, l.y0 + (j + 0.5) * kCell, p.level};
            if (const double d = std::hypot(q.x - p.x, q.y - p.y); d < least) least = d, best = q, found = true;
        }
    if (found) p = best;
    return found;
}

double Ground::exposure(const Spot& from, const Spot& to, bool crouched) const {
    if (from.level != to.level) return 0;
    const double dx = to.x - from.x, dy = to.y - from.y, length = std::hypot(dx, dy);
    if (length < 0.01) return 1;
    double open = 1;
    near(from.level, from.x, from.y, to.x, to.y, [&](const Solid& s) {
        const double px = (from.x - s.x) * s.c + (from.y - s.y) * s.s, py = (from.y - s.y) * s.c - (from.x - s.x) * s.s;
        const double ux = dx * s.c + dy * s.s, uy = dy * s.c - dx * s.s;
        double t0 = 0, t1 = 1;
        for (const auto& [p, u, h] : {std::tuple{px, ux, s.hx}, {py, uy, s.hy}}) {
            if (std::abs(u) < 1e-9) {
                if (std::abs(p) >= h) return true;
                continue;
            }
            const double a = (-h - p) / u, b = (h - p) / u;
            t0 = std::max(t0, std::min(a, b)), t1 = std::min(t1, std::max(a, b));
            if (t0 >= t1) return true;
        }
        if (s.opaque()) {
            open = 0;
            return false;
        }
        if ((1 - t1) * length > 1.7 || s.height < 0.7) return true; // one sees over it
        open = std::min(open, s.height >= 0.95 ? (crouched ? 0.1 : 0.55) : crouched ? 0.4 : 0.8);
        return true;
    });
    return open;
}

double Ground::reach(const Spot& p, double angle, double most) const {
    const double dx = std::cos(angle), dy = std::sin(angle);
    double least = most;
    near(p.level, p.x, p.y, p.x + dx * most, p.y + dy * most, [&](const Solid& s) {
        const double px = (p.x - s.x) * s.c + (p.y - s.y) * s.s, py = (p.y - s.y) * s.c - (p.x - s.x) * s.s;
        const double ux = dx * s.c + dy * s.s, uy = dy * s.c - dx * s.s;
        double t0 = 0, t1 = least;
        for (const auto& [q, u, h] : {std::tuple{px, ux, s.hx}, {py, uy, s.hy}}) {
            if (std::abs(u) < 1e-9) {
                if (std::abs(q) >= h) return true;
                continue;
            }
            const double a = (-h - q) / u, b = (h - q) / u;
            t0 = std::max(t0, std::min(a, b)), t1 = std::min(t1, std::max(a, b));
            if (t0 >= t1) return true;
        }
        least = std::min(least, t0);
        return true;
    });
    return least;
}

std::vector<Spot> Ground::path(const Spot& a, const Spot& b, const std::vector<Spot>& avoid) const {
    if (a.level != b.level) return {};
    if (avoid.empty() && walkable(a, b)) return {b};
    const Level& l = levels[static_cast<size_t>(a.level)];
    Spot start = a, end = b;
    if (!nearestFree(start, 1.6) || !nearestFree(end, 1.6)) return {};
    const int first = cell(l, start.x, start.y), goal = cell(l, end.x, end.y);
    if (first < 0 || goal < 0) return {};
    std::vector<int> costly;
    const auto extra = [&](int i, int j) {
        double e = 0;
        const double px = l.x0 + (i + 0.5) * kCell, py = l.y0 + (j + 0.5) * kCell;
        for (const Spot& s : avoid)
            if (s.level == a.level && std::abs(s.x - px) < 0.9 && std::abs(s.y - py) < 0.9) e += 5;
        return static_cast<float>(e);
    };
    const int gi = goal % l.nx, gj = goal / l.nx;
    const auto ahead = [&](int c) {
        const int di = std::abs(c % l.nx - gi), dj = std::abs(c / l.nx - gj);
        return static_cast<float>(std::max(di, dj) + 0.41421356 * std::min(di, dj));
    };
    ++visitRound_;
    using Entry = std::pair<float, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    const auto visited = [&](int c) { return visit_[static_cast<size_t>(c)] == visitRound_; };
    visit_[static_cast<size_t>(first)] = visitRound_, cost_[static_cast<size_t>(first)] = 0,
    from_[static_cast<size_t>(first)] = -1;
    open.push({ahead(first), first});
    bool found = false;
    for (int n = 0; !open.empty() && n < 60000; ++n) {
        const auto [value, c] = open.top();
        open.pop();
        if (c == goal) {
            found = true;
            break;
        }
        const float here = cost_[static_cast<size_t>(c)];
        if (value > here + ahead(c) + 1e-3f) continue;
        const int i = c % l.nx, j = c / l.nx;
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
                if ((!di && !dj) || i + di < 0 || j + dj < 0 || i + di >= l.nx || j + dj >= l.ny) continue;
                const int m = (j + dj) * l.nx + i + di;
                if (l.open[static_cast<size_t>(m)] != 2) continue;
                if (di && dj &&
                    (l.open[static_cast<size_t>(j * l.nx + i + di)] != 2 ||
                     l.open[static_cast<size_t>((j + dj) * l.nx + i)] != 2))
                    continue;
                const float next = here + (di && dj ? 1.41421356f : 1.0f) + (avoid.empty() ? 0 : extra(i + di, j + dj));
                if (visited(m) && cost_[static_cast<size_t>(m)] <= next) continue;
                visit_[static_cast<size_t>(m)] = visitRound_, cost_[static_cast<size_t>(m)] = next,
                from_[static_cast<size_t>(m)] = c;
                open.push({next + ahead(m), m});
            }
    }
    if (!found) return {};
    std::vector<Spot> raw;
    for (int c = goal; c >= 0; c = from_[static_cast<size_t>(c)])
        raw.push_back({l.x0 + (c % l.nx + 0.5) * kCell, l.y0 + (c / l.nx + 0.5) * kCell, a.level});
    std::reverse(raw.begin(), raw.end());
    if (walkable(raw.back(), b)) raw.push_back(b);
    // Straight on as far as one can. Around people the way keeps its bends.
    std::vector<Spot> way;
    size_t at_ = 0;
    const size_t far = avoid.empty() ? raw.size() : 6;
    while (at_ + 1 < raw.size()) {
        size_t next = at_ + 1;
        for (size_t k = std::min(raw.size() - 1, at_ + far); k > next; --k)
            if (walkable(raw[at_], raw[k])) {
                next = k;
                break;
            }
        way.push_back(raw[next]);
        at_ = next;
    }
    if (way.empty()) way.push_back(raw.back());
    return way;
}

bool Ground::stairTowards(int level, int goal, int& stair, bool& up) const {
    if (level == goal) return false;
    const Level &l = levels[static_cast<size_t>(level)], &g = levels[static_cast<size_t>(goal)];
    // Within one house one floor at a time; from one house to another by way of the ground.
    up = level == 0 || (goal != 0 && l.building == g.building && g.floor > l.floor);
    const Id house = level == 0 ? g.building : l.building;
    for (size_t i = 0; i < stairs.size(); ++i) {
        const Stair& s = stairs[i];
        if (s.from != level) continue;
        const Level& t = levels[static_cast<size_t>(s.to)];
        const Id its = s.to == 0 ? l.building : t.building;
        if (its != house || (t.floor > l.floor) != up) continue;
        stair = static_cast<int>(i);
        return true;
    }
    return false;
}

} // namespace metro::combat
