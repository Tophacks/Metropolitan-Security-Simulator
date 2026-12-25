// SPDX-License-Identifier: Apache-2.0
// Simulation tests. Usage: metrosim_tests <data folder> [group]. No framework: CHECK records a failure and carries on.
#include "Institutions/Fleet.h"
#include "Intelligence/Cognition.h"
#include "Physics/DamageModel.h"
#include "World/Street.h"
#include "World/View.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>

using namespace metro;

namespace {

int failures = 0, checks = 0;
std::string dataFolder;
#define CHECK(cond)                                                                                                              \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(cond)) ++failures, std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);                                 \
    } while (0)

std::string slurp(const std::string& name) {
    std::ifstream f(dataFolder + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
Scenario scenario(const char* name = "prototype_district.json") {
    Scenario s;
    const std::string problem = loadScenario(slurp(name), slurp("incident_types.json"), s);
    if (!problem.empty()) std::printf("  %s\n", problem.c_str());
    CHECK(problem.empty());
    return s;
}
/// A district in which nothing happens unless a test causes it.
Scenario quiet() {
    Scenario s = scenario();
    s.tuning.incidentRate = 0;
    return s;
}
Command cmd(CommandType t, Id a = kNone, Id b = kNone, Id c = kNone, double x = 0) { return {0, t, a, b, c, x}; }
Command policy(Id agency, Policy p, double x) { return cmd(CommandType::SetPolicy, agency, static_cast<Id>(p), kNone, x); }
double openDamage(const Simulation& s) {
    int n = 0;
    for (const auto& d : s.w.damages) n += d.stage != RecoveryStage::Reopened;
    return n;
}

void core() {
    Json j;
    std::string e;
    CHECK(parseJson(R"({"a":[1,2.5,-3e2,true,null,"x\n\u00e9\ud83d\ude00"]})", j, e));
    CHECK(j.find("a")->items.size() == 6 && j.find("a")->items[5].text == "x\n\u00e9\U0001F600");
    for (const char* bad : {"", "{", "[1,]", "{\"a\" 1}", "[1] x", "\"\\ud800\"", "nul", "[1e]", "\"abc", "-"})
        CHECK(!parseJson(bad, j, e) && !e.empty());
    CHECK(!parseJson(std::string(100000, '['), j, e)); // must not exhaust the stack

    // Doubles survive a round trip bit for bit.
    Rng r{42};
    for (int i = 0; i < 2000; ++i) {
        const double v = r.normal(0, 1) * std::pow(10, r.between(-12, 12));
        std::string text;
        appendNumber(text, v);
        CHECK(parseJson(text, j, e) && j.asDouble() == v);
    }
    // Published reference output of SplitMix64 for seed 0.
    Rng zero{0};
    CHECK(zero.next() == 0xE220A8397B1DCDAFull);
    double mean = 0;
    for (int i = 0; i < 100000; ++i) mean += r.uniform();
    CHECK(std::abs(mean / 100000 - 0.5) < 0.01);

    using namespace physics;
    CHECK(severity(kStreetProp, 1) == 0 && severity(kStreetProp, 100) == 1);
    CHECK(combine(0.5, 0.5) == 0.75 && combine(1, 0.3) == 1);
}

void map() {
    Simulation s;
    CHECK(s.create(quiet(), 7).empty());
    // Every road node reaches every other one.
    for (Id n = 1; n < sizeOf(s.w.nodes); ++n)
        if (at(s.w.nodes, n).district == 0) CHECK(!s.findPath(0, n, false, false).empty());

    // The router agrees with exhaustive relaxation (Bellman-Ford) under random loads and closures.
    Rng r{3};
    for (auto& e : s.w.edges) e.load = r.range(0, 8), e.closures = r.chance(0.15);
    for (int trial = 0; trial < 20; ++trial) {
        const Id from = r.index(sizeOf(s.w.nodes)), to = r.index(sizeOf(s.w.nodes));
        std::vector<double> d(s.w.nodes.size(), 1e18);
        at(d, from) = 0;
        for (size_t k = 0; k < d.size(); ++k)
            for (const auto& e : s.w.edges) {
                if (e.closures || e.kind == RoadKind::Water) continue;
                at(d, e.to) = std::min(at(d, e.to), at(d, e.from) + s.edgeSeconds(e));
                at(d, e.from) = std::min(at(d, e.from), at(d, e.to) + s.edgeSeconds(e));
            }
        const auto path = s.findPath(from, to, false, false);
        if (at(d, to) > 1e17 || from == to)
            CHECK(path.empty());
        else
            CHECK(std::abs(s.pathSeconds(path, false) - at(d, to)) < 1e-6);
        for (Id e : path) CHECK(at(s.w.edges, e).closures == 0);
    }
    Edge e = s.w.edges[0];
    e.load = 0;
    const double free = s.edgeSeconds(e);
    e.load = e.capacity * 2;
    CHECK(s.edgeSeconds(e) > free * 3);
}

void institutions() {
    Simulation s;
    CHECK(s.create(scenario(), 11).empty());
    CHECK(s.w.agencies.size() == 3 && s.w.people.size() == 110 && s.w.civilians.size() == 500);
    for (const auto& ag : s.w.agencies) {
        CHECK(!ag.legalAuthority.empty() && !ag.legalLimits.empty() && !ag.facilities.empty() && !ag.vehicles.empty());
        for (const auto& p : ag.positions) CHECK(p.holder != kNone);
    }
    // Two years without a player: people come and go, and strength holds.
    s.advanceTo(720 * kDay);
    int hired = 0, left = 0, promoted = 0;
    for (const auto& ag : s.w.agencies) {
        hired += ag.stats.hired, left += ag.stats.left, promoted += ag.stats.promoted;
        CHECK(s.headcount(ag) >= ag.authorisedStrength * 0.8 && s.headcount(ag) <= ag.authorisedStrength);
        CHECK(ag.history.size() == 24);
        CHECK(ag.spentPayroll > 0);
    }
    CHECK(hired > 0 && left > 0 && promoted > 0);

    // Invariants of the duty roster.
    for (const auto& u : s.w.units) {
        if (u.status == UnitStatus::OffDuty) continue;
        const Vehicle& v = at(s.w.vehicles, u.vehicle);
        CHECK(v.unit == u.id && v.agency == u.agency && static_cast<int>(u.crew.size()) == crewSize(v.kind));
        for (Id p : u.crew) CHECK(at(s.w.people, p).unit == u.id && at(s.w.people, p).agency == u.agency);
    }
    for (const auto& p : s.w.people)
        if (p.unit != kNone) CHECK(at(s.w.units, p.unit).status != UnitStatus::OffDuty);

    // Budget shares always add up to the whole envelope, and money buys capacity.
    CHECK(s.apply(cmd(CommandType::SetBudgetShare, 0, kNone, kNone, 0.6)).empty());
    double total = 0;
    for (const auto& ag : s.w.agencies) total += ag.budgetShare;
    CHECK(std::abs(total - 1) < 1e-12);
    Simulation rich = s, poor = s;
    CHECK(rich.apply(cmd(CommandType::SetBudgetShare, 1, kNone, kNone, 0.5)).empty());
    CHECK(poor.apply(cmd(CommandType::SetBudgetShare, 1, kNone, kNone, 0.05)).empty());
    rich.advance(180 * kDay), poor.advance(180 * kDay);
    CHECK(rich.w.agencies[1].balance > poor.w.agencies[1].balance);
}

void leadership() {
    Simulation s;
    CHECK(s.create(quiet(), 5).empty());
    s.advanceTo(kDay);
    const Id chief = s.w.agencies[0].positions[0].holder;
    CHECK(s.apply(cmd(CommandType::DismissLeader, 0, 0)).empty());
    CHECK(s.w.agencies[0].positions[0].holder == kNone);
    CHECK(!s.apply(cmd(CommandType::DismissLeader, 0, 0)).empty()); // already vacant
    s.advance(6 * kDay);
    CHECK(s.w.agencies[0].positions[0].holder != kNone && s.w.agencies[0].positions[0].acting &&
          s.w.agencies[0].positions[0].holder != chief);

    // Appointing somebody from another agency moves them and records it.
    const Id outsider = s.w.agencies[1].positions[1].holder;
    CHECK(s.apply(cmd(CommandType::AppointLeader, 0, 0, outsider)).empty());
    CHECK(s.w.agencies[0].positions[0].holder == outsider && !s.w.agencies[0].positions[0].acting);
    CHECK(s.w.agencies[1].positions[1].holder == kNone);
    CHECK(at(s.w.officials, outsider).agency == 0 && at(s.w.officials, outsider).career.size() >= 3);
    int posts = 0;
    for (const auto& ag : s.w.agencies)
        for (const auto& p : ag.positions) posts += p.holder == outsider;
    CHECK(posts == 1);

    // A loyal, trusted chief follows a directive more closely than a disloyal one who dislikes it.
    Simulation loyal = s, rebel = s;
    for (auto* x : {&loyal, &rebel}) {
        Official& o = at(x->w.officials, outsider);
        const bool good = x == &loyal;
        o.loyalty = o.directorTrust = good ? 1 : 0;
        o.preferences.fill(0);
        at(x->w.people, o.person).ageYears = 45; // not about to retire
        CHECK(x->apply(policy(0, Policy::Transparency, 1)).empty());
        x->advance(120 * kDay);
    }
    const auto level = [](const Simulation& x) { return x.w.agencies[0].effective[idx(Policy::Transparency)]; };
    CHECK(level(loyal) > 0.85 && level(rebel) < 0.6);

    // Every chief decides monthly and leaves a readable reason; memories stay bounded.
    // A chief appointed within the last month has had no meeting yet, and a post may be vacant.
    s.advance(365 * kDay);
    std::vector<Id> before;
    for (const auto& ag : s.w.agencies) before.push_back(ag.positions[0].holder);
    s.advance(35 * kDay);
    int longServing = 0;
    for (const auto& ag : s.w.agencies) {
        const Official* o = s.chief(ag);
        if (!o || o->id != at(before, ag.id)) continue;
        ++longServing;
        CHECK(!o->lastReason.empty());
    }
    CHECK(longServing >= 1);
    for (const auto& o : s.w.officials)
        CHECK(o.memories.size() <= 12 && o.mood >= -1 && o.mood <= 1 && o.stress >= 0 && o.stress <= 1);

    // An outside model can only nudge: a provider that shouts is clamped.
    struct Loud : CognitionProvider {
        double bias(const Official&, const Agency&, Option o) const override { return o == Option::ExpandFleet ? 1e9 : 0; }
    } loud;
    Simulation nudged;
    CHECK(nudged.create(quiet(), 5).empty());
    nudged.cognition = &loud;
    nudged.advanceTo(35 * kDay);
    for (const auto& ag : nudged.w.agencies)
        CHECK(nudged.chief(ag)->lastDecision != "expand_fleet"); // nothing is lost, so there is no need for it
}

void events() {
    Simulation s;
    CHECK(s.create(scenario(), 21).empty());
    s.advanceTo(360 * kDay);
    std::set<std::string> seen;
    int resolved = 0, dispatched = 0;
    for (const auto& i : s.w.incidents) {
        const auto& t = at(s.w.scenario.incidentTypes, i.type);
        seen.insert(t.key);
        resolved += i.status == IncidentStatus::Resolved, dispatched += i.arrived > 0;
        CHECK(i.severity >= 0 && i.severity <= 1);
        if (i.arrived) CHECK(i.arrived >= i.reported && i.reported >= i.created);
        if (i.parent != kNone) CHECK(i.parent < i.id);
        // Protected assembly keeps its own category for good; disorder is always a separate record.
        if (t.lawful) CHECK(i.outcome.empty() || i.outcome == "concluded peacefully" || i.status == IncidentStatus::Expired);
        if (i.status == IncidentStatus::Resolved || i.status == IncidentStatus::Expired) CHECK(!i.blocking && i.units.empty());
    }
    CHECK(seen.size() >= 12);
    CHECK(resolved > 0.9 * static_cast<double>(s.w.incidents.size()));
    CHECK(dispatched > 0);
    bool closedCase = false, found = false;
    for (const auto& v : s.w.investigations) {
        closedCase |= !v.open;
        if (v.accountability && v.subjectAgency != kNone && at(s.w.incidents, v.incident).type == s.typeIndex("misconduct")) {
            found = true;
            CHECK(v.agency != v.subjectAgency); // nobody investigates themselves while others can
        }
    }
    CHECK(closedCase && found);

    // Several incidents at once: units are never shared.
    Simulation busy;
    CHECK(busy.create(quiet(), 2).empty());
    busy.advanceTo(9 * kHour);
    for (int i = 0; i < 6; ++i)
        CHECK(busy.apply(cmd(CommandType::TriggerIncident, busy.typeIndex(i % 2 ? "fire" : "traffic_collision"), 0, kNone, 0.6))
                  .empty());
    busy.advance(20 * kMinute);
    std::set<Id> used;
    for (Id a : busy.w.activeIncidents)
        for (Id u : at(busy.w.incidents, a).units) CHECK(used.insert(u).second);
    CHECK(used.size() >= 5);

    // First reports are uncertain; a crew on scene settles the facts.
    Simulation fog;
    Scenario f = quiet();
    for (auto& t : f.incidentTypes)
        if (t.key == "armed_incident") t.mistakenChance = 1;
    CHECK(fog.create(f, 4).empty());
    fog.advanceTo(10 * kHour);
    CHECK(fog.apply(cmd(CommandType::TriggerIncident, fog.typeIndex("armed_incident"), 0, kNone, 0.8)).empty());
    CHECK(fog.w.incidents[0].reportedType == fog.typeIndex("violent_crime") && fog.w.incidents[0].certainty < 1);
    fog.advance(40 * kMinute);
    CHECK(fog.w.incidents[0].reportedType == fog.typeIndex("armed_incident") && fog.w.incidents[0].certainty == 1);

    // Conditions drive hazard: distrust breeds disorder and storms breed damage.
    Simulation h;
    CHECK(h.create(scenario(), 1).empty());
    const auto rate = [&](const char* k) { return h.hazard(at(h.w.scenario.incidentTypes, h.typeIndex(k)), h.w.districts[0]); };
    h.w.districts[0].confidence = 0.9;
    const double calm = rate("civil_disturbance"), dry = rate("storm_damage");
    h.w.districts[0].confidence = 0.1;
    h.w.weather = Weather::Storm;
    CHECK(rate("civil_disturbance") > 2 * calm && rate("storm_damage") > 10 * dry);
}

void recovery() {
    Simulation s;
    CHECK(s.create(quiet(), 9).empty());
    s.advanceTo(kDay);
    const Id road = 10, building = 3;
    CHECK(s.apply(cmd(CommandType::ReportPhysicalDamage, static_cast<Id>(TargetKind::Road), road, kNone, 0.9)).empty());
    CHECK(s.apply(cmd(CommandType::ReportPhysicalDamage, static_cast<Id>(TargetKind::Building), building, kNone, 0.95)).empty());
    CHECK(!s.apply(cmd(CommandType::ReportPhysicalDamage, static_cast<Id>(TargetKind::Road), road, kNone, 0.001)).empty());
    CHECK(at(s.w.edges, road).closures == 1 && at(s.w.buildings, building).condition < 0.1);
    const double funds = s.w.recoverySpent, condition = at(s.w.buildings, building).condition;

    // The stages happen in order, one after another, and nothing heals before the inspection.
    RecoveryStage last = RecoveryStage::Occurred;
    int days = 0;
    while (s.w.damages[1].stage != RecoveryStage::Reopened && days < 1500) {
        CHECK(at(s.w.buildings, building).condition == condition);
        s.advance(kDay);
        ++days;
        CHECK(s.w.damages[1].stage >= last || s.w.damages[1].reworks > 0);
        last = s.w.damages[1].stage;
    }
    CHECK(days > 20 && days < 1500);
    CHECK(at(s.w.buildings, building).condition > 0.9);
    const Damage& d = s.w.damages[1];
    for (size_t k = 1; k < d.reached.size(); ++k)
        if (d.reworks == 0) CHECK(d.reached[k] >= d.reached[k - 1]);
    CHECK(s.w.recoverySpent > funds && d.paid > 0.8 * d.cost);
    s.advance(400 * kDay);
    CHECK(at(s.w.edges, road).closures == 0 && at(s.w.edges, road).condition > 0.7);
    for (const auto& c : s.w.contractors) CHECK(c.busy == 0 && c.busy <= c.crews);

    // Without money nothing is rebuilt.
    Simulation broke;
    CHECK(broke.create(quiet(), 9).empty());
    CHECK(broke.apply(cmd(CommandType::SetRecoveryBudget, kNone, kNone, kNone, 0)).empty());
    broke.w.recoveryFunds = 0;
    CHECK(broke.apply(cmd(CommandType::ReportPhysicalDamage, static_cast<Id>(TargetKind::Road), road, kNone, 0.9)).empty());
    broke.advance(300 * kDay);
    CHECK(broke.w.damages[0].stage == RecoveryStage::Assessed && at(broke.w.edges, road).closures == 1);

    // A wrecked vehicle is out of service until its replacement is delivered.
    Simulation wreck;
    CHECK(wreck.create(quiet(), 9).empty());
    wreck.advanceTo(kDay);
    const Id car = wreck.w.agencies[0].vehicles[0];
    const size_t fleet = wreck.w.agencies[0].vehicles.size();
    const int ready = wreck.vehiclesReady(wreck.w.agencies[0]);
    CHECK(wreck.apply(cmd(CommandType::ReportPhysicalDamage, static_cast<Id>(TargetKind::Vehicle), car, kNone, 0.95)).empty());
    CHECK(wreck.vehiclesReady(wreck.w.agencies[0]) == ready - 1);
    wreck.advance(30 * kDay);
    CHECK(wreck.vehiclesReady(wreck.w.agencies[0]) == ready - 1);
    wreck.advance(60 * kDay);
    CHECK(wreck.w.agencies[0].vehicles.size() == fleet + 1 && wreck.vehiclesReady(wreck.w.agencies[0]) == ready);
    CHECK(at(wreck.w.vehicles, car).status == VehicleStatus::WrittenOff && at(wreck.w.vehicles, car).history.size() >= 2);

    // More money, less backlog.
    Simulation lean, funded;
    CHECK(lean.create(scenario(), 6).empty() && funded.create(scenario(), 6).empty());
    CHECK(lean.apply(cmd(CommandType::SetRecoveryBudget, kNone, kNone, kNone, 2e6)).empty());
    CHECK(funded.apply(cmd(CommandType::SetRecoveryBudget, kNone, kNone, kNone, 3e7)).empty());
    lean.advanceTo(360 * kDay), funded.advanceTo(360 * kDay);
    CHECK(openDamage(funded) < 0.6 * openDamage(lean));
}

Command hit(TargetKind k, Id target, double severity, Id cell = kNone) {
    return cmd(CommandType::ReportPhysicalDamage, static_cast<Id>(k), target, cell, severity);
}
Command blow(TargetKind k, Id target, double impulse, Id cell = kNone) {
    return cmd(CommandType::ReportImpact, static_cast<Id>(k), target, cell, impulse);
}
/// Advances day by day until the condition holds. Returns the days it took, or -1.
int until(Simulation& s, int limit, const std::function<bool()>& reached) {
    for (int day = 0; day <= limit; ++day) {
        if (reached()) return day;
        s.advance(kDay);
    }
    return -1;
}
/// A private building large enough to keep a crew busy for weeks, away from every other one that a test uses.
Id largeBuilding(const Simulation& s) {
    Id best = 0;
    for (const auto& b : s.w.buildings)
        if (b.agency == kNone && b.value > at(s.w.buildings, best).value) best = b.id;
    return best;
}

void damage() {
    using namespace physics;
    // Layout: every cell of the ring belongs to exactly one side, and the panels of a side tile it.
    for (const Facade f : {facadeOf(6, 6, 1), facadeOf(43, 17, 34), facadeOf(400, 400, 90)}) {
        double area[4] = {};
        for (int c = 0; c < f.grid().cells(); ++c) {
            const Panel p = panelOf(f, c);
            CHECK(p.side >= 0 && p.side < 4 && p.u0 >= 0 && p.u1 <= 1 + 1e-12 && p.v0 >= 0 && p.v1 <= 1 + 1e-12);
            area[p.side] += (p.u1 - p.u0) * (p.v1 - p.v0);
        }
        for (double a : area) CHECK(std::abs(a - 1) < 1e-9);
        CHECK(f.grid().cells() <= 4 * kMaxColumns * kMaxLevels);
    }
    // A blow stays local, windows go before walls, and a harder blow never breaks less.
    const Grid wall = facadeOf(30, 30, 12).grid();
    double before = 0;
    for (double impulse : {2.0, 10.0, 30.0, 66.0}) {
        double lost = 0;
        for (const Loss& l : fracture(wall, {2, impulse, 3, false}, kWindow, kFacade, Rng{5})) {
            CHECK(l.skin >= l.body && l.skin <= 1);
            const int across = std::abs(l.cell % wall.around - 2);
            CHECK(std::min(across, wall.around - across) < 3 && l.cell / wall.around < 3);
            lost += l.skin + l.body;
        }
        CHECK(lost > before);
        before = lost;
    }
    CHECK(fracture(wall, {2, 0.5, 3, false}, kWindow, kFacade, Rng{5}).empty());
    // Debris obeys its cap, comes to rest on the ground outside the wall, and is the same every time.
    const std::vector<DebrisSource> falling = {{Material::Masonry, 0, 0, 20, 0, 1, 6, 0.9, 500, 1},
                                               {Material::Glass, 9, 0, 3, 0, 1, 6, 0.3, 100, 2}};
    const auto pieces = settleDebris(falling, 60), again = settleDebris(falling, 60);
    CHECK(pieces.size() == 60 && settleDebris(falling, 0).empty() && settleDebris(falling, 5000).size() == 600);
    int glass = 0;
    for (size_t i = 0; i < pieces.size(); ++i) {
        const Piece& p = pieces[i];
        glass += p.material == Material::Glass;
        CHECK(p.z >= 0 && p.z < 4 && p.y >= 0 && p.y < 25 && p.seconds > 0 && p.seconds <= kDebrisSteps / 30.0);
        CHECK(p.x == again[i].x && p.z == again[i].z);
    }
    CHECK(glass == 10); // both sources keep their share

    Simulation s;
    CHECK(s.create(quiet(), 9).empty());
    s.advanceTo(kDay);
    // Windows break without harming the wall, and that is a small job.
    const Id tower = largeBuilding(s);
    const double sound = at(s.w.buildings, tower).condition;
    CHECK(s.apply(blow(TargetKind::Building, tower, 3.5, 1)).empty());
    const Damage panes = s.w.damages.back();
    CHECK(panes.hits.size() == 1 && panes.hits[0].cell == 1 && panes.hits[0].skin == 1 && panes.hits[0].body == 0);
    CHECK(panes.labour < 2 && !panes.replacement && panes.cordon == kNone);
    CHECK(at(s.w.buildings, tower).condition < sound);
    CHECK(!s.apply(blow(TargetKind::Building, tower, 0.5)).empty()); // not even a pane
    // A hard blow damages part of the wall; the far side of a large building is untouched.
    CHECK(s.apply(blow(TargetKind::Building, tower, 40, 1)).empty());
    const Damage& d = s.w.damages.back();
    CHECK(d.hits.size() > 1 && static_cast<int>(d.hits.size()) < s.cellsOf(TargetKind::Building, tower));
    for (const Hit& h : d.hits) CHECK(h.body <= d.hits[1].body + 1e-12); // nothing is worse than where it was struck

    // A position on a component leads back to that component.
    for (Id b = 0; b < 40; ++b) {
        Simulation one = s;
        CHECK(one.apply(hit(TargetKind::Building, b, 1)).empty());
        for (const auto& c : siteView(one, one.w.damages.back().id).cells)
            CHECK(cellNear(one, TargetKind::Building, b, c.x, c.y, c.z) == c.cell);
    }
    for (int c = 0; c < kRoadGrid.cells(); ++c) {
        const Edge& e = at(s.w.edges, 6);
        const StreetPoint p = roadCell(at(s.w.nodes, e.from), at(s.w.nodes, e.to), e.kind, c);
        CHECK(cellNear(s, TargetKind::Road, 6, p.x, p.y, 0) == c);
    }
    CHECK(cellNear(s, TargetKind::Vehicle, 0, 0, 0, 0) == kNone && cellNear(s, TargetKind::Building, 99999, 0, 0, 0) == kNone);

    // Street furniture breaks one piece at a time.
    CHECK(s.apply(hit(TargetKind::Prop, 4, 0.9, 1)).empty() && s.w.damages.back().cell == 1);
    CHECK(s.apply(hit(TargetKind::Prop, 4, 0.9, 2)).empty() && s.w.damages.back().cell == 2);
    CHECK(!s.apply(hit(TargetKind::Prop, 4, 0.9, 77)).empty());
    // Vehicles are hurt on the side that was struck.
    CHECK(s.apply(blow(TargetKind::Vehicle, 0, 12, 2)).empty());
    double worst = 0;
    Id side = kNone;
    for (const Hit& h : s.w.damages.back().hits)
        if (h.body > worst) worst = h.body, side = h.cell;
    CHECK(side == 2 && at(s.w.vehicles, 0).status == VehicleStatus::AwaitingRepair);

    // A lightly damaged road narrows, a badly damaged one closes.
    const double free = [&] {
        Edge e = at(s.w.edges, 20);
        return e.load = e.capacity, s.edgeSeconds(e);
    }();
    CHECK(s.apply(hit(TargetKind::Road, 20, 0.2)).empty());
    Edge narrowed = at(s.w.edges, 20);
    narrowed.load = narrowed.capacity;
    CHECK(narrowed.closures == 0 && narrowed.blocked > 0 && s.edgeSeconds(narrowed) > free * 1.3);
    CHECK(s.apply(hit(TargetKind::Road, 20, 0.5)).empty());
    CHECK(at(s.w.edges, 20).closures == 1 && at(s.w.edges, 20).blocked == 0);

    // Materials are data: a scenario that makes masonry soft breaks more, and changing one value keeps the others.
    Json root;
    std::string e;
    Scenario soft = quiet();
    CHECK(parseJson(R"({"damage_model":{"materials":{"masonry":{"capacity":10}},"facades":{"office":"masonry"},"cordon":0.2}})",
                    root, e));
    JsonReader reader(root);
    reader.read(root, soft);
    CHECK(reader.ok() && validate(soft).empty());
    const auto& masonry = soft.damageModel.materials.of[idx(Material::Masonry)];
    CHECK(masonry.toughness.capacity == 10 && masonry.toughness.threshold == kFacade.threshold && soft.damageModel.reach == 5);
    CHECK(soft.damageModel.facades.of[idx(BuildingKind::Office)] == "masonry" &&
          soft.damageModel.facades.of[idx(BuildingKind::House)] == "timber");
    Scenario bad = soft;
    bad.damageModel.facades.of[0] = "cheese";
    CHECK(validate(bad).find("cheese") != std::string::npos);
    bad = soft;
    bad.damageModel.materials.of[0].toughness.capacity = 0;
    CHECK(validate(bad).find("glass") != std::string::npos);
    Simulation weak, firm;
    Scenario hard = quiet();
    hard.damageModel.facades.of.fill("masonry");
    soft.damageModel.facades.of.fill("masonry");
    CHECK(weak.create(soft, 9).empty() && firm.create(hard, 9).empty());
    for (auto* x : {&weak, &firm}) CHECK(x->apply(blow(TargetKind::Building, tower, 14, 1)).empty());
    CHECK(weak.w.damages[0].severity > 3 * firm.w.damages[0].severity);
    CHECK(weak.w.damages[0].cordon != kNone && firm.w.damages[0].cordon == kNone);

    // A fire burns until the incident is over, then smokes, then stops, while the building stays damaged.
    Simulation blaze;
    CHECK(blaze.create(quiet(), 12).empty());
    blaze.advanceTo(9 * kHour);
    for (int i = 0; i < 20 && blaze.w.damages.empty(); ++i)
        CHECK(blaze.apply(cmd(CommandType::TriggerIncident, blaze.typeIndex("fire"), 0, kNone, 0.8)).empty());
    CHECK(!blaze.w.damages.empty() && blaze.w.damages[0].cause == DamageCause::Fire);
    CHECK(fireAt(blaze, blaze.w.damages[0]).fire > 0.3);
    CHECK(until(blaze, 2, [&] { return fireAt(blaze, blaze.w.damages[0]).fire == 0; }) >= 0);
    CHECK(fireAt(blaze, blaze.w.damages[0]).smoke > 0);
    blaze.advance(3 * kDay);
    CHECK(fireAt(blaze, blaze.w.damages[0]).smoke == 0 && blaze.w.damages[0].stage != RecoveryStage::Reopened);

    // Impacts are commands like any other, so a replay needs no physics engine.
    s.advance(40 * kDay);
    Simulation replay;
    CHECK(replay.create(s.w.scenario, s.w.seed).empty());
    for (const auto& c : s.w.commands) {
        replay.advanceTo(c.t);
        CHECK(replay.apply(c).empty());
    }
    replay.advanceTo(s.w.now);
    CHECK(replay.stateHash() == s.stateHash());
}

void reconstruction() {
    // Repeated damage before the survey is one job; afterwards it is another, and closing one does not mend the other.
    Simulation s;
    CHECK(s.create(quiet(), 9).empty());
    s.advanceTo(kDay);
    const Id tower = largeBuilding(s);
    Building& b = at(s.w.buildings, tower);
    const double sound = b.sound;
    CHECK(b.condition == sound);
    CHECK(s.apply(hit(TargetKind::Building, tower, 0.3, 1)).empty());
    const double once = s.w.damages[0].cost;
    CHECK(s.apply(hit(TargetKind::Building, tower, 0.3, 1)).empty());
    CHECK(s.w.damages.size() == 1 && std::abs(s.w.damages[0].severity - 0.51) < 1e-12 && s.w.damages[0].cost > once * 1.4);
    CHECK(std::abs(b.condition - sound * 0.49) < 1e-12);
    CHECK(until(s, 30, [&] { return s.w.damages[0].stage >= RecoveryStage::Assessed; }) > 0);
    CHECK(s.apply(hit(TargetKind::Building, tower, 0.4, s.facade(b).grid().around / 2)).empty()); // the far side
    CHECK(s.w.damages.size() == 2);
    CHECK(until(s, 900, [&] {
              return (s.w.damages[0].stage == RecoveryStage::Reopened) != (s.w.damages[1].stage == RecoveryStage::Reopened);
          }) > 0);
    const Damage& still = s.w.damages[s.w.damages[0].stage == RecoveryStage::Reopened ? 1 : 0];
    CHECK(std::abs(b.condition - b.sound * (1 - still.severity)) < 1e-12 && b.condition < 0.65 && !still.hits.empty());
    CHECK(until(s, 900, [&] { return openDamage(s) == 0; }) >= 0);
    CHECK(b.condition == b.sound && b.condition >= sound && s.w.damages[0].hits.empty());

    // Two holes in one road: mending the first leaves the second.
    CHECK(s.apply(hit(TargetKind::Road, 12, 0.6, 1)).empty());
    CHECK(until(s, 30, [&] { return s.w.damages[2].stage >= RecoveryStage::Assessed; }) > 0);
    CHECK(s.apply(hit(TargetKind::Road, 12, 0.7, 6)).empty() && at(s.w.edges, 12).closures == 2);
    CHECK(until(s, 400, [&] { return s.w.damages[2].stage == RecoveryStage::Reopened; }) > 0);
    CHECK(s.w.damages[3].stage != RecoveryStage::Reopened && at(s.w.edges, 12).closures == 1 &&
          at(s.w.edges, 12).condition < 0.4);

    // Partial repair: components are finished one by one, debris goes first, and the cordon lifts once it is gone. Every step
    // uses money, labour and materials in proportion.
    Simulation part;
    CHECK(part.create(quiet(), 9).empty());
    part.advanceTo(kDay);
    CHECK(part.apply(hit(TargetKind::Building, tower, 0.7, 1)).empty());
    const auto job = [&]() -> const Damage& { return part.w.damages[0]; };
    const Id street = job().cordon;
    CHECK(street != kNone && at(part.w.edges, street).closures == 1);
    CHECK(debrisLeft(part, job()) == 1 && !siteView(part, 0).pieces.empty());
    CHECK(until(part, 60, [&] { return job().stage == RecoveryStage::Reconstructing; }) > 0);
    const double cost = job().cost;
    double done = 0, repaired = 0;
    size_t pieces = 1000;
    bool halfway = false, workers = false, scaffold = false;
    while (job().stage == RecoveryStage::Reconstructing) {
        const double tonnes = part.w.materials, funds = part.w.recoveryFunds, spent = part.w.recoverySpent, paid = job().paid;
        part.advance(kDay);
        const double share = (job().done - done) / job().labour;
        const double bills = part.w.recoverySpent - spent; // this site, and once a month routine resurfacing elsewhere
        CHECK(std::abs(job().paid - paid - share * cost) < 1e-3 && bills >= share * cost - 1e-3);
        CHECK(std::abs(funds + part.w.recoveryAnnual / kDaysPerYear - bills - part.w.recoveryFunds) < 1e-3);
        if (part.w.now / kDay % 7) CHECK(std::abs(tonnes - share * job().materials - part.w.materials) < 1e-6);
        CHECK(share <= job().crews * 1.1 * 1.1 / job().labour + 1e-9 || job().crews == 0);
        done = job().done;
        const SiteView v = siteView(part, 0);
        double now = 0;
        for (const auto& c : v.cells) now += c.repaired;
        CHECK(now >= repaired && v.pieces.size() <= pieces);
        repaired = now, pieces = v.pieces.size();
        CHECK((job().cordon == kNone) == (done >= 0.25 * job().labour) &&
              at(part.w.edges, street).closures == (job().cordon != kNone));
        halfway |= now > 0 && now < static_cast<double>(v.cells.size());
        for (const auto& [name, n] : v.props) workers |= name == "construction_worker", scaffold |= name == "scaffold";
        CHECK(at(part.w.buildings, tower).condition < 0.4); // still unsafe until it passes inspection
    }
    CHECK(halfway && workers && scaffold && pieces == 0 && repaired == static_cast<double>(job().hits.size()));

    // New damage during the work destroys some of it, and doing it again costs again.
    Simulation back;
    CHECK(back.create(quiet(), 9).empty());
    back.advanceTo(kDay);
    CHECK(back.apply(hit(TargetKind::Building, tower, 0.7, 1)).empty());
    CHECK(until(back, 200, [&] { return back.w.damages[0].done > 0.7 * back.w.damages[0].labour; }) > 0);
    const double reached = back.w.damages[0].done;
    CHECK(back.apply(hit(TargetKind::Building, tower, 0.7, 1)).empty());
    CHECK(back.w.damages.size() == 2 && back.w.damages[0].done < 0.9 * reached && back.w.damages[0].setbacks == 1);
    CHECK(until(back, 900, [&] { return openDamage(back) == 0; }) > 0);
    CHECK(back.w.damages[0].paid > 1.05 * back.w.damages[0].cost);
    // The same just before the inspection: the inspection that was due must not pass it.
    CHECK(back.apply(hit(TargetKind::Building, tower, 0.5, 1)).empty());
    CHECK(until(back, 900, [&] { return back.w.damages[2].stage == RecoveryStage::Inspection; }) > 0);
    CHECK(back.apply(hit(TargetKind::Building, tower, 0.8, 1)).empty());
    CHECK(back.w.damages[2].stage == RecoveryStage::Authorised && back.w.damages[2].done < back.w.damages[2].labour);
    back.advance(kDay);
    CHECK(back.w.damages[2].stage < RecoveryStage::Inspection);
    CHECK(until(back, 900, [&] { return openDamage(back) == 0; }) > 0);
    for (const auto& c : back.w.contractors) CHECK(c.busy == 0);

    // Money runs out in the middle: the crew waits, then leaves. What is built stays, and work resumes when there is money.
    Simulation poor;
    CHECK(poor.create(quiet(), 9).empty());
    poor.advanceTo(kDay);
    CHECK(poor.apply(hit(TargetKind::Building, tower, 0.8, 1)).empty());
    const auto site = [&]() -> const Damage& { return poor.w.damages[0]; };
    CHECK(until(poor, 200, [&] { return site().done > 0.4 * site().labour; }) > 0);
    CHECK(poor.apply(cmd(CommandType::SetRecoveryBudget, kNone, kNone, kNone, 0)).empty());
    poor.w.recoveryFunds = 0;
    const double kept = site().done, shown = hitRepaired(poor, site(), 0);
    poor.advance(2 * kDay);
    CHECK(site().stage == RecoveryStage::Reconstructing && site().stall == StallReason::Funds && site().done == kept);
    for (const auto& [name, n] : worksiteProps(site())) CHECK(name != "construction_worker" && name != "dump_truck");
    poor.advance(200 * kDay);
    CHECK(site().stage == RecoveryStage::Authorised && site().standDowns == 1 && site().done == kept &&
          site().contractor == kNone);
    CHECK(shown > 0 && hitRepaired(poor, site(), 0) == shown);
    CHECK(at(poor.w.buildings, tower).condition < 0.3);
    scaffold = false;
    for (const auto& [name, n] : worksiteProps(site())) scaffold |= name == "scaffold";
    CHECK(scaffold);
    for (const auto& c : poor.w.contractors) CHECK(c.busy == 0); // free to work elsewhere
    Simulation stopped;
    CHECK(stopped.load(poor.save()).empty()); // an abandoned site survives a save
    CHECK(poor.apply(cmd(CommandType::SetRecoveryBudget, kNone, kNone, kNone, 2e7)).empty());
    CHECK(stopped.apply(cmd(CommandType::SetRecoveryBudget, kNone, kNone, kNone, 2e7)).empty());
    CHECK(until(poor, 900, [&] { return site().stage == RecoveryStage::Reopened; }) > 0);
    stopped.advanceTo(poor.w.now);
    CHECK(poor.stateHash() == stopped.stateHash());
    CHECK(std::abs(site().paid - site().cost) < 0.2 * site().cost); // finished work was not paid for twice

    // Without materials, the same.
    Simulation bare;
    CHECK(bare.create(quiet(), 9).empty());
    bare.w.materials = bare.w.scenario.tuning.materialsPerWeek = 0;
    CHECK(bare.apply(hit(TargetKind::Building, tower, 0.8, 1)).empty());
    bare.advance(200 * kDay);
    CHECK(bare.w.damages[0].stage == RecoveryStage::Contracted && bare.w.damages[0].stall == StallReason::Materials &&
          bare.w.damages[0].paid == 0);

    // Nothing else mends damage: a year of routine road and fleet care leaves unfunded sites as they are.
    Simulation idle;
    CHECK(idle.create(quiet(), 9).empty());
    CHECK(idle.apply(hit(TargetKind::Road, 14, 0.3)).empty() && idle.apply(hit(TargetKind::Vehicle, 0, 0.5)).empty());
    CHECK(idle.apply(hit(TargetKind::Prop, 9, 0.8, 1)).empty() && idle.apply(hit(TargetKind::Building, tower, 0.9)).empty());
    for (auto& c : idle.w.contractors) c.crews = c.baseCrews = 0; // money, but nobody to do the work
    const double road = at(idle.w.edges, 14).condition, car = at(idle.w.vehicles, 0).condition,
                 house = at(idle.w.buildings, tower).condition;
    idle.advance(360 * kDay);
    CHECK(openDamage(idle) == 4 && idle.w.damages[3].stall == StallReason::Crews);
    CHECK(at(idle.w.edges, 14).condition <= road && at(idle.w.vehicles, 0).condition <= car &&
          at(idle.w.buildings, tower).condition == house);
    CHECK(at(idle.w.edges, 14).blocked > 0 && siteView(idle, 2).pieces.size() > 0);
}

void persistence() {
    // Saving at every stage changes nothing: same future, same cracks, same rubble.
    Simulation a;
    CHECK(a.create(scenario(), 41).empty());
    a.advanceTo(kDay);
    const Id tower = largeBuilding(a);
    CHECK(a.apply(blow(TargetKind::Building, tower, 50, 1)).empty() && a.apply(blow(TargetKind::Road, 30, 50, 3)).empty());
    std::set<RecoveryStage> stages;
    for (int k = 0; k < 25; ++k) {
        a.advance(3 * kDay + 1234);
        for (const auto& d : a.w.damages) stages.insert(d.stage);
        const World& w = a.w;
        const std::string here = sitesJson(a, 300, 300, {});
        const uint64_t hash = a.stateHash();
        CHECK(sitesJson(a, 1e6, 1e6, {}) == "[]"); // the observer leaves, and the sites are streamed out
        CHECK(sitesJson(a, 300, 300, {}) == here && a.stateHash() == hash);
        Simulation c;
        CHECK(c.load(a.save()).empty() && c.stateHash() == hash && sitesJson(c, 300, 300, {}) == here);
        if (k % 7 == 0) {
            Simulation on = a;
            on.advance(5 * kDay), c.advance(5 * kDay);
            CHECK(on.stateHash() == c.stateHash());
        }
        // Closures always match the records and blocking incidents behind them.
        std::vector<int> closed(w.edges.size());
        for (const auto& d : w.damages) {
            if (d.stage == RecoveryStage::Reopened) {
                CHECK(d.hits.empty() && d.cordon == kNone);
                continue;
            }
            if (d.kind == TargetKind::Road && d.closesRoad) ++at(closed, d.target);
            if (d.cordon != kNone) ++at(closed, d.cordon);
        }
        for (Id i : w.activeIncidents)
            if (at(w.incidents, i).blocking) ++at(closed, at(w.incidents, i).edge);
        for (Id i = 0; i < sizeOf(w.edges); ++i) CHECK(at(w.edges, i).closures == at(closed, i));
    }
    CHECK(stages.size() >= 6);
    // The budget holds however much is broken.
    SiteBudget tight;
    tight.maxSites = 5, tight.maxPieces = 50, tight.radius = 1e9;
    for (Id e = 0; e < 40; ++e) a.apply(hit(TargetKind::Road, e, 0.9));
    size_t loose = 0;
    const auto seen = visibleSites(a, 0, 0, tight);
    for (const auto& v : seen) loose += v.pieces.size();
    CHECK(seen.size() == 5 && loose <= 50);
    Json parsed;
    std::string why;
    CHECK(parseJson(sitesJson(a, 300, 300, {}), parsed, why) && !parsed.items.empty());
}

void population() {
    Simulation s;
    CHECK(s.create(quiet(), 13).empty());
    std::set<int> modes;
    int peak = 0, night = 0;
    for (int h = 0; h < 48; ++h) {
        s.advance(kHour);
        int out = 0;
        for (const auto& c : s.w.civilians) {
            out += c.state != CivilianState::Home;
            CHECK((c.mover != kNone) == (c.state == CivilianState::Travelling));
            CHECK((c.inside == kNone) == (c.state == CivilianState::Travelling || c.state == CivilianState::Hospital));
            if (c.mover != kNone) CHECK(at(s.w.movers, c.mover).active && at(s.w.movers, c.mover).owner == c.id);
        }
        if (h == 11) peak = out;
        if (h == 26) night = out;
    }
    CHECK(peak > 200 && night < 60);
    int inside = 0, present = 0;
    for (const auto& b : s.w.buildings) inside += b.occupants;
    for (const auto& c : s.w.civilians) present += c.inside != kNone;
    CHECK(inside == present);
    // Road load is exactly the number of vehicles on the road.
    double load = 0, driving = 0;
    for (const auto& e : s.w.edges) load += e.load;
    for (const auto& m : s.w.movers) driving += m.active && m.mode == TravelMode::Drive && !m.path.empty();
    CHECK(load == driving);

    // Traffic meets a closure and goes around it.
    Simulation r;
    CHECK(r.create(quiet(), 13).empty());
    r.advanceTo(8 * kHour + 20 * kMinute);
    int closed = 0;
    for (Id e = 0; e < sizeOf(r.w.edges) && closed < 25; e += 4)
        if (r.apply(cmd(CommandType::ReportPhysicalDamage, 0, e, kNone, 0.9)).empty()) ++closed;
    r.advance(3 * kHour);
    CHECK(r.w.reroutes > 0);
    for (const auto& m : r.w.movers)
        if (m.active && !m.path.empty()) CHECK(at(r.w.edges, at(m.path, m.step)).closures == 0);

    // Casualties go to hospital and come back.
    CHECK(r.apply(cmd(CommandType::TriggerIncident, r.typeIndex("medical_emergency"), 0, kNone, 1)).empty());
    int hospital = 0;
    for (int i = 0; i < 12; ++i)
        CHECK(r.apply(cmd(CommandType::TriggerIncident, r.typeIndex("violent_crime"), 0, kNone, 1)).empty());
    for (const auto& c : r.w.civilians) hospital += c.state == CivilianState::Hospital;
    CHECK(hospital > 0);
    r.advance(30 * kDay);
    hospital = 0;
    for (const auto& c : r.w.civilians) hospital += c.state == CivilianState::Hospital;
    CHECK(hospital == 0);
    int reacted = 0;
    for (const auto& c : r.w.civilians) reacted += c.reaction != Reaction::None;
    CHECK(reacted > 0);
}

void determinism() {
    const Scenario sc = scenario();
    Simulation a, b, c;
    CHECK(a.create(sc, 99).empty() && b.create(sc, 99).empty() && c.create(sc, 100).empty());
    a.advanceTo(40 * kDay);
    Rng r{8};
    while (b.w.now < 40 * kDay) { // irregular frame times, as in a game, with an observer looking on
        b.advanceTo(std::min<SimTime>(40 * kDay, b.w.now + r.between(1, 30000)));
        if (r.chance(0.05)) {
            visibleAgents(b, r.range(0, 900), r.range(0, 700), {});
            stateJson(b);
            sitesJson(b, r.range(0, 900), 300, {});
        }
    }
    c.advanceTo(40 * kDay);
    CHECK(a.stateHash() == b.stateHash());
    CHECK(a.stateHash() != c.stateHash());
}

void save() {
    Simulation a, b;
    CHECK(a.create(scenario(), 31).empty());
    a.advanceTo(25 * kDay + 12345);
    const std::string text = a.save();
    CHECK(b.load(text).empty());
    CHECK(b.save() == text);
    a.advance(35 * kDay), b.advance(35 * kDay);
    CHECK(a.stateHash() == b.stateHash());

    Simulation keep = a;
    CHECK(!a.load("").empty() && !a.load("{}").empty() && !a.load(text.substr(0, text.size() / 2)).empty());
    std::string newer = text;
    newer.replace(newer.find("\"save_version\":3"), 16, "\"save_version\":9");
    CHECK(a.load(newer).find("version 9") != std::string::npos);
    CHECK(a.stateHash() == keep.stateHash()); // a refused file leaves the running game alone
}

void commands() {
    Simulation s;
    CHECK(s.create(scenario(), 77).empty());
    const uint64_t before = s.stateHash();
    const double nan = std::nan("");
    using C = CommandType;
    for (const Command& bad : {cmd(C::AppointLeader, 9, 0, 0),
                               cmd(C::AppointLeader, 0, 7, 0),
                               cmd(C::AppointLeader, 0, 0, 9999),
                               cmd(C::DismissLeader, -1, 0),
                               policy(0, Policy::Count, 0.5),
                               policy(0, Policy::Prevention, 2),
                               policy(0, Policy::Prevention, nan),
                               cmd(C::SetPriority, 99, 0, 0, 0.5),
                               cmd(C::SetBudgetShare, 0, 0, 0, -1),
                               cmd(C::AuthoriseReform, 0, 44),
                               cmd(C::SetCooperation, 1, 1, 0, 0.5),
                               cmd(C::DecideRequest, 0),
                               cmd(C::ReviewInvestigation, 0),
                               cmd(C::SetRecoveryBudget, 0, 0, 0, nan),
                               cmd(C::PrioritiseDamage, 0),
                               cmd(C::ReportPhysicalDamage, 0, 999999, 0, 0.5),
                               cmd(C::ReportPhysicalDamage, 1, 5, 9999, 0.5),
                               cmd(C::ReportPhysicalDamage, 1, 5, -2, 0.5),
                               cmd(C::ReportImpact, 1, 5, 0, nan),
                               cmd(C::ReportImpact, 1, 5, 0, -4),
                               cmd(C::ReportImpact, 9, 5, 0, 40),
                               cmd(C::AdviseOfficial, 0, 0, 0, 5),
                               cmd(C::TriggerIncident, 0, 5, 0, 0.5),
                               cmd(C::TriggerIncident, s.typeIndex("misconduct"), 0, 0, 0.5),
                               cmd(C::EnableOfficers),
                               cmd(C::FocusOfficer, -1, 1),
                               cmd(C::FocusOfficer, 9999, 1),
                               cmd(C::AdviseOfficer, 0, 0, 0, 0.5),
                               cmd(C::Count)})
        CHECK(!s.apply(bad).empty());
    CHECK(s.stateHash() == before); // refused commands change nothing

    // Scenario + seed + command log rebuilds the same world.
    s.advanceTo(20 * kDay);
    CHECK(s.apply(policy(0, Policy::CommunityEngagement, 0.9)).empty());
    CHECK(s.apply(cmd(C::AuthoriseReform, 0, static_cast<Id>(Reform::IndependentOversight))).empty());
    CHECK(!s.apply(cmd(C::AuthoriseReform, 0, static_cast<Id>(Reform::IndependentOversight))).empty());
    s.advanceTo(50 * kDay);
    CHECK(s.apply(cmd(C::SetCooperation, 0, 1, kNone, 0.9)).empty());
    CHECK(s.apply(cmd(C::AdviseOfficial, s.w.agencies[0].positions[0].holder, static_cast<Id>(Option::InternalReview), kNone, 1))
              .empty());
    CHECK(s.apply(cmd(C::ReportPhysicalDamage, 1, 5, kNone, 0.7)).empty());
    s.advanceTo(100 * kDay);
    Simulation again;
    CHECK(again.create(s.w.scenario, s.w.seed).empty());
    for (const auto& c : s.w.commands) {
        again.advanceTo(c.t);
        CHECK(again.apply(c).empty());
    }
    again.advanceTo(s.w.now);
    CHECK(again.stateHash() == s.stateHash());

    // Requests settle themselves when the Director is away.
    s.w.requests.push_back({});
    s.w.requests.back().id = sizeOf(s.w.requests) - 1;
    s.w.requests.back().agency = 0;
    s.w.requests.back().created = s.w.now;
    s.advance(16 * kDay);
    for (const auto& q : s.w.requests) CHECK(!q.open || s.w.now - q.created <= 15 * kDay);

    // Scenario mistakes are explained, not crashed on.
    Scenario bad = scenario();
    bad.agencies[0].capabilities.push_back("telepathy");
    CHECK(validate(bad).find("telepathy") != std::string::npos);
    bad = scenario();
    bad.facilities.clear();
    CHECK(!validate(bad).empty());
}

/// Lets a city run while somebody looks at every officer every ten minutes.
void watch(Simulation& s, SimTime until, const std::function<void()>& look) {
    while (s.w.now < until) s.advance(10 * kMinute), look();
}
double doneBy(const Simulation& s, Activity a) { return static_cast<double>(s.w.officerStats.done[idx(a)]); }

void officers() {
    // The tables themselves: every activity has a place, and the only way back from an incident leads through aftercare.
    for (size_t a = 0; a < kActivityCount; ++a) {
        int modes = 0;
        for (size_t m = 0; m < kDutyModeCount; ++m) modes += allowed(static_cast<DutyMode>(m), static_cast<Activity>(a));
        CHECK(modes >= 1);
    }
    CHECK(!canEnter(DutyMode::Incident, DutyMode::Station) && !canEnter(DutyMode::Incident, DutyMode::Field));
    CHECK(canEnter(DutyMode::Incident, DutyMode::Aftercare) && canEnter(DutyMode::Aftercare, DutyMode::Station));
    CHECK(!canEnter(DutyMode::OffDuty, DutyMode::Incident));

    // Forty ordinary days. Nobody gives an order.
    Simulation s;
    CHECK(s.create(scenario(), 5).empty());
    CHECK(s.w.officers.size() == s.w.people.size());
    int wrong = 0, returned = 0, helped = 0;
    std::vector<int> stage(s.w.people.size(), 0); // 1 at an incident, 2 in aftercare, back to 0 on routine duty
    watch(s, 40 * kDay, [&] {
        stage.resize(s.w.people.size(), 0);
        for (const auto& p : s.w.people) {
            const Officer& o = s.officer(p.id);
            wrong += !allowed(o.mode, o.activity) || o.memories.size() > kOfficerMemories || o.bonds.size() > kOfficerRelations ||
                     o.plan.size() >= kPlanSteps;
            for (double v : {o.health, o.stress, o.deterrence, o.performance, o.ambition}) wrong += !(v >= 0 && v <= 1);
            int& k = at(stage, p.id);
            if (o.mode == DutyMode::Incident)
                k = 1;
            else if (k == 1 && o.mode == DutyMode::Aftercare)
                k = 2;
            else if (k == 2 && (o.mode == DutyMode::Station || o.mode == DutyMode::Field))
                k = 0, ++returned;
            else if (o.mode == DutyMode::OffDuty)
                k = 0;
        }
        for (const auto& scene : s.w.scenes) helped += scene.helped;
    });
    const OfficerStats& st = s.w.officerStats;
    CHECK(wrong == 0 && st.refusedTransitions == 0);
    CHECK(returned > 50); // back to routine work after incidents
    CHECK(helped > 0);    // colleagues came when asked
    for (Activity a : {Activity::Patrol, Activity::Contact, Activity::Report, Activity::Rest, Activity::Study, Activity::Peer,
                       Activity::CheckIn, Activity::Desk, Activity::Return})
        CHECK(doneBy(s, a) > 0);
    CHECK(st.reports > 0.9 * static_cast<double>(st.scenes));
    CHECK(st.contactsGood > 0 && st.contactsGood < st.contacts);
    CHECK(st.planned > 0 && st.garbled > 0 && st.garbled < st.messages / 2);
    CHECK(st.beliefError / static_cast<double>(st.sceneChoices) < 0.75 * st.firstError / static_cast<double>(st.scenes));
    int supervised = 0, bonded = 0, remembered = 0;
    for (const auto& p : s.w.people) {
        const Officer& o = s.officer(p.id);
        if (o.supervisor != kNone) {
            ++supervised;
            CHECK(at(s.w.people, o.supervisor).agency == p.agency && at(s.w.people, o.supervisor).rank > p.rank);
        }
        bonded += !o.bonds.empty(), remembered += !o.memories.empty();
    }
    CHECK(supervised > 90 && bonded > 90 && remembered > 60);

    // The same city with other people in it. Character shows in what they do.
    const auto cityOf = [&](const std::function<void(Person&, Officer&)>& change, SimTime until, const Scenario& sc) {
        Simulation c;
        CHECK(c.create(sc, 8).empty());
        for (auto& p : c.w.people) change(p, at(c.w.officers, p.id));
        c.advanceTo(until);
        return c;
    };
    const auto withTrait = [&](Trait t, double v) {
        return cityOf([=](Person&, Officer& o) { o.traits[idx(t)] = v; }, 30 * kDay, scenario());
    };
    const Simulation outgoing = withTrait(Trait::Extraversion, 0.9), shy = withTrait(Trait::Extraversion, 0.1);
    CHECK(doneBy(outgoing, Activity::Peer) > 1.5 * doneBy(shy, Activity::Peer));
    CHECK(doneBy(outgoing, Activity::Contact) > doneBy(shy, Activity::Contact));
    const Simulation curious = withTrait(Trait::Openness, 0.9), settled = withTrait(Trait::Openness, 0.1);
    CHECK(doneBy(curious, Activity::Study) > 1.5 * doneBy(settled, Activity::Study));
    const Simulation kind = withTrait(Trait::Agreeableness, 0.9), hard = withTrait(Trait::Agreeableness, 0.1);
    const auto share = [](const Simulation& c, Approach a) {
        return static_cast<double>(c.w.officerStats.approaches[idx(a)]) / static_cast<double>(c.w.officerStats.sceneChoices);
    };
    CHECK(share(kind, Approach::Dialogue) > 1.2 * share(hard, Approach::Dialogue));

    // Learning: officers taught the wrong lesson unlearn it from results, and only if they can learn.
    const auto lesson = [](const Simulation& c) {
        double sum = 0;
        for (size_t i = 0; i < 110; ++i)
            sum += c.w.officers[i].lessons[idx(Situation::Service) * kApproachCount + idx(Approach::Hold)];
        return sum / 110;
    };
    double after[2];
    for (bool learning : {false, true}) {
        Simulation c;
        CHECK(c.create(scenario(), 8).empty());
        c.w.officerModel.learning = learning;
        for (auto& o : c.w.officers) o.lessons[idx(Situation::Service) * kApproachCount + idx(Approach::Hold)] = 0.95;
        c.advanceTo(120 * kDay);
        after[learning] = lesson(c);
    }
    CHECK(after[0] == 0.95 || std::abs(after[0] - 0.95) < 1e-9);
    CHECK(after[1] < 0.9);

    // Retirement is a personal decision.
    const Simulation leaving = cityOf(
        [](Person& p, Officer& o) {
            p.ageYears = 58, p.morale = 0.7;
            o.retireAge = p.id % 2 ? 55 : 64;
        },
        90 * kDay, quiet());
    int early = 0, late = 0;
    for (Id p = 0; p < 110; ++p)
        if (at(leaving.w.people, p).status == PersonStatus::Retired) ++(p % 2 ? early : late);
    CHECK(early > 10 && late == 0);
}

void accountability() {
    // Mistakes happen to everybody. Misconduct follows from low integrity in a poor culture, and has consequences.
    const auto withIntegrity = [&](double v) {
        Simulation c;
        CHECK(c.create(scenario(), 8).empty());
        for (auto& p : c.w.people) p.integrity = v;
        for (auto& ag : c.w.agencies) ag.culture = v;
        c.advanceTo(240 * kDay);
        return c;
    };
    const Simulation good = withIntegrity(0.95), poor = withIntegrity(0.15);
    CHECK(good.w.officerStats.mistakes > 20);
    CHECK(poor.w.officerStats.misconduct > 20 && poor.w.officerStats.misconduct > 5 * good.w.officerStats.misconduct);
    CHECK(poor.w.officerStats.misconductKnown > 0 && poor.w.officerStats.misconductKnown < poor.w.officerStats.misconduct);
    int punished = 0;
    Id unnoticed = kNone;
    for (const auto& c : poor.w.conduct) {
        if (c.sanction != Sanction::None) CHECK(c.known && c.upheld && c.closed > 0);
        if (isMisconduct(c.kind) && c.sanction >= Sanction::Warning) ++punished;
        if (isMisconduct(c.kind) && !c.known) unnoticed = c.person;
        CHECK(isMisconduct(c.kind) || c.kind == ConductKind::UnfoundedComplaint || c.sanction <= Sanction::Reprimand);
    }
    CHECK(punished > 0 && poor.w.officerStats.sanctions[idx(Sanction::Suspension)] > 0);
    // The Director learns only what has come to light.
    CHECK(unnoticed != kNone);
    int onFile = 0, known = 0;
    Json j;
    std::string e;
    CHECK(parseJson(detailJson(poor, "officer", unnoticed), j, e));
    onFile = static_cast<int>(j.find("conduct")->items.size());
    for (const auto& c : poor.w.conduct) known += c.person == unnoticed && c.known;
    CHECK(onFile == known);
    CHECK(parseJson(detailJson(poor, "roster", 0), j, e) && j.find("officers")->items.size() > 30);
    // Whoever is already under investigation answers for everything in that one case.
    std::set<Id> open;
    int joined = 0;
    for (const auto& i : poor.w.investigations) {
        std::set<Id> people;
        int n = 0;
        for (const auto& c : poor.w.conduct)
            if (c.investigation == i.id) people.insert(c.person), ++n;
        CHECK(people.size() <= 1);
        joined += n > 1;
        if (i.open && n) CHECK(open.insert(*people.begin()).second);
    }
    CHECK(joined > 0);
}

void important() {
    using C = CommandType;
    // A city from an older save keeps its rules, bit for bit, until the Director asks for the change.
    Simulation old, twin;
    CHECK(old.create(scenario(), 31, false).empty());
    old.advanceTo(10 * kDay + 12345);
    const std::string text = old.save();
    CHECK(text.find("\"individual_officers\":false") != std::string::npos && text.find("\"officers\":[]") != std::string::npos);
    CHECK(twin.load(text).empty() && !twin.minds());
    old.advance(10 * kDay), twin.advance(10 * kDay);
    CHECK(old.stateHash() == twin.stateHash());
    CHECK(!old.apply(cmd(C::FocusOfficer, 0, 1)).empty());
    CHECK(detailJson(old, "officer", 0).find("error") != std::string::npos);
    CHECK(old.apply(cmd(C::EnableOfficers)).empty() && old.minds());
    CHECK(!old.apply(cmd(C::EnableOfficers)).empty());

    // Characters in the spotlight take advice; nobody else does.
    CHECK(!old.apply(cmd(C::AdviseOfficer, 5, static_cast<Id>(Activity::Study), kNone, 1)).empty());
    const auto leader = [](const Simulation& c, Id p) { return c.holdsPost(at(c.w.people, p)); };
    CHECK(leader(old, 0) && !old.apply(cmd(C::FocusOfficer, 0, 1)).empty()); // leaders already have a mind of their own
    const auto eligible = [&](const Simulation& c, int n) {
        std::vector<Id> found;
        for (Id p = 0; sizeOf(found) < n; ++p)
            if (!leader(c, p)) found.push_back(p);
        return found;
    };
    const std::vector<Id> stars = eligible(old, kMostFocused);
    for (Id p : stars) CHECK(old.apply(cmd(C::FocusOfficer, p, 1)).empty());
    CHECK(!old.apply(cmd(C::FocusOfficer, eligible(old, kMostFocused + 1).back(), 1)).empty());
    CHECK(!old.apply(cmd(C::AdviseOfficer, stars[0], 99, kNone, 1)).empty());
    CHECK(!old.apply(cmd(C::AdviseOfficer, stars[0], kNone, kNone, 3)).empty());
    CHECK(old.apply(cmd(C::AdviseOfficer, stars[0], static_cast<Id>(Activity::Study), static_cast<Id>(Approach::Dialogue), 1))
              .empty());
    int wrong = 0;
    watch(old, old.w.now + 15 * kDay, [&] {
        for (const auto& o : old.w.officers) wrong += !allowed(o.mode, o.activity);
    });
    CHECK(wrong == 0 && old.w.officerStats.refusedTransitions == 0); // also for people converted in the middle of a shift

    // Save, load and replay carry the characters along.
    Simulation loaded, again;
    CHECK(loaded.load(old.save()).empty() && loaded.save() == old.save());
    CHECK(again.rebuild(old.w).empty());
    CHECK(again.stateHash() == old.stateHash());
    old.advance(10 * kDay), loaded.advance(10 * kDay);
    CHECK(loaded.stateHash() == old.stateHash());
    std::string broken = old.save();
    broken.replace(broken.find("\"officers\":["), 12, "\"officers\":[],\"x\":[");
    CHECK(!again.load(broken).empty());

    // However loud the adviser, it cannot make officers firm where the rules ask for restraint, and it is asked only about the
    // few who are followed.
    const auto firmness = [&](double strength) {
        Simulation c;
        CHECK(c.create(scenario(), 12).empty());
        const std::vector<Id> chosen = eligible(c, kMostFocused);
        for (Id p : chosen) CHECK(c.apply(cmd(C::FocusOfficer, p, 1)).empty());
        for (int d = 0; d < 60; ++d) {
            for (Id p : chosen)
                if (at(c.w.people, p).status < PersonStatus::Retired)
                    CHECK(c.apply(cmd(C::AdviseOfficer, p, kNone, static_cast<Id>(Approach::Firm), strength)).empty());
            c.advance(kDay);
        }
        return c.w.officerStats.breaches[idx(Rule::Proportionate)];
    };
    CHECK(firmness(1) <= firmness(0) + 3);
    struct Loud : CognitionProvider {
        mutable std::set<Id> asked;
        double bias(const Official&, const Agency&, Option) const override { return 0; }
        double officerBias(const Person& p, const Officer&, Activity a) const override {
            asked.insert(p.id);
            return a == Activity::Study ? 1e9 : 0;
        }
    } loud;
    Simulation c;
    CHECK(c.create(quiet(), 12).empty());
    const Id star = eligible(c, 4).back();
    CHECK(c.apply(cmd(C::FocusOfficer, star, 1)).empty());
    c.cognition = &loud;
    const auto spread = [&] {
        std::set<int> kinds;
        watch(c, c.w.now + 15 * kDay, [&] { kinds.insert(static_cast<int>(c.officer(star).activity)); });
        return kinds.size();
    };
    CHECK(spread() >= 4); // still lives a normal working life
    CHECK(loud.asked == std::set<Id>{star});
}

void region() {
    Simulation s;
    CHECK(s.create(scenario("metropolitan_region.json"), 1).empty());
    CHECK(s.w.agencies.size() == 14 && s.w.districts.size() == 6);
    const auto agency = [&](const char* key) {
        for (const auto& a : s.w.agencies)
            if (a.key == key) return a.id;
        return kNone;
    };
    const auto claim = [&](const char* type, const char* district, RoadKind road) {
        Incident i;
        i.type = i.reportedType = s.typeIndex(type);
        for (const auto& d : s.w.districts)
            if (d.key == district) i.district = d.id;
        for (Id e = 0; e < sizeOf(s.w.edges); ++e)
            if (at(s.w.edges, e).kind == road) i.edge = e;
        return s.jurisdictionFor(i);
    };
    CHECK(claim("property_crime", "fernhill", RoadKind::Street)[0].agency == agency("metropolitan_police"));
    CHECK(claim("property_crime", "skyfield", RoadKind::Street)[0].agency == agency("airport_police"));
    CHECK(claim("traffic_collision", "ironworks", RoadKind::Highway)[0].agency == agency("provincial_police"));
    CHECK(claim("fire", "fernhill", RoadKind::Street)[0].agency == agency("fire_ems"));
    const auto sea = claim("vessel_distress", "saltmarsh", RoadKind::Street);
    CHECK(sea.size() >= 2 && sea[0].primary && sea[1].primary &&
          sea[0].score == sea[1].score); // Marine Police and Coast Guard contest it
    s.advanceTo(20 * kDay);
    CHECK(s.w.agencies[idx(static_cast<Policy>(agency("marine_police")))].stats.resolved +
              s.w.agencies[idx(static_cast<Policy>(agency("coast_guard")))].stats.resolved >
          0);
    for (const auto& u : s.w.units) // boats stay on water, cars on land
        if (u.status != UnitStatus::OffDuty && u.mover != kNone)
            for (Id e : at(s.w.movers, u.mover).path)
                CHECK((at(s.w.edges, e).kind == RoadKind::Water) == isVessel(at(s.w.vehicles, u.vehicle).kind));

    // Detail follows the observer and respects its budget.
    FidelityBudget b;
    b.maxFull = 5;
    b.maxReduced = 20;
    s.advanceTo(21 * kDay + 8 * kHour + 30 * kMinute); // a weekday rush hour
    const auto agents = visibleAgents(s, s.w.districts[0].x + 400, s.w.districts[0].y + 300, b);
    int full = 0, reduced = 0;
    for (const auto& a : agents) full += a.fidelity == Fidelity::Full, reduced += a.fidelity == Fidelity::Reduced;
    CHECK(agents.size() > 40 && full <= 5 && reduced <= 20 && full + reduced > 0);
    Json j;
    std::string e;
    CHECK(parseJson(stateJson(s), j, e) && parseJson(mapJson(s), j, e) && parseJson(detailJson(s, "agency", 0), j, e) &&
          parseJson(detailJson(s, "official", 1), j, e));
    CHECK(detailJson(s, "official", -5).find("error") != std::string::npos);
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: metrosim_tests <data folder> [group]\n"), 2;
    dataFolder = argv[1];
    const std::pair<const char*, std::function<void()>> groups[] = {{"core", core},
                                                                    {"map", map},
                                                                    {"institutions", institutions},
                                                                    {"leadership", leadership},
                                                                    {"events", events},
                                                                    {"recovery", recovery},
                                                                    {"damage", damage},
                                                                    {"reconstruction", reconstruction},
                                                                    {"persistence", persistence},
                                                                    {"population", population},
                                                                    {"determinism", determinism},
                                                                    {"save", save},
                                                                    {"commands", commands},
                                                                    {"officers", officers},
                                                                    {"conduct", accountability},
                                                                    {"important", important},
                                                                    {"region", region}};
    bool ran = false;
    for (const auto& [name, run] : groups) {
        if (argc > 2 && std::string(argv[2]) != name) continue;
        ran = true;
        const int before = failures;
        run();
        std::printf("%-14s %s\n", name, failures == before ? "ok" : "FAILED");
    }
    if (!ran) return std::printf("no such group\n"), 2;
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
