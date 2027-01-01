// SPDX-License-Identifier: Apache-2.0
// What the air service of a city adds to its state. A helicopter is an ordinary vehicle with an ordinary crew; this holds only
// what other vehicles do not have: a position in the air, fuel, and the places where it can land. A city without helicopters
// saves none of it. See Aviation/Flight.cpp.
#pragma once
#include "Core/Json.h"
#include "Core/Rng.h"
#include "Physics/FlightDynamics.h"
#include "World/Basics.h"

#include <string>
#include <vector>

namespace metro {

struct LandingSite {
    double x = 0, y = 0, z = 0;
    double r = 0; ///< metres free of obstacles around it
};
inline void io(auto& a, LandingSite& v) {
    a("x", v.x);
    a("y", v.y);
    a("z", v.z);
    a("r", v.r);
}

enum class FlightPhase : int {
    Parked,   ///< the rotor stands still
    Starting, ///< crew aboard, rotor running up
    Climbing, ///< straight up, until nothing is in the way
    Cruising,
    Orbiting,    ///< circles over a place
    Approaching, ///< over the site, sinking
    Stopping,    ///< on the ground, rotor running down
    Count
};
constexpr const char* kFlightPhaseNames[] = {"parked", "starting", "climbing", "cruising", "orbiting", "approaching", "stopping"};

enum class FlightTask : int { None, Patrol, Overwatch, Search, Rescue, Transport, Return, Count };
constexpr const char* kFlightTaskNames[] = {"none", "patrol", "overwatch", "search", "rescue", "transport", "return"};

struct Aircraft {
    Id vehicle = kNone;
    physics::FlightBody body;
    double fuel = 0;       ///< kg
    double hours = 0;      ///< in the air since it was built
    double servicedAt = 0; ///< hours at the last service
    FlightPhase phase = FlightPhase::Parked;
    FlightTask task = FlightTask::None;
    Id pad = kNone;        ///< site of its own, next to its base
    Id site = kNone;       ///< where it stands or is going to land; kNone while it circles
    Id incident = kNone;   ///< that the crew watches from above
    Id patient = kNone;    ///< being carried to it by another crew
    double tx = 0, ty = 0; ///< where it is going
    double height = 0;     ///< at which it travels, clear of everything on the way
    double floor = 0;      ///< height of the ground where it stands or is going to land
    SimTime since = 0;     ///< of the present phase
    SimTime until = 0;     ///< a circling crew leaves
    SimTime ready = 0;     ///< refuelled
    SimTime step = -1;     ///< time of the next step; events of an earlier flight no longer count
    Id lastShift = kNone;  ///< in which it flew its round of the city
    int flights = 0;
};
inline void io(auto& a, physics::FlightBody& v) {
    a("x", v.x);
    a("y", v.y);
    a("z", v.z);
    a("vx", v.vx);
    a("vy", v.vy);
    a("vz", v.vz);
    a("roll", v.roll);
    a("pitch", v.pitch);
    a("yaw", v.yaw);
    a("yaw_rate", v.yawRate);
    a("rotor", v.rotor);
    a("ground", v.ground);
}
inline void io(auto& a, Aircraft& v) {
    a("vehicle", v.vehicle);
    a("body", v.body);
    a("fuel", v.fuel);
    a("hours", v.hours);
    a("serviced", v.servicedAt);
    a("phase", v.phase);
    a("task", v.task);
    a("pad", v.pad);
    a("site", v.site);
    a("incident", v.incident);
    a("patient", v.patient);
    a("tx", v.tx);
    a("ty", v.ty);
    a("height", v.height);
    a("floor", v.floor);
    a("since", v.since);
    a("until", v.until);
    a("ready", v.ready);
    a("step", v.step);
    a("last_shift", v.lastShift);
    a("flights", v.flights);
}

struct AviationStats {
    int flights = 0, landings = 0, patrols = 0, overwatches = 0, rescues = 0, airlifts = 0;
    int grounded = 0; ///< calls for which the weather was too bad
    int noSite = 0;   ///< calls with nowhere to land near them
    int diverted = 0; ///< landings that had to go to another place
    int spotted = 0;  ///< missing people seen from above
    int lowFuel = 0;  ///< tasks given up for it
    double fuel = 0, cost = 0, hours = 0, metres = 0;
    double hardest = 0; ///< landing, m/s
};
inline void io(auto& a, AviationStats& v) {
    a("flights", v.flights);
    a("landings", v.landings);
    a("patrols", v.patrols);
    a("overwatches", v.overwatches);
    a("rescues", v.rescues);
    a("airlifts", v.airlifts);
    a("grounded", v.grounded);
    a("no_site", v.noSite);
    a("diverted", v.diverted);
    a("spotted", v.spotted);
    a("low_fuel", v.lowFuel);
    a("fuel", v.fuel);
    a("cost", v.cost);
    a("hours", v.hours);
    a("metres", v.metres);
    a("hardest", v.hardest);
}

struct AviationState {
    bool enabled = false;
    Rng rng; ///< of its own, so that flying shifts nobody else's luck
    std::vector<LandingSite> sites;
    std::vector<Aircraft> fleet;
    std::vector<Id> refused; ///< the latest incidents for which nobody could fly, so that each counts once
    AviationStats stats;
};
inline void io(auto& a, AviationState& v) {
    a("enabled", v.enabled);
    a("rng", v.rng.state);
    a("sites", v.sites);
    a("fleet", v.fleet);
    a("refused", v.refused);
    a("stats", v.stats);
}

} // namespace metro
