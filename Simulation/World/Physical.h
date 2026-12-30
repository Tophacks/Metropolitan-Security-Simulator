// SPDX-License-Identifier: Apache-2.0
// Where things physically are. Every person and every vehicle always has a Place or a Mover that is taking it to one, whether or
// not anybody is looking. Views read this; nothing in a view may decide it.
#pragma once
#include "Core/Json.h"
#include "World/Basics.h"

#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

namespace metro {

enum class PlaceKind : int {
    None,     ///< not in the region: scrapped, or not placed yet
    Node,     ///< a junction, for trips that end on the street
    Building, ///< inside; the way out is the main door
    Space,    ///< a parking space
    Vehicle,  ///< in a seat, or on the bed of a recovery truck
    Point,    ///< standing at (x, y) in the open, nearest to node `id`
    Count
};
constexpr const char* kPlaceKindNames[] = {"none", "node", "building", "space", "vehicle", "point"};

struct Place {
    PlaceKind kind = PlaceKind::None;
    Id id = kNone;
    double x = 0, y = 0, heading = 0; ///< only for Point
    bool is(PlaceKind k, Id i) const { return kind == k && id == i; }
};
inline void io(auto& a, Place& v) {
    a("k", v.kind);
    a("i", v.id);
    if (v.kind == PlaceKind::Point) a("x", v.x), a("y", v.y), a("h", v.heading);
}

/// What a person is doing on the way somewhere.
enum class Leg : int { None, OnFoot, ByTransit, ToCar, Driving, FromCar, Count };
constexpr const char* kLegNames[] = {"none", "on_foot", "by_transit", "to_car", "driving", "from_car"};

/// The physical self of a resident or an officer. Looks and name follow from `look` for good; see World/Identity.h.
struct Body {
    Place at;   ///< while a mover carries the person: where that leg began
    Place goal; ///< end of the present journey
    Leg leg = Leg::None;
    Id mover = kNone;
    Id car = kNone;    ///< the vehicle this person owns
    double health = 1; ///< 1 is well
    int look = 0;
    int retries = 0; ///< times on this journey that a parking space was taken by somebody else first
};
inline void io(auto& a, Body& v) {
    a("at", v.at);
    a("goal", v.goal);
    a("leg", v.leg);
    a("mv", v.mover);
    a("car", v.car);
    a("hp", v.health);
    a("look", v.look);
    a("try", v.retries);
}

enum class SpaceKind : int {
    Driveway,  ///< of one house
    Residents, ///< of one apartment building
    Staff,     ///< for the people who work in the building
    Customer,  ///< open to anybody
    Public,    ///< public car park
    Bay,       ///< agency vehicles of the station
    EngineBay, ///< inside the station, for heavy vehicles
    Roadside,
    Count
};
constexpr const char* kSpaceKindNames[] = {"driveway", "residents", "staff",      "customer",
                                           "public",   "bay",       "engine_bay", "roadside"};

struct Point2 {
    double x = 0, y = 0;
    double z = 0; ///< only on imported maps, which have relief
};
/// Street furniture of an imported map that can be damaged. `model` names the piece in the map's asset pack.
struct RoadProp {
    std::string asset;
    double x = 0, y = 0, z = 0, heading = 0;
    int model = -1;
};
inline void io(auto& a, RoadProp& v) {
    a("asset", v.asset);
    a("x", v.x);
    a("y", v.y);
    a("z", v.z);
    a("h", v.heading);
    a("model", v.model);
}

/// A marked parking space at the kerb of an imported map.
struct Lot {
    Id edge = kNone;
    double x = 0, y = 0, z = 0, heading = 0, along = 0;
    int side = 1;
};
inline void io(auto& a, Lot& v) {
    a("e", v.edge);
    a("x", v.x);
    a("y", v.y);
    a("z", v.z);
    a("h", v.heading);
    a("at", v.along);
    a("side", v.side);
}

/// One marked parking space. Spaces follow from the map, so saves hold only who stands in them.
struct Space {
    SpaceKind kind = SpaceKind::Roadside;
    Id building = kNone, edge = kNone, node = kNone;
    double x = 0, y = 0, heading = 0;
    int level = 0; ///< below 0 in an underground garage
    int side = 0;  ///< at the kerb: the way the traffic beside it runs, 1 toward Edge::to and -1 away from it
    Point2 way[2]; ///< from the space to the mouth of its lane on the street
    int ways = 0;
    double along = 0; ///< metres from Edge::from to that mouth
    double z = 0;
};
struct Parking {
    std::vector<Space> spaces;
    std::vector<std::vector<Id>> ofBuilding, open;   ///< spaces of each building, and those open to anybody near each node
    std::vector<std::vector<Id>> ofEdge;             ///< along each street, in ascending order
    std::unordered_map<int64_t, std::vector<Id>> by; ///< in each square of kSquare metres

    static constexpr double kSquare = 8;
    static int64_t square(double x, double y) {
        return static_cast<int64_t>(std::floor(x / kSquare)) * 0x100000000 + static_cast<int64_t>(std::floor(y / kSquare));
    }
    void index(size_t edges) {
        ofEdge.assign(edges, {});
        by.clear();
        for (size_t s = 0; s < spaces.size(); ++s) {
            if (spaces[s].edge != kNone) ofEdge[static_cast<size_t>(spaces[s].edge)].push_back(static_cast<Id>(s));
            by[square(spaces[s].x, spaces[s].y)].push_back(static_cast<Id>(s));
        }
    }
};

} // namespace metro
