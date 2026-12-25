// SPDX-License-Identifier: Apache-2.0
// Pre-fractured layouts and bounded debris. Every target is divided in advance into a small grid of components, so a blow only
// has to decide how much of each component is lost. All functions are pure: the same input gives the same pieces on every visit.
#pragma once
#include "Core/Rng.h"
#include "Physics/DamageModel.h"

#include <vector>

namespace metro::physics {

/// Components of one target. Index = level * around + column. In a ring the last column is next to the first.
struct Grid {
    int around = 1, levels = 1;
    bool ring = false;
    int cells() const { return around * levels; }
};
constexpr Grid kRoadGrid{8, 2, false};   ///< eight sections along the road, two sides
constexpr Grid kVehicleGrid{4, 1, true}; ///< front, right, rear, left
constexpr int kMaxColumns = 5, kMaxLevels = 6;

/// A building's outer wall: columns along x, then y, then back again, and a few storeys to each level.
struct Facade {
    int alongX = 1, alongY = 1, levels = 1;
    Grid grid() const { return {2 * (alongX + alongY), levels, true}; }
};
Facade facadeOf(double width, double depth, int floors);

/// Where a component sits. Sides: 0 faces -y, 1 +x, 2 +y, 3 -x. u runs along the side in the direction of the ring, v upward;
/// 0..1.
struct Panel {
    int side = 0;
    double u0 = 0, u1 = 1, v0 = 0, v1 = 1;
};
Panel panelOf(const Facade& f, int cell);
/// The first column of a side and the number of columns it has.
void columnsOf(const Facade& f, int side, int& first, int& count);

struct Strike {
    int cell = 0;
    double impulse = 0;
    double reach = 0;   ///< components beyond this distance are untouched; 0 affects one component only
    bool rises = false; ///< fire climbs further than it spreads sideways
};
struct Loss {
    int cell = 0;
    double skin = 0, body = 0; ///< share lost of the breakable skin (windows) and of the body behind it
};
/// Losses per component in ascending order of cell. Untouched components are left out.
std::vector<Loss> fracture(const Grid& g, const Strike& s, const Toughness& skin, const Toughness& body, Rng random);

/// Where pieces break away. (nx, ny) points away from the wall; both zero on open ground.
struct DebrisSource {
    Material material = Material::Masonry;
    double x = 0, y = 0, z = 0, nx = 0, ny = 0;
    double width = 1, size = 0.5;
    int pieces = 0;
    uint64_t seed = 0;
};
struct Piece {
    Material material = Material::Masonry;
    double size = 0.3;
    double x0 = 0, y0 = 0, z0 = 0; ///< where it broke away
    double x = 0, y = 0, z = 0;    ///< where it came to rest
    double yaw = 0, tilt = 0;
    double seconds = 0; ///< time from breaking away to rest
};
constexpr int kDebrisSteps = 240; ///< a piece that still moves after this many steps is put down where it is
/// Lets at most `cap` pieces fall, bounce and pile up. When there are more, every source keeps its fair share.
std::vector<Piece> settleDebris(const std::vector<DebrisSource>& sources, int cap);

} // namespace metro::physics
