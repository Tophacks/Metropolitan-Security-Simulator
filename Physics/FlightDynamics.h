// SPDX-License-Identifier: Apache-2.0
// Helicopters as rigid bodies under a rotor. Lift acts along the mast, so that a helicopter has to lean to go anywhere, and every
// limit comes from one specification per class. Gameplay values: they do not describe any real product.
#pragma once

namespace metro::physics {

struct RotorSpec {
    double mass;     ///< kg, with crew and fuel
    double lift;     ///< greatest lift as a multiple of the weight
    double drag;     ///< deceleration per (m/s)² of airspeed, 1/m
    double tilt;     ///< greatest lean of the mast, radians
    double lag;      ///< seconds in which the attitude follows the stick
    double climb;    ///< m/s
    double sink;     ///< m/s, on the way down to a landing
    double cruise;   ///< m/s
    double turn;     ///< greatest rate of yaw, rad/s
    double spool;    ///< seconds from standstill to full rotor speed
    double capacity; ///< kg of fuel
    double burn;     ///< kg of fuel a second in level flight; a hover takes a quarter more, an idling rotor a third
};

struct FlightBody {
    double x = 0, y = 0, z = 0; ///< of the skids
    double vx = 0, vy = 0, vz = 0;
    double roll = 0, pitch = 0, yaw = 0; ///< roll to the right and nose up are positive
    double yawRate = 0;
    double rotor = 0; ///< share of the full speed
    bool ground = true;
    double speed() const;
};

/// What the crew wants: a velocity over the ground and a direction to look in.
struct FlightControls {
    double vx = 0, vy = 0, vz = 0, yaw = 0;
    bool power = true; ///< the engine drives the rotor
};
struct Wind {
    double x = 0, y = 0;
};

/// Moves the body by `dt` seconds. `ground` is the height of the ground below. Returns the speed of a touchdown in this step, or
/// 0.
double stepFlight(const RotorSpec& s, FlightBody& b, const FlightControls& c, const Wind& wind, double ground, double dt);
double fuelFlow(const RotorSpec& s, const FlightBody& b); ///< kg a second
/// Speed from which a helicopter still stops within `distance` metres without leaning more than usual.
double arrivalSpeed(const RotorSpec& s, double distance);

} // namespace metro::physics
