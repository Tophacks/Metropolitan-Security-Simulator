// SPDX-License-Identifier: Apache-2.0
// Rooms inside buildings. A plan follows from the building alone: its size, floors, door and what it is for. It is worked out
// when somebody asks and never saved. Who is in which room is part of the world, see Stay in Society.h.
#pragma once
#include "World/World.h"

namespace metro {

enum class RoomKind : int {
    Hall, ///< from the main door to the corridor
    Stairs,
    Reception,
    Briefing,
    Equipment,
    Office,
    Investigation,
    Dispatch,
    Garage,
    Staff,
    Custody,
    Interview,
    Command,
    Living,
    Kitchen,
    Bedroom,
    Sales,
    Store,
    Workshop,
    Classroom,
    Ward,
    Treatment,
    Court,
    Count
};
constexpr const char* kRoomKindNames[] = {"hall",          "stairs",    "reception", "briefing",  "equipment", "office",
                                          "investigation", "dispatch",  "garage",    "staff",     "custody",   "interview",
                                          "command",       "living",    "kitchen",   "bedroom",   "sales",     "store",
                                          "workshop",      "classroom", "ward",      "treatment", "meeting"};

/// A piece of furniture and the place of the one who uses it.
struct Seat {
    double p = 0, q = 0, heading = 0;      ///< where the person is
    const char* pose = "stand";            ///< stand, sit or lie
    const char* item = "";                 ///< furniture, "" for none
    double ip = 0, iq = 0, iw = 0, id = 0; ///< its middle and size
};
/// Rectangles in the frame of the building's front: p along it from the left end, q away from it into the house.
struct Room {
    RoomKind kind = RoomKind::Office;
    int floor = 0;
    double p0 = 0, q0 = 0, p1 = 0, q1 = 0;
    double doorP = 0, doorQ = 0;
    double aisle = 0; ///< middle of the corridor that the door leads to
    std::vector<Seat> spots;
};
struct Interior {
    double length = 0, depth = 0; ///< of the front, and behind it
    std::vector<double> aisles;   ///< middles of the corridors, from the front to the back
    double entry = 0;             ///< main door, passage across the corridors and stairs, along the front
    int floors = 1;
    double x = 0, y = 0, z = 0, px = 1, py = 0, qx = 0, qy = 1; ///< world place of the corner, and the two directions
    std::vector<Room> rooms;
    std::array<std::vector<int>, idx(RoomKind::Count)> ofKind;

    void toWorld(double p, double q, double& wx, double& wy) const { wx = x + p * px + q * qx, wy = y + p * py + q * qy; }
    void toPlan(double wx, double wy, double& p, double& q) const {
        p = (wx - x) * px + (wy - y) * py, q = (wx - x) * qx + (wy - y) * qy;
    }
    int find(RoomKind kind, int choice) const; ///< -1 when there is none
};
constexpr double kFloorHeight = 3.4, kAisleWidth = 2.2;

Interior interiorOf(const Building& b);

constexpr int kFrontDoor = -2; ///< Stay::spot of somebody who goes through the hall to the main door

/// Where somebody inside is at a moment, on the way from one place to the next.
struct IndoorSpot {
    int floor = 0;
    double p = 0, q = 0, heading = 0;
    bool moving = false;
    double climb = 0; ///< on the stairs: floors above this one, below it when negative
};
IndoorSpot indoorAt(const Interior& plan, const Stay& stay, SimTime now);

} // namespace metro
