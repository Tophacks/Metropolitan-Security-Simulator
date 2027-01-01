// SPDX-License-Identifier: Apache-2.0
#pragma once
// What every unit has been given to do, by whom, and what became of it. One record for patrol cars, specialist teams, ambulances,
// fire engines, boats and helicopters alike. See Documentation/COMMAND.md.
#include "Physics/Motion.h"
#include "World/Basics.h"

#include <array>
#include <vector>

namespace metro {

enum class AssignmentKind : int { Respond, Patrol, Watch, Transport, Return, Count };
constexpr const char* kAssignmentKindNames[] = {"respond", "patrol", "watch", "transport", "return"};
enum class TaskOrigin : int { Crew, Dispatch, Player, Count }; ///< who decided on it
constexpr const char* kTaskOriginNames[] = {"crew", "dispatch", "player"};
enum class TaskResult : int { Open, Completed, Interrupted, Failed, Count };
constexpr const char* kTaskResultNames[] = {"open", "completed", "interrupted", "failed"};
enum class TaskReason : int {
    None,
    Reassigned, ///< something more urgent came
    CalledOff,  ///< the incident was over before they arrived
    CrewUnfit,  ///< somebody of the crew could not go on
    Vehicle,    ///< the vehicle could not go on
    ShiftOver,
    Stuck, ///< no way on, and a new route did not help
    Count
};
constexpr const char* kTaskReasonNames[] = {"", "reassigned", "called_off", "crew_unfit", "vehicle", "shift_over", "stuck"};

struct Assignment {
    Id id = kNone, unit = kNone, agency = kNone, vehicle = kNone, incident = kNone, node = kNone;
    AssignmentKind kind = AssignmentKind::Patrol;
    TaskOrigin origin = TaskOrigin::Crew;
    TaskResult result = TaskResult::Open;
    TaskReason reason = TaskReason::None;
    SimTime began = 0, arrived = 0, ended = 0;
    int recoveries = 0;         ///< new routes after getting no nearer
    physics::Progress progress; ///< towards `node`
};
void io(auto& a, Assignment& v) {
    a("id", v.id), a("u", v.unit), a("ag", v.agency), a("v", v.vehicle), a("i", v.incident), a("n", v.node);
    a("k", v.kind), a("o", v.origin), a("r", v.result), a("y", v.reason);
    a("t0", v.began), a("ta", v.arrived), a("t1", v.ended), a("re", v.recoveries);
    a("p", v.progress);
}

enum class GroupOrder : int { None, Respond, Patrol, Recall, Stage, Count };
/// Stage: wait near an incident, out of the way, and do nothing else until the group is sent in.
constexpr const char* kGroupOrderNames[] = {"none", "respond", "patrol", "recall", "stage"};

/// Vehicles that a player commands together. They, and not their crews, are the members: crews change with every shift.
struct UnitGroup {
    std::vector<Id> vehicles;
    GroupOrder order = GroupOrder::None;
    Id target = kNone; ///< an incident or a district
    SimTime since = 0;
    std::vector<Id> waiting;  ///< vehicles whose crews finish something first
    std::vector<Id> replaced; ///< vehicles for which another one went, as they could not
};
void io(auto& a, UnitGroup& v) {
    a("v", v.vehicles), a("o", v.order), a("t", v.target), a("s", v.since), a("w", v.waiting), a("r", v.replaced);
}
constexpr int kUnitGroups = 9;
constexpr size_t kAssignmentsKept = 400;

struct TaskingStats {
    std::array<std::array<int, 4>, 5> results{}; ///< by AssignmentKind and TaskResult; Open counts all that were ever given
    std::array<int, 7> reasons{};                ///< by TaskReason
    int recoveries = 0, directed = 0, substituted = 0;
    double reactionSeconds = 0; ///< from a call to the scene, over all that arrived
    int refills = 0;
    double litres = 0; ///< of the vehicles on wheels and the boats; for helicopters see AviationStats
};
void io(auto& a, TaskingStats& v) {
    a("results", v.results), a("reasons", v.reasons), a("recoveries", v.recoveries), a("directed", v.directed);
    a("substituted", v.substituted), a("reaction", v.reactionSeconds);
    a("refills", v.refills), a("litres", v.litres);
}

struct Tasking {
    bool enabled = false;
    Id next = 0;
    std::vector<Assignment> log; ///< the newest last; the open ones are always among them
    std::vector<Id> open;        ///< by unit: position in the log counted from the first one ever, or kNone
    std::vector<UnitGroup> groups;
    std::vector<double> filled; ///< by vehicle: metres on its clock when the tank was last full
    TaskingStats stats;
};
void io(auto& a, Tasking& v) {
    a("enabled", v.enabled), a("next", v.next), a("log", v.log), a("open", v.open), a("groups", v.groups), a("filled", v.filled),
        a("stats", v.stats);
}

} // namespace metro
