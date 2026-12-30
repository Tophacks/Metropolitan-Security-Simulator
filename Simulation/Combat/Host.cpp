// SPDX-License-Identifier: Apache-2.0
// Engagements in the city. An encounter in which somebody threatens officers from a distance becomes one, with the same people,
// their equipment and their character, and gives them back afterwards to what the city does with them: arrest, care, inquiry.
// Staged ones for the sandbox use the same engine and the same streets, with people who exist only there.
#include "Combat/Engine.h"
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "Intelligence/Threat.h"
#include "World/Identity.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro::combat {
namespace {
constexpr double kHalf = 60;     ///< metres from the middle of the ground to its edge
constexpr size_t kPastKept = 40; ///< engagements of which everything is kept
constexpr int kMostTogether = 8; ///< at a time in the whole city
constexpr double kAccomplices = 70, kPassersBy = 35;

Id idOf(const Actor& a) { return static_cast<Id>(a.key / 4); }

uint64_t mix(uint64_t h, double v) {
    return (h ^ static_cast<uint64_t>(static_cast<int64_t>(std::llround(v * 100)) + 1)) * 0x100000001b3ull;
}

double vehicleTall(VehicleKind k) {
    const double length = vehicleLength(k);
    return length > 6.4 ? 2.7 : length > 5.1 ? 2.0 : 1.4;
}
} // namespace
} // namespace metro::combat

namespace metro {

const combat::Ground& Simulation::engagementGround(const combat::Engagement& e) const {
    using namespace combat;
    uint64_t sign = mix(mix(mix(0xcbf29ce484222325ull, e.x), e.y), e.half);
    for (Id h : e.houses) sign = mix(sign, h);
    for (const Obstacle& o : e.obstacles) sign = mix(mix(mix(mix(sign, static_cast<double>(o.id)), o.x), o.y), o.heading);
    auto& kept = grounds_[e.id];
    if (kept.second && kept.first == sign) return *kept.second;
    auto made = std::make_shared<Ground>();
    made->begin(e.x, e.y, e.half);
    for (const Building& b : w.buildings) {
        const double reach = 0.5 * std::hypot(b.width, b.depth);
        if (std::abs(b.x - e.x) > e.half + reach || std::abs(b.y - e.y) > e.half + reach) continue;
        if (std::find(e.houses.begin(), e.houses.end(), b.id) != e.houses.end())
            made->addInterior(b, interior(b.id));
        else
            made->addHouse(b);
    }
    for (const Obstacle& o : e.obstacles) made->addObstacle(o);
    made->finish();
    kept = {sign, made};
    return *kept.second;
}

/// Vehicles that stand there. One that would enclose somebody is left out until they have gone on.
void Simulation::engagementObstacles(combat::Engagement& e) const {
    using namespace combat;
    std::vector<Obstacle> now;
    for (const Vehicle& v : w.vehicles) {
        if (v.mover != kNone || v.place.kind == PlaceKind::None || v.place.kind == PlaceKind::Vehicle) continue;
        if (v.place.kind == PlaceKind::Space) {
            const Space& s = at(parking_->spaces, v.place.id);
            if (s.level < 0 || s.kind == SpaceKind::EngineBay) continue;
        }
        Obstacle o;
        vehiclePosition(v, o.x, o.y, o.heading);
        if (std::abs(o.x - e.x) > e.half + 6 || std::abs(o.y - e.y) > e.half + 6) continue;
        o.id = 4 * int64_t{v.id};
        o.length = vehicleLength(v.kind), o.width = vehicleWidth(v.kind), o.height = vehicleTall(v.kind);
        const double c = std::cos(o.heading), s = std::sin(o.heading);
        const bool on = std::any_of(e.actors.begin(), e.actors.end(), [&](const Actor& a) {
            const double dx = a.at.x - o.x, dy = a.at.y - o.y;
            return !a.gone && a.at.level == 0 && std::abs(dx * c + dy * s) < o.length / 2 + kBody + 0.05 &&
                   std::abs(dy * c - dx * s) < o.width / 2 + kBody + 0.05;
        });
        const bool before = std::any_of(e.obstacles.begin(), e.obstacles.end(), [&](const Obstacle& x) {
            return x.id == o.id && std::abs(x.x - o.x) < 0.05 && std::abs(x.y - o.y) < 0.05;
        });
        if (!on || before) now.push_back(o);
    }
    e.obstacles = std::move(now);
}

/// Where people come from and get away to: places along the edge, preferably on a street. Houses whose door opens into a closed
/// yard stay closed.
void Simulation::engagementWays(combat::Engagement& e) const {
    using namespace combat;
    const auto shut = [&](Id b) {
        const Interior& p = interior(b);
        combat::Spot door;
        p.toWorld(p.entry, 0, door.x, door.y);
        return !engagementGround(e).nearestFree(door, 0.9);
    };
    const std::vector<Id> closed = [&] {
        std::vector<Id> out;
        for (Id b : e.houses)
            if (shut(b)) out.push_back(b);
        return out;
    }();
    for (Id b : closed) e.houses.erase(std::find(e.houses.begin(), e.houses.end(), b));
    const Ground& g = engagementGround(e);
    e.ways.clear();
    for (int k = 0; k < 8; ++k) {
        const double a = k * 0.7853981633974483;
        const double out = 0.94 * e.half / std::max(std::abs(std::cos(a)), std::abs(std::sin(a)));
        combat::Spot p{e.x + std::cos(a) * out, e.y + std::sin(a) * out, 0};
        if (!g.nearestFree(p, 12)) continue;
        const Edge* street = nullptr;
        double least = 14;
        Point2 to{p.x, p.y};
        for (const Edge& s : w.edges) {
            if (s.kind == RoadKind::Water) continue;
            const RoadFoot f = roadFoot(w, s, p.x, p.y);
            if (f.away >= least) continue;
            const RoadSpot r = streetSpot(static_cast<Id>(&s - w.edges.data()), f.along, 1.2, true);
            if (std::abs(r.x - e.x) < e.half - 1 && std::abs(r.y - e.y) < e.half - 1)
                least = f.away, street = &s, to = {r.x, r.y};
        }
        combat::Spot q{to.x, to.y, 0};
        if (street && g.nearestFree(q, 4)) p = q;
        if (std::none_of(e.ways.begin(), e.ways.end(),
                         [&](const combat::Spot& o) { return std::hypot(o.x - p.x, o.y - p.y) < 8; }))
            e.ways.push_back(p);
    }
}

/// Houses whose rooms take part: the nearest ones that have rooms and are of a size that can be drawn and searched.
void Simulation::engagementHouses(combat::Engagement& e, size_t most) const {
    using namespace combat;
    std::vector<std::pair<double, Id>> near;
    for (const Building& b : w.buildings) {
        const double d = std::hypot(b.x - e.x, b.y - e.y);
        if (d > e.half - 0.5 * std::hypot(b.width, b.depth) || b.floors > 6) continue;
        if (interior(b.id).rooms.size() > 1) near.push_back({d, b.id});
    }
    std::sort(near.begin(), near.end());
    for (size_t i = 0; i < near.size() && e.houses.size() < most; ++i)
        if (!std::count(e.houses.begin(), e.houses.end(), near[i].second)) e.houses.push_back(near[i].second);
    std::sort(e.houses.begin(), e.houses.end());
}

std::string Simulation::stageEngagement(const Command& c) {
    using namespace combat;
    const int kind = c.a, officers = c.b % 100, foes = c.b / 100 % 100, others = c.b / 10000 % 100;
    if (kind == 6) return stageClash(c);
    if (kind < 0 || kind > 5) return "unknown scenario";
    if (c.b < 0 || officers < 1 || officers > 16 || foes < 1 || foes > 16 || others > 12)
        return "between 1 and 16 on each side, and up to 12 bystanders";
    if (std::count_if(w.engagements.list.begin(), w.engagements.list.end(), [](const Engagement& e) { return !e.over; }) >=
        kMostTogether)
        return "too many engagements at the same time";
    enum { Street, Open, Entrance, Indoors, Several, Words };
    Engagement e;
    e.id = sizeOf(w.engagements.list), e.staged = true, e.started = w.now, e.half = kHalf;
    e.rng.state = (static_cast<uint64_t>(static_cast<uint32_t>(c.c)) + 1) * 0x9E3779B97F4A7C15ull ^ w.seed;
    // The place: the best of a number of streets or houses drawn from the seed.
    struct Choice {
        double value = 0, x = 0, y = 0;
        Id house = kNone;
    };
    std::vector<Choice> choices;
    const bool inside = kind == Entrance || kind == Indoors;
    double ex = 0, ey = 0;
    for (const Node& n : w.nodes)
        ex += n.x / static_cast<double>(w.nodes.size()), ey += n.y / static_cast<double>(w.nodes.size());
    for (int i = 0; i < 80; ++i) {
        Choice o;
        const int pick = e.rng.index(inside ? sizeOf(w.buildings) : sizeOf(w.edges));
        o.value = e.rng.range(0, 25);
        if (inside) {
            const Building& b = at(w.buildings, pick);
            const Interior& p = interior(pick);
            const double area = p.length * p.depth;
            if (p.rooms.size() < 5 || area > 1300 || (kind == Indoors && (p.floors < 2 || p.floors > 4))) continue;
            o.house = pick, o.x = b.x, o.y = b.y;
            o.value += std::min(area, 700.0) / 25 + 1.2 * static_cast<double>(std::min<size_t>(p.rooms.size(), 24));
        } else {
            const Edge& s = at(w.edges, pick);
            if (s.kind == RoadKind::Water || s.length < 40) continue;
            const RoadSpot p = streetSpot(pick, s.length / 2, 0);
            o.x = p.x, o.y = p.y;
            int near = 0;
            for (const Building& b : w.buildings) near += std::hypot(b.x - o.x, b.y - o.y) < 55;
            o.value += kind == Open ? -14.0 * near : 5.0 * std::min(near, 6);
        }
        o.value -= 0.02 * std::hypot(o.x - ex, o.y - ey);
        choices.push_back(o);
    }
    std::stable_sort(choices.begin(), choices.end(), [](const Choice& a, const Choice& b) { return a.value > b.value; });
    Id house = kNone;
    for (size_t i = 0; i < choices.size() && i < 12 && e.ways.empty(); ++i) {
        const Choice& o = choices[i];
        e.x = o.x, e.y = o.y, house = o.house, e.houses.clear();
        if (house != kNone) e.houses.push_back(house);
        engagementHouses(e, inside ? 1 : 3);
        engagementObstacles(e);
        engagementWays(e);
        if (house != kNone && !std::count(e.houses.begin(), e.houses.end(), house)) e.ways.clear(); // nobody gets in
    }
    if (e.ways.empty()) return "this map has no place for it";
    const Ground& g = engagementGround(e);
    Engine engine(e, g);
    const auto character = [&](Actor& a) {
        a.look = static_cast<int>(e.rng.next() & 0x7fffffff);
        a.skill = e.rng.range(0.3, 0.85), a.judgement = e.rng.range(0.3, 0.95), a.courage = e.rng.range(0.3, 0.95);
        a.restraint = e.rng.range(0.25, 0.95), a.tact = e.rng.range(0.3, 0.9), a.duty = e.rng.range(0.45, 0.95);
        a.pace = e.rng.range(0.9, 1.1), a.stress = e.rng.range(0.1, 0.35), a.resolve = e.rng.range(0.55, 0.9);
    };
    // Officers come from one or two sides, the others are where it happens.
    const int first = e.rng.index(static_cast<int>(e.ways.size()));
    for (int i = 0; i < officers; ++i) {
        Actor a;
        character(a);
        const int squad = i / 5;
        const combat::Spot& way = e.ways[static_cast<size_t>(first + squad * 3) % e.ways.size()];
        a.at = way;
        if (kind != Indoors && kind != Entrance) a.at.x += (e.x - way.x) * 0.35, a.at.y += (e.y - way.y) * 0.35;
        a.side = Side::Officers, a.dress = kind == Indoors ? "tactical" : "patrol", a.rank = i % 5 == 0 ? 2 : 1;
        a.protection = kind == Indoors ? 0.7 : 0.5;
        a.firearm = true, a.loaded = 12, a.spare = 3, a.device = i % 5 != 0, a.charges = a.device ? 2 : 0;
        a.heading = std::atan2(e.y - a.at.y, e.x - a.at.x);
        engine.join(std::move(a));
    }
    const Building* b = house != kNone ? &at(w.buildings, house) : nullptr;
    std::vector<combat::Spot> rooms;
    for (const SearchPlace& p : g.places)
        if (b && p.house == b->id && (kind == Indoors ? p.at.level > 0 || e.rng.chance(0.4) : p.at.level == 0))
            rooms.push_back(p.at);
    for (int i = 0; i < foes; ++i) {
        Actor a;
        character(a);
        a.side = Side::Opponents, a.rank = i % 4 == 0 ? 2 : 1;
        a.aggression = kind == Words ? e.rng.range(0.1, 0.4) : e.rng.range(0.45, 0.95);
        if (kind == Words) a.resolve = e.rng.range(0.35, 0.6);
        a.firearm = kind == Words ? i % 3 == 0 : i % 5 != 4;
        a.loaded = a.firearm ? 12 : 0, a.spare = a.firearm ? 2 : 0;
        if (!rooms.empty()) {
            a.at = rooms[static_cast<size_t>(i / 2) % rooms.size()];
        } else {
            const double turn = kind == Several ? (i % 2 ? 1.0 : -1.0) * 24 : 0, dx = e.rng.range(-5, 5), dy = e.rng.range(-5, 5);
            a.at = {e.x + dx + turn, e.y + dy + turn * 0.4, 0};
        }
        a.heading = e.rng.range(-3, 3);
        engine.join(std::move(a));
    }
    for (int i = 0; i < others; ++i) {
        Actor a;
        character(a);
        a.side = Side::Bystanders;
        const double dx = e.rng.range(-26, 26), dy = e.rng.range(-26, 26);
        a.at = {e.x + dx, e.y + dy, 0};
        a.heading = e.rng.range(-3, 3);
        engine.join(std::move(a));
    }
    engine.form(Side::Officers), engine.form(Side::Opponents);
    e.reserve = {std::min(4, officers), kind == Words ? 0 : foes / 4};
    double nearest = 30;
    for (const Edge& s : w.edges)
        if (s.kind != RoadKind::Water)
            if (const RoadFoot f = roadFoot(w, s, e.x, e.y); f.away < nearest)
                nearest = f.away, e.closed = static_cast<Id>(&s - w.edges.data());
    if (e.closed != kNone) closeEdge(e.closed);
    w.engagements.list.push_back(std::move(e));
    schedule(w.now + 1, EventType::EngagementStep, w.engagements.list.back().id);
    return {};
}

combat::Actor Simulation::fighterOf(int64_t key) {
    using namespace combat;
    Actor a;
    a.key = key;
    const Id id = static_cast<Id>(key / 4);
    double x, y, h;
    if (key % 4 == 2) {
        const Person& p = at(w.people, id);
        const threat::Observer o = observerOf(id);
        est::Establishment e(*this);
        a.side = Side::Officers, a.look = p.body.look, a.rank = p.rank;
        a.skill = p.skill, a.judgement = o.judgement, a.tact = o.tact, a.restraint = o.restraint, a.duty = o.duty;
        a.courage = clamp01(0.9 - 0.7 * o.nerves), a.stress = clamp01(0.1 + 0.4 * o.nerves),
        a.stamina = clamp01(1 - 0.5 * o.fatigue);
        a.resolve = 0.8, a.health = p.body.health, a.protection = e.protectionOf(id);
        const Id firm = e.meansOf(id, true), mild = e.meansOf(id, false);
        a.firearm = firm != kNone, a.loaded = a.firearm ? 12 : 0, a.spare = a.firearm ? 2 : 0;
        a.device = mild != kNone && e.toolOf(mild) == "conducted_energy_device", a.charges = a.device ? 2 : 0;
        bodyPosition(p.body, x, y, h);
    } else {
        const Civilian& c = at(w.civilians, id);
        const Character& p = soul(id);
        a.side = Side::Bystanders, a.look = c.body.look, a.health = c.body.health;
        a.skill = 0.25 + 0.3 * p.impulse, a.judgement = 0.4 + 0.3 * p.conscience, a.courage = clamp01(0.75 - 0.5 * p.fear);
        a.stress = clamp01(0.2 + 0.5 * p.fear), a.pace = identityOf(c.body.look).age > 55 ? 0.8 : 1;
        bodyPosition(c.body, x, y, h);
    }
    a.at = {x, y, 0}, a.heading = h;
    return a;
}

/// True while the engagement, not Standoff.cpp, decides what happens in this contact.
bool Simulation::engagementTakes(Id contact) {
    using namespace combat;
    if (!w.engagements.enabled) return false;
    for (const Engagement& e : w.engagements.list)
        if (e.contact == contact && !e.over) return true;
    PoliceContact& k = at(w.society.contacts, contact);
    if (k.stage != ContactStage::Standoff || k.building != kNone || k.carries != Carries::Weapon || !k.distant || !k.shown)
        return false;
    if (k.stance != Stance::Menacing && k.stance != Stance::Attacking) return false;
    if (std::count_if(w.engagements.list.begin(), w.engagements.list.end(), [](const Engagement& e) { return !e.over; }) >=
        kMostTogether)
        return false;
    const Civilian& c = at(w.civilians, k.civilian);
    if (!atLarge(c) || at(w.units, k.unit).status != UnitStatus::OnScene) return false;
    // The engagement begins with those who are there, where they are, and what they already believe.
    Engagement e;
    e.id = sizeOf(w.engagements.list), e.contact = contact, e.incident = k.incident, e.started = w.now, e.half = kHalf;
    e.rng.state = w.seed ^ (static_cast<uint64_t>(contact) + 1) * 0x9E3779B97F4A7C15ull;
    double h;
    bodyPosition(c.body, e.x, e.y, h);
    engagementHouses(e, 2);
    engagementObstacles(e);
    engagementWays(e);
    if (e.ways.empty()) return false;
    Engine engine(e, engagementGround(e));
    Actor first = fighterOf(4 * int64_t{k.civilian} + 1);
    const Character& p = soul(k.civilian);
    first.side = Side::Opponents, first.rank = 2, first.firearm = true, first.loaded = 12, first.spare = std::min(3, k.tries);
    first.aggression = clamp01(0.15 + 0.35 * p.impulse + 0.3 * p.anger + 0.35 * k.nerve), first.resolve = k.nerve;
    first.drawn = first.wanted = Tool::Lethal;
    if (engine.join(first) < 0) return false;
    // Others of the same group who are out near there stand by them, if they are of that kind.
    if (p.network != kNone)
        for (Id m = 0; m < sizeOf(w.civilians) && e.actors.size() < 5; ++m) {
            const Civilian& o = at(w.civilians, m);
            if (m == k.civilian || soul(m).network != p.network || !atLarge(o) || o.inside != kNone || inContact(m)) continue;
            double x, y;
            bodyPosition(o.body, x, y, h);
            if (std::hypot(x - e.x, y - e.y) > kAccomplices || std::abs(x - e.x) > kHalf - 2 || std::abs(y - e.y) > kHalf - 2)
                continue;
            Actor a = fighterOf(4 * int64_t{m} + 1);
            a.side = Side::Opponents, a.resolve = clamp01(0.3 + 0.4 * soul(m).impulse),
            a.aggression = clamp01(0.5 * soul(m).impulse + 0.4 * soul(m).anger);
            a.firearm = e.rng.chance(0.1 + 0.08 * std::min(5, at(w.regional.networks, p.network).arms));
            a.loaded = a.firearm ? 12 : 0, a.spare = a.firearm ? 1 : 0;
            if (engine.join(a) >= 0) engagementHolds(m);
        }
    engagementCrews(e, engine, k);
    if (std::none_of(e.actors.begin(), e.actors.end(), [](const Actor& a) { return a.side == Side::Officers; })) return false;
    int passers = 0;
    for (Id m = 0; m < sizeOf(w.civilians) && passers < 8; ++m) {
        const Civilian& o = at(w.civilians, m);
        const bool walks =
            o.mover != kNone && at(w.movers, o.mover).mode == TravelMode::Walk && w.now >= at(w.movers, o.mover).entered;
        if (!atLarge(o) || o.inside != kNone || inContact(m) || soul(m).errand != Errand::None) continue;
        if (!walks && o.body.at.kind != PlaceKind::Point) continue;
        double x, y;
        bodyPosition(o.body, x, y, h);
        const int64_t key = 4 * int64_t{m} + 1;
        if (std::hypot(x - e.x, y - e.y) > kPassersBy ||
            std::any_of(e.actors.begin(), e.actors.end(), [&](const Actor& a) { return a.key == key; }))
            continue;
        if (engine.join(fighterOf(key)) >= 0) engagementHolds(m), ++passers;
    }
    engine.form(Side::Officers), engine.form(Side::Opponents);
    double nearest = 30;
    for (const Edge& s : w.edges)
        if (s.kind != RoadKind::Water)
            if (const RoadFoot f = roadFoot(w, s, e.x, e.y); f.away < nearest)
                nearest = f.away, e.closed = static_cast<Id>(&s - w.edges.data());
    if (e.closed != kNone) closeEdge(e.closed);
    log(LogCategory::Incident, 2,
        "An armed confrontation develops in " + at(w.districts, at(w.incidents, k.incident).district).name + ". " +
            std::to_string(
                std::count_if(e.actors.begin(), e.actors.end(), [](const Actor& a) { return a.side == Side::Officers; })) +
            " officers are there.",
        at(w.units, k.unit).agency, k.incident);
    threatened(k);
    w.engagements.list.push_back(std::move(e));
    schedule(w.now + 1, EventType::EngagementStep, w.engagements.list.back().id);
    return true;
}

/// Takes a resident out of their day until it is over.
void Simulation::engagementHolds(Id civilian) {
    using namespace combat;
    Civilian& c = at(w.civilians, civilian);
    Place here{PlaceKind::Point, c.mover != kNone ? at(w.movers, c.mover).node : nodeOf(c.body.at), 0, 0, 0};
    bodyPosition(c.body, here.x, here.y, here.heading);
    stepOut(c, here);
    soul(civilian).errand = Errand::Flee, soul(civilian).task = kNone;
}

/// Crews of the incident that are out of their vehicles join, whenever they come.
void Simulation::engagementCrews(combat::Engagement& e, combat::Engine& engine, PoliceContact& k) {
    using namespace combat;
    bool more = false;
    for (Id u : at(w.incidents, e.incident).units) {
        const Unit& crew = at(w.units, u);
        const bool ours = u == k.unit || std::count(k.helpers.begin(), k.helpers.end(), u);
        if (crew.status != UnitStatus::OnScene || crew.crew.empty() || (!ours && engaged(u))) continue;
        if (!at(w.agencies, crew.agency).can[idx(Capability::Patrol)] ||
            provides(at(w.vehicles, crew.vehicle).kind, Capability::Medical))
            continue;
        for (Id p : crew.crew) {
            const Person& q = at(w.people, p);
            const int64_t key = 4 * int64_t{p} + 2;
            if (q.status != PersonStatus::Active || q.body.at.kind != PlaceKind::Point || inCare(p)) continue;
            if (std::any_of(e.actors.begin(), e.actors.end(), [&](const Actor& a) { return a.key == key; })) continue;
            Actor a = fighterOf(key);
            if (std::abs(a.at.x - e.x) > e.half - 2 || std::abs(a.at.y - e.y) > e.half - 2) continue;
            for (const auto& v : k.views)
                if (v.officer == p && !e.actors.empty()) { // what they made of it before
                    Belief b;
                    b.who = 0, b.at = e.actors[0].at, b.seen = e.tick, b.armed = v.armed, b.hostile = std::max(0.3, v.danger),
                    b.sure = 1 - v.doubt;
                    a.beliefs.push_back(b);
                }
            const int id = engine.join(std::move(a));
            if (id < 0) continue;
            more = true;
            if (e.tick > 0) ++e.reinforced;
            if (!ours && !std::count(k.helpers.begin(), k.helpers.end(), u)) k.helpers.push_back(u), ++w.society.stats.joined;
        }
    }
    if (more && e.tick > 0) engine.form(Side::Officers);
}

void Simulation::engagementStep(Id id) {
    using namespace combat;
    if (at(w.engagements.list, id).over) return;
    {
        Engagement& e = at(w.engagements.list, id);
        if (e.tick % (2 * kTicks) == 0) engagementObstacles(e);
        Engine engine(e, engagementGround(e));
        if (!e.staged) {
            engagementCrews(e, engine, at(w.society.contacts, e.contact));
            for (Actor& a : e.actors) // taken away by somebody else meanwhile
                if (!a.gone && a.key >= 0 && a.key % 4 == 2 && at(w.people, idOf(a)).body.at.kind != PlaceKind::Point)
                    a.gone = true;
        }
        for (int i = 0; i < kTicks; ++i) engine.tick();
        if (!e.staged) {
            const Id node = at(w.society.contacts, e.contact).civilian;
            const Id near = at(w.civilians, node).node;
            for (const Actor& a : e.actors) { // the city sees everybody where they are
                if (a.key < 0) continue;
                Body& b = a.key % 4 == 2 ? at(w.people, idOf(a)).body : at(w.civilians, idOf(a)).body;
                if (b.at.kind != PlaceKind::Point || (a.gone && a.key % 4 == 1)) continue;
                b.at.x = a.at.x, b.at.y = a.at.y, b.at.heading = a.heading;
                if (b.at.id == kNone) b.at.id = near;
            }
            bool asks = false;
            for (const Group& g : e.groups) asks = asks || (g.side == Side::Officers && g.asked > e.tick - kTicks && g.asked > 0);
            PoliceContact& k = at(w.society.contacts, e.contact);
            if (asks) { // the control room looks for whoever is free
                if (!k.asked) k.asked = w.now;
                if (minds())
                    if (Scene* s = sceneOf(k.incident)) ++s->requests, s->asked = w.now;
                Incident& inc = at(w.incidents, k.incident);
                if (inc.status == IncidentStatus::OnScene && inc.lead != kNone) dispatch(inc);
            }
        }
    }
    // Dispatching can start nothing here, but closing an engagement can: refer to it by its number from now on.
    if (!at(w.engagements.list, id).over) return schedule(w.now + 1, EventType::EngagementStep, id);
    engagementOver(id);
}

/// Everybody goes back to the life of the city, with what happened to them.
void Simulation::engagementOver(Id id) {
    using namespace combat;
    {
        Engagement& e = at(w.engagements.list, id);
        if (e.closed != kNone) openEdge(e.closed);
        grounds_.erase(id);
        for (Actor& a : e.actors) a.trail.clear(), a.path.clear(), a.beliefs.clear();
        // Old ones keep who took part, how it ended and the record of force.
        size_t past = 0;
        for (auto i = w.engagements.list.rbegin(); i != w.engagements.list.rend(); ++i)
            if (i->over && ++past > kPastKept) i->cues.clear(), i->obstacles.clear(), i->ways.clear(), i->groups.clear();
        if (e.staged) return;
    }
    const Engagement e = at(w.engagements.list, id); // what follows changes the city in many places
    const Id contact = e.contact, incident = e.incident, subject = at(w.society.contacts, contact).civilian;
    est::Establishment est_(*this);
    const std::string where = at(w.districts, at(w.incidents, incident).district).name;
    // Equipment, records and inquiries, for every officer who used force.
    for (const ForceRecord& r : e.records) {
        const Actor &a = at(e.actors, r.who), &t = at(e.actors, r.target);
        if (a.side != Side::Officers || a.key < 0 || r.level == Force::Verbal || r.level == Force::Medical) continue;
        const Id officer_ = idOf(a);
        Decision d;
        d.t = e.started + r.t / kTicks, d.officer = officer_, d.incident = incident, d.contact = contact;
        d.response = r.level == Force::Physical ? Response::Apprehend : Response::Defend;
        d.armed = r.armed, d.danger = r.believed, d.doubt = clamp01(1 - r.believed), d.distance = r.distance;
        d.stated = d.response == Response::Defend
                       ? clamp01(r.believed + 0.8 * std::max(0.0, 0.65 - at(w.people, officer_).integrity))
                       : r.believed;
        d.colleagues = static_cast<int>(std::count_if(e.actors.begin(), e.actors.end(),
                                                      [](const Actor& x) { return x.side == Side::Officers; })) -
                       1;
        d.bystanders = static_cast<int>(
            std::count_if(e.actors.begin(), e.actors.end(), [](const Actor& x) { return x.side == Side::Bystanders; }));
        d.outcome = r.outcome, d.review = d.response == Response::Defend;
        w.society.decisions.push_back(std::move(d));
        if (r.level == Force::Physical) continue;
        ++w.society.stats.forceUsed, ++w.society.stats.defended;
        if (const Id item = est_.meansOf(officer_, r.level == Force::Lethal); item != kNone)
            est_.used(officer_, item, at(w.incidents, incident), a.at.x, a.at.y,
                      a.key >= 0 ? at(w.people, officer_).name + " used force in an armed confrontation in " + where + "." : "");
        if (r.harm <= 0 || t.key < 0 || t.key % 4 != 1) continue;
        Inquiry q;
        q.about = About::Force;
        q.officer = officer_, q.civilian = idOf(t), q.incident = incident, q.contact = contact;
        q.truth = r.disproportionate ? natureOfError(officer_) : Nature::NoFault;
        q.harm = clamp01(r.harm), q.complaint = w.society.rng.chance(1 - 0.7 * at(w.civilians, idOf(t)).trust);
        const PoliceContact copy = at(w.society.contacts, contact);
        openInquiry(std::move(q), idOf(t) == subject ? &copy : nullptr);
    }
    // Officers.
    for (const Actor& a : e.actors) {
        if (a.key < 0 || a.key % 4 != 2) continue;
        const Id p = idOf(a);
        const double harm = clamp01(at(w.people, p).body.health - a.health);
        if (minds()) {
            Officer& m = mind(p);
            m.stress = clamp01(m.stress + 0.25 * a.stress);
            remember(p, a.down ? MemoryKind::SceneBadly : MemoryKind::SceneWell, a.down ? -0.8 : 0.2, 0.8, kNone,
                     at(w.incidents, incident).district, static_cast<int>(Situation::Danger));
        }
        at(w.people, p).fatigue = clamp01(at(w.people, p).fatigue + 0.15 * (1 - a.stamina));
        if (harm < 0.05) continue;
        est_.injured(p, harm, at(w.incidents, incident), true);
        for (auto& v : at(w.society.contacts, contact).views)
            if (v.officer == p) v.hurt = at(w.people, p).status != PersonStatus::Active;
        if (a.down) officerDown(p, harm, incident);
    }
    // Residents, the one whom it was about last.
    const auto handOver = [&](const Actor& a) {
        const Id c = idOf(a);
        Civilian& them = at(w.civilians, c);
        if (a.at.level != 0) them.body.at = doorstep(e.houses.front(), 1.5); // carried or led out of the house
        const double harm = clamp01(them.body.health - a.health);
        const bool main = c == subject;
        PoliceContact& k = at(w.society.contacts, contact);
        if (a.down) {
            const double much = std::max(0.35, harm);
            if (!main) return static_cast<void>(newPatient(c, much, incident));
            k.hurt = true, k.shown = false, k.stance = Stance::Yielding, k.nerve = 0, k.carries = Carries::Nothing, k.force = 2;
            if (k.file == kNone && caseOf(incident) == kNone && k.offence != kNone) openInvestigation(at(w.incidents, incident));
            k.stage = ContactStage::Aid, k.since = w.now, k.until = w.now + 45 * kMinute;
            newPatient(c, much, incident);
            return schedule(w.now + 1, EventType::ContactStep, contact);
        }
        if (harm > 0.02) them.body.health = std::max(0.3, them.body.health - harm);
        if (a.side == Side::Opponents && (a.restrained || a.yielded)) {
            const Actor* by = a.holder >= 0 ? &at(e.actors, a.holder) : nullptr;
            if (main) {
                if (by && by->key >= 0) {
                    const Id officer_ = idOf(*by), unit = at(w.people, officer_).unit;
                    if (unit != k.unit && std::count(k.helpers.begin(), k.helpers.end(), unit))
                        std::replace(k.helpers.begin(), k.helpers.end(), unit, k.unit), k.unit = unit;
                    if (unit == k.unit) k.officer = officer_;
                }
                k.stance = Stance::Yielding, k.shown = false;
                k.stage = ContactStage::Restrain, k.since = w.now, k.until = w.now + 2;
                return schedule(w.now + 1, EventType::ContactStep, contact);
            }
            // A crew of their own for each of the others, as long as there are any.
            for (size_t i = 0; i < k.helpers.size(); ++i) {
                const Id unit = k.helpers[i], offence = k.offence;
                k.helpers.erase(k.helpers.begin() + static_cast<std::ptrdiff_t>(i));
                soul(c).errand = Errand::None;
                const Id next = startContact(unit, c, Purpose::Arrest, incident, offence);
                if (next == kNone) {
                    at(w.society.contacts, contact).helpers.push_back(unit);
                    break;
                }
                PoliceContact& n = at(w.society.contacts, next);
                n.carries = Carries::Nothing, n.distant = false;
                n.stage = ContactStage::Restrain, n.since = w.now, n.until = w.now + 2;
                return;
            }
        }
        if (main) {
            ++w.society.stats.escaped;
            endContact(at(w.society.contacts, contact), "got away after an armed confrontation");
        }
        soul(c).fear = clamp01(soul(c).fear + (a.side == Side::Bystanders ? 0.25 : 0.1));
        goHome(c);
    };
    for (const Actor& a : e.actors)
        if (a.key >= 0 && a.key % 4 == 1 && idOf(a) != subject) handOver(a);
    for (const Actor& a : e.actors)
        if (a.key >= 0 && a.key % 4 == 1 && idOf(a) == subject) handOver(a);
    log(LogCategory::Incident, 2,
        "The confrontation in " + where + " is over after " + std::to_string(e.tick / kTicks / 60 + 1) +
            " minutes: " + std::string(nameOf(kEndingNames, e.ending)) + ". What the officers did will be reviewed.",
        at(w.units, at(w.society.contacts, contact).unit).agency, incident);
}

} // namespace metro
