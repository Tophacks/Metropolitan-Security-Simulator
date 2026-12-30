// SPDX-License-Identifier: Apache-2.0
// What the emergency services and the traffic around them need to remember. Saves without this part start with it empty; see
// Simulation::emergencyFound.
#pragma once
#include "Core/Json.h"
#include "Core/Rng.h"
#include "World/Basics.h"

#include <string>
#include <vector>

namespace metro {

constexpr int kEmergencySchema = 1;

/// One vehicle in a collision, from the last moment of control until it stands.
struct CrashParty {
    Id vehicle = kNone, civilian = kNone;
    double harm = 0;           ///< to whoever was inside; 0 for unhurt
    double speed = 0;          ///< before it began, m/s
    double change = 0;         ///< greatest sudden change of velocity, m/s
    int side = 0;              ///< that was struck: 0 front, 1 right, 2 rear, 3 left
    std::vector<double> track; ///< x, y, heading, roll and pitch, ten times a second; dropped once it is over
};
inline void io(auto& a, CrashParty& v) {
    a("v", v.vehicle);
    a("c", v.civilian);
    a("harm", v.harm);
    a("speed", v.speed);
    a("change", v.change);
    a("side", v.side);
    a("track", v.track);
}
enum class CrashKind : int { RearEnd, Opposing, Parked, Alone, Crossing, Count };
constexpr const char* kCrashKindNames[] = {"rear_end", "opposing", "parked", "alone", "crossing"};
struct Crash {
    Id incident = kNone, edge = kNone;
    CrashKind kind = CrashKind::RearEnd;
    SimTime t = 0;
    double seconds = 0; ///< until everything stands
    double closing = 0;
    bool settled = false; ///< everything stands, and those who can have got out
    std::vector<CrashParty> parties;
};
inline void io(auto& a, Crash& v) {
    a("i", v.incident);
    a("e", v.edge);
    a("k", v.kind);
    a("t", v.t);
    a("s", v.seconds);
    a("closing", v.closing);
    a("done", v.settled);
    a("p", v.parties);
}

/// Somebody on foot who will cross a road where no signal stops the traffic.
struct Pedestrian {
    Id node = kNone;
    SimTime t = 0; ///< when they step off the pavement
};
inline void io(auto& a, Pedestrian& v) {
    a("n", v.node);
    a("t", v.t);
}

struct EmergencyStats {
    int64_t yields = 0, priorityCrossings = 0, pedestrianStops = 0, queueReroutes = 0;
    int64_t overtakings = 0, emergencyStops = 0;
    int crashes = 0, twoVehicle = 0;
};
inline void io(auto& a, EmergencyStats& v) {
    a("yields", v.yields);
    a("priority", v.priorityCrossings);
    a("pedestrians", v.pedestrianStops);
    a("reroutes", v.queueReroutes);
    a("overtakings", v.overtakings);
    a("emergency_stops", v.emergencyStops);
    a("crashes", v.crashes);
    a("two_vehicle", v.twoVehicle);
}

struct EmergencyState {
    int schema = 0;
    Rng rng;                           ///< of its own, so that these decisions do not shift anybody else's
    std::vector<Pedestrian> crossings; ///< still to come
    std::vector<Crash> crashes;
    EmergencyStats stats;
};
inline void io(auto& a, EmergencyState& v) {
    a("schema", v.schema);
    a("rng", v.rng.state);
    a("crossings", v.crossings);
    a("crashes", v.crashes);
    a("stats", v.stats);
}

} // namespace metro
