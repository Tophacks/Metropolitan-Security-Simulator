// SPDX-License-Identifier: Apache-2.0
// A city laid out from an imported map: Town12. Its streets bend, climb, end in stop signs or signals, and some run one way.
#include "Institutions/Fleet.h"
#include "World/Simulation.h"
#include "World/Street.h"
#include "World/View.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

using namespace metro;

namespace {

int failures = 0, checks = 0;
std::string dataFolder;
#define CHECK(cond)                                                                                                              \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(cond)) ++failures, failures < 30 ? std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond) : 0;             \
    } while (0)

std::string slurp(const std::string& name) {
    std::ifstream f(dataFolder + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
Scenario bare() {
    Scenario s;
    CHECK(loadScenario(slurp("town12.json"), slurp("incident_types.json"), s).empty());
    CHECK(s.map == "town12" && s.regional());
    return s;
}
Scenario town() {
    Scenario s = bare();
    const std::string problem = attachMap(slurp("maps/town12.json"), s);
    if (!problem.empty()) std::printf("  %s\n", problem.c_str());
    CHECK(problem.empty());
    return s;
}

/// Every road leads somewhere, and every vehicle can get from any junction to any other without driving against a one-way street.
void layout() {
    Simulation s;
    CHECK(s.create(bare(), 1) != ""); // a map that is not loaded is an error, not an empty city
    CHECK(s.create(town(), 1).empty());
    const World& w = s.w;
    CHECK(sizeOf(w.nodes) == 656 && sizeOf(w.edges) == 1103 && sizeOf(w.buildings) > 7000);
    int oneWay = 0, signals = 0, stops = 0;
    for (const auto& n : w.nodes) signals += n.control == Control::Signals, stops += n.control == Control::Stop;
    CHECK(signals == 320 && stops == 250);
    for (const auto& e : w.edges) {
        oneWay += e.oneWay();
        CHECK(e.points.size() >= 2 && e.length > 0.5 && e.points.back().s == e.length);
        const RoadSpot a = roadSpot(e, 0, 0), b = roadSpot(e, e.length, 0);
        CHECK(a.x == e.points.front().x && std::abs(b.y - e.points.back().y) < 1e-9);
        CHECK(e.points.front().kerb[0] > 0);
    }
    CHECK(oneWay > 50);
    for (const bool forwards : {true, false}) { // reachable from the first junction, and able to reach it
        std::vector<char> seen(w.nodes.size());
        std::vector<Id> open{0};
        seen[0] = 1;
        while (!open.empty()) {
            const Id n = open.back();
            open.pop_back();
            for (Id id : at(w.nodes, n).edges) {
                const Edge& e = at(w.edges, id);
                if (e.oneWay() && (e.from == n) != forwards) continue;
                const Id next = e.from == n ? e.to : e.from;
                if (!at(seen, next)) at(seen, next) = 1, open.push_back(next);
            }
        }
        CHECK(std::count(seen.begin(), seen.end(), 1) == sizeOf(w.nodes));
    }
    for (const auto& f : w.scenario.facilities) {
        const auto b = std::find_if(w.buildings.begin(), w.buildings.end(), [&](const Building& o) { return o.name == f.name; });
        CHECK(b != w.buildings.end());
        if (b != w.buildings.end()) CHECK(at(w.districts, b->district).key == f.district && b->model == kNone);
    }
    for (const auto& b : w.buildings) { // the door is in the wall that faces the building's street
        const RoadFoot door = roadFoot(w, at(w.edges, b.street), b.doorX, b.doorY),
                       middle = roadFoot(w, at(w.edges, b.street), b.x, b.y);
        CHECK(door.away < middle.away + 1);
        CHECK(std::hypot(b.doorX - b.x, b.doorY - b.y) < std::hypot(b.width, b.depth) / 2 + 0.05);
    }
}

/// The morning rush: vehicles keep to the road surface, to their side and to one-way streets, and nobody jumps.
void streets() {
    Simulation s;
    CHECK(s.create(town(), 5).empty());
    s.advance(7 * kHour + 30 * kMinute);
    struct Last {
        double x = 0, y = 0, z = 0;
        int seen = 0;
    };
    std::map<Id, Last> cars;
    int driving = 0, jumps = 0, wrong = 0, off = 0, sunk = 0, wrongSide = 0;
    double worst = 0;
    for (int t = 1; t <= 900; ++t) {
        s.advance(1);
        for (const auto& v : s.w.vehicles) {
            if (v.mover == kNone || isVessel(v.kind)) continue;
            const Mover& m = at(s.w.movers, v.mover);
            double x, y, h, z;
            s.vehiclePosition(v, x, y, h, &z);
            ++driving;
            auto [it, fresh] = cars.try_emplace(v.id);
            if (!fresh && it->second.seen == t - 1) {
                const double d = std::hypot(x - it->second.x, y - it->second.y);
                worst = std::max(worst, d);
                jumps += d > 33.4 * 1.5; // metres in one second: the fastest road, with the siren on
            }
            it->second = {x, y, z, t};
            if (m.stage != Stage::Network || m.step >= sizeOf(m.path)) continue;
            const Edge& e = at(s.w.edges, at(m.path, m.step));
            wrong += e.oneWay() && m.node != e.from;
            if (s.w.now - m.entered < 6) continue; // still crossing the junction before it
            const RoadFoot f = roadFoot(s.w, e, x, y);
            if (f.along < 1 || f.along > e.length - 1) continue; // entering the next one
            const RoadSpot line = roadSpot(e, f.along, 0);
            const double right = (x - line.x) * -std::sin(line.heading) + (y - line.y) * std::cos(line.heading);
            const int side = m.node == e.from ? 0 : 1;
            off += f.away > roadColumn(e, f.along, true, side) + 0.3;
            wrongSide += (side ? -right : right) < -0.3 && m.swerves.empty(); // unless they go round something
            sunk += std::abs(z - line.z) > 0.6;
        }
    }
    std::printf(
        "  %d vehicle seconds, %.1f m at most in one second; %d jumps, %d against one-way, %d off the road, %d on the wrong "
        "side, %d off the ground\n",
        driving, worst, jumps, wrong, off, wrongSide, sunk);
    CHECK(driving > 20000);
    CHECK(jumps == 0);
    CHECK(wrong == 0);
    CHECK(off == 0);
    CHECK(wrongSide == 0);
    CHECK(sunk == 0);
}

/// Parked vehicles stand in real spaces, one in each, and people and things are at the height of the ground.
void ground() {
    Simulation s;
    CHECK(s.create(town(), 9).empty());
    CHECK(sizeOf(s.w.lots) == 4115);
    s.advance(kDay + 11 * kHour);
    std::set<Id> taken;
    int kerbside = 0;
    for (const auto& v : s.w.vehicles) {
        if (v.mover != kNone || v.place.kind != PlaceKind::Space) continue;
        CHECK(taken.insert(v.place.id).second);
        double x, y, h, z = 0;
        s.vehiclePosition(v, x, y, h, &z);
        CHECK(z > 250 && z < 420);
        kerbside += v.place.id < sizeOf(s.w.lots);
    }
    CHECK(kerbside > 50);
    for (const auto& c : s.w.civilians) {
        if (c.state == CivilianState::Deceased) { // the dead are no longer anywhere in the streets
            CHECK(c.body.at.kind == PlaceKind::None && c.body.mover == kNone && c.mover == kNone);
            continue;
        }
        double x, y, h, z = 0;
        s.bodyPosition(c.body, x, y, h, &z);
        CHECK(z > 250 && z < 420);
    }
    const std::string map = mapJson(s);
    Json parsed;
    std::string error;
    CHECK(parseJson(map, parsed, error));
    CHECK(map.find("\"map\":\"town12\"") != std::string::npos && map.find("\"course\":[") != std::string::npos);
}

/// A week with incidents: agencies answer, damage and repair work, and a saved or replayed week is the same week.
void week() {
    Simulation s;
    CHECK(s.create(town(), 7).empty());
    s.advance(4 * kDay);
    const std::string middle = s.save();
    Simulation loaded;
    CHECK(loaded.load(middle).empty());
    CHECK(loaded.stateHash() == s.stateHash());
    s.advance(3 * kDay);
    loaded.advance(3 * kDay);
    CHECK(loaded.stateHash() == s.stateHash());
    Simulation again;
    CHECK(again.create(town(), 7).empty());
    again.advance(7 * kDay);
    CHECK(again.stateHash() == s.stateHash());
    int closed = 0, answered = 0;
    for (const auto& i : s.w.incidents) closed += i.status == IncidentStatus::Resolved;
    for (const auto& a : s.w.agencies) answered += a.stats.responses > 0;
    CHECK(closed > 40 && answered >= 4);
    CHECK(!s.w.damages.empty());
    CHECK(s.w.regional.enabled && !s.w.regional.networks.empty());
    // A prop that is struck is one that the map has.
    for (const auto& d : s.w.damages)
        if (d.kind == TargetKind::Prop) CHECK(hasProp(at(s.w.edges, d.target), d.cell));
}

/// People who meet on the pavement step aside for one another, and looking at them changes nothing.
void room() {
    Simulation s;
    CHECK(s.create(town(), 3).empty());
    s.advance(8 * kHour + 30 * kMinute);
    const World& w = s.w;
    int walking = 0, within = 0;
    const uint64_t before = s.stateHash();
    for (Id n = 0; n < sizeOf(w.nodes); n += 9) {
        const auto seen = visibleEntities(s, at(w.nodes, n).x, at(w.nodes, n).y, EntityBudget{});
        for (const auto& a : seen)
            for (const auto& b : seen)
                if (a.person && b.person && a.key < b.key && a.moving && b.moving && std::abs(a.z - b.z) < 1.5)
                    within += std::hypot(a.x - b.x, a.y - b.y) < 0.3;
        for (const auto& a : seen) walking += a.person && a.moving;
    }
    CHECK(walking > 100);
    CHECK(within == 0);
    CHECK(s.stateHash() == before); // whoever looks changes nothing
}

/// A damaged map file is refused with a reason.
void refusals() {
    const std::string good = slurp("maps/town12.json");
    const auto refused = [&](const std::string& what, const std::string& with, const char* reason) {
        std::string text = good;
        const size_t at = text.find(what);
        CHECK(at != std::string::npos);
        if (at == std::string::npos) return;
        text.replace(at, what.size(), with);
        Scenario s = bare();
        const std::string problem = attachMap(text, s);
        if (problem.find(reason) == std::string::npos) std::printf("  '%s' instead of '%s'\n", problem.c_str(), reason);
        CHECK(problem.find(reason) != std::string::npos && !s.layout);
    };
    refused("\"key\": \"town12\"", "\"key\": \"elsewhere\"", "needs 'town12'");
    refused("\"control\":\"signals\"", "\"control\":\"magic\"", "unknown control");
    refused("\"a\":0,\"b\":", "\"a\":99999,\"b\":", "no two ends");
    refused("\"lanes\":[1,1]", "\"lanes\":[0,1]", "no lanes");
    refused("\"facility\":\"Metropolitan Police Headquarters\"", "\"facility\":\"\"", "no building for");
    refused("\"district\":\"fernhill\"", "\"district\":\"atlantis\"", "unknown district");
    refused("]", "", "map:");
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::map<std::string, void (*)()> groups{{"layout", layout}, {"streets", streets}, {"ground", ground},
                                                   {"week", week},     {"room", room},       {"refusals", refusals}};
    const auto g = groups.find(argv[2]);
    if (g == groups.end()) return 2;
    g->second();
    std::printf("%s: %d checks, %d failed\n", argv[2], checks, failures);
    return failures ? 1 : 0;
}
