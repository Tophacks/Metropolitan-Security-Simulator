// SPDX-License-Identifier: Apache-2.0
// The ground on which an engagement takes place: what is solid, where one can walk, what one can see and where there is shelter.
// Streets and the ground floors of houses form one surface, so that people walk through a door like anywhere else; every upper
// floor is a level of its own that is reached by steps. All of it follows from the map and the obstacles and is never saved.
#pragma once
#include "Combat/Types.h"

namespace metro {
struct Building;
struct Interior;
} // namespace metro

namespace metro::combat {

enum class SolidKind : int { Wall, House, Vehicle, Furniture, Steps, Count };
constexpr const char* kSolidNames[] = {"wall", "house", "vehicle", "furniture", "steps"};

/// A box that stands on a level.
struct Solid {
    SolidKind kind = SolidKind::Wall;
    int level = 0;
    double x = 0, y = 0, heading = 0, hx = 1, hy = 0.1; ///< half sizes along the heading and across it
    double height = 3;
    double c = 1, s = 0; ///< of the heading
    const char* item = "";
    bool opaque() const { return height > 1.9; }
};
struct Level {
    Id building = kNone; ///< kNone for the ground
    int floor = 0;
    double z = 0;
    double x0 = 0, y0 = 0;
    int nx = 0, ny = 0;
    std::vector<uint8_t> open; ///< by cell: 0 blocked, 1 free, 2 free and connected with the rest
};
struct Stair {
    int from = 0, to = 0; ///< levels
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
/// Where somebody looking for people should look: a room, or a corner of the open ground.
struct SearchPlace {
    Spot at;
    int house = -1, room = -1;
};

class Ground {
  public:
    static constexpr double kCell = 0.4, kClear = 0.33;

    double x = 0, y = 0, half = 60;
    std::vector<Solid> solids;
    std::vector<Level> levels;
    std::vector<Stair> stairs;
    std::vector<Spot> shelters;
    std::vector<SearchPlace> places;
    std::vector<Spot> doors; ///< nobody should stand in them

    void begin(double cx, double cy, double half_);
    void addHouse(const Building& b);                       ///< one that cannot be entered
    void addInterior(const Building& b, const Interior& p); ///< one that can
    void addObstacle(const Obstacle& o);
    void finish(); ///< after everything has been added

    int levelOf(Id building, int floor) const; ///< -1 where there is none
    bool inside(const Spot& p) const;          ///< on the ground floor or an upper floor of a house that can be entered
    double z(const Actor& a) const;

    bool clear(const Spot& p, double radius = kBody) const; ///< a body fits here
    bool reachable(const Spot& p) const;
    bool walkable(const Spot& a, const Spot& b) const; ///< in a straight line
    bool nearestFree(Spot& p, double within) const;
    /// How much of somebody at `to` can be reached from `from`: 0 nothing, 1 all of them.
    double exposure(const Spot& from, const Spot& to, bool crouched) const;
    bool sees(const Spot& from, const Spot& to) const { return exposure(from, to, false) > 0; }
    double reach(const Spot& p, double angle, double most) const; ///< metres to the next wall or obstacle
    /// The way on one level, with few corners. `avoid` are places that cost extra. Empty when there is none.
    std::vector<Spot> path(const Spot& a, const Spot& b, const std::vector<Spot>& avoid) const;
    /// The flight of steps to take on the way to another level: index and direction. False when there is no way.
    bool stairTowards(int level, int goal, int& stair, bool& up) const;

  private:
    std::vector<std::vector<std::vector<int>>> cells_; ///< solids by level and square of the ground
    std::vector<int> width_;
    static constexpr double kSquare = 4;
    mutable std::vector<uint32_t> stamp_;
    mutable uint32_t round_ = 0;
    // Search
    mutable std::vector<float> cost_;
    mutable std::vector<int> from_;
    mutable std::vector<uint32_t> visit_;
    mutable uint32_t visitRound_ = 0;

    int cell(const Level& l, double px, double py) const;
    double distanceTo(const Solid& s, double px, double py) const;
    template <class F> void near(int level, double ax, double ay, double bx, double by, F&& each) const;
    void box(SolidKind kind, int level, double px, double py, double heading, double hx, double hy, double height,
             const char* item = "");
    void rasterise();
    void findShelters();
};

} // namespace metro::combat
