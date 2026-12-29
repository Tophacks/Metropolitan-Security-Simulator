// SPDX-License-Identifier: Apache-2.0
#include "Physics/Crowd.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace metro::physics {

namespace {
struct Vec {
    double x = 0, y = 0;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y}; }
Vec operator*(Vec a, double k) { return {a.x * k, a.y * k}; }
double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y; }
double det(Vec a, Vec b) { return a.x * b.y - a.y * b.x; }
double length(Vec a) { return std::sqrt(dot(a, a)); }

/// Velocities on the left of the line are permitted.
struct Line {
    Vec point, direction;
};
constexpr double kEps = 1e-9, kSee = 6;
constexpr size_t kNeighbours = 10;

/// Best point on line `i` that respects the earlier lines and the greatest speed. False when there is none.
bool alongLine(const std::vector<Line>& lines, size_t i, double most, Vec want, bool direction, Vec& result) {
    const double d = dot(lines[i].point, lines[i].direction);
    const double square = d * d + most * most - dot(lines[i].point, lines[i].point);
    if (square < 0) return false;
    const double root = std::sqrt(square);
    double left = -d - root, right = -d + root;
    for (size_t k = 0; k < i; ++k) {
        const double denominator = det(lines[i].direction, lines[k].direction);
        const double numerator = det(lines[k].direction, lines[i].point - lines[k].point);
        if (std::abs(denominator) <= kEps) {
            if (numerator < 0) return false;
            continue;
        }
        const double t = numerator / denominator;
        if (denominator >= 0)
            right = std::min(right, t);
        else
            left = std::max(left, t);
        if (left > right) return false;
    }
    double t;
    if (direction)
        t = dot(want, lines[i].direction) > 0 ? right : left;
    else
        t = std::clamp(dot(lines[i].direction, want - lines[i].point), left, right);
    result = lines[i].point + lines[i].direction * t;
    return true;
}

/// Returns the index of the first line that cannot be respected, or the number of lines.
size_t solve(const std::vector<Line>& lines, double most, Vec want, bool direction, Vec& result) {
    if (direction)
        result = want * most;
    else if (dot(want, want) > most * most)
        result = want * (most / length(want));
    else
        result = want;
    for (size_t i = 0; i < lines.size(); ++i)
        if (det(lines[i].direction, lines[i].point - result) > 0) {
            const Vec before = result;
            if (!alongLine(lines, i, most, want, direction, result)) {
                result = before;
                return i;
            }
        }
    return lines.size();
}

/// In a crush no velocity is safe; take the one that violates the rules least.
void leastBad(const std::vector<Line>& lines, size_t begin, double most, Vec& result) {
    double distance = 0;
    for (size_t i = begin; i < lines.size(); ++i) {
        if (det(lines[i].direction, lines[i].point - result) <= distance) continue;
        std::vector<Line> project;
        for (size_t k = 0; k < i; ++k) {
            Line line;
            const double d = det(lines[i].direction, lines[k].direction);
            if (std::abs(d) <= kEps) {
                if (dot(lines[i].direction, lines[k].direction) > 0) continue;
                line.point = (lines[i].point + lines[k].point) * 0.5;
            } else {
                line.point = lines[i].point + lines[i].direction * (det(lines[k].direction, lines[i].point - lines[k].point) / d);
            }
            const Vec turn = lines[k].direction - lines[i].direction;
            const double size = length(turn);
            if (size <= kEps) continue;
            line.direction = turn * (1 / size);
            project.push_back(line);
        }
        const Vec before = result;
        if (solve(project, most, {-lines[i].direction.y, lines[i].direction.x}, true, result) < project.size()) result = before;
        distance = det(lines[i].direction, lines[i].point - result);
    }
}
} // namespace

void stepCrowd(std::vector<Walker>& walkers, double dt, double horizon) {
    const size_t n = walkers.size();
    // Sorted by x, neighbours lie close together in the list.
    std::vector<std::pair<double, size_t>> order(n);
    for (size_t i = 0; i < n; ++i) order[i] = {walkers[i].x, i};
    std::sort(order.begin(), order.end());
    std::vector<Vec> next(n);
    std::vector<Line> lines;
    std::vector<std::pair<double, size_t>> near;
    for (size_t place = 0; place < n; ++place) {
        const size_t i = order[place].second;
        const Walker& a = walkers[i];
        if (a.still) continue;
        near.clear();
        const auto consider = [&](size_t k) {
            const Walker& b = walkers[order[k].second];
            const double dx = b.x - a.x, dy = b.y - a.y, square = dx * dx + dy * dy;
            if (square < kSee * kSee) near.push_back({square, order[k].second});
        };
        for (size_t k = place; k-- > 0 && a.x - order[k].first < kSee;) consider(k);
        for (size_t k = place + 1; k < n && order[k].first - a.x < kSee; ++k) consider(k);
        if (near.size() > kNeighbours) {
            std::partial_sort(near.begin(), near.begin() + kNeighbours, near.end());
            near.resize(kNeighbours);
        } else {
            std::sort(near.begin(), near.end());
        }
        lines.clear();
        const Vec va{a.vx, a.vy};
        for (const auto& [square, k] : near) {
            const Walker& b = walkers[k];
            Vec p{b.x - a.x, b.y - a.y};
            const Vec v = va - Vec{b.vx, b.vy};
            const double r = a.radius + b.radius;
            if (square < kEps) p = i < k ? Vec{1e-3, 0} : Vec{-1e-3, 0}; // two people on one spot part in opposite directions
            const double d2 = dot(p, p);
            Line line;
            Vec u;
            if (d2 > r * r) {
                const Vec cut = v - p * (1 / horizon);
                const double size2 = dot(cut, cut), along = dot(cut, p);
                if (along < 0 && along * along > r * r * size2) { // the rounded end of the obstacle
                    const double size = std::sqrt(size2);
                    const Vec unit = cut * (1 / size);
                    line.direction = {unit.y, -unit.x};
                    u = unit * (r / horizon - size);
                } else { // one of its two legs
                    const double leg = std::sqrt(d2 - r * r);
                    if (det(p, cut) > 0)
                        line.direction = Vec{p.x * leg - p.y * r, p.x * r + p.y * leg} * (1 / d2);
                    else
                        line.direction = Vec{p.x * leg + p.y * r, -p.x * r + p.y * leg} * (-1 / d2);
                    u = line.direction * dot(v, line.direction) - v;
                }
            } else { // already touching: part within this step
                const Vec cut = v - p * (1 / dt);
                const double size = std::max(kEps, length(cut));
                const Vec unit = cut * (1 / size);
                line.direction = {unit.y, -unit.x};
                u = unit * (r / dt - size);
            }
            line.point = va + u * (b.still ? 1.0 : 0.5);
            lines.push_back(line);
        }
        Vec result;
        // People who block each other in perfect symmetry would stand there for ever. Whoever is held up tends to the right.
        Vec want{a.wantX, a.wantY};
        const double aside = length(Vec{a.vx, a.vy}) < 0.5 * length(want) ? 0.35 : 0.03;
        want = {want.x + aside * want.y, want.y - aside * want.x};
        const size_t failed = solve(lines, a.most, want, false, result);
        if (failed < lines.size()) leastBad(lines, failed, a.most, result);
        next[i] = result;
    }
    for (size_t i = 0; i < n; ++i) {
        Walker& a = walkers[i];
        if (a.still) {
            a.vx = a.vy = 0;
            continue;
        }
        a.vx = next[i].x, a.vy = next[i].y;
        a.x += a.vx * dt, a.y += a.vy * dt;
    }
    // In a crush the steps are too long for the rule above alone. Bodies are solid, so whoever overlaps is moved apart.
    std::vector<Vec> push(n);
    for (int round = 0; round < 4; ++round) {
        bool any = false;
        for (size_t i = 0; i < n; ++i) order[i] = {walkers[i].x, i};
        std::sort(order.begin(), order.end());
        std::fill(push.begin(), push.end(), Vec{});
        for (size_t place = 0; place < n; ++place)
            for (size_t k = place + 1; k < n && order[k].first - order[place].first < 1.0; ++k) {
                const size_t i = order[place].second, j = order[k].second;
                const Walker &a = walkers[i], &b = walkers[j];
                Vec d{b.x - a.x, b.y - a.y};
                const double r = a.radius + b.radius, size = length(d);
                if (size >= r || (a.still && b.still)) continue;
                any = true;
                d = size > kEps ? d * (1 / size) : Vec{1, 0};
                const double shift = (r - size) * (a.still || b.still ? 1.0 : 0.5);
                if (!a.still) push[i] = push[i] - d * shift;
                if (!b.still) push[j] = push[j] + d * shift;
            }
        if (!any) break;
        for (size_t i = 0; i < n; ++i) walkers[i].x += push[i].x * 0.7, walkers[i].y += push[i].y * 0.7;
    }
}

} // namespace metro::physics
