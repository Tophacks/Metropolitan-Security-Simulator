// SPDX-License-Identifier: Apache-2.0
// Event-driven, longitudinal movement on a directed road stretch. This is a
// deterministic motion plan, not a rigid-body collision solver.
#pragma once
#include "World/Street.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace metro {

// City tracks use bounded, metre-scale coordinates. With contraction disabled,
// these IEEE-754 operations have a fixed evaluation order. std::hypot can
// differ by one ULP between CRTs; that difference reached the saved odometer.
inline double trackSegmentLength(double dx, double dy) {
    if (dx == 0) return std::abs(dy);
    if (dy == 0) return std::abs(dx);
    return std::sqrt(dx * dx + dy * dy);
}

inline double trafficDistance(const std::vector<TrafficKnot>& points, double now) {
    if (points.empty()) return 0;
    const auto it =
        std::upper_bound(points.begin(), points.end(), now, [](double t, const TrafficKnot& p) { return t < p.time; });
    if (it == points.begin()) return it->metres;
    if (it == points.end()) return points.back().metres;
    const auto& a = *std::prev(it);
    return lerp(a.metres, it->metres, (now - a.time) / (it->time - a.time));
}

/// A planned trajectory uses a normal cruise, a short deceleration when delayed,
/// and a stationary wait at the stop line. Four linear subsegments approximate
/// the braking curve. No simulation ticks or random draws are introduced.
inline std::vector<TrafficKnot> freeTrafficMotion(double entered, double ready, double release, double length) {
    std::vector<TrafficKnot> out{{entered, 0}};
    const double duration = ready - entered;
    const double brake = std::min({2.0, duration, release - ready});
    if (brake > 0 && length > 0) {
        const double cruise = length / duration, begin = ready - brake / 2;
        const double distance = cruise * (begin - entered);
        out.push_back({begin, distance});
        for (int i = 1; i <= 4; ++i) {
            const double t = brake * i / 4;
            out.push_back({begin + t, i == 4 ? length : distance + cruise * (t - t * t / (2 * brake))});
        }
    } else {
        out.push_back({ready, length});
    }
    if (out.back().time < release) out.push_back({release, length});
    return out;
}

/// Constrain the follower to the preceding vehicle's longitudinal envelope.
/// The lane endpoint is shared; track starts may differ because of turns.
/// After the lead crosses the stop line its virtual clearance extends for the
/// release headway. Connectors and the intersection itself are NOT modelled
/// as collision-free; a backed-up queue can exceed the finite road segment.
inline std::vector<TrafficKnot> followTrafficMotion(const std::vector<TrafficKnot>& free, const std::vector<TrafficKnot>& lead,
                                                    double gap) {
    if (free.size() < 2 || lead.size() < 2 || gap <= 0) return free;
    const double start = free.front().time, end = free.back().time, length = free.back().metres;
    const double leadEnd = lead.back().time, leadLength = lead.back().metres;
    const auto bound = [&](double time) {
        // Before the preceding release, maintain centre-to-centre separation.
        // Beyond it, leave a headway-length clearance interval.
        if (time >= leadEnd) return length - gap + gap * clamp01((time - leadEnd) / kTrafficHeadway);
        return length - leadLength + trafficDistance(lead, time) - gap;
    };
    std::vector<double> times;
    times.reserve(free.size() + lead.size() + 1);
    for (const auto& p : free) times.push_back(p.time);
    for (const auto& p : lead)
        if (p.time > start && p.time < end) times.push_back(p.time);
    const double cleared = leadEnd + kTrafficHeadway;
    if (cleared > start && cleared < end) times.push_back(cleared);
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    std::vector<TrafficKnot> out;
    out.reserve(times.size());
    const auto emit = [&](double t) {
        const double x = std::min(trafficDistance(free, t), std::max(0.0, bound(t)));
        if (out.size() >= 2) {
            const auto& a = out[out.size() - 2];
            const auto& b = out.back();
            // Remove redundant collinear points (and long duplicate waits).
            if (std::abs((b.metres - a.metres) * (t - b.time) - (x - b.metres) * (b.time - a.time)) <
                1e-9 * std::max(1.0, t - a.time)) {
                out.back() = {t, x};
                return;
            }
        }
        out.push_back({t, x});
    };
    emit(start);
    for (size_t i = 1; i < times.size(); ++i) {
        const double a = times[i - 1], b = times[i];
        const double ba = bound(a), bb = bound(b);
        const double fa = trafficDistance(free, a), fb = trafficDistance(free, b);
        std::array<double, 2> crossings{b, b};
        const auto crossing = [&](double x, double y) {
            return (x < 0 && y > 0) || (x > 0 && y < 0) ? a + (b - a) * (-x) / (y - x) : b;
        };
        crossings[0] = crossing(ba, bb);
        crossings[1] = crossing(ba - fa, bb - fb);
        std::sort(crossings.begin(), crossings.end());
        for (double t : crossings)
            if (t > out.back().time && t < b) emit(t);
        emit(b);
    }
    return out;
}

} // namespace metro
