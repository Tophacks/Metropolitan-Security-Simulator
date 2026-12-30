// SPDX-License-Identifier: Apache-2.0
// Ground vehicles as rigid bodies on tyres. Handling limits, collisions and body movement all come from one specification per
// class of vehicle. Gameplay values: they give each class its own character and do not describe any real product.
#pragma once
#include "Physics/VehicleSweep.h"

#include <vector>

namespace metro::physics {

struct VehicleSpec {
    double mass;      ///< kg
    double length;    ///< metres
    double width;     ///< metres
    double wheelbase; ///< metres
    double centre;    ///< height of the centre of mass, metres
    double drive;     ///< greatest acceleration, m/s²
    double brake;     ///< comfortable braking, m/s²
    double emergency; ///< braking with full force on a dry road, m/s²
    double grip;      ///< sideways acceleration before the tyres slide, m/s²
    double turn;      ///< tightest arc of the rear axle, metres
    double top;       ///< m/s
    double spring;    ///< natural frequency of the body on its suspension, Hz
};

struct VehicleControls {
    double throttle = 0; ///< -1..1; below 0 drives backwards
    double brake = 0;    ///< 0..1 of the emergency braking
    double steer = 0;    ///< -1..1 of the full lock; above 0 turns toward +heading
};

/// Position of the centre, velocity in the world, and the lean of the body on its springs.
struct VehicleBody {
    double x = 0, y = 0, heading = 0;
    double vx = 0, vy = 0, spin = 0;
    double roll = 0, pitch = 0, rollRate = 0, pitchRate = 0;
    double steer = 0;       ///< curvature that the front wheels are set to, 1/m
    double forward() const; ///< speed along the heading
    double speed() const;
};

double turningRadius(const VehicleSpec& s); ///< of the centre, at walking pace
/// Speed at which a curve of this radius can be driven without sliding, on a surface with `surface` of the dry grip.
double cornerSpeed(const VehicleSpec& s, double radius, double surface = 1);
double stoppingDistance(const VehicleSpec& s, double speed, double reaction, double surface = 1);

void stepVehicle(const VehicleSpec& s, VehicleBody& b, const VehicleControls& c, double surface, double dt);

struct Impact {
    bool hit = false;
    double x = 0, y = 0;   ///< where they touch
    double nx = 0, ny = 0; ///< from the first body toward the second
    double depth = 0;
    double closing = 0;              ///< speed at which they met along the normal, m/s
    double changeA = 0, changeB = 0; ///< change of velocity, m/s: what the occupants feel
};
Footprint footprintOf(const VehicleSpec& s, const VehicleBody& b);
/// Resolves an overlap of two vehicles with an impulse, and separates them. `fixedB` makes the second one immovable.
Impact collideVehicles(const VehicleSpec& sa, VehicleBody& a, const VehicleSpec& sb, VehicleBody& b, bool fixedB = false);
/// Which side of a vehicle a point lies at: 0 front, 1 right, 2 rear, 3 left. The same numbers as the cells of its damage.
int sideOf(const VehicleSpec& s, const VehicleBody& b, double x, double y);

#ifdef METRO_NATIVE_JOLT
/// The same collision computed by Jolt, to compare with collideVehicles. The simulation itself always uses the portable solver,
/// so that a build option cannot change what happens in the city.
void collideWithJolt(const VehicleSpec& sa, VehicleBody& a, const VehicleSpec& sb, VehicleBody& b);
#endif

} // namespace metro::physics
