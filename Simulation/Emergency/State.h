// SPDX-License-Identifier: Apache-2.0
// What the emergency services and the traffic around them need to remember. Saves without this part start with it empty; see
// Simulation::emergencyFound.
#pragma once
#include "Core/Json.h"
#include "Core/Rng.h"
#include "World/Basics.h"

#include <string>
#include <vector>

namespace metro {

constexpr int kEmergencySchema = 1;

/// One vehicle in a collision, from the last moment of control until it stands.
struct CrashParty {
    Id vehicle = kNone, civilian = kNone;
    double harm = 0;           ///< to whoever was inside; 0 for unhurt
    double speed = 0;          ///< before it began, m/s
    double change = 0;         ///< greatest sudden change of velocity, m/s
    int side = 0;              ///< that was struck: 0 front, 1 right, 2 rear, 3 left
    std::vector<double> track; ///< x, y, heading, roll and pitch, ten times a second; dropped once it is over
};
inline void io(auto& a, CrashParty& v) {
    a("v", v.vehicle);
    a("c", v.civilian);
    a("harm", v.harm);
    a("speed", v.speed);
    a("change", v.change);
    a("side", v.side);
    a("track", v.track);
}
enum class CrashKind : int { RearEnd, Opposing, Parked, Alone, Crossing, Count };
constexpr const char* kCrashKindNames[] = {"rear_end", "opposing", "parked", "alone", "crossing"};
struct Crash {
    Id incident = kNone, edge = kNone;
    CrashKind kind = CrashKind::RearEnd;
    SimTime t = 0;
    double seconds = 0; ///< until everything stands
    double closing = 0;
    bool settled = false; ///< everything stands, and those who can have got out
    std::vector<CrashParty> parties;
};
inline void io(auto& a, Crash& v) {
    a("i", v.incident);
    a("e", v.edge);
    a("k", v.kind);
    a("t", v.t);
    a("s", v.seconds);
    a("closing", v.closing);
    a("done", v.settled);
    a("p", v.parties);
}

/// Somebody on foot who will cross a road where no signal stops the traffic.
struct Pedestrian {
    Id node = kNone;
    SimTime t = 0; ///< when they step off the pavement
};
inline void io(auto& a, Pedestrian& v) {
    a("n", v.node);
    a("t", v.t);
}

// --- Scenes -------------------------------------------------------------------------------------------------------------------

enum class SceneKind : int { Traffic, Crime, Fire, Collapse, Industrial, Flood, Hazard, Count };
constexpr const char* kSceneKindNames[] = {"traffic", "crime", "fire", "collapse", "industrial", "flood", "hazard"};
/// Safety and rescue come first, then the examination, then everything that was put up is taken away again.
enum class SceneStage : int { Response, Examination, Clearing, Over, Count };
constexpr const char* kSceneStageNames[] = {"response", "examination", "clearing", "over"};
enum class ItemKind : int { Cone, Barrier, Tape, Marker, Lamp, Hose, Count };
constexpr const char* kItemKindNames[] = {"cone", "barrier", "tape", "marker", "lamp", "hose"};
/// Something that a crew has put down. Tape and hoses run to a second point.
struct SceneItem {
    ItemKind kind = ItemKind::Cone;
    double x = 0, y = 0, toX = 0, toY = 0, heading = 0;
    SimTime t = 0;
    bool there = false; ///< placed and not yet taken away
};
inline void io(auto& a, SceneItem& v) {
    a("k", v.kind);
    a("x", v.x);
    a("y", v.y);
    a("u", v.toX);
    a("v", v.toY);
    a("h", v.heading);
    a("t", v.t);
    a("on", v.there);
}
enum class FindingKind : int { Debris, TyreMarks, Object, Footprints, Fragment, BurnPattern, Defect, Count };
constexpr const char* kFindingKindNames[] = {"debris",     "tyre marks",     "an object left behind", "footprints",
                                             "a fragment", "a burn pattern", "a failed part"};
/// Something that is really there. Whether it is found, and what the investigators make of it, is another matter.
struct Finding {
    FindingKind kind = FindingKind::Object;
    double x = 0, y = 0, strength = 0;
    bool found = false, recorded = false, lost = false; ///< lost: washed or carried away before anybody protected it
    Id by = kNone;
    SimTime t = 0;
};
inline void io(auto& a, Finding& v) {
    a("k", v.kind);
    a("x", v.x);
    a("y", v.y);
    a("s", v.strength);
    a("f", v.found);
    a("r", v.recorded);
    a("l", v.lost);
    a("by", v.by);
    a("t", v.t);
}
enum class TaskKind : int { Place, Collect, Examine, Record, Guard, Hose, Search, Free, Clear, Count };
constexpr const char* kTaskKindNames[] = {"place", "collect", "examine", "record", "guard", "hose", "search", "free", "clear"};
/// A piece of work at a scene. Members of the crews choose the next one themselves.
struct SceneTask {
    TaskKind kind = TaskKind::Place;
    Id item = kNone;   ///< in SceneItem, Finding or Trapped, depending on the kind
    Id person = kNone; ///< who does it
    double x = 0, y = 0, heading = 0;
    int seconds = 8;
    bool done = false;
};
inline void io(auto& a, SceneTask& v) {
    a("k", v.kind);
    a("i", v.item);
    a("p", v.person);
    a("x", v.x);
    a("y", v.y);
    a("h", v.heading);
    a("s", v.seconds);
    a("d", v.done);
}
enum class Role : int { Traffic, Rescue, Fire, Care, Examination, Command, Count };
constexpr const char* kRoleNames[] = {"traffic", "rescue", "fire", "care", "examination", "command"};
constexpr const char* kRoleLabels[] = {"scene and traffic",        "rescue",      "firefighting", "care of the injured",
                                       "examination of the scene", "coordination"};
/// What one service does at a scene. Each keeps its own leader and its own crews.
struct SceneService {
    Id agency = kNone, leader = kNone;
    Role role = Role::Traffic;
    int crews = 0;
    SimTime arrived = 0, left = 0;
};
inline void io(auto& a, SceneService& v) {
    a("a", v.agency);
    a("l", v.leader);
    a("r", v.role);
    a("n", v.crews);
    a("t", v.arrived);
    a("e", v.left);
}
struct SceneNote {
    SimTime t = 0;
    std::string text;
};
inline void io(auto& a, SceneNote& v) {
    a("t", v.t);
    a("s", v.text);
}
struct ControlledScene {
    Id incident = kNone, edge = kNone, building = kNone;
    SceneKind kind = SceneKind::Traffic;
    SceneStage stage = SceneStage::Response;
    double x = 0, y = 0, heading = 0; ///< its centre
    double low = 0, high = 0;         ///< metres along the road that belong to it
    int side = 0;                     ///< pavement that is taped off: 1 right of Edge::from to to, -1 left, 0 none
    bool closed = false;              ///< the road stays closed on behalf of this scene
    bool secured = false;             ///< every cone, barrier and tape was once in place
    bool wanted = false;              ///< specialists for the examination have been asked for
    double heat = 0;                  ///< of a fire, or the depth of a flood: 0..1
    double peak = 0;                  ///< greatest heat so far
    SimTime t = 0, since = 0, asked = 0, over = 0;
    std::vector<SceneItem> items;
    std::vector<Finding> findings;
    std::vector<SceneTask> tasks;
    std::vector<Id> units;    ///< crews that stay although the incident itself is over
    std::vector<Id> vehicles; ///< waiting for a recovery truck until the examination is over
    std::vector<SceneService> services;
    std::vector<SceneNote> notes;
    int diverted = 0; ///< people on foot who were led round it
    double cost = 0;
};
inline void io(auto& a, ControlledScene& v) {
    a("i", v.incident);
    a("e", v.edge);
    a("b", v.building);
    a("k", v.kind);
    a("st", v.stage);
    a("x", v.x);
    a("y", v.y);
    a("h", v.heading);
    a("low", v.low);
    a("high", v.high);
    a("side", v.side);
    a("closed", v.closed);
    a("secured", v.secured);
    a("wanted", v.wanted);
    a("heat", v.heat);
    a("peak", v.peak);
    a("t", v.t);
    a("since", v.since);
    a("asked", v.asked);
    a("over", v.over);
    a("items", v.items);
    a("findings", v.findings);
    a("tasks", v.tasks);
    a("units", v.units);
    a("vehicles", v.vehicles);
    a("services", v.services);
    a("notes", v.notes);
    a("diverted", v.diverted);
    a("cost", v.cost);
}

enum class TrapKind : int { Vehicle, Smoke, Rubble, Machine, Water, Count };
constexpr const char* kTrapNames[] = {"in a vehicle", "in a building on fire", "under rubble", "by machinery", "by the water"};
/// Somebody who cannot get out without help. As long as that lasts no ambulance crew can reach them.
struct Trapped {
    Id patient = kNone, incident = kNone, vehicle = kNone, building = kNone;
    TrapKind kind = TrapKind::Vehicle;
    SimTime t = 0, found = 0, freed = 0;
    double work = 0; ///< seconds of work by one person that are left
    Id by = kNone;   ///< who got them out
};
inline void io(auto& a, Trapped& v) {
    a("p", v.patient);
    a("i", v.incident);
    a("v", v.vehicle);
    a("b", v.building);
    a("k", v.kind);
    a("t", v.t);
    a("found", v.found);
    a("freed", v.freed);
    a("w", v.work);
    a("by", v.by);
}

// --- Searches -----------------------------------------------------------------------------------------------------------------

enum class SearchKind : int { Missing, Hiker, Child, Count };
constexpr const char* kSearchKindNames[] = {"missing", "hiker", "child"};
enum class SearchStage : int { Active, Found, Returned, Suspended, Count };
constexpr const char* kSearchStageNames[] = {"active", "found", "returned", "suspended"};
/// A stretch of street and what lies beside it.
struct Sector {
    Id edge = kNone, unit = kNone;
    double weight = 0; ///< how likely the searchers think it is that the person is there
    int passes = 0;
    SimTime until = 0; ///< end of the present pass
};
inline void io(auto& a, Sector& v) {
    a("e", v.edge);
    a("u", v.unit);
    a("w", v.weight);
    a("n", v.passes);
    a("t", v.until);
}
struct SearchClue {
    SimTime t = 0;
    Id edge = kNone;                      ///< where it points to
    bool sighting = false, wrong = false; ///< `wrong` is the truth and not known to the searchers
    std::string text;
};
inline void io(auto& a, SearchClue& v) {
    a("t", v.t);
    a("e", v.edge);
    a("s", v.sighting);
    a("w", v.wrong);
    a("x", v.text);
}
struct SearchEffort {
    Id incident = kNone, civilian = kNone;
    SearchKind kind = SearchKind::Missing;
    SearchStage stage = SearchStage::Active;
    double x = 0, y = 0; ///< last seen
    double reach = 0;    ///< metres around it that are being searched
    SimTime t = 0, lost = 0, ended = 0;
    std::vector<Sector> sectors;
    std::vector<SearchClue> clues;
    Id finder = kNone;
    double unitMinutes = 0;
    double plain = 1; ///< how easily they are seen: somebody asleep in a shed is passed by many times
    // Children are not residents of their own; the one who is missed belongs to `civilian`, who waits at home.
    std::string child;
    double childX = 0, childY = 0, goalX = 0, goalY = 0, childHeading = 0;
};
inline void io(auto& a, SearchEffort& v) {
    a("i", v.incident);
    a("c", v.civilian);
    a("k", v.kind);
    a("st", v.stage);
    a("x", v.x);
    a("y", v.y);
    a("r", v.reach);
    a("t", v.t);
    a("lost", v.lost);
    a("ended", v.ended);
    a("sectors", v.sectors);
    a("clues", v.clues);
    a("by", v.finder);
    a("min", v.unitMinutes);
    a("plain", v.plain);
    a("child", v.child);
    a("cx", v.childX);
    a("cy", v.childY);
    a("gx", v.goalX);
    a("gy", v.goalY);
    a("ch", v.childHeading);
}

// --- Getting in and out
// ---------------------------------------------------------------------------------------------------------

/// Somebody who is getting into a vehicle or out of it, through the door of one seat.
struct Boarding {
    int64_t who = 0; ///< 4 * number + 1 for residents, + 2 for officers, as in EntityView
    Id vehicle = kNone;
    int seat = 0;
    bool out = false;
    SimTime from = 0, to = 0;
};
inline void io(auto& a, Boarding& v) {
    a("w", v.who);
    a("v", v.vehicle);
    a("s", v.seat);
    a("o", v.out);
    a("t", v.from);
    a("e", v.to);
}

struct EmergencyStats {
    int64_t yields = 0, priorityCrossings = 0, pedestrianStops = 0, queueReroutes = 0;
    int64_t overtakings = 0, emergencyStops = 0;
    int crashes = 0, twoVehicle = 0, breakdowns = 0;
    int scenes = 0, secured = 0, examined = 0, recorded = 0, lost = 0, reopened = 0, unattended = 0, diverted = 0;
    int trapped = 0, freed = 0, flareUps = 0;
    int searches = 0, found = 0, returned = 0, suspended = 0;
    int boardings = 0;
};
inline void io(auto& a, EmergencyStats& v) {
    a("yields", v.yields);
    a("priority", v.priorityCrossings);
    a("pedestrians", v.pedestrianStops);
    a("reroutes", v.queueReroutes);
    a("overtakings", v.overtakings);
    a("emergency_stops", v.emergencyStops);
    a("crashes", v.crashes);
    a("two_vehicle", v.twoVehicle);
    a("breakdowns", v.breakdowns);
    a("scenes", v.scenes);
    a("secured", v.secured);
    a("examined", v.examined);
    a("recorded", v.recorded);
    a("lost", v.lost);
    a("reopened", v.reopened);
    a("unattended", v.unattended);
    a("diverted", v.diverted);
    a("trapped", v.trapped);
    a("freed", v.freed);
    a("flare_ups", v.flareUps);
    a("searches", v.searches);
    a("found", v.found);
    a("returned", v.returned);
    a("suspended", v.suspended);
    a("boardings", v.boardings);
}

struct EmergencyState {
    int schema = 0;
    Rng rng;                           ///< of its own, so that these decisions do not shift anybody else's
    std::vector<Pedestrian> crossings; ///< still to come
    std::vector<Crash> crashes;
    std::vector<ControlledScene> scenes;
    std::vector<Trapped> trapped;
    std::vector<SearchEffort> searches;
    std::vector<Boarding> boardings; ///< of the last few seconds
    EmergencyStats stats;
};
inline void io(auto& a, EmergencyState& v) {
    a("schema", v.schema);
    a("rng", v.rng.state);
    a("crossings", v.crossings);
    a("crashes", v.crashes);
    a("scenes", v.scenes);
    a("trapped", v.trapped);
    a("searches", v.searches);
    a("boardings", v.boardings);
    a("stats", v.stats);
}

} // namespace metro
