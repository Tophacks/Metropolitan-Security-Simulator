// SPDX-License-Identifier: Apache-2.0
// Simulation tests. Usage: metrosim_tests <data folder> [group]. No framework: CHECK records a failure and carries on.
#include "Institutions/Fleet.h"
#include "Intelligence/Cognition.h"
#include "Physics/DamageModel.h"
#include "World/View.h"

#include <algorithm>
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
    newer.replace(newer.find("\"save_version\":1"), 16, "\"save_version\":9");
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
                               cmd(C::AdviseOfficial, 0, 0, 0, 5),
                               cmd(C::TriggerIncident, 0, 5, 0, 0.5),
                               cmd(C::TriggerIncident, s.typeIndex("misconduct"), 0, 0, 0.5),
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
                                                                    {"population", population},
                                                                    {"determinism", determinism},
                                                                    {"save", save},
                                                                    {"commands", commands},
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
