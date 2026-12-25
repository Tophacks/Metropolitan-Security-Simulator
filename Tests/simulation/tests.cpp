// SPDX-License-Identifier: Apache-2.0
// Simulation tests. Usage: metrosim_tests <data folder> [group]. No framework: CHECK records a failure and carries on.
#include "Institutions/Fleet.h"
#include "Intelligence/Cognition.h"
#include "Physics/DamageModel.h"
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
    const auto working = [&] { // ready for duty, or only away for routine servicing
        int n = 0;
        for (Id v : wreck.w.agencies[0].vehicles) {
            const VehicleStatus status = at(wreck.w.vehicles, v).status;
            n += status == VehicleStatus::Available || status == VehicleStatus::InUse || status == VehicleStatus::Servicing;
        }
        return n;
    };
    const int ready = working();
    CHECK(wreck.apply(cmd(CommandType::ReportPhysicalDamage, static_cast<Id>(TargetKind::Vehicle), car, kNone, 0.95)).empty());
    CHECK(working() == ready - 1);
    wreck.advance(30 * kDay);
    CHECK(working() == ready - 1);
    wreck.advance(60 * kDay);
    CHECK(wreck.w.agencies[0].vehicles.size() == fleet + 1 && working() == ready);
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
    newer.replace(newer.find("\"save_version\":2"), 16, "\"save_version\":9");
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
                               cmd(C::SetStaffing, 0, kBranchCount, 0, 0.5),
                               cmd(C::SetStaffing, 0, 0, 0, 0.95),
                               cmd(C::SetStaffing, 0, 0, 0, nan),
                               cmd(C::SetStrength, 0, 1),
                               cmd(C::SetStrength, 0, 1000000),
                               cmd(C::SetOversightFunding, 0, 0, 0, 1.5),
                               cmd(C::SetOversightFunding, 0, 0, 0, nan),
                               cmd(C::AnswerRecommendation, 0, 1),
                               cmd(C::SetProtocol, 0, 0, 0),
                               cmd(C::SetProtocol, 0, 1, 9999),
                               cmd(C::SetProtocol, 0, 9, 0),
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

/// Every agency has the ranks, posts and departments its scenario describes, and a bad description is refused.
void organisation() {
    Simulation s;
    CHECK(s.create(scenario("metropolitan_region.json"), 4).empty());
    std::set<AgencyTier> tiers;
    for (const auto& ag : s.w.agencies) {
        tiers.insert(ag.tier);
        std::array<int, kPostRoleCount> posts{};
        for (const auto& p : ag.positions) {
            ++posts[idx(p.role)];
            CHECK(p.holder != kNone && p.branches != 0);
        }
        CHECK(posts[idx(PostRole::Chief)] == 1 && ag.positions[0].role == PostRole::Chief && posts[idx(PostRole::Deputy)] >= 1);
        CHECK(posts[idx(PostRole::DivisionCommander)] >= 1);
        double share = 0;
        for (int b = 0; b < kBranchCount; ++b) {
            CHECK(s.branchStrength(ag, static_cast<Branch>(b)) >= 1);
            share += at(ag.staffing, b);
        }
        CHECK(std::abs(share - 1) < 1e-9);
        int supervisors = 0;
        for (const auto& p : s.w.people) supervisors += p.agency == ag.id && p.rank > 0;
        CHECK(supervisors >= 3);
    }
    CHECK(tiers.size() == static_cast<size_t>(AgencyTier::Count));

    // The Director appoints the chief only. The chief chooses everybody below, and an able chief chooses better.
    for (Id k = 1; k < sizeOf(s.w.agencies[0].positions); ++k) {
        CHECK(s.apply(cmd(CommandType::DismissLeader, 0, k)).find("chooses deputies") != std::string::npos);
        CHECK(s.apply(cmd(CommandType::AppointLeader, 0, k, s.w.agencies[0].positions[0].holder)).find("chooses deputies") !=
              std::string::npos);
    }
    {
        double quality[2] = {};
        for (const bool able : {false, true}) {
            Simulation d = s;
            const Id boss = d.w.agencies[0].positions[0].holder;
            Official& o = at(d.w.officials, boss);
            o.leadership = o.integrity = able ? 1 : 0;
            at(d.w.people, o.person).ageYears = 45; // not about to retire
            for (auto& other : d.w.officials)       // the capable are not the flatterers
                if (other.id != boss) other.loyalty = 1 - other.leadership;
            for (auto& p : d.w.agencies[0].positions)
                if (p.role != PostRole::Chief) p.holder = kNone, p.since = d.w.now;
            const auto lower = [&](const auto& check) {
                int n = 0;
                for (const auto& p : d.w.agencies[0].positions) n += p.role != PostRole::Chief && check(p);
                return n;
            };
            d.advance(5 * kDay);
            CHECK(lower([](const Position& p) { return p.holder == kNone || p.acting; }) == 0);
            for (const auto& p : d.w.agencies[0].positions)
                if (p.role != PostRole::Chief) quality[able] += at(d.w.officials, p.holder).leadership;

            // Without a chief, vacancies are only covered. The next chief settles them.
            CHECK(d.apply(cmd(CommandType::DismissLeader, 0, 0)).empty());
            d.w.agencies[0].positions[1].holder = kNone;
            d.advance(10 * kDay); // long enough for a post left by the acting chief to be covered in turn
            CHECK(d.w.agencies[0].positions[0].acting && d.w.agencies[0].positions[1].acting);
            const Id next = d.w.agencies[0].positions[0].holder;
            at(d.w.people, at(d.w.officials, next).person).ageYears = 45;
            CHECK(d.apply(cmd(CommandType::AppointLeader, 0, 0, next)).empty());
            d.advance(20 * kDay);
            CHECK(lower([](const Position& p) { return p.holder == kNone || p.acting; }) == 0);
        }
        CHECK(quality[1] > quality[0]);
    }

    // The Director reshapes a department; transfers and recruitment carry it out over the following months.
    const int before = s.branchStrength(s.w.agencies[0], Branch::Investigation);
    const double share = s.w.agencies[0].staffing[idx(Branch::Investigation)];
    CHECK(s.apply(cmd(CommandType::SetStaffing, 0, static_cast<Id>(Branch::Investigation), kNone, share + 0.1)).empty());
    double total = 0;
    for (double x : s.w.agencies[0].staffing) total += x;
    CHECK(std::abs(total - 1) < 1e-9);
    CHECK(s.branchStrength(s.w.agencies[0], Branch::Investigation) == before); // nobody moves overnight
    s.advanceTo(120 * kDay);
    CHECK(s.branchStrength(s.w.agencies[0], Branch::Investigation) > before);

    const auto refused = [](const std::function<void(OrganisationDef&)>& spoil, const char* why) {
        Scenario sc = scenario();
        spoil(sc.agencies[0].organisation);
        Simulation x;
        const std::string problem = x.create(sc, 1);
        if (problem.find(why) == std::string::npos) std::printf("  expected '%s', got '%s'\n", why, problem.c_str());
        return problem.find(why) != std::string::npos;
    };
    CHECK(refused([](auto& o) { o.tier = "galactic"; }, "unknown tier"));
    CHECK(refused([](auto& o) { o.staffing["catering"] = 1; }, "unknown branch"));
    CHECK(refused([](auto& o) { o.staffing["patrol"] = -1; }, "negative share"));
    CHECK(refused([](auto& o) { o.divisions.push_back(o.divisions.at(0)); }, "two divisions"));
    CHECK(refused([](auto& o) { o.districts.push_back({"Nowhere Command", "atlantis"}); }, "unknown district"));
    CHECK(refused([](auto& o) { o.academyDays = 0; }, "unusable length"));
    CHECK(refused([](auto& o) { o.deputies.resize(80, {"Deputy", {"patrol"}}); }, "more leaders"));
}

/// The working day: each kind of duty happens, in order, and calls interrupt it.
void operations() {
    Simulation s;
    CHECK(s.create(scenario(), 12).empty());
    std::set<Duty> seen;
    int working = 0, away = 0;
    for (int step = 0; step < 6 * 24 * 10; ++step) { // ten days, looked at every ten minutes
        s.advance(10 * kMinute);
        for (const auto& u : s.w.units) {
            if (u.status == UnitStatus::OffDuty) continue;
            seen.insert(u.duty);
            ++working;
            if (u.shiftEnds < u.shiftStart || (u.incident != kNone && u.duty != Duty::Response)) CHECK(false);
            for (Id p : u.crew) away += at(s.w.people, p).leaveUntil > s.w.now || !at(s.w.people, p).onDuty;
        }
    }
    CHECK(working > 1000 && away == 0); // nobody on leave or off duty is in a crew
    for (Duty d : {Duty::Briefing, Duty::Equipment, Duty::Patrol, Duty::Response, Duty::Community, Duty::Reports, Duty::Break,
                   Duty::Standby})
        CHECK(seen.count(d));

    // Over three months every duty takes time in the police service, and the routine is kept.
    s.advanceTo(90 * kDay);
    for (const auto& ag : s.w.agencies) {
        const OperationsStats& o = ag.ops;
        for (int d = 0; d < kDutyCount; ++d)
            if (ag.id == 0) CHECK(at(o.minutes, d) > 0);
        CHECK(o.briefings > 0 && o.community > 0 && o.services > 0);
        CHECK(o.breaks > 4 * o.missedBreaks);
        CHECK(o.handovers > 4 * o.missedHandovers); // missed when a crew is still out on a call
        CHECK(o.reportsDue > 0 && o.reportsFiled > 0.7 * o.reportsDue);
        CHECK(ag.equipment > 0 && ag.equipment <= 1 && ag.backlog >= 0);
    }
    // Vehicles go in for service and come back.
    int serviced = 0;
    for (const auto& v : s.w.vehicles) {
        serviced += v.lastService > 0;
        if (v.status == VehicleStatus::Servicing) CHECK(v.unit == kNone);
    }
    CHECK(serviced > 0);

    // A call interrupts whatever a crew is doing, and leaves a report to write.
    Simulation q;
    CHECK(q.create(quiet(), 12).empty());
    q.advanceTo(2 * kDay + 11 * kHour);
    const int due = q.w.agencies[0].ops.reportsDue;
    CHECK(q.apply(cmd(CommandType::TriggerIncident, q.typeIndex("property_crime"), 0, kNone, 0.4)).empty());
    bool responded = false;
    for (int k = 0; k < 24 * 60 && q.w.incidents.at(0).status != IncidentStatus::Resolved; ++k) {
        q.advance(kMinute);
        for (Id u : q.w.incidents[0].units) responded |= at(q.w.units, u).duty == Duty::Response;
    }
    CHECK(responded && q.w.incidents[0].status == IncidentStatus::Resolved);
    q.advance(kDay);
    CHECK(q.w.agencies[0].ops.reportsDue > due);
}

/// From application to retirement.
void careers() {
    Simulation s;
    CHECK(s.create(scenario(), 14).empty());
    // Follow the first recruits through the academy and probation.
    Id recruit = kNone;
    while (recruit == kNone && s.w.now < 360 * kDay) {
        s.advance(kDay);
        for (const auto& p : s.w.people)
            if (p.status == PersonStatus::Training && p.branch == Branch::Patrol && recruit == kNone) recruit = p.id;
    }
    CHECK(recruit != kNone);
    if (recruit == kNone) return;
    const Id employer = at(s.w.people, recruit).agency;
    const SimTime academy = at(s.w.agencies, employer).academyDays * kDay,
                  trial = at(s.w.agencies, employer).probationDays * kDay;
    const SimTime ends = at(s.w.people, recruit).statusUntil;
    CHECK(ends > s.w.now + academy - 2 * kDay && ends <= s.w.now + academy);
    at(s.w.people, recruit).skill = at(s.w.people, recruit).integrity = 0.95; // certain to pass
    s.advanceTo(ends - kDay);
    CHECK(at(s.w.people, recruit).status == PersonStatus::Training && at(s.w.people, recruit).unit == kNone);
    s.advanceTo(ends + kDay);
    CHECK(at(s.w.people, recruit).status == PersonStatus::Active && at(s.w.people, recruit).probationUntil == ends + trial);
    s.advanceTo(ends + trial + 2 * kDay);
    CHECK(at(s.w.people, recruit).probationUntil == 0 && at(s.w.people, recruit).rating > 0.7);

    // Three years: every step of a career happens somewhere.
    s.advanceTo(1080 * kDay);
    OperationsStats sum;
    int promoted = 0;
    for (const auto& ag : s.w.agencies) {
        const OperationsStats& o = ag.ops;
        sum.applicants += o.applicants, sum.graduates += o.graduates, sum.confirmed += o.confirmed, sum.reviews += o.reviews;
        sum.transfers += o.transfers, sum.retired += o.retired, sum.resigned += o.resigned, sum.coached += o.coached;
        promoted += ag.stats.promoted;
        CHECK(o.applicants >= ag.stats.hired - o.transfers && o.graduates <= ag.stats.hired);
        CHECK(ag.record.size() == 36);
    }
    CHECK(sum.applicants > 0 && sum.graduates > 0 && sum.confirmed > 0 && sum.reviews > 300 && sum.coached > 0);
    CHECK(sum.transfers > 0 && sum.retired > 0 && sum.resigned > 0 && promoted > 0);
    for (const auto& p : s.w.people) {
        if (p.status >= PersonStatus::Retired) CHECK(p.unit == kNone && !p.onDuty);
        if (p.status == PersonStatus::Training) CHECK(p.unit == kNone && p.rank == 0);
        if (p.probationUntil && p.status == PersonStatus::Active) CHECK(p.rank == 0); // nobody is promoted on probation
    }

    // A chief who reaches retirement age leaves, and the post is filled again.
    const Id chief = s.w.agencies[0].positions[0].holder;
    CHECK(chief != kNone);
    if (chief == kNone) return;
    const Id person = at(s.w.officials, chief).person;
    at(s.w.people, person).ageYears = 70;
    s.advance(31 * kDay);
    CHECK(at(s.w.people, person).status == PersonStatus::Retired && s.w.agencies[0].positions[0].holder != chief);
    s.advance(30 * kDay);
    CHECK(s.w.agencies[0].positions[0].holder != kNone);

    // The policies of the Director shape careers: training builds skill and costs money, welfare lifts morale and costs money.
    const auto year = [](Policy p, double level) {
        Scenario sc = quiet();
        sc.civilians = 30;
        Simulation x;
        CHECK(x.create(sc, 15).empty());
        CHECK(x.apply(policy(0, p, level)).empty());
        for (auto& o : x.w.officials) o.loyalty = o.directorTrust = 1, o.preferences.fill(0);
        x.advanceTo(360 * kDay);
        return std::pair{measure(x, 0), x.w.agencies[0]};
    };
    const auto [taught, taughtAgency] = year(Policy::TrainingInvestment, 1);
    const auto [untaught, untaughtAgency] = year(Policy::TrainingInvestment, 0);
    CHECK(taught.skill > untaught.skill + 0.01 && taughtAgency.spentTraining > untaughtAgency.spentTraining);
    const auto [cared, caredAgency] = year(Policy::StaffWelfare, 1);
    const auto [neglected, neglectedAgency] = year(Policy::StaffWelfare, 0);
    CHECK(cared.morale > neglected.morale + 0.03 && caredAgency.spentWelfare > neglectedAgency.spentWelfare);
}

/// Agencies share and dispute work, and a commission none of them controls looks over their shoulders.
void cooperation() {
    Simulation s;
    CHECK(s.create(scenario("metropolitan_region.json"), 17).empty());
    s.advanceTo(90 * kDay);
    int aid = 0, disputes = 0;
    for (const auto& ag : s.w.agencies) aid += ag.stats.mutualAid, disputes += ag.stats.disputes;
    CHECK(aid > 0 && disputes > 0);
    CHECK(!s.w.protocols.empty()); // repeated disputes end in a ruling
    const Oversight& o = s.w.oversight;
    CHECK(o.audits > 0 && o.spent > 0 && !o.recommendations.empty());
    for (const auto& v : s.w.investigations) {
        CHECK((v.agency == kNone) == v.oversight);
        if (v.accountability) CHECK(v.agency != v.subjectAgency); // nobody investigates themselves
        if (v.oversight) CHECK(v.accountability);
    }

    // The Director's own ruling decides who leads, and replaces an earlier one.
    const auto agency = [&](const char* key) {
        for (const auto& ag : s.w.agencies)
            if (ag.key == key) return ag.id;
        return kNone;
    };
    const Id police = agency("marine_police"), guard = agency("coast_guard"), type = s.typeIndex("vessel_distress");
    Id sea = kNone;
    for (const auto& d : s.w.districts)
        if (d.key == "saltmarsh") sea = d.id;
    for (Id lead : {guard, police}) {
        const Id other = lead == guard ? police : guard;
        CHECK(s.apply(cmd(CommandType::SetProtocol, lead, other, type)).empty());
        int valid = 0;
        for (const auto& p : s.w.protocols)
            valid += p.type == type && p.until > s.w.now && (p.lead == lead || p.lead == other) &&
                     (p.other == lead || p.other == other);
        CHECK(valid == 1);
        const size_t first = s.w.incidents.size();
        for (int k = 0; k < 3; ++k) {
            CHECK(s.apply(cmd(CommandType::TriggerIncident, type, sea, kNone, 0.4)).empty());
            s.advance(12 * kHour);
        }
        int led = 0, wrong = 0;
        for (size_t i = first; i < s.w.incidents.size(); ++i)
            if (s.w.incidents[i].type == type) led += s.w.incidents[i].lead == lead, wrong += s.w.incidents[i].lead == other;
        CHECK(led > wrong);
    }

    // Advice: the agency answers first. The Director can overrule a refusal once, at the price of the chief's trust.
    Simulation q;
    CHECK(q.create(quiet(), 18).empty());
    Recommendation r;
    r.id = 0, r.agency = 0, r.policy = Policy::Transparency, r.level = 0.95, r.text = "test";
    q.w.oversight.recommendations = {r};
    CHECK(!q.apply(cmd(CommandType::AnswerRecommendation, 0, 1)).empty()); // not answered yet
    q.w.oversight.recommendations[0].status = AdviceStatus::Rejected;
    const double trust = q.chief(q.w.agencies[0])->directorTrust, level = q.w.agencies[0].effective[idx(Policy::Transparency)];
    CHECK(q.apply(cmd(CommandType::AnswerRecommendation, 0, 1)).empty());
    CHECK(q.w.oversight.recommendations[0].status == AdviceStatus::Ordered);
    CHECK(q.chief(q.w.agencies[0])->directorTrust < trust && q.w.agencies[0].effective[idx(Policy::Transparency)] > level);
    CHECK(!q.apply(cmd(CommandType::AnswerRecommendation, 0, 0)).empty()); // settled

    // Funding buys audits, not verdicts.
    Simulation funded, starved;
    for (auto* x : {&funded, &starved}) {
        CHECK(x->create(quiet(), 19).empty());
        CHECK(x->apply(cmd(CommandType::SetOversightFunding, kNone, kNone, kNone, x == &funded)).empty());
        x->advanceTo(180 * kDay);
    }
    CHECK(funded.w.oversight.audits > 5 && starved.w.oversight.audits == 0 && starved.w.oversight.spent == 0);
}

/// A city saved before agencies had departments still loads, keeps its past and carries on.
void migration() {
    const std::string old = slurp("../../Tests/simulation/saves/version_1.json");
    CHECK(old.find("\"save_version\":1") != std::string::npos);
    Simulation s, again;
    const std::string problem = s.load(old);
    if (!problem.empty()) std::printf("  %s\n", problem.c_str());
    CHECK(problem.empty() && again.load(old).empty());
    if (!problem.empty()) return;
    CHECK(s.w.saveVersion == kSaveVersion && s.w.migratedFrom == 1 && s.w.now == 9 * kDay);
    CHECK(s.w.people.size() >= 110 && s.w.civilians.size() == 5);
    for (const auto& ag : s.w.agencies)
        for (int b = 0; b < kBranchCount; ++b) CHECK(s.branchStrength(ag, static_cast<Branch>(b)) >= 1);
    Simulation copy;
    CHECK(copy.load(s.save()).empty() && copy.save() == s.save()); // now an ordinary version 2 save
    s.advance(60 * kDay), again.advance(60 * kDay);
    CHECK(s.stateHash() == again.stateHash());
    for (const auto& ag : s.w.agencies) CHECK(ag.ops.briefings > 0 && ag.stats.resolved > 0);
    std::string broken = old;
    broken.replace(broken.find("\"agencies\":["), 12, "\"agencies\":7,\"x\":[");
    CHECK(!again.load(broken).empty());
}

/// The same city twice: on day 10 the same person becomes chief of police, able in one city and unable in the other. The chief
/// then chooses the deputies and commanders. Everything else is equal, so any difference comes from that one appointment.
struct Effect {
    AgencyMeasures good, bad; ///< totals count from the day of the appointment
};
std::vector<Effect> changeLeaders(int days, int seeds) {
    std::vector<Effect> all;
    for (int seed = 1; seed <= seeds; ++seed) {
        Effect e;
        for (const bool able : {true, false}) {
            Scenario sc = scenario();
            sc.civilians = 30; // residents matter little here and cost time
            Simulation s;
            CHECK(s.create(sc, static_cast<uint64_t>(seed)).empty());
            s.advanceTo(10 * kDay);
            Id successor = kNone;
            for (const auto& o : s.w.officials)
                if (o.agency == 0 && o.available && !s.postOf(at(s.w.people, o.person)) && successor == kNone) successor = o.id;
            CHECK(successor != kNone);
            if (successor == kNone) return all;
            Official& o = at(s.w.officials, successor);
            o.leadership = o.communication = o.crisis = o.integrity = o.traits[1] = able ? 0.9 : 0.2;
            at(s.w.people, o.person).ageYears = 45; // not about to retire
            CHECK(s.apply(cmd(CommandType::AppointLeader, 0, 0, successor)).empty());
            const AgencyMeasures from = measure(s, 0);
            s.advance(days * kDay);
            AgencyMeasures m = measure(s, 0);
            m.left -= from.left, m.responses -= from.responses, m.resolved -= from.resolved, m.balance -= from.balance;
            m.responseMinutes -= from.responseMinutes, m.closingMinutes -= from.closingMinutes;
            (able ? e.good : e.bad) = m;
        }
        all.push_back(e);
    }
    return all;
}
/// Mean advantage of the able leaders. `every` asks that the sign is the same in each city.
double advantage(const std::vector<Effect>& all, const std::function<double(const AgencyMeasures&)>& of, bool every = false) {
    double sum = 0;
    for (const auto& e : all) {
        const double d = of(e.good) - of(e.bad);
        if (every) CHECK(d > 0);
        sum += d;
    }
    return sum / static_cast<double>(all.size());
}
double closing(const AgencyMeasures& m) { return -m.closingMinutes / std::max(1, m.resolved); } ///< higher is better

void effects30() { // a month: the tone changes, the institution hardly does
    const auto e = changeLeaders(30, 4);
    CHECK(advantage(e, [](const auto& m) { return m.command; }, true) > 0.1);
    const double morale = advantage(e, [](const auto& m) { return m.morale; }, true);
    CHECK(morale > 0.02 && morale < 0.2);
    CHECK(advantage(e, closing) > 0);
    CHECK(std::abs(advantage(e, [](const auto& m) { return m.skill; })) < 0.02);
    CHECK(std::abs(advantage(e, [](const auto& m) { return static_cast<double>(m.strength); })) <= 2);
}
void effects90() { // a season: morale, standing and the pace of work follow
    const auto e = changeLeaders(90, 4);
    CHECK(advantage(e, [](const auto& m) { return m.command; }, true) > 0.2);
    CHECK(advantage(e, [](const auto& m) { return m.morale; }, true) > 0.12);
    CHECK(advantage(e, [](const auto& m) { return m.reputation; }, true) > 0.05);
    CHECK(advantage(e, closing, true) > 5);
    CHECK(advantage(e, [](const auto& m) { return m.confidence; }) > 0);
}
void effects365() { // a year: staffing, skill, public confidence and the budget as well
    const auto e = changeLeaders(365, 4);
    CHECK(advantage(e, [](const auto& m) { return m.morale; }, true) > 0.2);
    CHECK(advantage(e, [](const auto& m) { return m.reputation; }, true) > 0.2);
    CHECK(advantage(e, [](const auto& m) { return m.skill; }, true) > 0.02);
    CHECK(advantage(e, [](const auto& m) { return m.confidence; }, true) > 0.05);
    CHECK(advantage(e, [](const auto& m) { return static_cast<double>(-m.left); }) > 2);
    CHECK(advantage(e, closing, true) > 8);
    CHECK(advantage(e, [](const auto& m) { return m.balance; }, true) > 100000);
    CHECK(advantage(e, [](const auto& m) { return -m.backlog; }) > 100);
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
                                                                    {"region", region},
                                                                    {"organisation", organisation},
                                                                    {"operations", operations},
                                                                    {"careers", careers},
                                                                    {"cooperation", cooperation},
                                                                    {"migration", migration},
                                                                    {"effects_30", effects30},
                                                                    {"effects_90", effects90},
                                                                    {"effects_365", effects365}};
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
