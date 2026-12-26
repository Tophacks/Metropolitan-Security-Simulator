// SPDX-License-Identifier: Apache-2.0
// Ground-plane stopping forecast for a straight approach to a stationary object.
// This is an inspection aid. It does not apply forces or schedule world events.
#pragma once
#include <cmath>
#include <optional>

namespace metro::physics {
struct BrakingForecast {
    double stoppingDistance;
    double stoppingSeconds;
    double availableDistance;
    bool canStop;
};

// Constant speed during reaction, followed by constant deceleration. Distances
// are measured from the probe's starting centre to first contact.
inline std::optional<BrakingForecast> forecastBraking(double speed, double contactDistance, double deceleration,
                                                      double reactionSeconds, double safetyGap) {
    if (!std::isfinite(speed) || !std::isfinite(contactDistance) || !std::isfinite(deceleration) ||
        !std::isfinite(reactionSeconds) || !std::isfinite(safetyGap) || speed < 0 || contactDistance < 0 || deceleration <= 0 ||
        reactionSeconds < 0 || safetyGap < 0)
        return {};
    const double distance = speed * reactionSeconds + speed * speed / (2 * deceleration);
    const double seconds = reactionSeconds + speed / deceleration;
    if (!std::isfinite(distance) || !std::isfinite(seconds)) return {};
    const double available = contactDistance - safetyGap;
    return BrakingForecast{distance, seconds, available, available >= 0 && distance <= available};
}
} // namespace metro::physics
