// SPDX-License-Identifier: Apache-2.0
// Roads with their true course, as an imported map has them.
#include "World/Simulation.h"
#include "World/Street.h"

namespace metro {

/// Works out what the saved course of every road implies: distances, normals, and which approaches of a junction face each other.
void layRoads(World& w) {
    for (Edge& e : w.edges) {
        const size_t n = e.course.size() / kCourseColumns;
        e.points.assign(n, {});
        for (size_t i = 0; i < n; ++i) {
            const double* c = &e.course[i * kCourseColumns];
            e.points[i] = {c[0], c[1], c[2], {c[3], c[4]}, {c[5], c[6]}};
        }
        for (size_t i = 1; i < n; ++i) {
            const RoadPoint& p = e.points[i - 1];
            RoadPoint& q = e.points[i];
            const double dx = q.x - p.x, dy = q.y - p.y;
            q.s = p.s + std::sqrt(dx * dx + dy * dy);
        }
        for (size_t i = 0; i < n; ++i) { // the normal in the middle of a bend halves the angle, so lanes stay continuous
            const RoadPoint &p = e.points[i ? i - 1 : 0], &q = e.points[std::min(i + 1, n - 1)];
            const double dx = q.x - p.x, dy = q.y - p.y, d = std::sqrt(dx * dx + dy * dy);
            if (d > 0) e.points[i].nx = -dy / d, e.points[i].ny = dx / d;
        }
        if (n > 1) e.length = e.points.back().s;
    }
    for (Id id = 0; id < sizeOf(w.nodes); ++id) {
        double hx = 0, hy = 0;
        for (Id road : w.nodes[static_cast<size_t>(id)].edges) {
            Edge& e = w.edges[static_cast<size_t>(road)];
            if (e.points.empty()) continue;
            const bool leaves = e.from == id;
            const RoadPoint& p = leaves ? e.points.front() : e.points.back();
            if (hx == 0 && hy == 0) hx = -p.ny, hy = p.nx;
            const double along = std::abs(hx * -p.ny + hy * p.nx), across = std::abs(hx * p.nx + hy * p.ny);
            e.axis[leaves ? 1 : 0] = along >= across ? 0 : 1;
        }
    }
}

RoadSpot roadSpot(const Edge& e, double along, double right) {
    const auto& p = e.points;
    along = std::clamp(along, 0.0, e.length);
    size_t i = 1;
    while (i + 1 < p.size() && p[i].s < along) ++i;
    const RoadPoint &a = p[i - 1], &b = p[i];
    const double d = b.s - a.s, f = d > 0 ? (along - a.s) / d : 0;
    const double nx = lerp(a.nx, b.nx, f), ny = lerp(a.ny, b.ny, f);
    return {lerp(a.x, b.x, f) + nx * right, lerp(a.y, b.y, f) + ny * right, lerp(a.z, b.z, f), std::atan2(-nx, ny)};
}

double roadColumn(const Edge& e, double along, bool kerb, int side) {
    const auto& p = e.points;
    size_t i = 1;
    while (i + 1 < p.size() && p[i].s < along) ++i;
    const RoadPoint &a = p[i - 1], &b = p[i];
    const double d = b.s - a.s, f = d > 0 ? clamp01((along - a.s) / d) : 0;
    const size_t k = static_cast<size_t>(side);
    return kerb ? lerp(a.kerb[k], b.kerb[k], f) : lerp(a.lane[k], b.lane[k], f);
}

RoadFoot roadFoot(const World& w, const Edge& e, double x, double y) {
    RoadFoot best;
    const auto consider = [&](double ax, double ay, double bx, double by, double start) {
        const double dx = bx - ax, dy = by - ay, square = dx * dx + dy * dy;
        const double t = square > 0 ? clamp01(((x - ax) * dx + (y - ay) * dy) / square) : 0;
        const double ox = ax + dx * t - x, oy = ay + dy * t - y, away = std::sqrt(ox * ox + oy * oy);
        if (away < best.away - 1e-6) best = {start + t * std::sqrt(square), away};
    };
    if (e.points.empty()) {
        const Node &a = w.nodes[static_cast<size_t>(e.from)], &b = w.nodes[static_cast<size_t>(e.to)];
        consider(a.x, a.y, b.x, b.y, 0);
    }
    for (size_t i = 1; i < e.points.size(); ++i)
        consider(e.points[i - 1].x, e.points[i - 1].y, e.points[i].x, e.points[i].y, e.points[i - 1].s);
    return best;
}

StreetPoint propPlace(const World& w, const Edge& e, int slot) {
    if (e.points.empty())
        return propPlace(w.nodes[static_cast<size_t>(e.from)], w.nodes[static_cast<size_t>(e.to)], e.kind, slot);
    const RoadProp& p = e.props[static_cast<size_t>(slot)];
    return {p.x, p.y, p.heading, p.z};
}

StreetPoint roadCell(const World& w, const Edge& e, int cell) {
    if (e.points.empty()) return roadCell(w.nodes[static_cast<size_t>(e.from)], w.nodes[static_cast<size_t>(e.to)], e.kind, cell);
    const double along = (cell % 8 + 0.5) / 8 * e.length;
    const int side = cell / 8 ? 1 : 0;
    const RoadSpot s = roadSpot(e, along, (side ? -0.5 : 0.5) * roadColumn(e, along, true, side));
    return {s.x, s.y, s.heading, s.z};
}

} // namespace metro
