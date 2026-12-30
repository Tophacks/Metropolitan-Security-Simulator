// SPDX-License-Identifier: Apache-2.0
// For demonstration and tests: two groups meet now, as many and as well armed as asked for. Only the beginning is arranged. The
// people are residents of the city, past words already, and what they do, who calls the police and who is sent is decided as at
// any other time (Factions.cpp, Standoff.cpp).
#include "World/Identity.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr int kMostStaged = 16;        ///< on each side
constexpr double kSidesApart = 14;     ///< metres
constexpr SimTime kSomebodyCalls = 20; ///< after which the police know, whoever else has called
} // namespace

/// c.b = first side + 100 second side + 10000 firearms among ten, c.c = seed.
std::string Simulation::stageClash(const Command& c) {
    Society& s = w.society;
    const std::array<int, 2> many{c.b % 100, c.b / 100 % 100};
    const int guns = c.b / 10000;
    if (c.b < 0 || many[0] < 1 || many[1] < 1 || many[0] > kMostStaged || many[1] > kMostStaged || guns > 10)
        return "between 1 and 16 on each side, and up to 10 firearms among ten people";
    if (!w.law.enabled) return "this city has no rival groups";
    // A street that is long enough, where both sides see each other.
    std::vector<Id> streets;
    for (Id e = 0; e < sizeOf(w.edges); ++e) {
        const Edge& x = at(w.edges, e);
        if (x.kind != RoadKind::Street || x.closures > 0 || x.length < kSidesApart + 40) continue;
        const RoadSpot a = streetSpot(e, x.length / 2 - kSidesApart / 2, 1.2, true),
                       b = streetSpot(e, x.length / 2 + kSidesApart / 2, 1.2, true);
        if (inSight(a.x, a.y, b.x, b.y)) streets.push_back(e);
    }
    if (streets.empty()) return "there is no street for it on this map";
    std::vector<Id> others; // who have nothing to do and belong to no group
    for (const Civilian& p : w.civilians)
        if (idle(p) && !inContact(p.id) && soul(p.id).network == kNone) others.push_back(p.id);
    if (sizeOf(others) < many[0] + many[1]) return "not enough people are free at this hour";

    if (s.feuds.empty()) feudsDay(); // on the first day the groups do not know each other yet
    const auto feud = std::find_if(s.feuds.begin(), s.feuds.end(), [](const Feud& f) { return f.clash == kNone; });
    if (feud == s.feuds.end()) return "every group in this city is busy already";
    Rng r;
    r.state = (static_cast<uint64_t>(static_cast<uint32_t>(c.c)) + 1) * 0x9E3779B97F4A7C15ull ^ w.seed;

    // Members of the two groups first, then others who have nothing to do.
    std::array<std::vector<Id>, 2> who;
    for (size_t side = 0; side < 2; ++side) {
        for (Id m : at(w.regional.networks, side ? feud->b : feud->a).members)
            if (sizeOf(who[side]) < many[side] && idle(at(w.civilians, m)) && !inContact(m)) who[side].push_back(m);
        while (sizeOf(who[side]) < many[side]) {
            const int n = r.index(sizeOf(others));
            who[side].push_back(at(others, n));
            others.erase(others.begin() + n);
        }
    }

    // Of a few of them the one that a patrol reaches soonest, so that there is something to see of the police too.
    Id edge = kNone;
    double least = 1e18;
    for (int n = 0; n < 24; ++n) {
        const Id one = at(streets, r.index(sizeOf(streets)));
        const RoadSpot p = streetSpot(one, at(w.edges, one).length / 2, 0, false);
        double near = 1e17;
        for (const Unit& u : w.units) {
            if ((u.status != UnitStatus::Station && u.status != UnitStatus::Patrolling) || u.crew.empty() ||
                !at(w.agencies, u.agency).can[idx(Capability::Patrol)])
                continue;
            double x, y, h;
            vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
            near = std::min(near, std::hypot(x - p.x, y - p.y));
        }
        if (near < least) least = near, edge = one;
    }
    const Edge& e = at(w.edges, edge);

    Clash x;
    x.id = sizeOf(s.clashes), x.feud = feud->id, x.edge = edge, x.district = e.district;
    x.stage = ClashStage::Open, x.since = x.called = w.now;
    const RoadSpot middle = streetSpot(edge, e.length / 2, 1.2, true);
    x.x = middle.x, x.y = middle.y;
    for (int side = 0; side < 2; ++side)
        for (int n = 0; n < at(many, side); ++n) {
            Fighter f;
            f.civilian = at(at(who, side), n), f.side = side;
            f.nerve = r.range(0.8, 1); // they have come for a fight
            const double kind = r.uniform();
            f.distant = kind < guns / 10.0;
            f.armed = f.distant || kind > 0.6;
            const RoadSpot p =
                streetSpot(edge, e.length / 2 + (side ? 1 : -1) * (kSidesApart / 2 + 1.1 * (n / 2)), 1.0 + 1.1 * (n % 2), true);
            f.x = p.x, f.y = p.y;
            const double back = std::remainder(p.heading + 3.14159265358979, 6.28318530717958);
            const Place spot{PlaceKind::Point, e.from, p.x, p.y, side ? back : p.heading};
            stepOut(at(w.civilians, f.civilian), spot);
            soul(f.civilian).errand = Errand::Fight, soul(f.civilian).task = x.id;
            x.fighters.push_back(f);
        }
    feud->clash = x.id, feud->stage = FeudStage::Open, feud->relation = -1;
    const Id id = x.id;
    s.clashes.push_back(std::move(x));
    ++s.stats.clashes, ++s.stats.clashesOpen;
    clashMoment(at(s.clashes, id), MomentKind::Meet, at(who[0], 0), at(who[1], 0), false);
    clashHeard(at(s.clashes, id), true);
    if (const Id o = at(s.clashes, id).offence; o != kNone) schedule(w.now + kSomebodyCalls, EventType::OffenceKnown, o);
    schedule(w.now + 1, EventType::ClashStep, id);
    return {};
}

} // namespace metro
