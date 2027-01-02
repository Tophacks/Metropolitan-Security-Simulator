// SPDX-License-Identifier: Apache-2.0
#pragma once
// Ways on foot over open ground with houses and streets. It knows boxes and lines and nothing of the game that uses them: whoever
// does gives it the boxes and the streets once, and asks where to go next. What it works out on the way is kept, never saved, and
// changes no answer, so the same question always has the same one.
#include <cstdint>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace metro::nav {

struct Spot {
    double x = 0, y = 0;
};
/// Something that nobody walks or sees through. Its number is its place in the list.
struct Box {
    double x = 0, y = 0, heading = 0, width = 0, depth = 0;
};
/// From one junction to another, by way of `between`.
struct Street {
    int from = 0, to = 0;
    std::vector<Spot> between;
};
struct Next {
    enum class Kind { Goal, Beside, Round } kind = Kind::Goal; ///< the goal, the free place nearest to it, or a place on the way
    Spot to;
};

class OnFoot {
  public:
    /// Both forget everything that was worked out before.
    void setBoxes(std::vector<Box> boxes);
    void setStreets(std::vector<Spot> junctions, std::vector<Street> streets);
    size_t boxes() const { return boxes_.size(); }

    bool sight(double ax, double ay, double bx, double by) const;
    bool outside(double x, double y) const { return sight(x, y, x, y); } ///< in no box
    Spot freeGround(double x, double y) const;                           ///< the place itself, or the nearest one in no box
    /// The boxes in the squares that a place and what is within `reach` of it touch.
    void around(double x, double y, double reach, std::set<int>& out) const;
    /// Corner k of box b is 4 b + k: a place from which somebody can see along two walls. False where another box stands.
    bool corner(int64_t number, Spot& at) const;
    /// Where to go first on the shortest way round the boxes. False when there is none of up to `longest` metres.
    bool round(Spot me, Spot goal, Spot& first, double longest) const;
    /// Straight on where the way is clear, round the houses when it is near, and along the streets when it is far.
    Next next(Spot me, Spot goal) const;

  private:
    struct Stop { ///< a junction, or a place on a street
        double x, y;
        int from, to;
        double back, on; ///< metres to either end of the street
    };
    using Seen = std::vector<std::pair<int64_t, double>>; ///< corners with their distances
    struct Shape { ///< of a box: what the question whether a line crosses it needs every time
        double x, y, cos, sin, halfWidth, halfDepth, reach;
        bool crosses(double ax, double ay, double bx, double by) const;
    };
    struct Corner {
        Spot at;
        enum class State : uint8_t { Unknown, Free, Blocked } state = State::Unknown;
    };
    Seen cornersFrom(double x, double y) const;
    const Seen& cornersOf(Spot goal) const; ///< the same, and it remembers the last goals: everybody asks again at every step
    const std::vector<double>& streetsTo(double x, double y) const;

    std::vector<Box> boxes_;
    std::vector<Shape> shapes_;
    std::unordered_map<int64_t, std::vector<int>> squares_;
    std::vector<Spot> junctions_;
    std::vector<Street> streets_;
    std::vector<std::vector<int>> leaving_; ///< by junction: its streets
    std::vector<double> lengths_;
    std::vector<Stop> stops_;
    mutable std::vector<Corner> places_;                      ///< by corner: where it is
    mutable std::unordered_map<int64_t, Seen> corners_;       ///< what each corner sees
    mutable std::map<std::pair<double, double>, Seen> goals_; ///< what the last goals see
    mutable std::map<int, std::vector<double>> rests_;        ///< by junction: how far it is from each stop to there
};

} // namespace metro::nav
