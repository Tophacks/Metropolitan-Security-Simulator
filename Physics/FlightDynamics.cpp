// SPDX-License-Identifier: Apache-2.0
#include "Physics/FlightDynamics.h"

#include "Physics/Angle.h"

#include <algorithm>
#include <cmath>

namespace metro::physics {

namespace {
constexpr double kGravity = 9.81;
constexpr double kTurn = 6.283185307179586;
constexpr double kFlies = 0.9;     ///< rotor speed below which the machine stays on the ground
constexpr double kResponse = 1.5;  ///< seconds in which an error of the speed is corrected
constexpr double kAttitude = 0.55; ///< greatest change of the attitude, rad/s
constexpr double kDownwash = 0.06; ///< additional lift close to the ground
constexpr double kBraking = 0.16;  ///< share of gravity with which a crew slows down
/// Arc tangent of something below 1, good to half a hundredth and the same with every compiler.
constexpr double lean(double v) { return v / (1 + 0.28125 * v * v); }
} // namespace

double FlightBody::speed() const { return std::sqrt(vx * vx + vy * vy); }

double arrivalSpeed(const RotorSpec& s, double distance) {
    const double d = std::max(0.0, distance);
    return std::min({s.cruise, std::sqrt(2 * kBraking * kGravity * d), 0.45 * d + 0.05});
}

double fuelFlow(const RotorSpec& s, const FlightBody& b) {
    if (b.rotor <= 0) return 0;
    if (b.ground) return s.burn * b.rotor / 3;
    return s.burn * (1 + 0.25 * std::max(0.0, 1 - b.speed() / 20));
}

double stepFlight(const RotorSpec& s, FlightBody& b, const FlightControls& c, const Wind& wind, double ground, double dt) {
    b.rotor = std::clamp(b.rotor + (c.power ? dt : -0.7 * dt) / s.spool, 0.0, 1.0);
    if (b.ground && (b.rotor < kFlies || c.vz <= 0)) { // stands on its skids
        b.vx = b.vy = b.vz = b.yawRate = 0;
        b.roll -= b.roll * std::min(1.0, 3 * dt);
        b.pitch -= b.pitch * std::min(1.0, 3 * dt);
        b.z = ground;
        return 0;
    }
    const Heading yaw = headingOf(b.yaw);
    const double cy = yaw.cos, sy = yaw.sin;
    // Air that moves past the fuselage slows it down; a wind therefore pushes a hovering machine until the crew leans into it.
    const double ax = b.vx - wind.x, ay = b.vy - wind.y, air = std::sqrt(ax * ax + ay * ay);
    const double dragX = -s.drag * air * ax, dragY = -s.drag * air * ay;

    // The stick: the lean that brings the wanted speed, and never more than the machine allows.
    double wantX = (c.vx - b.vx) / kResponse - dragX, wantY = (c.vy - b.vy) / kResponse - dragY;
    const Heading limit = headingOf(s.tilt);
    const double most = kGravity * limit.sin / limit.cos, want = std::sqrt(wantX * wantX + wantY * wantY);
    if (want > most) wantX *= most / want, wantY *= most / want;
    const double ahead = wantX * cy + wantY * sy, right = -wantX * sy + wantY * cy;
    const auto follow = [&](double& now, double to) {
        now += std::clamp((to - now) * std::min(1.0, dt / s.lag), -kAttitude * dt, kAttitude * dt);
    };
    follow(b.pitch, -lean(ahead / kGravity));
    follow(b.roll, lean(right / kGravity));

    // The collective: lift along the mast, as much as holds the height while the machine leans.
    const Heading nose = headingOf(b.pitch), bank = headingOf(b.roll);
    const double up = nose.cos * bank.cos;
    const double cushion = 1 + kDownwash * std::max(0.0, 1 - (b.z - ground) / 8);
    const double climb = std::clamp(c.vz, -s.sink * 1.6, s.climb);
    const double lift =
        std::clamp((kGravity + (climb - b.vz) / 0.9) / std::max(0.5, up), 0.0, s.lift * kGravity * b.rotor * b.rotor * cushion);
    const double push = -lift * nose.sin, side = lift * nose.cos * bank.sin;
    b.vx += (push * cy - side * sy + dragX) * dt;
    b.vy += (push * sy + side * cy + dragY) * dt;
    b.vz += (lift * up - kGravity) * dt;

    const double turn = std::remainder(c.yaw - b.yaw, kTurn);
    const double rate = std::clamp(0.9 * turn, -s.turn, s.turn);
    b.yawRate += std::clamp(rate - b.yawRate, -0.8 * dt, 0.8 * dt);
    b.yaw = std::remainder(b.yaw + b.yawRate * dt, kTurn);

    b.x += b.vx * dt, b.y += b.vy * dt, b.z += b.vz * dt;
    b.ground = false;
    if (b.z > ground) return 0;
    const double impact = std::max(0.0, -b.vz);
    b.z = ground;
    b.vz = 0;
    if (c.vz <= 0) b.ground = true, b.vx = b.vy = 0;
    return impact;
}

} // namespace metro::physics
