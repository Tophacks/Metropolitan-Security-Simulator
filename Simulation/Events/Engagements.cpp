// SPDX-License-Identifier: Apache-2.0
// Fights of Operations Mode: a group holds a street or a building, or two groups fight each other, and the services come with
// crews and specialist teams. Who takes part, their equipment and what becomes of them are those of this city; how they fight is
// the business of the shared combat core (Combat/Engine.h), which knows nothing of all that. Commanders choose the teams, or the
// player does. Everything is made up from the residents, crews and streets of this city.
#include "Establishment/Establishment.h"
#include "Events/BattleGround.h"
#include "Institutions/Fleet.h"
#include "Intelligence/Threat.h"
#include "World/Identity.h"
#include "World/Simulation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace metro {

using combat::Battle;
using combat::Combatant;

namespace {
constexpr SimTime kPlanLapses = 25 * kMinute; ///< after which the commanders do not wait for the player any longer
constexpr SimTime kGathers = 45;              ///< seconds after the first crew until they begin without the others
constexpr SimTime kGathersLongest = 6 * kMinute;
constexpr SimTime kArrests = 5 * kMinute; ///< after which those who gave up are taken along by others
constexpr double kStandOff = 62, kGroundReach = 130, kRoundCost = 2, kGoesDown = 0.3;
constexpr int kSquadSize = 5, kMostTeams = 14;

const std::vector<combat::RoleDef>& roles() { return combat::commonRoles(); }
int role(const char* key) { return combat::roleNamed(roles(), key); }
int64_t officerNo(Id p) { return 4 * int64_t{p} + 2; }
int64_t residentNo(Id c) { return 4 * int64_t{c} + 1; }
bool isOfficer(int64_t who) { return who % 4 == 2; }
Id idOf(int64_t who) { return static_cast<Id>(who / 4); }
combat::WeaponKind weaponOf(est::Category c) {
    return c == est::Category::PatrolRifle || c == est::Category::Carbine ? combat::WeaponKind::Carbine
           : c == est::Category::PrecisionRifle                           ? combat::WeaponKind::Rifle
           : c == est::Category::Shotgun                                  ? combat::WeaponKind::Shotgun
                                                                          : combat::WeaponKind::Sidearm;
}
/// Whether a building belongs to the kind of place that was asked for; -1 is any.
bool fitsGround(const Building& b, int ground) {
    switch (ground < 0 ? Ground::Count : static_cast<Ground>(ground)) {
    case Ground::Residential:
        return b.kind == BuildingKind::House;
    case Ground::Apartments:
        return b.kind == BuildingKind::Apartment;
    case Ground::Commercial:
        return b.kind == BuildingKind::Shop || b.kind == BuildingKind::Office;
    case Ground::Industrial:
        return b.kind == BuildingKind::Factory || b.kind == BuildingKind::Warehouse;
    default:
        return b.kind <= BuildingKind::Warehouse;
    }
}
} // namespace

/// Whether a street runs through places of that kind.
bool Simulation::lined(double x, double y, int ground) const {
    std::set<Id> houses;
    ways().around(x, y, 45, houses);
    return std::count_if(houses.begin(), houses.end(), [&](Id b) { return fitsGround(at(w.buildings, b), ground); }) >= 2;
}

/// Made-up names, one for each group of the city.
std::string factionName(Id network) {
    static constexpr const char* names[] = {"Ashgrove Crew", "Lantern Court",  "Redwater Company", "Kestrel Line",
                                            "Ninth Quay",    "Hollow Ring",    "Saltmarsh Union",  "Copper Street Lot",
                                            "Winter Gate",   "Old Mill Circle"};
    return network == kNone ? "strangers" : std::string("the ") + names[network % 10];
}

Engagement* Simulation::engagementNow() {
    auto& all = w.campaign.engagements;
    return all.empty() || all.back().stage == EngagementStage::Over ? nullptr : &all.back();
}
const Engagement* Simulation::engagementNow() const { return const_cast<Simulation*>(this)->engagementNow(); }
const Engagement* Simulation::engagementAt(Id incident) const {
    const Engagement* e = engagementNow();
    return e && incident != kNone && e->incident == incident ? e : nullptr;
}
const Combatant* Simulation::combatant(int64_t who) const {
    const Engagement* e = engagementNow();
    if (!e) return nullptr;
    for (const Combatant& f : e->battle.fighters)
        if (f.key == who) return &f;
    return nullptr;
}

/// What a crew on duty can be sent for, or Count.
TeamKind Simulation::teamKind(const Unit& u) const {
    if (u.crew.empty() || u.vehicle == kNone) return TeamKind::Count;
    switch (specialistOf(u)) {
    case static_cast<int>(Specialism::Negotiation):
        return TeamKind::Negotiation;
    case static_cast<int>(Specialism::Medical):
        return TeamKind::Medical;
    case static_cast<int>(Specialism::Rescue):
        return TeamKind::Rescue;
    case static_cast<int>(Specialism::Technical):
        return TeamKind::Technical;
    default:
        break;
    }
    const VehicleKind k = at(w.vehicles, u.vehicle).kind;
    const Agency& ag = at(w.agencies, u.agency);
    if (k == VehicleKind::ArmouredResponse && ag.can[idx(Capability::Tactical)]) return TeamKind::Response;
    return provides(k, Capability::Patrol) && ag.can[idx(Capability::Patrol)] ? TeamKind::Patrol : TeamKind::Count;
}

/// Whether a team could set out now.
bool Simulation::teamFree(const Unit& u) const {
    if (teamKind(u) == TeamKind::Count || u.incident != kNone || u.ending || u.shiftEnds - w.now < 25 * kMinute) return false;
    if (u.status != UnitStatus::Station && u.status != UnitStatus::Patrolling && u.status != UnitStatus::Returning) return false;
    if (u.status == UnitStatus::Station && !crewTogether(u)) return false;
    return !engaged(u.id) && std::all_of(u.crew.begin(), u.crew.end(),
                                         [&](Id p) { return at(w.people, p).status == PersonStatus::Active && !inCare(p); });
}

Id Simulation::nearestTeam(TeamKind kind, double x, double y) const {
    Id best = kNone;
    double least = 1e18;
    for (const Unit& u : w.units) {
        if (teamKind(u) != kind || !teamFree(u)) continue;
        double a, b, h;
        vehiclePosition(at(w.vehicles, u.vehicle), a, b, h);
        if (const double d = std::hypot(a - x, b - y); d < least) least = d, best = u.id;
    }
    return best;
}

bool Simulation::sendTeam(Engagement& e, Id unit, bool reserve) {
    const Unit& u = at(w.units, unit);
    if (!teamFree(u) || e.incident == kNone) return false;
    Incident& inc = at(w.incidents, e.incident);
    if (inc.lead == kNone || inc.closed) return false;
    const double price = kTeamCost[idx(teamKind(u))];
    e.cost += price, w.campaign.spent += price, w.campaign.funds -= price;
    e.units.push_back(unit), ++e.wanted;
    e.pulled.erase(std::remove(e.pulled.begin(), e.pulled.end(), unit), e.pulled.end());
    if (reserve) e.spared.push_back(unit);
    commit(inc, unit);
    return true;
}

/// A commander weighs up who is there against whom they expect, and sends for teams of different kinds.
void Simulation::engagementPlanned(Engagement& e) {
    Rng& r = w.campaign.rng;
    int foes = 0;
    for (const Combatant& f : e.battle.fighters) foes += f.side != 0 && f.able();
    const double level = at(w.campaign.missions, e.mission).level;
    const auto send = [&](TeamKind kind, int count, bool reserve = false) {
        int people = 0;
        for (int n = 0; n < count && sizeOf(e.units) < kMostTeams * 2; ++n) {
            const Id u = nearestTeam(kind, e.sx, e.sy);
            if (u == kNone) break;
            const int crew = sizeOf(at(w.units, u).crew);
            if (!sendTeam(e, u, reserve)) break;
            people += crew;
        }
        return people;
    };
    int people = 0;
    for (Id u : at(w.incidents, e.incident).units) people += teamKind(at(w.units, u)) == TeamKind::Patrol;
    const int seen = std::max(3, foes + r.between(-2, 2)); // nobody knows exactly
    const double enough = seen * r.range(0.95, 1.6);
    const int teams = std::clamp(static_cast<int>(std::ceil(seen / 4.5)), 1, 6);
    people += send(TeamKind::Response, teams);
    send(TeamKind::Medical, 1 + (seen > 16));
    if (level > 0.15 || seen > 7) people += send(TeamKind::Rescue, 1);
    if (e.building != kNone || r.chance(0.5)) people += send(TeamKind::Technical, 1);
    if (r.chance(0.6)) send(TeamKind::Negotiation, 1);
    while (people < enough && sizeOf(e.units) < kMostTeams + seen / 3)
        if (const int more = send(TeamKind::Patrol, 1); more > 0)
            people += more;
        else
            break;
    if (seen > 9) send(TeamKind::Response, 1, true);
}

// --- How it begins -------------------------------------------------------------------------------------------------------------

/// People of a group, with those whom it finds in the city when it has too few of its own.
std::vector<Id> Simulation::factionPeople(Id network, int count) {
    CrimeNetwork& g = at(w.regional.networks, network);
    std::vector<Id> who;
    for (Id c : g.members)
        if (sizeOf(who) < count && idle(at(w.civilians, c)) && !inContact(c)) who.push_back(c);
    if (sizeOf(who) >= count) return who;
    std::vector<std::pair<double, Id>> all;
    for (const Civilian& c : w.civilians)
        if (idle(c) && !inContact(c.id) && soul(c.id).network == kNone) all.push_back({-nerveOf(c.id), c.id});
    std::sort(all.begin(), all.end());
    const int pool = std::min(sizeOf(all), 4 * count + 30);
    for (int n = 0; n < pool && sizeOf(who) < count; ++n) {
        std::swap(all[static_cast<size_t>(n)], all[static_cast<size_t>(w.campaign.rng.between(n, pool - 1))]);
        const Id c = all[static_cast<size_t>(n)].second;
        soul(c).network = network;
        g.members.push_back(c), ++g.joined;
        who.push_back(c);
    }
    return who;
}

/// Puts the people of a group on a side of the fight, in squads, each where they find shelter.
void Simulation::factionStands(Engagement& e, int side, const std::vector<Id>& who, Id network, Point2 middle,
                               combat::Spot threat) {
    Rng& r = w.campaign.rng;
    Battle& b = e.battle;
    const double set = w.campaign.setting(CampaignSetting::Arms), level = at(w.campaign.missions, e.mission).level;
    const double arms = set >= 0 ? set : clamp01(0.25 + 0.55 * level + 0.03 * at(w.regional.networks, network).arms);
    BattleGround ground(*this, middle.x, middle.y, 60, &e.shelters);
    std::vector<combat::Spot> places;
    combat::Spot here;
    here.x = middle.x, here.y = middle.y, here.building = e.building;
    if (e.building == kNone) ground.shelters(here, threat, 30, places);
    std::vector<combat::Spot> used;
    const auto taken = [&](const combat::Spot& p) {
        for (const Combatant& f : b.fighters)
            if (std::hypot(f.at.x - p.x, f.at.y - p.y) < 1.2 && f.at.floor == p.floor) return true;
        return false;
    };
    const Interior* plan = e.building == kNone ? nullptr : &interior(e.building);
    std::vector<int> rooms;
    if (plan)
        for (size_t i = 0; i < plan->rooms.size(); ++i)
            if (const Room& k = plan->rooms[i]; k.kind != RoomKind::Hall && k.kind != RoomKind::Stairs && k.floor < 2)
                rooms.push_back(static_cast<int>(i));
    const Id node = w.edges.empty() ? 0 : at(w.edges, e.edge).from;
    const bool behind = e.building == kNone && sizeOf(b.sides) == 2 && sizeOf(who) >= 2 * kSquadSize;
    int squad = -1;
    for (int n = 0; n < sizeOf(who); ++n) {
        const Id c = who[static_cast<size_t>(n)];
        if (n % kSquadSize == 0) {
            combat::Squad q;
            q.side = side, q.name = factionName(network) + ", group " + std::to_string(n / kSquadSize + 1), q.kind = "group";
            b.squads.push_back(q);
            squad = sizeOf(b.squads) - 1;
        }
        combat::Spot p = here;
        bool found = false;
        if (plan && !rooms.empty()) {
            const Room& k = plan->rooms[static_cast<size_t>(at(rooms, (n / 2 * 7 + squad) % sizeOf(rooms)))];
            for (int t = 0; t < 12 && !found; ++t) {
                const double q = r.range(k.q0 + 0.5, k.q1 - 0.5), along = r.range(k.p0 + 0.5, k.p1 - 0.5);
                plan->toWorld(along, q, p.x, p.y);
                p.floor = k.floor, found = !taken(p);
            }
        }
        for (const combat::Spot& s : places)
            if (!found && !taken(s)) p = s, found = true;
        for (int t = 0; t < 40 && !found; ++t) {
            p.x = middle.x + r.range(-11, 11), p.y = middle.y + r.range(-11, 11);
            found = ground.free(p) && !taken(p) && (e.building != kNone || inSight(p.x, p.y, middle.x, middle.y));
        }
        p.h = std::atan2(threat.y - p.y, threat.x - p.x);
        if (n % kSquadSize == 0) b.squads.back().start = p;
        if (behind && n >= sizeOf(who) - kSquadSize) { // others of them are not far away and come when it gets serious
            const Edge& s = at(w.edges, e.edge);
            const double l = std::hypot(middle.x - threat.x, middle.y - threat.y);
            Point2 back{middle.x + 45 * (middle.x - threat.x) / l, middle.y + 45 * (middle.y - threat.y) / l};
            const double dy = r.range(-3, 3), dx = r.range(-3, 3);
            back = freeGround(back.x + dx, back.y + dy);
            if (s.length > 0 && ground.free({back.x, back.y})) p.x = back.x, p.y = back.y;
            if (!b.squads.back().reserve) b.squads.back().start = p, b.squads.back().reserve = true;
        }
        stepOut(at(w.civilians, c), {PlaceKind::Point, node, p.x, p.y, p.h});
        soul(c).errand = Errand::Fight, soul(c).task = kNone;
        const double kind = r.uniform();
        const char* as = n % kSquadSize == 0        ? (arms > 0.3 ? "ringleader" : "fighter")
                         : kind < 0.18 * arms       ? "gunner"
                         : kind < 0.18 + 0.5 * arms ? "raider"
                                                    : "fighter";
        combat::join(b, roles(), residentNo(c), squad, role(as), p, clamp01(0.35 + 0.6 * nerveOf(c)), r.range(0.3, 0.6));
        firearm(residentNo(c), kNone);
    }
}

/// Out in the country there are no cars and no corners of houses. What lies about there gives shelter instead, made up for each
/// fight from the numbers of the campaign: thick where the group waits, thinner on the way there.
void Simulation::openGround(Engagement& e) {
    Rng& r = w.campaign.rng;
    const double way = std::atan2(e.y - e.sy, e.x - e.sx), length = std::hypot(e.x - e.sx, e.y - e.sy);
    const double road = at(w.edges, e.edge).length;
    const auto onRoad = [&](double x, double y) {
        for (double l = 0; l < road; l += 4)
            if (const RoadSpot p = streetSpot(e.edge, l, 0, false); std::hypot(p.x - x, p.y - y) < 7.5) return true;
        return false;
    };
    for (int n = 0; n < 400 && sizeOf(e.shelters) < 46; ++n) {
        const double along = r.range(6, length + 45), side = r.range(-34, 34);
        Shelter k;
        k.kind = r.index(3), k.half = k.kind == 0 ? r.range(0.8, 1.4) : r.range(1.6, 2.8);
        k.x = e.sx + along * std::cos(way) - side * std::sin(way), k.y = e.sy + along * std::sin(way) + side * std::cos(way);
        k.h = way + 1.5708 + r.range(-0.5, 0.5);
        const auto near = [&](const Shelter& o) { return std::hypot(o.x - k.x, o.y - k.y) < o.half + k.half + 2.5; };
        if (!outside(k.x, k.y) || onRoad(k.x, k.y) || std::any_of(e.shelters.begin(), e.shelters.end(), near)) continue;
        e.shelters.push_back(k);
    }
}

/// A group in a street or a building, or two of them against each other.
bool Simulation::missionBattle(Mission& m) {
    Campaign& k = w.campaign;
    Rng& r = k.rng;
    if (w.regional.networks.empty()) return false;
    const bool inside = m.kind == MissionKind::Raid, three = m.kind == MissionKind::ThreeSided;
    const int ground = static_cast<int>(k.setting(CampaignSetting::Ground));
    const Id last = k.missions.empty() ? kNone : k.missions.back().district;
    Engagement e;
    e.id = sizeOf(k.engagements), e.mission = m.id, e.since = w.now;
    if (inside) {
        std::vector<Id> all;
        for (const bool anywhere : {false, true}) {
            for (const Building& b : w.buildings) {
                const bool fits = fitsGround(b, ground);
                if (!fits || (!anywhere && b.district == last) || b.width * b.depth < 90 || streetInFront(b) == kNone) continue;
                if (at(w.edges, streetInFront(b)).closures == 0) all.push_back(b.id);
            }
            if (!all.empty()) break;
        }
        for (int n = 0; n < 20 && !all.empty() && e.building == kNone; ++n) {
            const Id b = at(all, r.index(sizeOf(all)));
            const Interior& plan = interior(b);
            int rooms = 0;
            for (const Room& x : plan.rooms) rooms += x.kind != RoomKind::Hall && x.kind != RoomKind::Stairs && x.floor < 2;
            if (rooms >= 4) e.building = b;
        }
        if (e.building == kNone) return false;
        const Building& b = at(w.buildings, e.building);
        e.edge = streetInFront(b), e.district = b.district;
        const Place door = doorstep(b.id);
        e.x = b.x, e.y = b.y, e.sx = door.x, e.sy = door.y;
    } else {
        const bool open = ground == static_cast<int>(Ground::Open) || (ground < 0 && !three && r.chance(0.25));
        const int kind = open ? -1 : ground;
        e.edge = missionStreet(kStandOff + 6, open, kind);
        if (e.edge == kNone && (open || kind >= 0)) e.edge = missionStreet(kStandOff + 6);
        if (e.edge == kNone) return false;
        const Edge& s = at(w.edges, e.edge);
        e.district = s.district;
        // The crews gather at the end that is nearer to those who will come.
        const Id first = nearestTeam(TeamKind::Response, at(w.nodes, s.from).x, at(w.nodes, s.from).y);
        double x = 0, y = 0, h;
        if (first != kNone) vehiclePosition(at(w.vehicles, at(w.units, first).vehicle), x, y, h);
        const bool from = std::hypot(at(w.nodes, s.from).x - x, at(w.nodes, s.from).y - y) <
                          std::hypot(at(w.nodes, s.to).x - x, at(w.nodes, s.to).y - y);
        const RoadSpot far = streetSpot(e.edge, s.length / 2 + (from ? 0.5 : -0.5) * kStandOff, 1.2, true);
        const RoadSpot near = streetSpot(e.edge, s.length / 2 - (from ? 0.5 : -0.5) * kStandOff, 1.2, true);
        e.x = far.x, e.y = far.y, e.sx = near.x, e.sy = near.y;
        std::set<Id> houses;
        ways().around(e.x, e.y, 55, houses);
        if (open || houses.size() < 2) openGround(e);
    }
    // Who.
    const int faction = static_cast<int>(k.setting(CampaignSetting::Faction));
    e.network = faction >= 0 ? faction % sizeOf(w.regional.networks) : r.index(sizeOf(w.regional.networks));
    const double size = k.setting(CampaignSetting::Size);
    const int count =
        std::clamp(static_cast<int>(std::lround((5 + 9 * m.level + r.range(-1, 2)) * size * (inside ? 0.8 : 1))), 3, 70);
    Battle& b = e.battle;
    const double heat = k.setting(CampaignSetting::Intensity);
    b.tuning.accuracy = 0.42 + 0.2 * heat, b.tuning.aggression = 0.25 + 0.6 * heat, b.tuning.endurance = 1.2 + 1.2 * heat;
    // Darkness and foul weather make it harder to hit anything.
    const SimTime hour = w.now % kDay / kHour;
    if (hour >= 21 || hour < 6) b.tuning.accuracy *= 0.85;
    if (w.weather == Weather::Storm || w.weather == Weather::Snow) b.tuning.accuracy *= 0.85;
    b.tuning.longest = static_cast<SimTime>((5 + 5 * heat) * kMinute);
    b.sides.resize(three ? 3 : 2);
    b.sides[0].name = "The services", b.sides[0].objective = combat::Objective::Take, b.sides[0].resolve = r.range(0.4, 0.8);
    b.sides[0].surrenders = false, b.sides[0].hostile = three ? 6 : 2;
    b.awaited = 1;
    combat::Spot goal, gather;
    goal.x = e.x, goal.y = e.y, goal.building = e.building;
    gather.x = e.sx, gather.y = e.sy;
    b.sides[0].place = goal;
    std::vector<Id> first = factionPeople(e.network, count), second;
    if (three) {
        do e.rival = r.index(sizeOf(w.regional.networks));
        while (e.rival == e.network && sizeOf(w.regional.networks) > 1);
        if (e.rival == e.network) return false;
        second = factionPeople(e.rival, count);
        if (second.size() < 3) return false;
    }
    if (first.size() < 3) return false;
    k.missions.push_back(m); // the level is asked for below
    for (int side = 1; side < sizeOf(b.sides); ++side) {
        combat::Side& s = at(b.sides, side);
        const Id net = side == 1 ? e.network : e.rival;
        s.name = factionName(net), s.objective = combat::Objective::Hold, s.place = goal;
        s.resolve = clamp01(r.range(0.25, 0.75) + 0.2 * (at(w.regional.networks, net).morale - 0.5));
        s.hostile = side == 1 ? (three ? 5 : 1) : 3;
        if (three) s.objective = side == 1 ? combat::Objective::Take : combat::Objective::Hold;
    }
    const auto edge = [&](double along) {
        const RoadSpot p = streetSpot(e.edge, std::clamp(along, 4.0, at(w.edges, e.edge).length - 4), 1.2, true);
        combat::Spot q;
        q.x = p.x, q.y = p.y;
        return q;
    };
    if (three) { // they face each other along the street, and the crews come from one end
        const double l = at(w.edges, e.edge).length;
        const combat::Spot one = edge(l / 2 - 18), two = edge(l / 2 + 18);
        const bool near = std::hypot(one.x - e.sx, one.y - e.sy) < std::hypot(two.x - e.sx, two.y - e.sy);
        const combat::Spot& close = near ? one : two;
        const combat::Spot& away = near ? two : one;
        factionStands(e, 1, first, e.network, {close.x, close.y}, away);
        factionStands(e, 2, second, e.rival, {away.x, away.y}, close);
        e.fighting = true;
        e.x = (one.x + two.x) / 2, e.y = (one.y + two.y) / 2;
    } else {
        factionStands(e, 1, first, e.network, {e.x, e.y}, gather);
    }
    k.missions.pop_back();

    // What the crews are called to.
    Offence o;
    o.id = sizeOf(w.society.offences), o.kind = OffenceKind::Robbery, o.stage = OffenceStage::Done;
    o.offender = first[0], o.network = e.network, o.severity = 0.75 + 0.2 * m.level, o.district = e.district;
    o.place = {PlaceKind::Point, at(w.edges, e.edge).from, e.sx, e.sy, 0}, o.t = w.now;
    const Place where = o.place;
    std::vector<Id> services;
    for (const Agency& a : w.agencies)
        if (a.can[idx(Capability::Patrol)] && a.can[idx(Capability::Tactical)] && section("arrest_powers", "", &a))
            services.push_back(a.id);
    if (services.empty())
        for (const Agency& a : w.agencies)
            if (a.can[idx(Capability::Patrol)]) services.push_back(a.id);
    if (services.empty()) return false;
    call_ = {};
    call_.active = true, call_.place = where, call_.agency = at(services, r.index(sizeOf(services)));
    e.offence = o.id;
    e.incident = createIncident(typeIndex("armed_incident"), e.district, o.severity, kNone, e.edge, e.building);
    m.agency = call_.agency;
    call_ = {};
    at(w.incidents, e.incident).reportedType = at(w.incidents, e.incident).type;
    o.incident = e.incident;
    w.society.offences.push_back(std::move(o));
    ++w.society.stats.committed;

    m.engagement = e.id, m.incident = e.incident, m.offence = e.offence, m.building = e.building, m.district = e.district;
    m.x = e.x, m.y = e.y;
    const std::string street = at(w.edges, e.edge).name;
    std::string who = factionName(e.network);
    who[0] = 'T';
    m.task = inside  ? who + " have taken over a building in " + street + "; " + std::to_string(count) + " people or more."
             : three ? who + " and " + factionName(e.rival) + " shoot at each other in " + street + "."
                     : who + " hold " + street + " with weapons and let nobody through.";
    schedule(w.now + 1, EventType::BattleStep, e.id);
    k.engagements.push_back(std::move(e));
    return true;
}

// --- While it goes on
// -----------------------------------------------------------------------------------------------------------

/// Crews who have arrived take their place on the side of the services.
void Simulation::engagementJoined(Engagement& e) {
    Battle& b = e.battle;
    const std::vector<Id> there = at(w.incidents, e.incident).units;
    bool coming = false;
    for (Id id : there) {
        const Unit& u = at(w.units, id);
        const TeamKind kind = teamKind(u);
        if (kind == TeamKind::Count) continue;
        coming |= u.status == UnitStatus::Responding;
        if (u.status != UnitStatus::OnScene || engaged(id, false)) continue;
        if (std::any_of(b.squads.begin(), b.squads.end(), [&](const combat::Squad& q) { return q.host == id; })) continue;
        combat::Squad q;
        q.host = id, q.side = 0, q.kind = kTeamKindNames[idx(kind)];
        const std::string& service = at(w.agencies, u.agency).shortName;
        q.name = kind == TeamKind::Patrol     ? service + " " + at(w.vehicles, u.vehicle).callsign
                 : kind == TeamKind::Response ? service + " response team"
                                              : service + " " + kSpecialismLabels[specialistOf(u)];
        q.reserve = kind == TeamKind::Negotiation || std::count(e.spared.begin(), e.spared.end(), id);
        double x, y, h;
        vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
        q.start.x = x, q.start.y = y, q.start.h = h;
        b.squads.push_back(q);
        const int squad = sizeOf(b.squads) - 1;
        est::Establishment est(*this);
        auto& beats = w.society.beats;
        int n = 0;
        for (Id p : u.crew) {
            Person& who = at(w.people, p);
            if (who.status != PersonStatus::Active || inCare(p)) continue;
            beats.erase(std::remove_if(beats.begin(), beats.end(), [&](const Beat& k) { return k.person == p; }), beats.end());
            combat::Spot s;
            bodyPosition(who.body, s.x, s.y, s.h);
            const Point2 out = freeGround(s.x, s.y);
            s.x = out.x, s.y = out.y;
            if (!n) b.squads.back().start.x = s.x, b.squads.back().start.y = s.y;
            who.body.at = {PlaceKind::Point, at(w.edges, e.edge).from, s.x, s.y, s.h};
            const Id item = est.meansOf(p, true, true);
            const est::State& stock = w.establishment;
            const est::Category arm = item == kNone || !est.firearm(item)
                                          ? est::Category::Sidearm
                                          : at(stock.models, at(stock.items, item).model).category;
            const char* as = kind == TeamKind::Medical     ? "medic"
                             : kind == TeamKind::Rescue    ? (n ? "medic" : "shield")
                             : kind == TeamKind::Technical ? "technician"
                             : kind != TeamKind::Response  ? "patrol"
                             : n == 0                      ? "leader"
                             : n == 1                      ? "shield"
                             : n == 2                      ? "marksman"
                             : n == 3                      ? "breacher"
                                                           : "assault";
            const double nerve = minds() ? 0.4 + 0.4 * observerOf(p).judgement : 0.6;
            const int me = combat::join(b, roles(), officerNo(p), squad, role(as), s, nerve, who.skill);
            Combatant& f = at(b.fighters, me);
            f.armour = std::max(0.15, est.protectionOf(p));
            if (kind == TeamKind::Patrol || kind == TeamKind::Negotiation) f.weapon = weaponOf(arm);
            f.loaded = combat::kWeapons[idx(f.weapon)].load;
            firearm(officerNo(p), item == kNone || !est.firearm(item) ? kNone : item);
            ++n;
        }
    }
    b.awaited = coming || e.stage < EngagementStage::Fight ? 1 : 0;
    for (combat::Squad& q : b.squads) // the player may have changed their mind about somebody
        if (q.side == 0 && q.kind != "negotiation" && q.reserve && !std::count(e.spared.begin(), e.spared.end(), q.host))
            q.reserve = false;
}

/// What happened in the last second, for the records and for those who watch.
void Simulation::engagementEvents(Engagement& e, const std::vector<combat::Event>& events) {
    Battle& b = e.battle;
    const Id key = battleKey(e.id), incident = e.incident;
    est::Establishment est(*this);
    std::vector<int> left(b.fighters.size());
    for (const auto& v : events)
        if (v.kind == combat::EventKind::Shot) ++left[static_cast<size_t>(v.who)];
    std::vector<char> shown(b.fighters.size());
    const auto place = [&](int i) { return at(b.fighters, i).at; };
    const auto tell = [&](MomentKind kind, int who, int target, bool effect = false, std::string tool = {}) {
        Moment m;
        m.t = w.now, m.contact = key, m.kind = kind, m.who = at(b.fighters, who).key;
        const int to = target < 0 ? who : target;
        m.target = at(b.fighters, to).key, m.effect = effect, m.tool = std::move(tool);
        m.x = place(who).x, m.y = place(who).y, m.tx = place(to).x, m.ty = place(to).y;
        keepMoment(std::move(m));
    };
    const auto toolOf = [&](const Combatant& f) -> std::string {
        if (const Firearm* g = firearmOf(f.key); g && g->item != kNone) return est.toolOf(g->item);
        static constexpr const char* names[] = {"none",    "service_pistol", "tactical_carbine", "precision_rifle",
                                                "shotgun", "patrol_rifle"};
        return names[idx(f.weapon)];
    };
    for (const auto& v : events) {
        using combat::EventKind;
        if (v.kind == EventKind::Over) continue;
        if (v.kind == EventKind::Order) {
            const combat::Squad& q = at(b.squads, v.who);
            if (q.leader >= 0 && at(b.fighters, q.leader).able())
                tell(MomentKind::Order, q.leader, -1, false, combat::kOrderNames[idx(q.order)]);
            continue;
        }
        Mission* mission = e.mission != kNone ? &at(w.campaign.missions, e.mission) : nullptr;
        if (mission) {
            mission->sheltered += v.kind == EventKind::Drag, mission->dressed += v.kind == EventKind::Dressed;
            mission->regrouped += v.kind == EventKind::Join;
        }
        if (v.who < 0 || v.kind == EventKind::Join) continue; // that is about squads, not about somebody
        const Combatant f = at(b.fighters, v.who);
        switch (v.kind) {
        case EventKind::Shot: {
            const std::string tool = toolOf(f);
            Firearm& g = firearm(f.key, firearmOf(f.key) ? firearmOf(f.key)->item : kNone);
            g.drawn = true, g.loaded = f.loaded + left[static_cast<size_t>(v.who)]--;
            discharge(g, key, incident, at(b.fighters, v.target).key, v.hit, tool);
            if (shown[static_cast<size_t>(v.who)]++ && !v.hit) break; // one picture for a burst
            tell(isOfficer(f.key) ? MomentKind::Force : MomentKind::Attack, v.who, v.target, v.hit,
                 isOfficer(f.key) ? tool : "distant");
            break;
        }
        case EventKind::Draw:
            firearm(f.key, firearmOf(f.key) ? firearmOf(f.key)->item : kNone).drawn = true;
            tell(MomentKind::Draw, v.who, v.target);
            break;
        case EventKind::Reload:
            tell(MomentKind::Reload, v.who, f.target);
            break;
        case EventKind::Wounded:
            tell(MomentKind::Wounded, v.who, v.target, true);
            break;
        case EventKind::TakeCover:
            tell(MomentKind::Cover, v.who, -1);
            break;
        case EventKind::Drag:
        case EventKind::Aid:
            tell(MomentKind::Aid, v.who, v.target);
            break;
        case EventKind::Stabilised:
            for (Patient& p : w.society.patients)
                if (p.stage != CareStage::Over &&
                    at(b.fighters, v.target).key == (p.officer != kNone ? officerNo(p.officer) : residentNo(p.civilian)))
                    p.harm *= 0.8, ++w.society.stats.tended;
            break;
        case EventKind::FallBack:
        case EventKind::Left:
            tell(MomentKind::Flee, v.who, -1);
            break;
        case EventKind::Surrender:
            tell(MomentKind::PutDown, v.who, -1);
            tell(MomentKind::GiveUp, v.who, v.target < 0 ? -1 : v.target);
            firearm(f.key, kNone).drawn = false;
            break;
        case EventKind::Fell: {
            tell(MomentKind::Fall, v.who, v.target, true);
            const double harm = std::min(0.95, 0.35 + 0.55 * (v.harm - 0.6) + w.campaign.rng.range(0, 0.25));
            const Id id = idOf(f.key);
            if (isOfficer(f.key)) {
                est.injured(id, harm, at(w.incidents, incident), true);
                officerDown(id, harm, incident);
            } else {
                const Id net = soul(id).network;
                newPatient(id, harm, incident);
                if (net != kNone) ++at(w.regional.networks, net).hurt;
            }
            if (Firearm& g = firearm(f.key, firearmOf(f.key) ? firearmOf(f.key)->item : kNone); g.drawn) g.drawn = false;
            Combatant& down = at(b.fighters, v.who);
            const Place& lies = isOfficer(f.key) ? at(w.people, id).body.at : at(w.civilians, id).body.at;
            if (lies.kind == PlaceKind::Point) down.at.x = lies.x, down.at.y = lies.y;
            break;
        }
        default:
            break;
        }
    }
}

void Simulation::battleStep(Id id) {
    Campaign& k = w.campaign;
    if (id < 0 || id >= sizeOf(k.engagements)) return;
    Engagement& e = at(k.engagements, id);
    if (e.stage == EngagementStage::Over) return;
    const Incident& inc = at(w.incidents, e.incident);
    Battle& b = e.battle;
    const auto again = [&](SimTime later) { schedule(w.now + later, EventType::BattleStep, id); };
    const auto turn = [&](EngagementStage to) { e.stage = to, e.since = w.now; };

    if (e.stage == EngagementStage::Planning && w.now > inc.reported && inc.lead != kNone) {
        const bool player = k.setting(CampaignSetting::Control) > 0 && !e.delegated;
        if (!player || w.now - e.since > kPlanLapses) engagementPlanned(e), turn(EngagementStage::Staging);
    }
    if (e.stage == EngagementStage::Staging) {
        int there = 0, special = 0, coming = 0;
        for (Id u : inc.units) {
            const TeamKind kind = teamKind(at(w.units, u));
            if (kind == TeamKind::Count) continue;
            const UnitStatus s = at(w.units, u).status;
            there += s == UnitStatus::OnScene, coming += s == UnitStatus::Responding;
            special += s == UnitStatus::OnScene && kind != TeamKind::Patrol;
        }
        if (there && !e.arrived) e.arrived = w.now;
        const SimTime waited = e.arrived ? w.now - e.arrived : 0;
        if (there && ((!coming && waited > 4) || (special && there > 2 && waited > kGathers) || waited > kGathersLongest)) {
            turn(EngagementStage::Fight), e.fighting = true;
            engagementJoined(e);
            int talks = 0, leader = -1, first = -1;
            for (int i = 0; i < sizeOf(b.fighters); ++i) {
                const Combatant& f = b.fighters[static_cast<size_t>(i)];
                if (f.side) {
                    if (first < 0 && f.able()) first = i;
                    continue;
                }
                if (leader < 0) leader = i;
                talks += at(b.squads, f.squad).kind == "negotiation";
            }
            if (leader >= 0 && first >= 0) { // they are told to come out; now and then somebody does, or all of them
                std::vector<combat::Event> all;
                Moment m;
                m.t = w.now, m.contact = battleKey(e.id), m.kind = MomentKind::Call, m.who = at(b.fighters, leader).key;
                m.target = at(b.fighters, first).key;
                m.x = at(b.fighters, leader).at.x, m.y = at(b.fighters, leader).at.y;
                m.tx = at(b.fighters, first).at.x, m.ty = at(b.fighters, first).at.y;
                keepMoment(std::move(m));
                const bool everybody = !b.first && k.rng.chance(0.03 + 0.04 * (talks > 0));
                for (int i = 0; i < sizeOf(b.fighters); ++i) {
                    Combatant& f = b.fighters[static_cast<size_t>(i)];
                    if (!f.side || !f.able() || !(everybody || k.rng.chance(0.03 + 0.05 * (talks > 0)))) continue;
                    f.activity = combat::Activity::Surrendered, f.posture = combat::Posture::Kneeling, f.since = w.now,
                    f.drawn = false;
                    all.push_back({combat::EventKind::Surrender, i, leader});
                }
                engagementEvents(e, all);
            }
        }
    }
    if (e.fighting) {
        if (!e.closed && inc.arrived) closeEdge(e.edge), e.closed = true; // nobody drives through it any more
        if (e.stage == EngagementStage::Fight && w.now % 3 == 0) engagementJoined(e);
        for (Id u : e.pulled)
            for (combat::Squad& q : b.squads)
                if (q.host == u && q.order != combat::Order::Withdraw)
                    for (Combatant& f : b.fighters)
                        if (&at(b.squads, f.squad) == &q && f.able() && f.activity != combat::Activity::FallingBack)
                            f.activity = combat::Activity::FallingBack, f.goal = q.start, f.since = w.now,
                            f.target = f.patient = -1, f.duty = combat::Duty::Fight;
        std::vector<combat::Event> events;
        for (Combatant& f : b.fighters) { // somebody may have been hurt by a stray round, or taken away
            const Id who = idOf(f.key);
            const bool lost = isOfficer(f.key) ? at(w.people, who).status != PersonStatus::Active || inCare(who)
                                               : !atLarge(at(w.civilians, who));
            if (lost && f.able())
                f.activity = combat::Activity::Down, f.posture = combat::Posture::Lying, f.since = w.now, f.wound = 0.7;
        }
        const auto body = [&](const Combatant& f) -> Place& {
            return isOfficer(f.key) ? at(w.people, idOf(f.key)).body.at : at(w.civilians, idOf(f.key)).body.at;
        };
        for (const Patient& p : w.society.patients) { // whom an ambulance crew is busy with is not pulled away from them
            if (p.stage == CareStage::Waiting || p.stage == CareStage::Over || p.t < b.began) continue;
            const int64_t who = p.officer != kNone ? officerNo(p.officer) : residentNo(p.civilian);
            for (Combatant& f : b.fighters)
                if (f.key == who) f.pulled = true;
        }
        BattleGround ground(*this, e.x, e.y, kGroundReach, &e.shelters);
        combat::step(b, roles(), ground, k.rng, w.now, events);
        for (const Combatant& f : b.fighters) // somebody is pulled out of the line of fire
            if (f.activity == combat::Activity::Dragging && f.patient >= 0) {
                const Combatant& hurt = at(b.fighters, f.patient);
                if (Place& p = body(hurt); p.kind == PlaceKind::Point) p.x = hurt.at.x, p.y = hurt.at.y, p.heading = hurt.at.h;
            }
        for (const Combatant& f : b.fighters) {
            if (!f.able() && f.activity != combat::Activity::Surrendered) continue;
            Place& p = body(f);
            if (p.kind == PlaceKind::Point) p.x = f.at.x, p.y = f.at.y, p.heading = f.at.h;
        }
        engagementEvents(e, events);
        for (const auto& v : events) // those who got away
            if (v.kind == combat::EventKind::Left && !isOfficer(at(b.fighters, v.who).key)) {
                const Id who = idOf(at(b.fighters, v.who).key);
                const Combatant& f = at(b.fighters, v.who);
                Place& p = at(w.civilians, who).body.at;
                if (f.at.building != kNone && p.kind == PlaceKind::Point) {
                    const Place out = doorstep(f.at.building, 2);
                    p.x = out.x, p.y = out.y;
                }
                goHome(who);
            }
        if (b.over()) {
            if (e.stage == EngagementStage::Fight) {
                engagementDecided(e);
            } else { // the groups have finished with each other before anybody came
                b.ended = 0, b.awaited = 1;
            }
        }
    }
    if (e.stage == EngagementStage::Secured) return engagementSecured(e);
    again(e.fighting ? 1 : 2);
}

/// The shooting is over: what it did to people, groups and services.
void Simulation::engagementDecided(Engagement& e) {
    Campaign& k = w.campaign;
    Battle& b = e.battle;
    e.fighting = false, e.stage = EngagementStage::Secured, e.since = w.now;
    if (e.closed) openEdge(e.edge), e.closed = false;
    est::Establishment est(*this);
    const bool won = b.winner == 0;
    int best = -1, foes = 0, lost = 0;
    double rounds = 0;
    for (int i = 0; i < sizeOf(b.fighters); ++i) {
        Combatant& f = b.fighters[static_cast<size_t>(i)];
        const Id id = idOf(f.key);
        Firearm& g = firearm(f.key, firearmOf(f.key) ? firearmOf(f.key)->item : kNone);
        g.drawn = false;
        if (isOfficer(f.key)) {
            rounds += f.shots;
            g.loaded = 8, g.spare = 16; // replaced from the stores; the campaign pays
            if (g.item != kNone && f.shots) {
                est::Item& x = at(w.establishment.items, g.item);
                x.condition = std::max(0.05, x.condition - 0.0006 * f.shots);
            }
            if (f.able() && f.wound > kGoesDown) est.injured(id, 0.5 * f.wound, at(w.incidents, e.incident), true);
            if (f.downed && (best < 0 || f.downed > at(b.fighters, best).downed)) best = i;
            if (Place& p = at(w.people, id).body.at; f.at.building != kNone && f.able() && p.kind == PlaceKind::Point)
                walkOut(id, f.at.building, f.at.floor, 2 * (i % 6));
            continue;
        }
        ++foes, lost += !f.able() && f.activity != combat::Activity::Gone;
        g.loaded = std::min(g.loaded, 5);
        Civilian& c = at(w.civilians, id);
        if (f.wound > 0.1 && f.activity != combat::Activity::Down) c.body.health = std::max(0.2, c.body.health - 0.4 * f.wound);
        if (!f.able()) continue;
        if (Place& p = c.body.at; f.at.building != kNone && p.kind == PlaceKind::Point) p = doorstep(f.at.building, 2);
        goHome(id);
    }
    int fell = 0, gaveUp = 0, away = 0, ours = 0, hurt = 0;
    for (const Combatant& f : b.fighters) {
        const bool down = f.activity == combat::Activity::Down;
        if (f.side == 0)
            ++ours, hurt += down;
        else
            fell += down, gaveUp += f.activity == combat::Activity::Surrendered, away += f.activity == combat::Activity::Gone;
    }
    if (won)
        b.outcome = 2 * gaveUp >= foes    ? "most of them give up"
                    : 2 * fell >= foes    ? "the group is overcome"
                    : 2 * away >= foes    ? "most of them get away"
                    : e.building != kNone ? "the building is cleared"
                                          : "the street is cleared and the group scattered";
    else
        b.outcome = b.winner > 0 ? "the crews have to pull back" : "both sides break off";
    if (won && 3 * hurt >= ours) b.outcome += ", at a high price";
    const double cost = rounds * kRoundCost;
    e.cost += cost, k.spent += cost, k.funds -= cost;
    for (const Id net : {e.network, e.rival}) {
        if (net == kNone) continue;
        CrimeNetwork& g = at(w.regional.networks, net);
        ++g.clashes, g.fatigue = clamp01(g.fatigue + 0.3);
        g.morale = clamp01(g.morale + (won ? -0.12 : 0.1)), g.influence = clamp01(g.influence + (won ? -0.08 : 0.08));
        g.arms = std::max(0, g.arms - lost / 3);
    }
    k.funds += won ? 26000 + 900 * foes : 12000; // what the services are given for the next one
    double& trust = at(w.districts, e.district).confidence;
    trust = sway(trust, won ? 0.02 : -0.03);
    if (best >= 0) { // whoever used the most force answers for it, as after any other encounter
        Id struck = kNone;
        for (const Combatant& f : b.fighters)
            if (!isOfficer(f.key) && f.activity == combat::Activity::Down) struck = idOf(f.key);
        Inquiry q;
        q.officer = idOf(at(b.fighters, best).key), q.civilian = struck, q.incident = e.incident, q.harm = 0.6;
        if (struck != kNone) openInquiry(q, nullptr);
    }
    for (Id u : std::vector<Id>(at(w.incidents, e.incident).units))
        if (const Unit& x = at(w.units, u); x.status == UnitStatus::OnScene && teamKind(x) != TeamKind::Count) takeUpWork(u);
    schedule(w.now + 2, EventType::BattleStep, e.id);
}

/// Those who gave up are arrested one after the other, and ambulances may come closer.
void Simulation::engagementSecured(Engagement& e) {
    Society& s = w.society;
    const bool late = w.now - e.since > kArrests, won = e.battle.winner == 0;
    int open = 0;
    for (const Combatant& f : e.battle.fighters) {
        if (f.activity != combat::Activity::Surrendered || std::count(e.held.begin(), e.held.end(), f.key)) continue;
        const Id who = idOf(f.key);
        if (!won) { // nobody is there to take them along
            e.held.push_back(f.key), goHome(who);
            continue;
        }
        if (at(w.civilians, who).state ==
            CivilianState::AwaitingCare) { // wounded as well: the ambulance takes them, not the police
            e.held.push_back(f.key);
            continue;
        }
        Id unit = kNone;
        double least = 1e18;
        for (Id u : at(w.incidents, e.incident).units) {
            const Unit& x = at(w.units, u);
            const TeamKind kind = teamKind(x);
            if (x.status != UnitStatus::OnScene || (kind != TeamKind::Patrol && kind != TeamKind::Response) || engaged(u))
                continue;
            if (at(w.people, x.crew[0]).status != PersonStatus::Active || inCare(x.crew[0])) continue;
            const Place& p = at(w.people, x.crew[0]).body.at;
            const double d = std::hypot(p.x - f.at.x, p.y - f.at.y) + (kind == TeamKind::Patrol ? 0 : 60);
            if (d < least) least = d, unit = u;
        }
        if (unit != kNone && w.now - e.since > 6) {
            const Place there = at(w.civilians, who).body.at;
            if (const Id c = startContact(unit, who, Purpose::Arrest, e.incident, e.offence); c != kNone) {
                PoliceContact& q = at(s.contacts, c);
                q.carries = Carries::Nothing, q.distant = false, q.nerve = 0, q.stance = Stance::Yielding;
                if (f.at.building != kNone) {
                    at(w.civilians, who).body.at = there;
                    q.building = f.at.building, q.floor = f.at.floor;
                    beatsEnd(at(w.units, unit));
                }
                e.held.push_back(f.key), ++e.taken;
                continue;
            }
        }
        ++open;
        if (!late) continue;
        for (const Agency& a : w.agencies) // others come for them
            if (a.id == at(w.incidents, e.incident).lead && !a.vehicles.empty())
                for (const Person& p : w.people)
                    if (p.agency == a.id && p.status == PersonStatus::Active) {
                        PoliceContact q;
                        q.civilian = who, q.officer = p.id, q.incident = e.incident, q.offence = e.offence;
                        soul(who).errand = Errand::None, soul(who).task = kNone;
                        takeIn(q, at(w.vehicles, a.vehicles[0]).home);
                        e.held.push_back(f.key), ++e.taken, --open;
                        break;
                    }
    }
    for (const Id a : std::vector<Id>(w.activeIncidents)) // ambulances that waited at a distance
        if (at(w.incidents, a).parent == e.incident)
            for (Id u : std::vector<Id>(at(w.incidents, a).units))
                if (at(w.units, u).status == UnitStatus::OnScene) crewLooks(u);
    if (!open && w.now - e.since > 40) {
        e.stage = EngagementStage::Over;
        for (double& left : at(w.incidents, e.incident).work) left = 0;
        return;
    }
    schedule(w.now + 4, EventType::BattleStep, e.id);
}

void Simulation::beatsEnd(const Unit& u) {
    auto& beats = w.society.beats;
    beats.erase(std::remove_if(beats.begin(), beats.end(), [&](const Beat& k) { return k.unit == u.id; }), beats.end());
}

// --- The player as commander
// ----------------------------------------------------------------------------------------------------

std::string Simulation::campaignCommand(const Command& c) {
    Campaign& k = w.campaign;
    if (!k.on) return "this city is not in Operations Mode";
    if (c.type == CommandType::OperationsSetting) {
        if (c.a < 0 || c.a >= static_cast<Id>(CampaignSetting::Count)) return "unknown setting";
        static constexpr double most[] = {
            1, 1, 6, 1, 1, idx(MissionKind::Count) - 1.0, idx(Ground::Count) - 1.0, 23, idx(Weather::Count) - 1.0, 99};
        const double least =
            c.a <= static_cast<Id>(CampaignSetting::Size) ? (c.a == static_cast<Id>(CampaignSetting::Size) ? 0.4 : 0) : -1;
        if (!(c.x >= least && c.x <= most[c.a])) return "that value is out of range";
        if (k.settings.empty()) k.settings.assign(std::begin(kSettingAuto), std::end(kSettingAuto));
        at(k.settings, c.a) = c.x;
        if (c.a == static_cast<Id>(CampaignSetting::Sky) && c.x >= 0) w.weather = static_cast<Weather>(static_cast<int>(c.x));
        return {};
    }
    Engagement* e = engagementNow();
    if (!e || e->stage >= EngagementStage::Secured) return "there is no operation that needs a commander now";
    if (at(w.incidents, e->incident).lead == kNone || w.now <= at(w.incidents, e->incident).reported)
        return "the call has not come in yet";
    if (c.type == CommandType::OperationsOrder) {
        if (c.a < 0 || c.a > 5) return "unknown order";
        if (c.a == 4) {
            e->delegated = true;
            e->battle.sides[0].will = combat::Will::Free;
        } else if (c.a == 5) {
            e->delegated = false;
        } else {
            e->battle.sides[0].will = static_cast<combat::Will>(c.a), e->battle.sides[0].thinks = 0;
        }
        return {};
    }
    if (c.type == CommandType::OperationsRequest) {
        if (c.a < 0 || c.a >= static_cast<Id>(TeamKind::Count)) return "unknown kind of team";
        const Id u = nearestTeam(static_cast<TeamKind>(c.a), e->sx, e->sy);
        if (u == kNone) return "no such team is free";
        if (k.funds < kTeamCost[c.a]) return "the operation cannot pay for more teams";
        if (!sendTeam(*e, u, c.b == 1)) return "that team cannot leave now";
    } else {
        if (c.a < 0 || c.a >= sizeOf(w.units)) return "unknown team";
        const bool sent = std::count(e->units.begin(), e->units.end(), c.a) && at(w.units, c.a).incident == e->incident;
        if (c.b == 0 || c.b == 1) {
            if (sent) return "that team has been sent already";
            if (!teamFree(at(w.units, c.a))) return "that team is not free";
            if (k.funds < kTeamCost[idx(teamKind(at(w.units, c.a)))]) return "the operation cannot pay for more teams";
            if (!sendTeam(*e, c.a, c.b == 1)) return "that team cannot leave now";
        } else if (c.b == 2) {
            if (at(w.units, c.a).incident != e->incident) return "that team is not part of the operation";
            const bool part = std::any_of(e->battle.squads.begin(), e->battle.squads.end(),
                                          [&](const combat::Squad& q) { return q.host == c.a; });
            if (part) {
                e->pulled.push_back(c.a);
            } else {
                auto& units = at(w.incidents, e->incident).units;
                units.erase(std::remove(units.begin(), units.end(), c.a), units.end());
                releaseUnit(c.a);
            }
            return {};
        } else if (c.b == 3) {
            const auto n = e->spared.size();
            e->spared.erase(std::remove(e->spared.begin(), e->spared.end(), c.a), e->spared.end());
            return n == e->spared.size() ? "that team is not in reserve" : "";
        } else {
            return "unknown order for a team";
        }
    }
    if (e->stage == EngagementStage::Planning) e->stage = EngagementStage::Staging, e->since = w.now;
    return {};
}

} // namespace metro
