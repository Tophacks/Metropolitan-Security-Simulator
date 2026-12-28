// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <optional>

namespace metro::physics {

// Ground-plane oriented rectangle: centre in metres, heading in radians (+x
// toward +y), half-length along heading and half-width across heading.
struct Footprint {
    double x, y, heading, halfLength, halfWidth;
};

// Earliest contact fraction in [0, 1] while moving the first box by dx,dy
// without rotation. Starting overlap is zero. No contact is std::nullopt.
// The reference is also the dependency-free backend used by the Unreal bridge.
std::optional<double> sweepReference(const Footprint& mover, double dx, double dy, const Footprint& obstacle);
std::optional<double> sweepVehicle(const Footprint& mover, double dx, double dy, const Footprint& obstacle);
const char* vehicleSweepBackend();
} // namespace metro::physics
