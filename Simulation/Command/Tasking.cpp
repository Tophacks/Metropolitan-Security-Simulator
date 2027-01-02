// SPDX-License-Identifier: Apache-2.0
// The common command of all units. Dispatch, crews, commanders and a player in Operations Mode each decide for themselves; what
// they decide goes through the same few functions of the simulation, and here it is written down, watched over and, where it
// comes to nothing, put right.
#include "Institutions/Fleet.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {
namespace {
constexpr SimTime kCommandStep = 10; ///< a sixth of the units is looked at each time
constexpr Id kShares = 6;
constexpr SimTime kNoNearer = 12 * kMinute;   ///< on the way to something without getting there
constexpr double kNearer = 25;                ///< metres that count as getting nearer
constexpr SimTime kOrderLasts = 45 * kMinute; ///< for those of a group who cannot come at once
constexpr int kNewRoutes = 2;
constexpr SimTime kNoNearerAloft = 5 * kMinute; ///< a helicopter is anywhere in the city within that
constexpr double kStagingLeast = 120, kStagingBest = 250, kStagingMost = 700; ///< metres from the incident
constexpr double kTopsUp = 0.8, kPumpPrice = 1.7; ///< share below which a tank is filled at the station; price

AssignmentKind kindFor(UnitStatus s) {
    return s == UnitStatus::Responding     ? AssignmentKind::Respond
           : s == UnitStatus::Transporting ? AssignmentKind::Transport
           : s == UnitStatus::Returning    ? AssignmentKind::Return
                                           : AssignmentKind::Patrol;
}
} // namespace

std::string Simulation::openTasking() {
    Tasking& k = w.tasking;
    if (k.enabled) return "units are commanded together already";
    advanceTo(w.now); // what happens in this very second belongs to the time before, in a replay as well
    k.enabled = true;
    k.groups.assign(kUnitGroups, {});
    for (const Vehicle& v : w.vehicles) k.filled.push_back(v.metres);
    schedule(w.now + kCommandStep, EventType::CommandStep, 0);
    return {};
}

double Simulation::fuelOf(Id vehicle) const {
    const Vehicle& v = at(w.vehicles, vehicle);
    if (const Aircraft* a = isAircraft(v.kind) ? aircraftOf(vehicle) : nullptr) return a->fuel / rotorSpec(v.kind).capacity;
    const auto& filled = w.tasking.filled;
    if (!w.tasking.enabled || vehicle >= sizeOf(filled)) return 1;
    return std::max(0.0, 1 - (v.metres - at(filled, vehicle)) / tankOf(v.kind).range());
}

/// At the pump of its station. Helicopters have their own, see turnround.
void Simulation::refill(Id vehicle) {
    const Vehicle& v = at(w.vehicles, vehicle);
    auto& filled = w.tasking.filled;
    if (!w.tasking.enabled || isAircraft(v.kind) || v.agency == kNone || fuelOf(vehicle) > kTopsUp) return;
    const double litres = (1 - fuelOf(vehicle)) * tankOf(v.kind).litres;
    at(filled, vehicle) = v.metres;
    Agency& ag = at(w.agencies, v.agency);
    ag.balance -= litres * kPumpPrice, ag.spentFleet += litres * kPumpPrice;
    ++w.tasking.stats.refills, w.tasking.stats.litres += litres;
}

Assignment* Simulation::openTask(Id unit) {
    return const_cast<Assignment*>(static_cast<const Simulation&>(*this).assignmentOf(unit));
}
const Assignment* Simulation::assignmentOf(Id unit) const {
    const Tasking& k = w.tasking;
    if (!k.enabled || unit >= sizeOf(k.open) || at(k.open, unit) == kNone) return nullptr;
    const Id first = k.next - sizeOf(k.log), place = at(k.open, unit) - first;
    return place >= 0 ? &at(k.log, place) : nullptr;
}

void Simulation::taskEnds(Id unit, TaskResult result, TaskReason reason) {
    Assignment* a = openTask(unit);
    if (!a) return;
    a->result = result, a->reason = reason, a->ended = w.now;
    ++w.tasking.stats.results[idx(a->kind)][idx(result)];
    ++w.tasking.stats.reasons[idx(reason)];
    at(w.tasking.open, unit) = kNone;
}

/// Called wherever a unit is sent somewhere. What it was doing until now ends with that.
void Simulation::taskBegins(const Unit& u, Id node, UnitStatus status) {
    Tasking& k = w.tasking;
    if (!k.enabled) return;
    while (sizeOf(k.filled) < sizeOf(w.vehicles)) k.filled.push_back(at(w.vehicles, sizeOf(k.filled)).metres); // bought since
    AssignmentKind kind = kindFor(status);
    Id incident = status == UnitStatus::Responding || status == UnitStatus::Transporting ? u.incident : kNone;
    if (const Aircraft* air = isAircraft(at(w.vehicles, u.vehicle).kind) ? aircraftOf(u.vehicle) : nullptr;
        air && kind == AssignmentKind::Patrol && air->incident != kNone)
        kind = AssignmentKind::Watch, incident = air->incident;
    if (Assignment* a = openTask(u.id)) {
        if (a->kind == kind && a->incident == incident && !a->arrived && a->node == node) return; // the same again on a new route
        if (a->kind == AssignmentKind::Respond && kind == AssignmentKind::Respond &&
            a->incident == incident) { // elsewhere at the same scene
            a->node = node, a->progress = {};
            return;
        }
        finishTask(u, kind == AssignmentKind::Return ? TaskReason::CalledOff : TaskReason::Reassigned);
    }
    Assignment a;
    a.id = k.next++, a.unit = u.id, a.agency = u.agency, a.vehicle = u.vehicle, a.incident = incident, a.node = node;
    a.kind = kind, a.began = w.now;
    a.origin = directing_ ? TaskOrigin::Player : incident != kNone ? TaskOrigin::Dispatch : TaskOrigin::Crew;
    ++k.stats.results[idx(kind)][idx(TaskResult::Open)];
    k.stats.directed += directing_;
    k.log.push_back(a);
    if (sizeOf(k.open) < sizeOf(w.units)) k.open.resize(w.units.size(), kNone);
    at(k.open, u.id) = a.id;
    // Forget the oldest ones. One that is still open holds the others back, but not for ever: a shift ends.
    size_t old = 0;
    while (k.log.size() - old > kAssignmentsKept && k.log[old].result != TaskResult::Open && k.log[old].ended < w.now - kHour)
        ++old;
    if (old > 50 || (old && k.log.size() > 2 * kAssignmentsKept))
        k.log.erase(k.log.begin(), k.log.begin() + static_cast<std::ptrdiff_t>(old));
}

/// Ends a task for the next one: whoever has been where they were sent has done it.
void Simulation::finishTask(const Unit& u, TaskReason otherwise) {
    const Assignment* a = assignmentOf(u.id);
    if (a)
        taskEnds(u.id, a->arrived ? TaskResult::Completed : TaskResult::Interrupted, a->arrived ? TaskReason::None : otherwise);
}

void Simulation::taskArrived(const Unit& u) {
    Assignment* a = openTask(u.id);
    if (!a || a->arrived) return;
    a->arrived = w.now;
    if (a->kind == AssignmentKind::Respond) w.tasking.stats.reactionSeconds += static_cast<double>(w.now - a->began);
    if (a->kind == AssignmentKind::Return) refill(u.vehicle);
    if (a->kind == AssignmentKind::Return || a->kind == AssignmentKind::Transport)
        taskEnds(u.id, TaskResult::Completed, TaskReason::None);
}

/// The crew goes off duty. Called before it is taken apart.
void Simulation::taskAbandoned(const Unit& u) {
    const Assignment* a = assignmentOf(u.id);
    if (!a) return;
    if (a->arrived) return taskEnds(u.id, TaskResult::Completed, TaskReason::None);
    const bool unfit = std::any_of(u.crew.begin(), u.crew.end(),
                                   [&](Id p) { return at(w.people, p).status != PersonStatus::Active || inCare(p); });
    const bool broken = u.vehicle != kNone && at(w.vehicles, u.vehicle).status != VehicleStatus::InUse;
    const TaskReason why = unfit                                                       ? TaskReason::CrewUnfit
                           : broken                                                    ? TaskReason::Vehicle
                           : a->reason == TaskReason::Stuck                            ? TaskReason::Stuck
                           : w.now >= u.shiftEnds || a->kind == AssignmentKind::Return ? TaskReason::ShiftOver
                                                                                       : TaskReason::CalledOff;
    taskEnds(u.id, why == TaskReason::ShiftOver || why == TaskReason::CalledOff ? TaskResult::Interrupted : TaskResult::Failed,
             why);
}

// --- Watching over them -----------------------------------------------------------------------------------------------------

void Simulation::commandStep(Id share) {
    Tasking& k = w.tasking;
    if (!k.enabled) return;
    schedule(w.now + kCommandStep, EventType::CommandStep, (share + 1) % kShares);
    for (Id unit = share; unit < sizeOf(k.open); unit += kShares) checkTask(unit);
    for (Id g = 0; g < sizeOf(k.groups); ++g)
        if (!at(k.groups, g).waiting.empty()) remindGroup(at(k.groups, g));
}

/// Whoever gets no nearer for a long time gets a new route, and if that does not help, somebody else gets the task.
void Simulation::checkTask(Id unit) {
    Assignment* a = openTask(unit);
    if (!a) return;
    const Unit& u = at(w.units, unit);
    if (u.vehicle == kNone) return taskEnds(unit, TaskResult::Failed, TaskReason::Vehicle);
    const Vehicle& v = at(w.vehicles, u.vehicle);
    // A crew that can no longer do it: others are asked at once, instead of after it has been missed at the scene.
    if (a->kind == AssignmentKind::Respond && u.status == UnitStatus::Responding &&
        std::none_of(u.crew.begin(), u.crew.end(), [&](Id p) { return at(w.people, p).status == PersonStatus::Active; })) {
        const Id incident = a->incident;
        taskEnds(unit, TaskResult::Failed, TaskReason::CrewUnfit);
        leaveTask(unit);
        if (incident != kNone && !at(w.incidents, incident).closed) dispatch(at(w.incidents, incident));
        return;
    }
    if (isAircraft(v.kind)) return checkFlight(unit, *a);
    if (u.mover == kNone || a->node == kNone) return;
    double x, y, h;
    vehiclePosition(v, x, y, h);
    const Node& to = at(w.nodes, a->node);
    if (!a->progress.none(std::hypot(x - to.x, y - to.y), w.now, kNearer, kNoNearer)) return;
    if (a->kind == AssignmentKind::Transport || engaged(unit)) return; // somebody is in the vehicle with them
    ++w.tasking.stats.recoveries;
    if (++a->recoveries <= kNewRoutes) return sendUnit(unit, a->node, u.status);
    const Id incident = a->incident;
    a->reason = TaskReason::Stuck;
    if (a->kind == AssignmentKind::Return) return; // it will come home some time
    taskEnds(unit, TaskResult::Failed, TaskReason::Stuck);
    leaveTask(unit);
    if (incident != kNone && !at(w.incidents, incident).closed) dispatch(at(w.incidents, incident));
}

/// The same for a helicopter that is going somewhere: first higher and, if it was to land, to another place close by.
void Simulation::checkFlight(Id unit, Assignment& a) {
    Aircraft* air = aircraftOf(at(w.units, unit).vehicle);
    const bool going = air && (air->phase == FlightPhase::Climbing || air->phase == FlightPhase::Cruising ||
                               air->phase == FlightPhase::Approaching);
    if (!going) {
        a.progress = {}; // on the ground, or circling where it was to go
        return;
    }
    const double away = std::hypot(air->body.x - air->tx, air->body.y - air->ty);
    const double left = air->phase == FlightPhase::Approaching ? std::hypot(away, air->body.z - air->floor) : away;
    if (!a.progress.none(left, w.now, kNearer, kNoNearerAloft)) return;
    ++w.tasking.stats.recoveries;
    if (++a.recoveries <= kNewRoutes) return otherCourse(*air);
    if (a.kind == AssignmentKind::Transport || a.kind == AssignmentKind::Return || engaged(unit)) return;
    const Id incident = a.incident;
    taskEnds(unit, TaskResult::Failed, TaskReason::Stuck);
    leaveTask(unit);
    if (incident != kNone && !at(w.incidents, incident).closed) dispatch(at(w.incidents, incident));
}

/// Takes a unit away from what it is doing. Whoever called for it gets somebody else at the next look at the incident.
void Simulation::leaveTask(Id unit) {
    const Unit& u = at(w.units, unit);
    if (u.incident != kNone) {
        auto& units = at(w.incidents, u.incident).units;
        units.erase(std::remove(units.begin(), units.end(), unit), units.end());
    }
    releaseUnit(unit);
}

// --- Groups, for a player who commands directly -------------------------------------------------------------------------------

/// Why a crew cannot be sent now; empty if it can. `later` is set when waiting is enough. Whoever is `recalled` leaves a scene at
/// once, unless they are with somebody.
std::string Simulation::cannotGo(Id vehicle, bool& later, bool recalled) const {
    later = false;
    const Vehicle& v = at(w.vehicles, vehicle);
    if (v.status == VehicleStatus::WrittenOff || v.status == VehicleStatus::AwaitingRepair || v.status == VehicleStatus::InRepair)
        return "the vehicle is damaged";
    if (v.status == VehicleStatus::Servicing) return "the vehicle is being serviced";
    if (fuelOf(vehicle) < 0.06) return "the tank is empty";
    if (v.unit == kNone) return "nobody is on duty with it";
    const Unit& u = at(w.units, v.unit);
    if (u.ending || u.shiftEnds - w.now < 15 * kMinute) return "the shift of the crew ends";
    for (Id p : u.crew)
        if (at(w.people, p).status != PersonStatus::Active || (w.society.enabled && inCare(p)))
            return "somebody of the crew is hurt";
    if (const Aircraft* a = isAircraft(v.kind) ? aircraftOf(vehicle) : nullptr; a && !flyable())
        return "the weather does not allow it";
    if (u.status == UnitStatus::Transporting || (w.society.enabled && engaged(u.id)))
        return later = true, "the crew is with somebody";
    if (!recalled && u.incident != kNone && u.status == UnitStatus::OnScene) return later = true, "the crew works at a scene";
    if (u.status == UnitStatus::Station && !crewTogether(u)) return later = true, "the crew is not together";
    return {};
}

/// A junction near an incident where vehicles can wait without being in the way.
Id Simulation::stagingPlace(Id incident, bool boat) const {
    const Node& there = at(w.nodes, at(w.incidents, incident).node);
    Id best = kNone;
    double least = 1e18;
    for (Id i = 0; i < sizeOf(w.nodes); ++i) {
        const Node& n = at(w.nodes, i);
        const double d = std::hypot(n.x - there.x, n.y - there.y);
        if (!boat && (d < kStagingLeast || d > kStagingMost)) continue;
        if (!std::any_of(n.edges.begin(), n.edges.end(), [&](Id e) { return (at(w.edges, e).kind == RoadKind::Water) == boat; }))
            continue;
        if (const double off = std::abs(d - kStagingBest); off < least) least = off, best = i;
    }
    return best;
}

bool Simulation::heldBack(const Unit& u, Id incident) const {
    if (!w.campaign.on || u.vehicle == kNone) return false;
    for (const UnitGroup& g : w.tasking.groups)
        if (g.order == GroupOrder::Stage && g.target != incident && w.now - g.since < kOrderLasts &&
            !at(w.incidents, g.target).closed && std::count(g.vehicles.begin(), g.vehicles.end(), u.vehicle))
            return true;
    return false;
}

/// Gives the order of the group to one of its vehicles.
bool Simulation::directUnit(const UnitGroup& g, Id vehicle) {
    Unit& u = at(w.units, at(w.vehicles, vehicle).unit);
    directing_ = true;
    bool done = true;
    if (g.order == GroupOrder::Respond) {
        Incident& inc = at(w.incidents, g.target);
        const Engagement* now = engagementAt(inc.id);
        if (u.incident == inc.id) {
            directing_ = false;
            return true;
        }
        if (u.incident != kNone) leaveTask(u.id);
        if (now && teamKind(u) != TeamKind::Count) {
            Command c;
            c.type = CommandType::OperationsDeploy, c.a = u.id, c.b = 0;
            done = campaignCommand(c).empty();
        } else {
            commit(inc, u.id);
        }
    } else if (g.order == GroupOrder::Stage) {
        const VehicleKind kind = at(w.vehicles, vehicle).kind;
        const Id place = stagingPlace(g.target, isVessel(kind));
        if (u.incident != kNone) leaveTask(u.id);
        if (isAircraft(kind)) { // ready on its pad, a few minutes from everywhere
            if (u.status == UnitStatus::Patrolling) sendUnit(u.id, homeNode(at(w.vehicles, vehicle)), UnitStatus::Returning);
        } else if (place == kNone) {
            done = false;
        } else {
            if (minds())
                for (Id p : u.crew) ++mind(p).chain, enter(p, DutyMode::Field, Activity::Patrol);
            setDuty(u, Duty::Patrol);
            sendUnit(u.id, place, UnitStatus::Patrolling);
        }
    } else if (g.order == GroupOrder::Patrol) {
        if (u.incident != kNone) leaveTask(u.id);
        const District& d = at(w.districts, g.target);
        const auto& nodes = isVessel(at(w.vehicles, vehicle).kind) ? d.waterNodes : d.roadNodes;
        if (nodes.empty()) {
            done = false;
        } else {
            if (minds())
                for (Id p : u.crew) ++mind(p).chain, enter(p, DutyMode::Field, Activity::Patrol);
            setDuty(u, Duty::Patrol);
            // Spread over the district instead of all at one corner, and the same places in every replay.
            sendUnit(u.id, at(nodes, static_cast<Id>((vehicle * 7919LL + w.now / 60) % sizeOf(nodes))), UnitStatus::Patrolling);
        }
    } else if (u.status != UnitStatus::Station && u.status != UnitStatus::Returning) {
        leaveTask(u.id);
    }
    directing_ = false;
    return done;
}

/// Another vehicle of the same kind and service, for one that cannot go.
Id Simulation::substituteFor(Id vehicle, const UnitGroup& g, double x, double y) const {
    const Vehicle& v = at(w.vehicles, vehicle);
    Id best = kNone;
    double least = 1e18;
    for (const Vehicle& o : w.vehicles) {
        bool later;
        if (o.kind != v.kind || o.agency != v.agency || o.unit == kNone || !cannotGo(o.id, later).empty()) continue;
        if (at(w.units, o.unit).incident != kNone || std::count(g.vehicles.begin(), g.vehicles.end(), o.id)) continue;
        if (std::any_of(w.tasking.groups.begin(), w.tasking.groups.end(),
                        [&](const UnitGroup& k) { return std::count(k.vehicles.begin(), k.vehicles.end(), o.id); }))
            continue;
        double a, b, h;
        vehiclePosition(o, a, b, h);
        if (const double d = std::hypot(a - x, b - y); d < least) least = d, best = o.id;
    }
    return best;
}

std::string Simulation::groupCommand(const Command& c) {
    Tasking& k = w.tasking;
    if (!w.campaign.on) return "units are commanded directly only in Operations Mode";
    if (!k.enabled) return "units are not commanded together in this city";
    if (c.a < 0 || c.a >= sizeOf(k.groups)) return "unknown group";
    UnitGroup& g = at(k.groups, c.a);
    if (c.type == CommandType::GroupMember) { // b = vehicle or -1 for all of them, c = 1 takes it out
        if (c.b == kNone) return g = {}, "";
        if (c.b < 0 || c.b >= sizeOf(w.vehicles)) return "unknown vehicle";
        if (at(w.vehicles, c.b).agency == kNone) return "that vehicle belongs to no service";
        for (UnitGroup& o : k.groups) // a vehicle is in one group only
            for (auto* list : {&o.vehicles, &o.waiting}) list->erase(std::remove(list->begin(), list->end(), c.b), list->end());
        if (c.c != 1) g.vehicles.push_back(c.b);
        return {};
    }
    if (g.vehicles.empty()) return "nobody is in that group";
    if (c.b <= 0 || c.b >= static_cast<Id>(GroupOrder::Count)) return "unknown order";
    const auto order = static_cast<GroupOrder>(c.b);
    double x = 0, y = 0;
    if (order == GroupOrder::Respond || order == GroupOrder::Stage) {
        if (c.c < 0 || c.c >= sizeOf(w.incidents)) return "unknown incident";
        const Incident& inc = at(w.incidents, c.c);
        if (inc.closed || inc.lead == kNone || inc.status == IncidentStatus::Undetected) return "nobody can be sent there";
        x = at(w.nodes, inc.node).x, y = at(w.nodes, inc.node).y;
    } else if (order == GroupOrder::Patrol) {
        if (c.c < 0 || c.c >= sizeOf(w.districts)) return "unknown district";
        const Node& n = at(w.nodes, at(w.districts, c.c).roadNodes.at(0));
        x = n.x, y = n.y;
    }
    g.order = order, g.target = c.c, g.since = w.now;
    g.waiting.clear(), g.replaced.clear();
    std::string why;
    int going = 0;
    for (const Id v : std::vector<Id>(g.vehicles)) {
        bool later = false;
        why = cannotGo(v, later, order == GroupOrder::Recall);
        if (why.empty()) {
            going += directUnit(g, v);
        } else if (later) {
            g.waiting.push_back(v), ++going;
        } else if (order != GroupOrder::Recall) {
            if (const Id other = substituteFor(v, g, x, y); other != kNone) {
                g.replaced.push_back(v), ++k.stats.substituted;
                going += directUnit(g, other);
            }
        }
    }
    return going ? "" : "nobody of that group can go: " + why;
}

/// Those who had to finish something first.
void Simulation::remindGroup(UnitGroup& g) {
    const bool stale = w.now - g.since > kOrderLasts ||
                       ((g.order == GroupOrder::Respond || g.order == GroupOrder::Stage) && at(w.incidents, g.target).closed);
    if (stale) return g.waiting.clear();
    for (const Id v : std::vector<Id>(g.waiting)) {
        bool later = false;
        const std::string why = cannotGo(v, later, g.order == GroupOrder::Recall);
        if (later) continue;
        g.waiting.erase(std::remove(g.waiting.begin(), g.waiting.end(), v), g.waiting.end());
        if (why.empty()) directUnit(g, v);
    }
}

} // namespace metro
