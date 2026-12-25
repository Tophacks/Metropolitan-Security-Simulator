// SPDX-License-Identifier: Apache-2.0
// Fixed street geometry that the simulation and every viewer must agree on: road widths and where street furniture stands.
#pragma once
#include "World/World.h"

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
    double x = 0, y = 0, heading = 0;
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

} // namespace metro
