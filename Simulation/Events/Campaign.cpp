// SPDX-License-Identifier: Apache-2.0
// Operations Mode: finds the next operation in the city as it is, arranges its beginning and measures what comes of it. A person
// with a weapon in a street, two groups who meet, or a warrant for somebody at home: from there on everybody decides as at any
// other time (Standoff.cpp, Factions.cpp, PlannedArrest.cpp, Specialists.cpp). Every operation is made up from the residents, the
// services and the streets of this city; none follows a real event.
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/Simulation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <vector>

namespace metro {

namespace {
constexpr SimTime kMissionLook = 5;              ///< seconds between two looks at an operation
constexpr SimTime kMissionAftermath = 150;       ///< seconds in which the end can be watched
constexpr SimTime kMissionLapses = 45 * kMinute; ///< after which an operation without an encounter is over
constexpr SimTime kLongestMission = 3 * kHour;
constexpr double kMissionGrowth = 12; ///< operations until they are as hard as they get
constexpr double kMissionSides = 14;
constexpr int kMissionStreets = 24;

std::string codeName(Rng& r, const std::vector<Mission>& before) {
    static constexpr const char* first[] = {"Amber",    "Quiet", "Copper", "Winter", "Hollow", "Silver", "Distant", "Broken",
                                            "Northern", "Paper", "Iron",   "Velvet", "Slate",  "Early",  "Crimson", "Grey"};
    static constexpr const char* second[] = {"Lantern", "Harbour", "Orchard", "Compass", "Ledger", "Heron",  "Bridge", "Chimney",
                                             "Anchor",  "Willow",  "Mirror",  "Kestrel", "Gate",   "Beacon", "Quarry", "Tram"};
    for (;;) {
        const int a = r.index(16), b = r.index(16);
        std::string name = std::string(first[a]) + " " + second[b];
        if (before.size() > 200 || std::none_of(before.begin(), before.end(), [&](const Mission& m) { return m.name == name; }))
            return name;
    }
}
bool contactGoesOn(ContactStage s) { return s != ContactStage::Over && s != ContactStage::Transport && s != ContactStage::Aid; }
} // namespace

/// How likely somebody is to stand up to the police.
double Simulation::nerveOf(Id civilian) const {
    const Character& p = at(w.society.people, civilian);
    return clamp01(0.3 + 0.35 * p.impulse + 0.3 * p.anger + 0.15 * (1 - at(w.civilians, civilian).trust) - 0.2 * p.conscience);
}

std::string Simulation::beginCampaign() {
    if (!w.law.enabled || !w.society.enabled) return "this city has no groups and no law, which operations need";
    if (w.campaign.on) return "this city is a campaign already";
    Campaign& k = w.campaign;
    k.on = true;
    k.rng.state = w.seed * 0x9E3779B97F4A7C15ull ^ 0x6F7065726174696Full;
    k.began = w.now;
    if (w.society.feuds.empty()) feudsDay(); // on the first day the groups do not know each other yet
    for (CrimeNetwork& n : w.regional.networks)
        n.arms = std::max(n.arms, k.rng.between(1, 4)); // what they have got hold of so far
    k.next = w.now + 5;
    schedule(k.next, EventType::MissionStep, kNone);
    return {};
}

/// Of a few streets the one that crews reach soonest: long enough, open, and in another district than the last operation.
Id Simulation::missionStreet(double room, bool country, int ground) {
    Rng& r = w.campaign.rng;
    const auto& past = w.campaign.missions;
    std::vector<Id> streets;
    for (const bool anywhere : {false, true}) {
        for (Id e = 0; e < sizeOf(w.edges); ++e) {
            const Edge& x = at(w.edges, e);
            if ((x.kind != RoadKind::Street && !(country && x.kind == RoadKind::Arterial)) || x.closures > 0 ||
                x.length < room + 30)
                continue;
            if (!country && ground < 0 && !anywhere && !past.empty() && past.back().district == x.district) continue;
            const RoadSpot a = streetSpot(e, x.length / 2 - room / 2, 1.2, true),
                           b = streetSpot(e, x.length / 2 + room / 2, 1.2, true);
            if (!inSight(a.x, a.y, b.x, b.y)) continue;
            if (ground >= 0 && !lined((a.x + b.x) / 2, (a.y + b.y) / 2, ground)) continue;
            std::set<Id> houses;
            if (country) buildingsAround((a.x + b.x) / 2, (a.y + b.y) / 2, 80, houses);
            if (houses.size() < 2) streets.push_back(e);
        }
        if (!streets.empty()) break;
    }
    Id best = kNone;
    double least = 1e18;
    for (int n = 0; n < kMissionStreets && !streets.empty(); ++n) {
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
        if (near < least) least = near, best = one;
    }
    return best;
}

/// Somebody whom people have seen with a weapon, who does not go away.
bool Simulation::missionArmed(Mission& m) {
    Society& s = w.society;
    Rng& r = w.campaign.rng;
    const Id edge = missionStreet(12);
    std::vector<std::pair<double, Id>> all;
    for (const Civilian& c : w.civilians)
        if (idle(c) && !inContact(c.id)) all.push_back({-nerveOf(c.id) - 0.1 * (soul(c.id).network != kNone), c.id});
    if (edge == kNone || all.size() < 40) return false;
    std::sort(all.begin(), all.end());
    const Id who = at(all, r.index(std::min(sizeOf(all), 60 - static_cast<int>(40 * m.level)))).second;
    const Edge& e = at(w.edges, edge);
    const RoadSpot p = streetSpot(edge, e.length / 2, 1.2, true);
    const Place spot{PlaceKind::Point, e.from, p.x, p.y, p.heading};
    stepOut(at(w.civilians, who), spot);
    soul(who).errand = Errand::Flee, soul(who).task = kNone;
    Offence o;
    o.id = sizeOf(s.offences);
    o.kind = OffenceKind::Robbery, o.stage = OffenceStage::Done;
    o.offender = who, o.network = soul(who).network;
    o.severity = r.range(0.65, 0.75) + 0.2 * m.level;
    o.district = e.district, o.place = spot, o.t = w.now;
    sightings(o);
    if (o.witnesses.empty()) // somebody at a window; without a caller nobody would come
        for (const Civilian& c : w.civilians)
            if (c.id != who && c.inside != kNone &&
                std::hypot(at(w.buildings, c.inside).x - p.x, at(w.buildings, c.inside).y - p.y) < 120) {
                o.witnesses.push_back({c.id, 0.7, false});
                break;
            }
    for (auto& k : o.witnesses) k.heard = true, k.certainty = std::max(k.certainty, 0.7);
    m.offence = o.id, m.suspect = who, m.district = e.district, m.x = p.x, m.y = p.y;
    m.task = "Somebody with a weapon has been seen in " + e.name + " and does not leave.";
    s.offences.push_back(std::move(o));
    ++s.stats.committed;
    schedule(w.now + r.between(8, 25), EventType::OffenceKnown, m.offence);
    schedule(w.now + 40 * kMinute, EventType::ErrandOver, who);
    return true;
}

/// Two groups who are not at peace meet in a street. Whether they talk, fight or leave is up to them.
bool Simulation::missionGroups(Mission& m) {
    Society& s = w.society;
    Rng& r = w.campaign.rng;
    Feud* feud = nullptr;
    std::array<std::vector<Id>, 2> who;
    const int most = 2 + static_cast<int>(std::lround(5 * m.level));
    double worst = 1e9;
    for (Feud& f : s.feuds) {
        if (f.clash != kNone) continue;
        std::array<std::vector<Id>, 2> able;
        for (size_t side = 0; side < 2; ++side)
            for (Id c : at(w.regional.networks, side ? f.b : f.a).members)
                if (sizeOf(able[side]) < most && idle(at(w.civilians, c)) && !inContact(c)) able[side].push_back(c);
        if (sizeOf(able[0]) < 2 || sizeOf(able[1]) < 2) continue; // they have not recovered from the last time
        if (const double x = f.relation + r.range(0, 0.5); x < worst) worst = x, feud = &f, who = std::move(able);
    }
    const Id edge = feud ? missionStreet(kMissionSides) : kNone;
    if (edge == kNone) return false;
    const Edge& e = at(w.edges, edge);
    Clash x;
    x.id = sizeOf(s.clashes), x.feud = feud->id, x.edge = edge, x.district = e.district;
    x.stage = ClashStage::Gathering, x.since = w.now;
    x.called = w.now + r.between(120, 220); // somebody tells the police while they still wait for each other
    const RoadSpot middle = streetSpot(edge, e.length / 2, 1.2, true);
    x.x = middle.x, x.y = middle.y;
    for (int side = 0; side < 2; ++side) {
        const int arms = at(w.regional.networks, side ? feud->b : feud->a).arms;
        for (int n = 0; n < sizeOf(at(who, side)); ++n) {
            Fighter f;
            f.civilian = at(at(who, side), n), f.side = side;
            f.nerve = clamp01(0.45 + 0.4 * nerveOf(f.civilian) + r.range(0, 0.2));
            const double kind = r.uniform();
            f.distant = n < arms && kind < 0.3 + 0.4 * m.level;
            f.armed = f.distant || kind > 0.5;
            const RoadSpot p =
                streetSpot(edge, e.length / 2 + (side ? 1 : -1) * (kMissionSides / 2 + 1.1 * (n / 2)), 1.0 + 1.1 * (n % 2), true);
            f.x = p.x, f.y = p.y;
            const double back = std::remainder(p.heading + 3.14159265358979, 6.28318530717958);
            stepOut(at(w.civilians, f.civilian), {PlaceKind::Point, e.from, p.x, p.y, side ? back : p.heading});
            soul(f.civilian).errand = Errand::Fight, soul(f.civilian).task = x.id;
            x.fighters.push_back(f);
        }
    }
    feud->clash = x.id, feud->stage = FeudStage::Open, feud->relation = std::min(feud->relation, -0.5);
    m.clash = x.id, m.district = e.district, m.x = middle.x, m.y = middle.y;
    m.task =
        "Two groups of " + std::to_string(who[0].size()) + " and " + std::to_string(who[1].size()) + " gather in " + e.name + ".";
    const Id id = x.id;
    s.clashes.push_back(std::move(x));
    ++s.stats.clashes, ++s.stats.clashesOpen;
    clashHeard(at(s.clashes, id), false);
    Offence& o = at(s.offences, at(s.clashes, id).offence);
    o.severity = std::max(o.severity, 0.7 + 0.2 * m.level);
    schedule(w.now + r.between(8, 25), EventType::OffenceKnown, o.id);
    schedule(w.now + 1, EventType::ClashStep, id);
    return true;
}

/// A warrant for somebody who is at home now. The file, with an older offence in it, is what the investigators hand over.
bool Simulation::missionArrest(Mission& m) {
    Society& s = w.society;
    Rng& r = w.campaign.rng;
    std::vector<Id> services;
    for (const Agency& a : w.agencies) {
        if (!a.can[idx(Capability::Patrol)] || !section("arrest_powers", "", &a)) continue;
        int free = 0;
        for (const Unit& u : w.units)
            free +=
                u.agency == a.id && !u.crew.empty() && u.incident == kNone && !u.ending && u.shiftEnds - w.now > 2 * kHour &&
                (u.status == UnitStatus::Station || u.status == UnitStatus::Patrolling || u.status == UnitStatus::Returning) &&
                provides(at(w.vehicles, u.vehicle).kind, Capability::Patrol);
        if (free >= 3) services.push_back(a.id);
    }
    const Id last = w.campaign.missions.empty() ? kNone : w.campaign.missions.back().district;
    std::vector<std::pair<double, Id>> all;
    for (const Civilian& c : w.civilians)
        if (idle(c) && !inContact(c.id) && c.state == CivilianState::Home && c.inside == c.home && c.home != kNone &&
            at(w.buildings, c.home).district != last)
            all.push_back({-nerveOf(c.id) - 0.15 * (soul(c.id).network != kNone), c.id});
    if (services.empty() || all.size() < 40) return false;
    std::sort(all.begin(), all.end());
    Id who = at(all, r.index(std::min(sizeOf(all), 50 - static_cast<int>(35 * m.level)))).second;
    // Some have let it be known that they will not come out. Then it is up to the commander to wait, to go in or to leave.
    const bool defiant = r.chance(w.scenario.tuning.profile == Profile::Realism ? 0.3 : 0.6);
    if (defiant) {
        // Somebody who stays where they are rather than run or give in.
        const auto stays = [&](Id x) { return 0.5 * soul(x).impulse + soul(x).conscience; };
        for (int n = 0; n < 8; ++n)
            if (const Id other = at(all, r.index(sizeOf(all) / 3)).second; stays(other) < stays(who)) who = other;
        soul(who).anger = std::max(soul(who).anger, r.range(0.85, 1.0));
        at(w.civilians, who).trust = std::min(at(w.civilians, who).trust, 0.1);
    }
    const Id agency = at(services, r.index(sizeOf(services)));
    const Building& home = at(w.buildings, at(w.civilians, who).home);

    // What is on file: an offence some days ago, its closed incident and the investigation that led here.
    const Id type = typeIndex("armed_incident");
    Incident inc;
    inc.id = sizeOf(w.incidents), inc.type = inc.reportedType = type, inc.status = IncidentStatus::Resolved;
    inc.severity = inc.reportedSeverity = 0.6 + 0.3 * m.level, inc.certainty = 1;
    inc.district = home.district, inc.node = home.node, inc.edge = streetInFront(home);
    inc.created = inc.reported = inc.arrived = inc.closed = w.now, inc.lead = agency;
    inc.work.assign(at(w.scenario.incidentTypes, type).needs.size(), 0.0);
    inc.outcome = "on file";
    Offence o;
    o.id = sizeOf(s.offences), o.kind = OffenceKind::Robbery, o.stage = OffenceStage::Done;
    o.offender = who, o.network = soul(who).network, o.severity = inc.severity, o.district = home.district;
    o.place = doorstep(home.id), o.t = w.now, o.incident = inc.id;
    Investigation v;
    v.id = sizeOf(w.investigations), v.incident = inc.id, v.agency = agency, v.opened = w.now;
    v.evidence = v.progress = 0.9;
    assignInvestigator(v);
    v.title = "armed robbery in " + at(w.districts, home.district).name;
    w.incidents.push_back(std::move(inc));
    s.offences.push_back(std::move(o));
    ++s.stats.committed;
    w.investigations.push_back(v);
    openFile(v);
    Case& f = s.cases.back();
    f.suspect = who, f.known = true, f.stage = CaseStage::WarrantSought, ++f.attempts;
    for (const ClueKind kind : {ClueKind::Trace, ClueKind::Footage, ClueKind::Statement})
        f.clues.push_back({kind, who, r.range(0.4, 0.6), w.now});
    Operation op;
    op.id = sizeOf(s.operations), op.file = f.id, op.agency = agency, op.suspect = who, op.investigator = v.investigator;
    op.evidence = weightOf(f, who), op.asked = op.granted = op.since = w.now;
    m.operation = op.id, m.agency = agency, m.suspect = who, m.building = home.id, m.district = home.district;
    m.x = home.x, m.y = home.y;
    m.task = "The " + at(w.agencies, agency).shortName + " has a warrant for somebody in a house on " +
             (streetInFront(home) == kNone ? at(w.districts, home.district).name : at(w.edges, streetInFront(home)).name) + " " +
             (defiant ? "who has said they will not come out." : "who may be armed.");
    noteOn(op, "authorised");
    s.operations.push_back(std::move(op));
    operationPlanned(s.operations.back(), w.now + 2 * kMinute, 0.5 + 0.35 * m.level);
    Operation& ready = at(s.operations, m.operation);
    ready.crews = std::min(ready.crews, sizeOf(ready.units)); // the plan is made for those who are there
    return ready.stage == OpStage::Briefing && ready.crews >= 2;
}

/// The next operation. What there is to do depends on who is where at this hour; where nothing fits, it is tried again later.
void Simulation::missionFound() {
    Campaign& k = w.campaign;
    Rng& r = k.rng;
    std::array<MissionKind, 3> order{MissionKind::ArmedPerson, MissionKind::Groups, MissionKind::Arrest};
    for (int i = 2; i > 0; --i) std::swap(at(order, i), at(order, r.index(i + 1)));
    if (const double hour = k.setting(CampaignSetting::Hour); hour >= 0 && w.now % kDay / kHour != static_cast<SimTime>(hour)) {
        const SimTime wanted = w.now - w.now % kDay + static_cast<SimTime>(hour) * kHour; // always at the same time of the day
        k.next = wanted > w.now ? wanted : wanted + kDay;
        return schedule(k.next, EventType::MissionStep, kNone);
    }
    if (!w.units.empty()) { // not while one shift goes home and the next one is not there yet
        const SimTime change = endOfShift(w.now);
        if (change - w.now < 50 * kMinute) return k.next = change + 25 * kMinute, schedule(k.next, EventType::MissionStep, kNone);
        if (endOfShift(w.now - 20 * kMinute) <= w.now)
            return k.next = w.now + 25 * kMinute, schedule(k.next, EventType::MissionStep, kNone);
    }
    // Most of them are fights; how many depends on the profile. The player may ask for one kind.
    const double share = w.scenario.tuning.profile == Profile::Realism  ? 0.55
                         : w.scenario.tuning.profile == Profile::Action ? 0.8
                                                                        : 0.9;
    std::vector<MissionKind> kinds;
    // A player who commands gets operations in which there is something to command.
    if (r.chance(share) || k.setting(CampaignSetting::Control) > 0) {
        kinds = {MissionKind::Stronghold, MissionKind::Raid, MissionKind::ThreeSided};
        for (int i = 2; i > 0; --i) std::swap(at(kinds, i), at(kinds, r.index(i + 1)));
        std::stable_partition(kinds.begin(), kinds.end(),
                              [&](MissionKind x) { return k.missions.empty() || x != k.missions.back().kind; });
    }
    if (const int one = static_cast<int>(k.setting(CampaignSetting::Kind)); one >= 0) kinds = {static_cast<MissionKind>(one)};
    const auto last = [&](size_t back) {
        return k.missions.size() > back ? k.missions[k.missions.size() - 1 - back].kind : MissionKind::Count;
    };
    std::stable_partition(order.begin(), order.end(), [&](MissionKind x) { return x != last(0) && x != last(1); });
    kinds.insert(kinds.end(), order.begin(), order.end());
    const double hard = k.setting(CampaignSetting::Difficulty);
    for (const MissionKind kind : kinds) {
        Mission m;
        m.id = sizeOf(k.missions), m.kind = kind;
        m.level = clamp01(m.id / kMissionGrowth + r.range(-0.15, 0.15));
        if (hard >= 0) m.level = clamp01(hard + r.range(-0.05, 0.05));
        m.began = m.since = w.now;
        m.seen = w.society.stats.discharges;
        const bool found = kind == MissionKind::ArmedPerson  ? missionArmed(m)
                           : kind == MissionKind::Groups     ? missionGroups(m)
                           : kind >= MissionKind::Stronghold ? missionBattle(m)
                                                             : missionArrest(m);
        if (!found) {
            if (m.operation != kNone)
                operationEnds(at(w.society.operations, m.operation), OpResult::Cancelled, "no crews are free");
            continue;
        }
        m.name = codeName(r, k.missions);
        k.next = 0;
        log(LogCategory::Incident, 1, "Operation " + m.name + ": " + m.task, m.agency);
        k.missions.push_back(std::move(m));
        return schedule(w.now + kMissionLook, EventType::MissionStep, k.missions.back().id);
    }
    k.next = w.now + 10 * kMinute;
    schedule(k.next, EventType::MissionStep, kNone);
}

/// Follows the present operation, counts what happens and sees when it is over.
void Simulation::missionStep(Id id) {
    Campaign& k = w.campaign;
    if (!k.on) return;
    if (id == kNone) return missionFound();
    Society& s = w.society;
    Mission& m = at(k.missions, id);
    if (m.stage == MissionStage::Over) return;
    const Clash* c = m.clash == kNone ? nullptr : &at(s.clashes, m.clash);
    const Operation* op = m.operation == kNone ? nullptr : &at(s.operations, m.operation);
    if (m.incident == kNone) m.incident = c ? c->incident : op ? op->incident : at(s.offences, m.offence).incident;

    // The encounters that belong to it, and how each of them stands.
    bool danger = c && (c->stage == ClashStage::Facing || c->stage == ClashStage::Open), going = danger, met = false;
    int detained = 0, surrendered = 0, down = 0;
    const PoliceContact* main = nullptr;
    for (const auto& q : s.contacts) {
        if (m.incident == kNone || q.incident != m.incident) continue;
        met = true, going |= contactGoesOn(q.stage), danger |= q.stage == ContactStage::Standoff;
        const bool held = q.stage == ContactStage::Transport || q.outcome == "taken to a station";
        detained += held, surrendered += held && q.force == 0 && !q.ran;
        for (const auto& v : q.views) down += v.hurt;
        if (!main || q.civilian == m.suspect) main = &q;
    }
    m.detained = detained, m.surrendered = surrendered;
    const auto here = [&](Id contact, Id incident) {
        return (m.incident != kNone && incident == m.incident) || (c && contact == clashKey(m.clash)) ||
               (m.engagement != kNone && contact == battleKey(m.engagement));
    };
    for (const auto& d : s.discharges)
        if (d.id >= m.seen && here(d.contact, d.incident)) ++m.shots, m.hits += d.hit;
    m.seen = s.stats.discharges;
    m.fallen = std::max(m.fallen, down);
    m.officersHurt = m.othersHurt = m.treated = m.deaths = 0;
    for (const auto& p : s.patients) {
        const bool fell =
            c && p.civilian != kNone && p.t >= m.began &&
            std::any_of(c->fighters.begin(), c->fighters.end(), [&](const Fighter& f) { return f.civilian == p.civilian; });
        // An ambulance that is called to somebody has an incident of its own, which names the one it came from.
        const bool there = m.incident != kNone && p.incident != kNone && p.t >= m.began &&
                           (p.incident == m.incident || at(w.incidents, p.incident).parent == m.incident);
        if (!fell && !there) continue;
        ++(p.officer != kNone ? m.officersHurt : m.othersHurt);
        m.treated += p.reached > 0;
        m.deaths += p.officer != kNone ? at(w.people, p.officer).status == PersonStatus::Deceased
                                       : at(w.civilians, p.civilian).state == CivilianState::Deceased;
    }
    m.officersHurt = std::max(m.officersHurt, m.fallen);
    if (m.incident != kNone) {
        std::set<Id> services;
        int crews = 0, special = 0;
        for (Id u : at(w.incidents, m.incident).units)
            if (at(w.units, u).status == UnitStatus::OnScene) {
                ++(standsBack(at(w.units, u)) ? special : crews);
                services.insert(at(w.units, u).agency);
            }
        m.crews = std::max(m.crews, crews), m.specialists = std::max(m.specialists, special);
        m.services = std::max(m.services, sizeOf(services));
    }
    const Engagement* e = m.engagement == kNone ? nullptr : &at(k.engagements, m.engagement);
    if (e) {
        danger = e->fighting && (e->battle.first > 0 || e->stage == EngagementStage::Fight),
        going = e->stage != EngagementStage::Over;
        m.cost = e->cost;
        std::set<Id> teams;
        int gaveUp = 0;
        for (const auto& f : e->battle.fighters) gaveUp += f.activity == combat::Activity::Surrendered;
        for (const auto& q : e->battle.squads)
            if (q.host != kNone && q.kind != kTeamKindNames[idx(TeamKind::Patrol)]) teams.insert(q.host);
        m.specialists = std::max(m.specialists, sizeOf(teams));
        m.surrendered = gaveUp, m.detained = std::max(m.detained, e->taken);
    }
    if (danger) m.danger += kMissionLook;

    const bool busy = op && op->stage != OpStage::Over && op->stage != OpStage::Searching && op->stage != OpStage::Preparing;
    const auto turn = [&](MissionStage to) { m.stage = to, m.since = w.now; };
    if (danger && m.stage != MissionStage::Danger) turn(MissionStage::Danger);
    if (!danger && m.stage == MissionStage::Danger && !going) turn(MissionStage::Aftermath);
    if (m.stage == MissionStage::Approach) {
        const bool settled = e     ? !going
                             : c   ? c->stage == ClashStage::Over
                             : op  ? !busy
                             : met ? !going
                                   : m.incident != kNone && at(w.incidents, m.incident).closed > 0;
        if (settled || (!e && w.now - m.began > kMissionLapses + (busy ? kHour : 0))) turn(MissionStage::Aftermath);
    }
    if ((m.stage == MissionStage::Aftermath && w.now - m.since >= kMissionAftermath) || w.now - m.began > kLongestMission) {
        turn(MissionStage::Over);
        m.ended = w.now;
        m.outcome = e && !e->battle.outcome.empty()                               ? e->battle.outcome
                    : c && !c->outcome.empty()                                    ? c->outcome
                    : c                                                           ? "they lose sight of each other"
                    : op && op->stage != OpStage::Preparing && !op->notes.empty() ? op->notes.back().text
                    : op                                                          ? "postponed"
                    : main && !main->outcome.empty()                              ? main->outcome
                    : main && main->stage == ContactStage::Transport              ? "taken to a station"
                    : main                                                        ? "handed to the ambulance crew"
                                                                                  : "nobody was met";
        if (op && main && (main->stage == ContactStage::Transport || main->stage == ContactStage::Over) && !main->outcome.empty())
            m.outcome = main->outcome;
        log(LogCategory::Incident, 1, "Operation " + m.name + " is over: " + m.outcome + ".", m.agency);
        // Crews write, wash and rest; meanwhile the city goes on. After a hard one the services get longer.
        k.next = w.now + k.rng.between(8, 20) * kMinute + (m.officersHurt ? 20 * kMinute : 0);
        if (e && k.engagements.size() > 1) // the record stays, the places of everybody are not needed any more
            for (size_t i = 0; i + 1 < k.engagements.size(); ++i) k.engagements[i].battle.fighters.clear();
        return schedule(k.next, EventType::MissionStep, kNone);
    }
    schedule(w.now + kMissionLook, EventType::MissionStep, id);
}

} // namespace metro
