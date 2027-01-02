// SPDX-License-Identifier: Apache-2.0
// The officer whom the others follow in a standoff says what they should do, from what they themselves believe. The others hear
// it a moment later and still decide on their own. On the way there they keep together in a shape that fits the street; at the
// place they spread out on their side of it. All of this is abstract game behaviour.
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {
namespace {
constexpr double kReached = 45;   ///< metres to the person at which the way there is over
constexpr double kFromCover = 60; ///< as far as somebody in cover may stay, the same as in Standoff.cpp
constexpr double kTogether = 28;  ///< whoever is further from the leader comes on their own way
constexpr double kLooks = 9;      ///< metres to each side that the leader looks for room
} // namespace

/// What the leader wants now, and in which shape. Said aloud when it changes.
void Simulation::leadStep(PoliceContact& k, const std::vector<size_t>& fit, int hurt) {
    if (k.coordinator == kNone) {
        k.order = LeaderOrder::None, k.formation = Formation::Loose;
        return;
    }
    if (w.now < k.leadNext) return;
    Rng& r = w.society.rng;
    const Impression& v =
        *std::find_if(k.views.begin(), k.views.end(), [&](const Impression& i) { return i.officer == k.coordinator; });
    const Place &me = at(w.people, k.coordinator).body.at, &them = at(w.civilians, k.civilian).body.at;
    const double dx = them.x - me.x, dy = them.y - me.y, distance = std::hypot(dx, dy);
    k.leadNext = w.now + r.between(2, 4);
    // Whoever leads from behind cover, with the person in view, stays there: nobody orders what they do not do themselves.
    const bool settled = v.response == Response::Shelter && v.sees && distance <= kFromCover;
    const LeaderOrder next = v.yields                                                      ? LeaderOrder::Arrest
                             : hurt >= sizeOf(fit) && v.danger > 0.5                       ? LeaderOrder::FallBack
                             : k.building == kNone && distance > kReached && !settled      ? LeaderOrder::MoveUp
                             : v.danger > (k.order == LeaderOrder::TakeCover ? 0.45 : 0.6) ? LeaderOrder::TakeCover
                                                                                           : LeaderOrder::Surround;
    if (next != k.order) {
        k.order = next;
        for (size_t i : fit)
            if (k.views[i].officer != k.coordinator) k.views[i].hears = w.now + r.between(1, 3);
        ++w.society.stats.orders;
        moment(k, MomentKind::Order, k.coordinator, false, false, kLeaderOrderNames[idx(next)]);
    }
    if (k.building != kNone) { // rooms and corridors give the shape
        k.formation = Formation::Loose;
        return;
    }
    if (distance <= kReached || settled) {
        k.formation = next == LeaderOrder::Surround ? Formation::Perimeter : Formation::Loose;
        return;
    }
    const double way = me.heading; // along the street, not through the houses
    double room = 0;
    for (const double side : {-1.0, 1.0})
        for (double d = 1; d <= kLooks; d += 1) {
            const double x = me.x - side * d * std::sin(way), y = me.y + side * d * std::cos(way);
            if (!outside(x, y) || !clearOfCars(x, y)) break;
            room += 1;
        }
    k.formation = room < 3                                ? Formation::Column
                  : room < 8                              ? Formation::Staggered
                  : room < 15 || distance < kReached + 15 ? Formation::Line
                                                          : Formation::Spread;
}

/// The place of an officer in the shape, or false when they go their own way: the leader does, and whoever is far from them.
bool Simulation::formationSpot(const PoliceContact& k, const std::vector<size_t>& fit, Id officer, Point2& spot) const {
    if (k.coordinator == kNone || officer == k.coordinator || k.formation == Formation::Loose) return false;
    const Place &lead = at(w.people, k.coordinator).body.at, &me = at(w.people, officer).body.at;
    if (lead.kind != PlaceKind::Point || std::hypot(me.x - lead.x, me.y - lead.y) > kTogether) return false;
    if (const auto v = std::find_if(k.views.begin(), k.views.end(), [&](const Impression& i) { return i.officer == officer; });
        v != k.views.end()) { // who has arrived, stays in cover, leaves or helps somebody is not on the way with them
        const Place& them = at(w.civilians, k.civilian).body.at;
        const double near = v->response == Response::Shelter && v->sees ? kFromCover : kReached;
        if (std::hypot(me.x - them.x, me.y - them.y) <= near || v->response == Response::Withdraw || v->response == Response::Aid)
            return false;
    }
    int n = 0;
    for (size_t i : fit) {
        const Id other = k.views[i].officer;
        if (other == officer) break;
        const Place& p = at(w.people, other).body.at;
        n += other != k.coordinator && std::hypot(p.x - lead.x, p.y - lead.y) <= kTogether;
    }
    const double side = n % 2 ? 1 : -1, row = n / 2 + 1, way = lead.heading;
    double back = 0, off = 0;
    switch (k.formation) {
    case Formation::Line:
        off = side * row * 2.1, back = 0.3 * row;
        break;
    case Formation::Column:
        back = 1.6 * (n + 1);
        break;
    case Formation::Staggered:
        back = 1.5 * (n + 1), off = side;
        break;
    case Formation::Spread:
        off = side * row * 4.2, back = 1.8 * row;
        break;
    default:
        return false;
    }
    for (const double k_ : {1.0, 0.6, 0.25, 0.0}) { // narrower until it fits
        const Point2 p{lead.x - std::cos(way) * back - std::sin(way) * off * k_,
                       lead.y - std::sin(way) * back + std::cos(way) * off * k_};
        if (!outside(p.x, p.y) || !clearOfCars(p.x, p.y) || !inSight(lead.x, lead.y, p.x, p.y)) continue;
        spot = p;
        return true;
    }
    return false;
}

/// How fast the leader goes: slower while somebody near is not in their place yet.
double Simulation::leadPace(const PoliceContact& k, const std::vector<size_t>& fit) const {
    double worst = 0;
    for (size_t i : fit) {
        const Place& p = at(w.people, k.views[i].officer).body.at;
        if (Point2 spot; formationSpot(k, fit, k.views[i].officer, spot))
            worst = std::max(worst, std::hypot(p.x - spot.x, p.y - spot.y));
    }
    return worst > 8 ? 1.2 : worst > 3 ? 1.8 : 2.6;
}

} // namespace metro
