// SPDX-License-Identifier: Apache-2.0
// What units are given to do and what becomes of it: in an ordinary city, and under a player who commands groups of them.
#include "Institutions/Fleet.h"
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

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
Scenario plan(double rate = 1) {
    Scenario s;
    CHECK(loadScenario(slurp("town12.json"), slurp("incident_types.json"), s).empty());
    CHECK(attachMap(slurp("maps/town12.json"), s).empty());
    s.tuning.incidentRate *= rate;
    return s;
}
Command order(CommandType type, Id a = kNone, Id b = kNone, Id c_ = kNone, double x = 0) {
    Command c;
    c.type = type, c.a = a, c.b = b, c.c = c_, c.x = x;
    return c;
}
Simulation city(uint64_t seed, double rate = 1) {
    Simulation s;
    CHECK(s.create(plan(rate), seed).empty());
    CHECK(s.apply(order(CommandType::CommandTogether)).empty());
    return s;
}

/// Three busy days: every unit on its way has a task, every task ends in some way, and the books agree.
void ledger() {
    Simulation s = city(5, 2);
    CHECK(!s.apply(order(CommandType::CommandTogether)).empty()); // once is enough
    Simulation copy;
    std::map<Id, Assignment> ended;
    for (int minute = 0; minute < 3 * 1440; ++minute) {
        s.advance(kMinute);
        for (const auto& u : s.w.units) {
            const Assignment* a = s.assignmentOf(u.id);
            if (u.status == UnitStatus::Responding) {
                CHECK(a && a->kind == AssignmentKind::Respond && a->incident == u.incident);
            } else if (u.status == UnitStatus::Transporting) {
                CHECK(a && a->kind == AssignmentKind::Transport);
            } else if (u.status == UnitStatus::OffDuty) {
                CHECK(!a);
            }
            CHECK(!a || (a->unit == u.id && a->vehicle == u.vehicle && a->result == TaskResult::Open));
        }
        for (const auto& a : s.w.tasking.log)
            if (a.result != TaskResult::Open) ended[a.id] = a;
        if (minute == 1440) CHECK(copy.load(s.save()).empty());
    }
    const Tasking& k = s.w.tasking;
    int given = 0, over = 0, open = 0;
    for (const auto& kind : k.stats.results) given += kind[0], over += kind[1] + kind[2] + kind[3];
    for (Id a : k.open) open += a != kNone;
    CHECK(given == k.next && given == over + open);
    CHECK(sizeOf(ended) == over);
    for (const auto& [id, a] : ended) {
        CHECK(a.ended >= a.began && (!a.arrived || (a.arrived >= a.began && a.arrived <= a.ended)));
        CHECK((a.result == TaskResult::Completed) == (a.reason == TaskReason::None));
        CHECK(a.result != TaskResult::Completed || a.arrived);
    }
    for (size_t i = 1; i < k.log.size(); ++i) CHECK(k.log[i].id == k.log[i - 1].id + 1);
    CHECK(k.log.size() < 2 * kAssignmentsKept);
    const auto& r = k.stats.results[idx(AssignmentKind::Respond)];
    std::printf("  %d tasks: %d calls, of which %d reached, %d broken off, %d failed; %d new routes, %.1f min to a scene\n",
                given, r[0], r[1], r[2], r[3], k.stats.recoveries, k.stats.reactionSeconds / 60 / std::max(1, r[1]));
    double lowest = 1;
    for (const auto& v : s.w.vehicles)
        if (v.agency != kNone) lowest = std::min(lowest, s.fuelOf(v.id));
    std::printf("  %d times at the pump for %.0f litres, lowest tank at the end %.0f%%\n", k.stats.refills, k.stats.litres,
                100 * lowest);
    CHECK(k.stats.refills > 20 && k.stats.litres > 200 && lowest > 0.06);
    CHECK(r[0] > 60 && r[1] > 0.75 * r[0] && r[3] < 0.05 * r[0]);
    CHECK(stateJson(s).find("\"assignments\"") != std::string::npos);

    copy.advanceTo(s.w.now);
    CHECK(copy.stateHash() == s.stateHash());
    Simulation again;
    World from = s.w;
    from.scenario.layout = plan().layout;
    CHECK(again.rebuild(from).empty());
    CHECK(again.stateHash() == s.stateHash());
}

/// Metres to the scene as the crow flies.
double remaining(const Simulation& s, const Unit& u) {
    double x, y, h;
    s.vehiclePosition(at(s.w.vehicles, u.vehicle), x, y, h);
    const Node& n = at(s.w.nodes, at(s.w.incidents, u.incident).node);
    return std::hypot(n.x - x, n.y - y);
}

/// A crew can do nothing more on its way to a call: the task fails for that reason, and others go.
void unavailable() {
    int tried = 0, replaced = 0;
    for (uint64_t seed = 1; seed <= 6; ++seed) {
        Simulation s = city(seed, 2);
        s.advance(8 * kHour);
        for (int k = 0; k < 3000 && tried < static_cast<int>(seed); ++k) {
            s.advance(20);
            for (const auto& u : s.w.units) {
                if (u.status != UnitStatus::Responding || u.mover == kNone || !s.assignmentOf(u.id)) continue;
                const Id unit = u.id, incident = u.incident, task = s.assignmentOf(unit)->id;
                if (at(s.w.incidents, incident).units.size() != 1 || remaining(s, u) < 400) continue;
                for (Id p : u.crew) at(s.w.people, p).status = PersonStatus::Injured;
                s.advance(2 * kMinute);
                const auto a = std::find_if(s.w.tasking.log.begin(), s.w.tasking.log.end(),
                                            [&](const Assignment& q) { return q.id == task; });
                CHECK(a != s.w.tasking.log.end() && a->result == TaskResult::Failed && a->reason == TaskReason::CrewUnfit);
                CHECK(at(s.w.units, unit).incident != incident);
                ++tried;
                replaced += std::any_of(s.w.tasking.log.begin(), s.w.tasking.log.end(), [&](const Assignment& q) {
                    return q.incident == incident && q.id > task && q.unit != unit;
                });
                break;
            }
        }
    }
    std::printf("  %d crews could not go on, %d times others went at once\n", tried, replaced);
    CHECK(tried >= 5 && replaced >= tried - 1);
}

/// A crew that stops on its way for no reason that anybody knows: it is noticed, sent another way, and gets there.
void stuck() {
    physics::Progress p;
    CHECK(!p.none(500, 0, 25, 60) && !p.none(490, 50, 25, 60)); // a little nearer is not enough
    CHECK(p.none(480, 60, 25, 60) && !p.none(300, 110, 25, 60) && !p.none(320, 160, 25, 60) && p.none(310, 170, 25, 60));
    for (const double wanted : {0.3, 3.0, -2.5, 6.0}) { // arrives by the shorter way, and not too far
        physics::Slew m{1, 0};
        const double way = std::remainder(wanted - 1, 6.283185307179586);
        double turned = 0;
        for (int k = 0; k < 400; ++k) {
            const physics::Slew n = physics::slew(m, wanted, 0.5, 0.5, 0.05);
            CHECK(std::abs(n.rate) <= 0.5 + 1e-9 && (n.rate == 0 || std::abs(n.rate - m.rate) <= 0.025 + 1e-9));
            turned += std::remainder(n.angle - m.angle, 6.283185307179586), m = n;
            CHECK(std::abs(turned) < std::abs(way) + 0.02);
        }
        CHECK(std::abs(std::remainder(m.angle - wanted, 6.283185307179586)) < 1e-3);
    }
    int tried = 0, arrived = 0, moved = 0;
    for (uint64_t seed = 1; seed <= 4; ++seed) {
        Simulation s = city(seed, 2);
        s.advance(8 * kHour);
        for (int k = 0; k < 3000 && tried < static_cast<int>(seed); ++k) {
            s.advance(20);
            for (const auto& u : s.w.units) {
                if (u.status != UnitStatus::Responding || u.mover == kNone || isAircraft(at(s.w.vehicles, u.vehicle).kind) ||
                    isVessel(at(s.w.vehicles, u.vehicle).kind) || remaining(s, u) < 400)
                    continue;
                const Id unit = u.id, task = s.assignmentOf(unit)->id, incident = u.incident;
                ++at(s.w.movers, u.mover).generation; // its next step never comes
                const int before = s.w.tasking.stats.recoveries;
                ++tried;
                s.advance(18 * kMinute); // to the end of the street, then twelve without getting nearer
                moved += s.w.tasking.stats.recoveries > before || at(s.w.units, unit).incident != incident;
                s.advance(30 * kMinute);
                for (const auto& q : s.w.tasking.log)
                    if (q.id == task) arrived += q.arrived > 0 || q.result != TaskResult::Open;
                break;
            }
        }
    }
    std::printf("  %d crews stopped for no reason, %d were noticed, %d came to an end\n", tried, moved, arrived);
    CHECK(tried == 4 && moved == tried && arrived == tried);
}

/// The same for boats and helicopters. One is held where it is by hand, again and again; nobody tells the crew.
void aloft() {
    int boats = 0, noticed = 0, came = 0;
    for (uint64_t seed = 1; seed <= 12 && boats < 3; ++seed) {
        Scenario coast;
        CHECK(loadScenario(slurp("metropolitan_region.json"), slurp("incident_types.json"), coast).empty());
        Simulation s;
        CHECK(s.create(coast, seed).empty() && s.apply(order(CommandType::CommandTogether)).empty());
        s.advance(8 * kHour);
        for (int k = 0; k < 1500 && boats < 3; ++k) {
            s.advance(20);
            const auto far = [&](const Unit& q) {
                double x, y, h;
                s.vehiclePosition(at(s.w.vehicles, q.vehicle), x, y, h);
                const Id node = s.assignmentOf(q.id)->node;
                return node != kNone && std::hypot(x - at(s.w.nodes, node).x, y - at(s.w.nodes, node).y) > 400;
            };
            const auto u = std::find_if(s.w.units.begin(), s.w.units.end(), [&](const Unit& q) {
                return q.mover != kNone && q.vehicle != kNone && isVessel(at(s.w.vehicles, q.vehicle).kind) &&
                       s.assignmentOf(q.id) && far(q);
            });
            if (u == s.w.units.end()) continue;
            const Id unit = u->id, task = s.assignmentOf(unit)->id;
            ++at(s.w.movers, u->mover).generation; // its next step never comes
            const int before = s.w.tasking.stats.recoveries;
            ++boats;
            s.advance(18 * kMinute);
            noticed += s.w.tasking.stats.recoveries > before;
            s.advance(40 * kMinute);
            for (const auto& q : s.w.tasking.log)
                if (q.id == task) came += q.arrived > 0 || q.result != TaskResult::Open;
            break;
        }
    }
    std::printf("  %d boats stopped for no reason, %d were noticed, %d came to an end\n", boats, noticed, came);
    CHECK(boats >= 1 && noticed == boats && came == boats);

    int flights = 0, seen = 0, home = 0;
    for (uint64_t seed = 1; seed <= 6 && flights < 3; ++seed) {
        Simulation s = city(seed, 2);
        for (Id a = 0; a < sizeOf(s.w.agencies); ++a)
            if (at(s.w.agencies, a).key == "metropolitan_police")
                CHECK(s.apply(order(CommandType::EstablishAirService, a, 1)).empty());
        size_t held = s.w.aviation.fleet.size();
        for (int k = 0; k < 3 * 1440 && held == s.w.aviation.fleet.size(); ++k) {
            s.advance(kMinute);
            for (size_t i = 0; i < s.w.aviation.fleet.size(); ++i) {
                const Aircraft& a = s.w.aviation.fleet[i];
                const Id u = at(s.w.vehicles, a.vehicle).unit;
                if (a.phase == FlightPhase::Cruising && u != kNone && s.assignmentOf(u) &&
                    std::hypot(a.body.x - a.tx, a.body.y - a.ty) > 800)
                    held = i;
            }
        }
        if (held == s.w.aviation.fleet.size()) continue;
        const physics::FlightBody where = s.w.aviation.fleet[held].body;
        const double height = s.w.aviation.fleet[held].height;
        const int before = s.w.tasking.stats.recoveries;
        ++flights;
        for (int t = 0; t < 8 * kMinute; ++t) {
            s.advance(1);
            s.w.aviation.fleet[held].body.x = where.x, s.w.aviation.fleet[held].body.y = where.y;
        }
        seen += s.w.tasking.stats.recoveries > before && s.w.aviation.fleet[held].height > height;
        for (int t = 0; t < 3 * kHour && s.w.aviation.fleet[held].phase != FlightPhase::Parked; t += 60) s.advance(60);
        home += s.w.aviation.fleet[held].phase == FlightPhase::Parked;
    }
    std::printf("  %d helicopters held in the air, %d were noticed, %d landed afterwards\n", flights, seen, home);
    CHECK(flights >= 2 && seen == flights && home == flights);
}

/// A group waits near an incident until it is sent in: close, not in the way, and not taken for anything else.
void staging() {
    Simulation s = city(3);
    s.advance(9 * kHour);
    CHECK(s.apply(order(CommandType::BeginCampaign)).empty());
    std::vector<Id> cars;
    for (int k = 0; k < 3 * 1440 && cars.size() < 3; ++k) {
        s.advance(kMinute), cars.clear();
        for (const auto& v : s.w.vehicles)
            if (bool later; cars.size() < 3 && v.kind == VehicleKind::PatrolCar && v.agency == 0 && v.unit != kNone &&
                            s.cannotGo(v.id, later).empty() && at(s.w.units, v.unit).incident == kNone &&
                            at(s.w.units, v.unit).shiftEnds - s.w.now > 3 * kHour)
                cars.push_back(v.id);
    }
    CHECK(cars.size() == 3);
    if (cars.size() != 3) return;
    for (Id v : cars) CHECK(s.apply(order(CommandType::GroupMember, 0, v)).empty());
    CHECK(!s.apply(order(CommandType::GroupTask, 0, static_cast<Id>(GroupOrder::Stage), 99999)).empty());
    Id type = kNone;
    for (Id i = 0; i < sizeOf(s.w.scenario.incidentTypes); ++i)
        if (at(s.w.scenario.incidentTypes, i).key == "violent_crime") type = i;
    const Id incident = sizeOf(s.w.incidents);
    CHECK(s.apply(order(CommandType::TriggerIncident, type, 0, kNone, 0.9)).empty());
    for (int k = 0; k < 60 && at(s.w.incidents, incident).lead == kNone; ++k) s.advance(10);
    CHECK(s.apply(order(CommandType::GroupTask, 0, static_cast<Id>(GroupOrder::Stage), incident)).empty());
    Simulation copy;
    CHECK(copy.load(s.save()).empty());
    int waited = 0, elsewhere = 0, moved = 0;
    std::map<Id, std::pair<double, double>> stands;
    for (int k = 0; k < 40 && !at(s.w.incidents, incident).closed; ++k) {
        s.advance(kMinute);
        for (Id v : cars) {
            const Id unit = at(s.w.vehicles, v).unit;
            if (unit == kNone) continue;
            const Unit& u = at(s.w.units, unit);
            elsewhere += u.incident != kNone && u.incident != incident;
            if (u.status != UnitStatus::Patrolling || u.mover != kNone) continue;
            double x, y, h;
            s.vehiclePosition(at(s.w.vehicles, v), x, y, h);
            const Node& there = at(s.w.nodes, at(s.w.incidents, incident).node);
            const double d = std::hypot(x - there.x, y - there.y);
            ++waited;
            CHECK(d > 60 && d < 760);
            const auto [was, fresh] = stands.try_emplace(v, x, y);
            moved += !fresh && std::hypot(was->second.first - x, was->second.second - y) > 1;
        }
    }
    std::printf("  three cars waited %d minutes near it, moved on %d times, were taken for something else %d times\n", waited,
                moved, elsewhere);
    CHECK(waited >= 15 && moved == 0 && elsewhere == 0);
    copy.advanceTo(s.w.now);
    CHECK(copy.stateHash() == s.stateHash());
    if (at(s.w.incidents, incident).closed) return;
    CHECK(s.apply(order(CommandType::GroupTask, 0, static_cast<Id>(GroupOrder::Respond), incident)).empty());
    int going = 0;
    for (Id v : cars)
        if (const Id u = at(s.w.vehicles, v).unit; u != kNone) going += at(s.w.units, u).incident == incident;
    CHECK(going >= 1);
}

/// Direct command belongs to Operations Mode alone.
void groups() {
    Simulation minister = city(3);
    minister.advance(kHour);
    CHECK(!minister.apply(order(CommandType::GroupMember, 0, 0)).empty());

    Simulation s = city(3);
    s.advance(9 * kHour); // a quiet morning: in a campaign most cars are damaged before long
    CHECK(s.apply(order(CommandType::BeginCampaign)).empty());
    std::vector<Id> cars, gone;
    const auto free = [&](const Vehicle& v) {
        bool later;
        return v.kind == VehicleKind::PatrolCar && v.agency == 0 && v.unit != kNone && s.cannotGo(v.id, later).empty() &&
               at(s.w.units, v.unit).incident == kNone;
    };
    // An hour in which there are enough free cars for a group and for whoever has to take a place in it.
    while (std::count_if(s.w.vehicles.begin(), s.w.vehicles.end(), free) < 8 && s.w.now < 3 * kDay) s.advance(kMinute);
    for (const auto& v : s.w.vehicles) {
        if (v.kind != VehicleKind::PatrolCar || v.agency != 0) continue;
        if (cars.size() < 3 && free(v))
            cars.push_back(v.id);
        else if (v.unit == kNone)
            gone.push_back(v.id);
    }
    CHECK(cars.size() == 3 && !gone.empty());
    if (cars.size() != 3 || gone.empty()) return;
    for (Id v : cars) CHECK(s.apply(order(CommandType::GroupMember, 1, v)).empty());
    CHECK(!s.apply(order(CommandType::GroupMember, 99, cars[0])).empty());
    CHECK(!s.apply(order(CommandType::GroupMember, 1, 99999)).empty());
    CHECK(!s.apply(order(CommandType::GroupTask, 2, 2, 0)).empty()); // nobody in it
    CHECK(!s.apply(order(CommandType::GroupTask, 1, 1, 99999)).empty());

    { // One that nobody is on duty with: a free car of the same kind and service goes instead, and is not taken from the group.
        Simulation r = s;
        CHECK(r.apply(order(CommandType::GroupMember, 1, gone[0])).empty());
        CHECK(r.apply(order(CommandType::GroupTask, 1, static_cast<Id>(GroupOrder::Patrol), 1)).empty());
        CHECK(r.w.tasking.stats.substituted == 1);
        std::vector<Id> out;
        for (const auto& u : r.w.units)
            if (const Assignment* a = r.assignmentOf(u.id); a && a->origin == TaskOrigin::Player) out.push_back(u.vehicle);
        CHECK(out.size() == 4 && !std::count(out.begin(), out.end(), gone[0]));
        for (Id v : cars) CHECK(std::count(out.begin(), out.end(), v) == 1);
        for (Id v : out) CHECK(at(r.w.vehicles, v).kind == VehicleKind::PatrolCar && at(r.w.vehicles, v).agency == 0);
    }

    // Out on patrol in a certain district, all of them.
    CHECK(s.apply(order(CommandType::GroupTask, 1, static_cast<Id>(GroupOrder::Patrol), 1)).empty());
    for (Id v : cars) {
        const Unit& u = at(s.w.units, at(s.w.vehicles, v).unit);
        CHECK(u.status == UnitStatus::Patrolling && s.assignmentOf(u.id)->origin == TaskOrigin::Player);
        CHECK(at(s.w.nodes, s.assignmentOf(u.id)->node).district == 1);
    }
    s.advance(4 * kMinute);

    // Something happens: the whole group goes there, and one that cannot is replaced.
    CHECK(s.apply(order(CommandType::GroupMember, 1, gone[0])).empty());
    const Id incident = sizeOf(s.w.incidents);
    Id type = kNone;
    for (Id i = 0; i < sizeOf(s.w.scenario.incidentTypes); ++i)
        if (at(s.w.scenario.incidentTypes, i).key == "burglary" ||
            (type == kNone && at(s.w.scenario.incidentTypes, i).key == "violent_crime"))
            type = i;
    CHECK(s.apply(order(CommandType::TriggerIncident, type, 0, kNone, 0.6)).empty());
    for (int k = 0; k < 60 && at(s.w.incidents, incident).lead == kNone; ++k) s.advance(30);
    // One other car for each that cannot come at all, as long as there are any.
    const auto& members = s.w.tasking.groups[1].vehicles;
    const auto spare = std::count_if(s.w.vehicles.begin(), s.w.vehicles.end(), [&](const Vehicle& v) {
        return free(v) && !std::count(members.begin(), members.end(), v.id);
    });
    const auto missing = std::count_if(members.begin(), members.end(), [&](Id v) {
        bool later;
        return !s.cannotGo(v, later).empty() && !later;
    });
    CHECK(missing >= 1);
    CHECK(s.apply(order(CommandType::GroupTask, 1, static_cast<Id>(GroupOrder::Respond), incident)).empty());
    int going = 0;
    for (const auto& u : s.w.units) going += u.incident == incident && u.status == UnitStatus::Responding;
    CHECK(going >= 3);
    CHECK(s.w.tasking.stats.substituted == std::min(missing, spare));
    Simulation copy;
    CHECK(copy.load(s.save()).empty());
    int arrived = 0;
    for (int k = 0; k < 40; ++k) {
        s.advance(kMinute);
        arrived = 0;
        for (const auto& a : s.w.tasking.log) arrived += a.incident == incident && a.kind == AssignmentKind::Respond && a.arrived;
    }
    CHECK(arrived >= 3);
    copy.advanceTo(s.w.now);
    CHECK(copy.stateHash() == s.stateHash());

    CHECK(s.apply(order(CommandType::GroupTask, 1, static_cast<Id>(GroupOrder::Recall))).empty());
    s.advance(2 * kHour); // those who are with somebody finish that first
    for (Id v : cars)
        if (const Id u = at(s.w.vehicles, v).unit; u != kNone) CHECK(at(s.w.units, u).incident != incident);
    CHECK(s.apply(order(CommandType::GroupMember, 1)).empty());
    CHECK(s.w.tasking.groups[1].vehicles.empty());

    Simulation again;
    World from = s.w;
    from.scenario.layout = plan().layout;
    CHECK(again.rebuild(from).empty());
    CHECK(again.stateHash() == s.stateHash());
}

/// As the command centre does it: a city with helicopters is saved, goes on for days, and is opened again in its own place.
void saved() {
    Simulation s = city(20);
    for (Id a = 0; a < sizeOf(s.w.agencies); ++a)
        if (const auto& key = at(s.w.agencies, a).key; key == "metropolitan_police" || key == "fire_ems")
            CHECK(s.apply(order(CommandType::EstablishAirService, a, 1)).empty());
    const auto table = [&](const char* when) {
        std::string out = when;
        for (const auto& row : s.w.tasking.stats.results) {
            out += " |";
            for (int n : row) out += " " + std::to_string(n);
        }
        return out + "\n";
    };
    s.advance(20 * kMinute);
    for (int hour = 0; hour < 100; ++hour) s.advance(kHour);
    const auto results = s.w.tasking.stats.results;
    std::string story = table("when saved  ");
    const std::string text = s.save(), before = stateJson(s);
    const size_t place = text.find("\"results\":");
    CHECK(place != std::string::npos);
    story += "in the file  " + text.substr(place, 120) + "\n";
    s.advance(67 * kHour), s.advance(40 * kMinute);
    const std::string first = stateJson(s);
    const uint64_t hash = s.stateHash();
    story += table("a week later");
    CHECK(s.load(text).empty());
    story += table("opened again");
    const bool whole = s.w.tasking.stats.results == results && stateJson(s) == before && s.save() == text;
    CHECK(whole);
    s.advance(67 * kHour), s.advance(40 * kMinute);
    story += table("a week later");
    const bool same = stateJson(s) == first && s.stateHash() == hash;
    CHECK(same);
    if (!whole || !same) std::printf("%s", story.c_str());
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    dataFolder = argv[1];
    const std::string group = argv[2];
    const std::map<std::string, void (*)()> groups_{{"ledger", ledger}, {"unavailable", unavailable}, {"stuck", stuck},
                                                    {"aloft", aloft},   {"staging", staging},         {"groups", groups},
                                                    {"saved", saved}};
    const auto found = groups_.find(group);
    if (found == groups_.end()) return 2;
    found->second();
    std::printf("%s: %d checks, %d failures\n", group.c_str(), checks, failures);
    return failures ? 1 : 0;
}
