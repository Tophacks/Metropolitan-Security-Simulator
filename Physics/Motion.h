// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Alexander Dines
//
// Adapted from Frontline, https://github.com/Dynasty9/Frontline, commit c75463b970bfa0bd80838715ea5080b1567bb784:
//   slew()    from VehicleMotion.slew, scripts/game/vehicles/vehicle_motion.gd
//   Progress  from VehicleDriver.no_progress, scripts/game/vehicles/vehicle_driver.gd
// The complete licence is in Licenses/Frontline-MIT.txt.
//
// Changes for Metropolitan (2027): GDScript to C++20. slew() takes radians and returns its two results by name; std::remainder
// takes the place of wrapf. Progress keeps simulated time instead of adding up frames, its limits are parameters, and it knows
// nothing of vehicles or routes.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace metro::physics {

struct Slew {
    double angle = 0, rate = 0;
};
/// One step of a motor that turns something towards a bearing: it speeds up, brakes before it gets there, and takes the shorter
/// way round.
inline Slew slew(Slew now, double wanted, double fastest, double acceleration, double dt) {
    constexpr double kFullTurn = 6.283185307179586;
    const double error = std::remainder(wanted - now.angle, kFullTurn), sign = error < 0 ? -1 : 1;
    const double most = std::max(0.0, std::sqrt(2 * acceleration * std::abs(error)) - acceleration * dt);
    const double demand = sign * std::min(fastest, most);
    now.rate += std::clamp(demand - now.rate, -acceleration * dt, acceleration * dt);
    double step = now.rate * dt;
    if (step * error > 0 && std::abs(step) >= std::abs(error)) step = error, now.rate = 0;
    now.angle = std::remainder(now.angle + step, kFullTurn);
    return now;
}

/// Whoever drives to and fro, or round in circles, moves all the time. What they do not do is get nearer to where they are going.
struct Progress {
    double nearest = -1; ///< metres to the destination, the least so far; below zero before the first look
    int64_t since = 0;   ///< when that was

    /// True when they have come no `gain` metres nearer for `patience` seconds. Then the watch begins anew.
    bool none(double distance, int64_t now, double gain, int64_t patience) {
        if (nearest < 0 || distance < nearest - gain) {
            nearest = distance, since = now;
            return false;
        }
        if (now - since < patience) return false;
        nearest = distance, since = now;
        return true;
    }
};
inline void io(auto& a, Progress& v) { a("d", v.nearest), a("t", v.since); }

} // namespace metro::physics
