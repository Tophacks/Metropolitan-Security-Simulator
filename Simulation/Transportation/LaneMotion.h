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

/// Metres to the right of the lane's middle at a point of a stretch. Drivers move over within twelve metres.
inline double asideAt(const std::vector<Swerve>& all, double along, double* slope = nullptr) {
    constexpr double kEase = 12;
    double most = 0;
    if (slope) *slope = 0;
    for (const auto& s : all) {
        const double in = (along - s.from) / kEase, out = (s.to - along) / kEase, f = clamp01(std::min(in, out));
        const double here = s.aside * f * f * (3 - 2 * f);
        if (std::abs(here) <= std::abs(most)) continue;
        most = here;
        if (slope) *slope = f < 1 ? s.aside * 6 * f * (1 - f) / kEase * (in < out ? 1 : -1) : 0;
    }
    return most;
}

/// Speed at a moment of a motion plan.
inline double trafficSpeed(const std::vector<TrafficKnot>& points, double now) {
    const auto it =
        std::upper_bound(points.begin(), points.end(), now, [](double t, const TrafficKnot& p) { return t < p.time; });
    if (it == points.begin() || it == points.end()) return 0;
    const auto& a = *std::prev(it);
    return (it->metres - a.metres) / (it->time - a.time);
}

/// The moment at which a motion plan reaches a distance.
inline double trafficTime(const std::vector<TrafficKnot>& points, double metres) {
    for (size_t i = 1; i < points.size(); ++i)
        if (points[i].metres >= metres) {
            const double step = points[i].metres - points[i - 1].metres;
            return step > 0 ? lerp(points[i - 1].time, points[i].time, (metres - points[i - 1].metres) / step)
                            : points[i - 1].time;
        }
    return points.empty() ? 0 : points.back().time;
}

/// What a driver does with a stretch: from one speed to another within what the vehicle can do.
struct Stretch {
    double start = 0, cruise = 10, end = 0; ///< m/s
    double gain = 2, brake = 3;             ///< m/s²
};
/// Appends the motion over `length` metres and returns the speed at its end, which can differ from the one asked for where the
/// stretch is too short.
inline double driveTraffic(std::vector<TrafficKnot>& out, double length, Stretch s) {
    if (length < 0.05) return s.start;
    double t = out.back().time, x = out.back().metres;
    const size_t first = out.size();
    const double origin = x;
    s.start = std::max(0.0, s.start), s.cruise = std::max(0.5, s.cruise);
    s.end = std::min({s.end, s.cruise, std::sqrt(s.start * s.start + 2 * s.gain * length)});
    if (s.start * s.start - s.end * s.end > 2 * s.brake * length) s.brake = (s.start * s.start - s.end * s.end) / (2 * length);
    double peak =
        std::sqrt((2 * s.gain * s.brake * length + s.brake * s.start * s.start + s.gain * s.end * s.end) / (s.gain + s.brake));
    peak = std::max({std::min(peak, s.cruise), s.end, 0.5});
    const auto change = [&](double from, double to, double rate) {
        const double time = std::abs(to - from) / rate;
        if (time < 0.05) return;
        for (int i = 1; i <= 4; ++i) {
            const double f = i / 4.0, v = lerp(from, to, f);
            out.push_back({t + time * f, x + (from + v) / 2 * time * f});
        }
        t += time, x += (from + to) / 2 * time;
    };
    // Whoever is already faster than they want to be slows down first.
    change(s.start, peak, s.start > peak ? s.brake : s.gain);
    const double left = length - (x - origin) - (peak * peak - s.end * s.end) / (2 * s.brake);
    if (left > 0.01) t += left / peak, x += left, out.push_back({t, x});
    change(peak, s.end, s.brake);
    if (out.size() == first) out.push_back({t + length / peak, 0});
    out.back().metres = origin + length;
    for (size_t i = out.size() - 1; i-- > first && out[i].metres > origin + length;) out[i].metres = origin + length;
    return s.end;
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

/// Whoever follows a faster vehicle does not go faster than their own can: they fall behind and arrive later.
/// Returns whether the plan had to change; it then ends when the end of the road is reached.
inline bool limitTrafficSpeed(std::vector<TrafficKnot>& plan, double top) {
    bool fast = false;
    for (size_t i = 1; i < plan.size(); ++i)
        fast |= plan[i].metres - plan[i - 1].metres > top * (plan[i].time - plan[i - 1].time) + 1e-6;
    if (!fast) return false;
    std::vector<TrafficKnot> out{plan.front()};
    double y = plan.front().metres;
    for (size_t i = 1; i < plan.size(); ++i) {
        const TrafficKnot &a = plan[i - 1], &b = plan[i];
        const double span = b.time - a.time;
        if (span <= 0) continue;
        const double speed = (b.metres - a.metres) / span, behind = a.metres - y;
        if (behind > 1e-9 && speed < top && behind < (top - speed) * span) { // catches up on the way
            const double t = behind / (top - speed);
            out.push_back({a.time + t, a.metres + speed * t});
            y = b.metres;
        } else {
            y = std::min(b.metres, y + top * span);
        }
        out.push_back({b.time, y});
    }
    if (const double left = plan.back().metres - y; left > 1e-9)
        out.push_back({plan.back().time + left / top, plan.back().metres});
    plan = std::move(out);
    return true;
}

} // namespace metro
