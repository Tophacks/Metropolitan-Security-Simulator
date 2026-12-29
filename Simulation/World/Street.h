// SPDX-License-Identifier: Apache-2.0
// Fixed street geometry that the simulation and every viewer must agree on: road widths and where street furniture stands.
#pragma once
#include "World/World.h"

#include <algorithm>
#include <cmath>

namespace metro {

/// Metres from the centre line to the middle of the lane that keeps clear of cars parked at the kerb.
constexpr double laneOffset(RoadKind k) {
    switch (k) {
    case RoadKind::Arterial:
        return 3.2;
    case RoadKind::Highway:
        return 6;
    case RoadKind::Bridge:
        return 4;
    case RoadKind::Tunnel:
        return 3.4;
    case RoadKind::Water:
        return 0;
    default:
        return 1.35;
    }
}
constexpr double roadWidth(RoadKind k) {
    switch (k) {
    case RoadKind::Arterial:
        return 15;
    case RoadKind::Highway:
        return 24;
    case RoadKind::Bridge:
        return 16;
    case RoadKind::Tunnel:
        return 14;
    case RoadKind::Water:
        return 40;
    default:
        return 9;
    }
}

/// Fixed-time traffic control at arterial junctions; no signals on the regional or water network.
/// Axis 0 is predominantly east/west, axis 1 north/south. Opposite approaches share the same phase.
inline bool signalised(const World& w, Id node) {
    if (const Control c = w.nodes[static_cast<size_t>(node)].control; c != Control::Rule) return c == Control::Signals;
    int streets = 0;
    bool arterial = false;
    for (Id id : w.nodes[static_cast<size_t>(node)].edges) {
        const RoadKind k = w.edges[static_cast<size_t>(id)].kind;
        if (k == RoadKind::Street || k == RoadKind::Arterial) ++streets;
        arterial |= k == RoadKind::Arterial;
    }
    return streets >= 3 && arterial;
}
inline int signalAxis(const Node& a, const Node& b) { return std::abs(a.x - b.x) >= std::abs(a.y - b.y) ? 0 : 1; }
constexpr SimTime kSignalCycle = 40, kSignalGreen = 17, kTrafficHeadway = 3;
constexpr SimTime kStopSeconds = 2; ///< at a stop sign; one vehicle after another then crosses in the order of arrival
/// Node offsets are fixed and deterministic. Three seconds of clearance separate both green phases.
inline SimTime nextSignalGreen(Id node, int axis, SimTime ready) {
    const SimTime phase =
        (ready + (static_cast<SimTime>(node) * 7) % kSignalCycle + (axis ? kSignalCycle / 2 : 0)) % kSignalCycle;
    return phase < kSignalGreen ? ready : ready + kSignalCycle - phase;
}

/// Network-flow reservation, not a rigid-body or car-following solver. Consecutive arrivals on
/// the same directed edge are released in arrival order, and signalised axes cannot cross on red.
/// The next slot is stored in world state so observers and save/reload cannot change traffic.
inline SimTime reserveTrafficRelease(World& w, Id edge, Id from, SimTime ready) {
    Edge& e = w.edges[static_cast<size_t>(edge)];
    if (e.kind == RoadKind::Water) return ready;
    const size_t direction = e.from == from ? 0 : 1;
    const Id to = direction == 0 ? e.to : e.from;
    SimTime release = std::max(ready, e.trafficNext[direction]);
    const bool imported = !e.points.empty();
    if (Node& junction = w.nodes[static_cast<size_t>(to)]; junction.control == Control::Stop) {
        release = std::max(release + kStopSeconds, junction.signalNext[0]);
        junction.signalNext[0] = release + kStopSeconds;
    }
    if ((imported || e.kind == RoadKind::Street || e.kind == RoadKind::Arterial) && signalised(w, to)) {
        Node& junction = w.nodes[static_cast<size_t>(to)];
        const int axis = imported ? e.axis[direction] : signalAxis(w.nodes[static_cast<size_t>(from)], junction);
        SimTime& next = junction.signalNext[static_cast<size_t>(axis)];
        release = nextSignalGreen(to, axis, std::max(release, next));
        next = release + kTrafficHeadway;
    }
    e.trafficNext[direction] = release + kTrafficHeadway;
    return release;
}

/// Every road has the same slots. `along` is a fraction of its length and `side` says which pavement.
struct PropSlot {
    const char* asset;
    double along;
    int side;
};
constexpr PropSlot kPropSlots[] = {
    {"street_light", 0.25, 1}, {"bench", 0.4, 1}, {"litter_bin", 0.6, -1}, {"street_light", 0.75, -1}};
constexpr int kPropSlotCount = 4;

/// Benches and bins stand only on city streets; nothing stands on water.
constexpr bool hasProp(RoadKind k, int slot) {
    return slot >= 0 && slot < kPropSlotCount && k != RoadKind::Water && (k <= RoadKind::Arterial || slot % 3 == 0);
}

struct StreetPoint {
    double x = 0, y = 0, heading = 0, z = 0;
};
/// Heading: the direction in which its front faces, toward the road.
inline StreetPoint propPlace(const Node& a, const Node& b, RoadKind kind, int slot) {
    const PropSlot& s = kPropSlots[slot];
    const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy), off = (roadWidth(kind) / 2 + 1.2) * s.side;
    return {a.x + dx * s.along - dy / length * off, a.y + dy * s.along + dx / length * off,
            std::atan2(-dx * s.side, dy * s.side)};
}

/// Middle of one cell of physics::kRoadGrid. Heading: along the road.
inline StreetPoint roadCell(const Node& a, const Node& b, RoadKind kind, int cell) {
    const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
    const double along = (cell % 8 + 0.5) / 8, off = roadWidth(kind) / 4 * (cell / 8 ? -1 : 1);
    return {a.x + dx * along - dy / length * off, a.y + dy * along + dx / length * off, std::atan2(dy, dx)};
}

// --- Roads of imported maps (Roads.cpp) ----------------------------------------------------------------------------------------

void layRoads(World& w); ///< after building or loading a world
struct RoadSpot {
    double x = 0, y = 0, z = 0, heading = 0; ///< heading of travel from Edge::from to Edge::to
};
/// A point `along` metres down a road that has a course, `right` metres toward side 0.
RoadSpot roadSpot(const Edge& e, double along, double right);
double roadColumn(const Edge& e, double along, bool kerb, int side); ///< RoadPoint::kerb or RoadPoint::lane there
struct RoadFoot {
    double along = 0, away = 1e18;
};
RoadFoot roadFoot(const World& w, const Edge& e, double x, double y); ///< closest point of the centre line, on any map

// The same questions for any road.
inline bool hasProp(const Edge& e, int slot) {
    return e.points.empty() ? hasProp(e.kind, slot) : slot >= 0 && slot < static_cast<int>(e.props.size());
}
inline const char* propAsset(const Edge& e, int slot) {
    return e.points.empty() ? kPropSlots[slot].asset : e.props[static_cast<size_t>(slot)].asset.c_str();
}
StreetPoint propPlace(const World& w, const Edge& e, int slot);
StreetPoint roadCell(const World& w, const Edge& e, int cell);
inline double roadWidth(const Edge& e) {
    return e.points.empty() ? roadWidth(e.kind) : e.points[e.points.size() / 2].kerb[0] + e.points[e.points.size() / 2].kerb[1];
}

} // namespace metro
