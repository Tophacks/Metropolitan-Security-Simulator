// SPDX-License-Identifier: Apache-2.0
// People who walk among each other without colliding: optimal reciprocal collision avoidance (van den Berg, Guy, Lin and Manocha,
// "Reciprocal n-body collision avoidance", 2011), written from the published method. Pure functions of their input.
#pragma once
#include <vector>

namespace metro::physics {

struct Walker {
    double x = 0, y = 0, vx = 0, vy = 0;
    double wantX = 0, wantY = 0; ///< velocity this person would choose alone
    double radius = 0.3, most = 1.6;
    bool still = false; ///< does not give way, such as an officer who holds a line; others walk around
};

/// Moves everybody by `dt` seconds. The result does not depend on the order in which walkers see each other.
void stepCrowd(std::vector<Walker>& walkers, double dt, double horizon = 2.0);

} // namespace metro::physics
