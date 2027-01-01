// SPDX-License-Identifier: Apache-2.0
// Persistent world state. Plain structs, no behaviour: every field is listed in io(), so saving, loading and hashing cannot drift
// apart.
#pragma once
#include "Core/Json.h"
#include "Core/Rng.h"
#include "World/Society.h"
#include "World/Basics.h"
#include "World/Campaign.h"
#include "Aviation/State.h"
#include "Command/State.h"
#include "Emergency/State.h"
#include "Establishment/State.h"
#include "World/Enums.h"
#include "World/Officer.h"
#include "World/Physical.h"
#include "World/Scenario.h"

namespace metro {

enum class EventType : int {
    HourTick,
    DayTick,
    MonthTick,
    ShiftChange,
    CivilianNext,
    MoverStep,
    IncidentReport,
    IncidentUpdate,
    RecoveryStep,
    VehicleDelivery,
    PatrolNext,
    ServiceNext,
    PersonRecovered,
    CivilianRecovered,
    WorksReturn,
    OfficerNext,
    VehicleServiced,
    OfficerMoves, ///< an officer looks whether to be somewhere else
    TowNext,
    ContactStep, ///< one officer and one resident
    CrowdStep,
    OffenceStep,
    OffenceKnown, ///< somebody tells the police
    CustodyStep,
    CareStep,
    MeetingEnd,
    ErrandOver,
    NetworkActs,
    AssemblyCalled,
    AlarmStep,     ///< a building on fire is being left
    BeatStep,      ///< a member of a crew on foot
    OperationStep, ///< a planned arrest
    IndoorStep,    ///< who goes to which room
    Arises,        ///< conditions of a district bring about something: incident type, district
    CrashSettled,  ///< everything stands after a collision: incident
    ClashPlanned,  ///< two groups call their people: feud
    ClashStep,
    SceneStep,   ///< the state of a scene: incident
    SearchStep,  ///< of a search for somebody: incident
    Breakdown,   ///< a vehicle gives up on the road: mover, generation
    SupportStep, ///< of a specialist team that was asked for
    MissionStep, ///< Operations Mode: the next one is found, or the present one is followed
    BattleStep,  ///< one second of a fight between sides: engagement
    FlightStep,  ///< one second of a flight: vehicle, 1 when it is brought home by road
    CommandStep, ///< a look at those who are on the way: which sixth of them
    Count
};
struct Event {
    SimTime t = 0;
    uint64_t seq = 0;
    EventType type = EventType::HourTick;
    Id a = kNone, b = kNone;
};
inline void io(auto& a, Event& v) {
    a("t", v.t);
    a("s", v.seq);
    a("e", v.type);
    a("a", v.a);
    a("b", v.b);
}

struct District {
    Id id = kNone;
    std::string key, name;
    DistrictKind kind = DistrictKind::Residential;
    double x = 0, y = 0, width = 0, height = 0;
    double representedResidents = 0;
    double confidence = 0.6; ///< public confidence, 0..1
    double commerce = 0;     ///< visits to shops today
    double commerceTrend = 0;
    std::vector<Id> roadNodes, waterNodes, edges, buildings;
};
inline void io(auto& a, District& v) {
    a("id", v.id);
    a("key", v.key);
    a("name", v.name);
    a("kind", v.kind);
    a("x", v.x);
    a("y", v.y);
    a("w", v.width);
    a("h", v.height);
    a("residents", v.representedResidents);
    a("confidence", v.confidence);
    a("commerce", v.commerce);
    a("commerce_trend", v.commerceTrend);
    a("nodes", v.roadNodes);
    a("water", v.waterNodes);
    a("edges", v.edges);
    a("buildings", v.buildings);
}

/// How traffic is ordered at a junction. Generated cities follow the rule in Street.h; imported maps say it.
enum class Control : int { Rule, Open, Stop, Signals };
struct Node {
    double x = 0, y = 0;
    Id district = kNone;
    std::vector<Id> edges;
    std::array<SimTime, 2> signalNext{}; ///< next reserved release slot by approach axis
    double z = 0;                        ///< metres above the datum of an imported map
    Control control = Control::Rule;
};
inline void io(auto& a, Node& v) {
    a("x", v.x);
    a("y", v.y);
    a("d", v.district);
    a("e", v.edges);
    a("signal_next", v.signalNext);
    if (std::remove_reference_t<decltype(a)>::kReading || v.control != Control::Rule) a("z", v.z), a("control", v.control);
}

/// One point of a road's true course, on the line between the two directions of travel. Side 0 lies on the right of travel from
/// Edge::from to Edge::to, side 1 on its left.
struct RoadPoint {
    double x = 0, y = 0, z = 0;
    std::array<double, 2> lane{}, kerb{}; ///< metres from the line to the middle of the kerbside lane, and to the kerb
    double s = 0, nx = 0, ny = 0;         ///< metres from the start, and the unit normal toward side 0
};
constexpr size_t kCourseColumns = 7; ///< x, y, z, lane 0 and 1, kerb 0 and 1

struct Edge {
    Id from = kNone, to = kNone, district = kNone;
    RoadKind kind = RoadKind::Street;
    double length = 0, speed = 13.9, capacity = 1;
    double condition = 1; ///< 1 is new
    double load = 0;      ///< vehicles on the edge now
    double dayVolume = 0, volumeTrend = 0;
    int closures = 0;   ///< count of independent reasons for closure; open when 0
    double blocked = 0; ///< share of the capacity lost to damage that leaves the road open
    std::string name;
    std::array<SimTime, 2> trafficNext{};        ///< earliest following release, by direction
    std::array<Id, 2> trafficTail{kNone, kNone}; ///< last mover admitted in each direction; validated on use
    // Imported maps only; a generated street is the straight line between its junctions.
    std::vector<double> course; ///< kCourseColumns numbers for every point
    std::array<int, 2> lanes{}; ///< driving lanes toward `to` and toward `from`; vehicles never drive where there are none
    std::vector<RoadProp> props;
    std::vector<RoadPoint> points; ///< worked out from `course` by layRoads(), never saved
    std::array<int, 2> axis{};     ///< the same: signal axis for traffic arriving at `to` and at `from`
    bool oneWay() const { return !points.empty() && lanes[1] == 0; }
};
inline void io(auto& a, Edge& v) {
    a("f", v.from);
    a("to", v.to);
    a("d", v.district);
    a("k", v.kind);
    a("len", v.length);
    a("spd", v.speed);
    a("cap", v.capacity);
    a("cond", v.condition);
    a("load", v.load);
    a("vol", v.dayVolume);
    a("trend", v.volumeTrend);
    a("closed", v.closures);
    a("blocked", v.blocked);
    a("name", v.name);
    a("traffic_next", v.trafficNext);
    a("traffic_tail", v.trafficTail);
    if (std::remove_reference_t<decltype(a)>::kReading || !v.course.empty())
        a("course", v.course), a("lanes", v.lanes), a("props", v.props);
}

struct Building {
    Id id = kNone, district = kNone, node = kNone, agency = kNone;
    BuildingKind kind = BuildingKind::House;
    std::string name;
    double x = 0, y = 0, width = 20, depth = 20;
    int floors = 2;
    double condition = 1; ///< `sound` less every open damage; Recovery keeps it up to date
    double sound = 1;     ///< condition that the building would have without its open damage
    double value = 1e6;
    int occupants = 0; ///< people inside now (homes and workplaces)
    int garage = 0;    ///< underground parking spaces
    std::vector<std::string> history;
    // Imported maps only; generated buildings stand parallel to the axes.
    Id street = kNone;         ///< the road that the main door faces
    double heading = 0, z = 0; ///< direction of the width, and height of the ground floor
    double doorX = 0, doorY = 0;
    int model = -1; ///< the building in the map's asset pack
};
inline void io(auto& a, Building& v) {
    a("id", v.id);
    a("d", v.district);
    a("n", v.node);
    a("ag", v.agency);
    a("k", v.kind);
    a("name", v.name);
    a("x", v.x);
    a("y", v.y);
    a("w", v.width);
    a("dp", v.depth);
    a("fl", v.floors);
    a("cond", v.condition);
    a("sound", v.sound);
    a("val", v.value);
    a("occ", v.occupants);
    a("gar", v.garage);
    a("hist", v.history);
    if (std::remove_reference_t<decltype(a)>::kReading || v.street != kNone)
        a("street", v.street), a("h", v.heading), a("z", v.z), a("door_x", v.doorX), a("door_y", v.doorY), a("model", v.model);
}

/// Every vehicle in the region, whoever owns it. An entry is never reused: a scrapped vehicle keeps its record and has no place.
struct Vehicle {
    Id id = kNone, agency = kNone, home = kNone, unit = kNone;
    VehicleKind kind = VehicleKind::PatrolCar;
    VehicleStatus status = VehicleStatus::Available;
    std::string callsign;
    double condition = 1, metres = 0;
    double servicedAt = 0; ///< metres on the clock at the last service
    SimTime lastService = 0;
    std::vector<std::string> history;
    Id owner = kNone, ownerOfficer = kNone; ///< the civilian or the officer who owns it privately
    Id bay = kNone;                         ///< its own parking space at `home`
    Place place;                            ///< while a mover carries it: where the trip began
    Id mover = kNone, driver = kNone;       ///< `driver` is a civilian, or an officer when a unit or `ownerOfficer` has it
    SimTime stood = 0;                      ///< since when it stands where it is
    int trips = 0;
};
inline void io(auto& a, Vehicle& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("home", v.home);
    a("unit", v.unit);
    a("k", v.kind);
    a("st", v.status);
    a("cs", v.callsign);
    a("cond", v.condition);
    a("m", v.metres);
    a("svc_m", v.servicedAt);
    a("svc_t", v.lastService);
    a("hist", v.history);
    a("own", v.owner);
    a("own_o", v.ownerOfficer);
    a("bay", v.bay);
    a("at", v.place);
    a("mv", v.mover);
    a("drv", v.driver);
    a("since", v.stood);
    a("trips", v.trips);
}

struct Person {
    Id id = kNone, agency = kNone, unit = kNone, official = kNone;
    std::string name;
    int rank = 0; ///< 0 constable, 1 sergeant, 2 inspector, 3 superintendent
    int shift = 0;
    PersonStatus status = PersonStatus::Active;
    SimTime hired = 0, statusUntil = 0, lastPromotion = 0;
    double ageYears = 30, experience = 1, skill = 0.5, integrity = 0.8, fatigue = 0, morale = 0.6;
    int commendations = 0, complaints = 0;
    Branch branch = Branch::Patrol;
    Id district = kNone; ///< the district command a member reports to
    bool onDuty = false;
    SimTime leaveUntil = 0, probationUntil = 0, nextReview = 0; ///< probationUntil is 0 once a member is confirmed
    bool probationExtended = false;
    int handled = 0;     ///< incidents attended since the last review
    double rating = 0.5; ///< result of the last performance review
    Body body;
    Id home = kNone, station = kNone; ///< buildings
    bool equipped = false;            ///< carries the equipment issued for this shift
};
inline void io(auto& a, Person& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("unit", v.unit);
    a("off", v.official);
    a("name", v.name);
    a("rank", v.rank);
    a("shift", v.shift);
    a("st", v.status);
    a("hired", v.hired);
    a("until", v.statusUntil);
    a("promoted", v.lastPromotion);
    a("age", v.ageYears);
    a("exp", v.experience);
    a("skill", v.skill);
    a("int", v.integrity);
    a("fat", v.fatigue);
    a("mor", v.morale);
    a("com", v.commendations);
    a("cpl", v.complaints);
    a("br", v.branch);
    a("d", v.district);
    a("on", v.onDuty);
    a("leave", v.leaveUntil);
    a("prob", v.probationUntil);
    a("review", v.nextReview);
    a("ext", v.probationExtended);
    a("handled", v.handled);
    a("rating", v.rating);
    a("body", v.body);
    a("home", v.home);
    a("station", v.station);
    a("eq", v.equipped);
}

/// A crewed vehicle for one shift.
struct Unit {
    Id id = kNone, agency = kNone, vehicle = kNone, node = kNone, mover = kNone, incident = kNone;
    UnitStatus status = UnitStatus::Station;
    int chain = 0; ///< invalidates patrol events scheduled for earlier crews
    std::vector<Id> crew;
    Duty duty = Duty::Standby;
    SimTime dutySince = 0, shiftStart = 0, shiftEnds = 0;
    int reports = 0; ///< incident reports this crew still has to write
    bool hadBreak = false, handedOver = false;
    double briefing = 0.5, kit = 0.6; ///< quality of this shift's briefing and equipment, 0..1
    bool ending = false;              ///< on the way back to be stood down
};
inline void io(auto& a, Unit& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("veh", v.vehicle);
    a("n", v.node);
    a("mv", v.mover);
    a("inc", v.incident);
    a("st", v.status);
    a("ch", v.chain);
    a("crew", v.crew);
    a("duty", v.duty);
    a("duty_t", v.dutySince);
    a("start", v.shiftStart);
    a("ends", v.shiftEnds);
    a("reports", v.reports);
    a("break", v.hadBreak);
    a("handed", v.handedOver);
    a("brief", v.briefing);
    a("kit", v.kit);
    a("ending", v.ending);
}

struct Memory {
    SimTime t = 0;
    std::string kind;
    double valence = 0, salience = 0;
};
inline void io(auto& a, Memory& v) {
    a("t", v.t);
    a("k", v.kind);
    a("v", v.valence);
    a("s", v.salience);
}

struct Relation {
    Id other = kNone;
    double trust = 0; ///< -1..1
};
inline void io(auto& a, Relation& v) {
    a("o", v.other);
    a("t", v.trust);
}

/// A senior official: the richly modelled minority of characters.
struct Official {
    Id id = kNone, person = kNone, agency = kNone; ///< `agency` is the home organisation
    std::string name;
    double experience = 15; ///< years
    double leadership = 0.5, integrity = 0.7, crisis = 0.5, communication = 0.5, loyalty = 0.5;
    /// openness, conscientiousness, extraversion, agreeableness, neuroticism
    std::array<double, 5> traits{0.5, 0.5, 0.5, 0.5, 0.5};
    std::array<double, kPolicyCount> preferences{};
    double stress = 0.2, mood = 0; ///< mood in -1..1
    double directorTrust = 0.5;
    std::vector<Relation> relations;
    std::vector<Memory> memories;
    std::vector<std::string> career;
    std::string lastDecision, lastReason;
    int adviceOption = kNone; ///< suggestion waiting for the next monthly decision
    double adviceBias = 0;
    bool available = true;
};
inline void io(auto& a, Official& v) {
    a("id", v.id);
    a("person", v.person);
    a("ag", v.agency);
    a("name", v.name);
    a("exp", v.experience);
    a("lead", v.leadership);
    a("int", v.integrity);
    a("crisis", v.crisis);
    a("comm", v.communication);
    a("loyal", v.loyalty);
    a("traits", v.traits);
    a("prefs", v.preferences);
    a("stress", v.stress);
    a("mood", v.mood);
    a("trust", v.directorTrust);
    a("rel", v.relations);
    a("mem", v.memories);
    a("career", v.career);
    a("decision", v.lastDecision);
    a("reason", v.lastReason);
    a("advice", v.adviceOption);
    a("advice_bias", v.adviceBias);
    a("avail", v.available);
}

struct Position {
    std::string title;
    Id holder = kNone; ///< official
    bool acting = false;
    SimTime since = 0;
    PostRole role = PostRole::Chief;
    int branches = 0;    ///< bit set of the branches this post answers for
    Id district = kNone; ///< for district commanders
};
inline void io(auto& a, Position& v) {
    a("title", v.title);
    a("holder", v.holder);
    a("acting", v.acting);
    a("since", v.since);
    a("role", v.role);
    a("branches", v.branches);
    a("district", v.district);
}

struct ReformProgress {
    Reform kind = Reform::IndependentOversight;
    SimTime ends = 0;
    bool complete = false;
};
inline void io(auto& a, ReformProgress& v) {
    a("k", v.kind);
    a("ends", v.ends);
    a("done", v.complete);
}

struct AgencyStats {
    int handled = 0, resolved = 0, expired = 0, mutualAid = 0, disputes = 0, misconduct = 0, hired = 0, left = 0, promoted = 0;
    double responseSeconds = 0;
    int responses = 0;
};
inline void io(auto& a, AgencyStats& v) {
    a("handled", v.handled);
    a("resolved", v.resolved);
    a("expired", v.expired);
    a("aid", v.mutualAid);
    a("disputes", v.disputes);
    a("misconduct", v.misconduct);
    a("hired", v.hired);
    a("left", v.left);
    a("promoted", v.promoted);
    a("resp_s", v.responseSeconds);
    a("resp_n", v.responses);
}

/// Running totals of the daily cycle, and the career events that keep an agency staffed.
struct OperationsStats {
    std::array<double, kDutyCount> minutes{}; ///< person-minutes per kind of duty
    int briefings = 0, breaks = 0, missedBreaks = 0, handovers = 0, missedHandovers = 0, community = 0;
    int reportsDue = 0, services = 0, callBacks = 0;
    double reportsFiled = 0;
    int applicants = 0, graduates = 0, academyFailures = 0, confirmed = 0, released = 0;
    int reviews = 0, coached = 0, transfers = 0, retired = 0, resigned = 0;
};
inline void io(auto& a, OperationsStats& v) {
    a("minutes", v.minutes);
    a("briefings", v.briefings);
    a("breaks", v.breaks);
    a("missed_breaks", v.missedBreaks);
    a("handovers", v.handovers);
    a("missed_handovers", v.missedHandovers);
    a("community", v.community);
    a("reports_due", v.reportsDue);
    a("reports_filed", v.reportsFiled);
    a("services", v.services);
    a("call_backs", v.callBacks);
    a("applicants", v.applicants);
    a("graduates", v.graduates);
    a("academy_failures", v.academyFailures);
    a("confirmed", v.confirmed);
    a("released", v.released);
    a("reviews", v.reviews);
    a("coached", v.coached);
    a("transfers", v.transfers);
    a("retired", v.retired);
    a("resigned", v.resigned);
}

/// One line of an agency's monthly record, from which the effect of its leaders can be read.
struct MonthRecord {
    int month = 0, strength = 0, resolved = 0, expired = 0;
    double morale = 0, skill = 0, reputation = 0, command = 0, responseMinutes = 0, backlog = 0, balance = 0;
};
inline void io(auto& a, MonthRecord& v) {
    a("month", v.month);
    a("strength", v.strength);
    a("resolved", v.resolved);
    a("expired", v.expired);
    a("morale", v.morale);
    a("skill", v.skill);
    a("reputation", v.reputation);
    a("command", v.command);
    a("response_min", v.responseMinutes);
    a("backlog", v.backlog);
    a("balance", v.balance);
}

struct Agency {
    Id id = kNone;
    std::string key, name, shortName, colour;
    std::array<bool, kCapabilityCount> can{};
    std::vector<JurisdictionDef> jurisdiction;
    std::vector<std::string> legalAuthority, legalLimits;
    std::vector<Id> facilities, vehicles;
    std::vector<Position> positions; ///< chief first, then deputies, division commanders and district commanders
    AgencyTier tier = AgencyTier::Municipal;
    std::array<double, kBranchCount> staffing{}; ///< share of the members in each branch; adds up to 1
    std::array<double, kBranchCount> command{};  ///< how well each branch is led in practice, 0..1; follows the leaders slowly
    double supervisorShare = 0.2;
    int academyDays = 120, probationDays = 180, retirementAge = 63;
    double equipment = 0.8;       ///< state of the equipment store, 0..1
    double dispatchQuality = 0.6; ///< of the communications desk on the present shift
    double vigilance = 0.5;       ///< reach of the professional standards department
    double handoverQuality = 0.7; ///< how much one shift tells the next
    double backlog = 0;           ///< reports nobody has completed
    double caseMinutes = 0;       ///< investigators' time not yet spent on a case
    double recruitDrive = 0;      ///< extra interest in the next recruitment round
    double spentWelfare = 0, spentEquipment = 0, spentOverhead = 0, spentOversight = 0;
    double spentRecruitment = 0, spentOutreach = 0, spentJointOperations = 0;
    double legacyTrainingLedger = 0; ///< pre-v6 mixed programme spending; cannot be classified reliably
    OperationsStats ops;
    std::vector<MonthRecord> record;
    int authorisedStrength = 0;
    double patrolShare = 0.6;
    double budgetShare = 0; ///< share of the security envelope
    double balance = 0;
    double spentPayroll = 0, spentFleet = 0, spentTraining = 0, spentReform = 0; ///< since the start
    std::array<double, kPolicyCount> directive{}, effective{};
    double reputation = 0.6, culture = 0.6;
    std::vector<ReformProgress> reforms;
    std::vector<double> cooperation; ///< with every agency, 0..1
    AgencyStats stats, monthStats;
    std::vector<std::string> history;
};
inline void io(auto& a, Agency& v) {
    a("id", v.id);
    a("key", v.key);
    a("name", v.name);
    a("short", v.shortName);
    a("colour", v.colour);
    a("can", v.can);
    a("jur", v.jurisdiction);
    a("authority", v.legalAuthority);
    a("limits", v.legalLimits);
    a("fac", v.facilities);
    a("veh", v.vehicles);
    a("pos", v.positions);
    a("auth", v.authorisedStrength);
    a("patrol", v.patrolShare);
    a("share", v.budgetShare);
    a("bal", v.balance);
    a("pay", v.spentPayroll);
    a("fleet", v.spentFleet);
    a("train", v.spentTraining);
    a("recruitment_cost", v.spentRecruitment);
    a("outreach_cost", v.spentOutreach);
    a("joint_operations_cost", v.spentJointOperations);
    a("legacy_training_ledger", v.legacyTrainingLedger);
    a("reform_cost", v.spentReform);
    a("dir", v.directive);
    a("eff", v.effective);
    a("rep", v.reputation);
    a("culture", v.culture);
    a("reforms", v.reforms);
    a("coop", v.cooperation);
    a("stats", v.stats);
    a("month", v.monthStats);
    a("tier", v.tier);
    a("staffing", v.staffing);
    a("command", v.command);
    a("supervisors", v.supervisorShare);
    a("academy_days", v.academyDays);
    a("probation_days", v.probationDays);
    a("retirement_age", v.retirementAge);
    a("equipment", v.equipment);
    a("dispatch", v.dispatchQuality);
    a("vigilance", v.vigilance);
    a("handover", v.handoverQuality);
    a("backlog", v.backlog);
    a("case_minutes", v.caseMinutes);
    a("drive", v.recruitDrive);
    a("welfare", v.spentWelfare);
    a("equipment_cost", v.spentEquipment);
    a("overhead", v.spentOverhead);
    a("oversight_cost", v.spentOversight);
    a("ops", v.ops);
    a("record", v.record);
    a("history", v.history);
}

struct Civilian {
    Id id = kNone, home = kNone, work = kNone, node = kNone, mover = kNone, inside = kNone;
    CivilianState state = CivilianState::Home, destinationState = CivilianState::Home;
    TravelMode mode = TravelMode::Drive;
    Id destination = kNone;
    int workMinute = 540; ///< minute of the day at which work starts
    double bravery = 0.5, empathy = 0.5, trust = 0.6;
    Reaction reaction = Reaction::None;
    SimTime reactionUntil = 0;
    int trips = 0, injuries = 0;
    int chain = 0; ///< invalidates routine events scheduled before a hospital stay
    Body body;     ///< `node`, `mover` and `inside` above are the same facts in the terms of the daily routine
};
inline void io(auto& a, Civilian& v) {
    a("id", v.id);
    a("h", v.home);
    a("w", v.work);
    a("n", v.node);
    a("mv", v.mover);
    a("in", v.inside);
    a("s", v.state);
    a("ds", v.destinationState);
    a("m", v.mode);
    a("dst", v.destination);
    a("wm", v.workMinute);
    a("br", v.bravery);
    a("em", v.empathy);
    a("tr", v.trust);
    a("re", v.reaction);
    a("ru", v.reactionUntil);
    a("trips", v.trips);
    a("inj", v.injuries);
    a("ch", v.chain);
    a("body", v.body);
}

/// Parts of a trip: out of the place to the street, along the network, in to the destination. Direct joins two places that share
/// a street or a plot.
enum class Stage : int { Depart, Network, Arrive, Direct, Count };

/// A point on an immutable longitudinal trajectory, in simulated seconds and metres from the track start.
struct TrafficKnot {
    double time = 0, metres = 0;
};
inline void io(auto& a, TrafficKnot& v) {
    a("t", v.time);
    a("s", v.metres);
}

/// A trip in progress. Slots are reused, because a trip is not an entity; `generation` invalidates events of an earlier one.
/// A stretch on which a vehicle leaves the middle of its lane, `aside` metres to the right.
struct Swerve {
    double from = 0, to = 0, aside = 0;
};
inline void io(auto& a, Swerve& v) {
    a("f", v.from);
    a("t", v.to);
    a("a", v.aside);
}

struct Mover {
    MoverKind kind = MoverKind::Civilian;
    Id owner = kNone;
    int generation = 0;
    bool active = false;
    double speedFactor = 1;
    TravelMode mode = TravelMode::Drive;
    std::vector<Id> path;            ///< edges
    int step = 0;                    ///< index of the edge being travelled
    Id node = kNone, target = kNone; ///< node the current edge started at, and the destination
    SimTime entered = 0, leaves = 0;
    Place from, to;
    Id vehicle = kNone;                     ///< being driven, if any
    Stage stage = Stage::Network;           ///< older saves know no other
    Id on = kNone;                          ///< edge whose traffic load includes this mover
    SimTime trafficDelay = 0;               ///< signal/headway delay on this network stretch
    SimTime obstructionDelay = 0;           ///< additional travel time assigned at admission for stationary obstructions
    std::vector<TrafficKnot> trafficMotion; ///< planned continuous motion for the current land-road network stretch
    bool distancePrepaid = true;            ///< old saves charged the planned route at departure; do not charge those trips again
    double pace = 0;                        ///< m/s at the end of the present stretch
    bool priority = false;                  ///< blue lights: others make way, and signals are passed with care
    std::vector<Swerve> swerves;            ///< on the present stretch
    double swervesOver = 0;                 ///< length of that stretch
};
inline void io(auto& a, Mover& v) {
    a("k", v.kind);
    a("o", v.owner);
    a("g", v.generation);
    a("on", v.active);
    a("sf", v.speedFactor);
    a("m", v.mode);
    a("p", v.path);
    a("i", v.step);
    a("n", v.node);
    a("t", v.target);
    a("t0", v.entered);
    a("t1", v.leaves);
    a("from", v.from);
    a("to", v.to);
    a("veh", v.vehicle);
    a("stage", v.stage);
    a("ld", v.on);
    a("traffic_delay", v.trafficDelay);
    a("obstruction_delay", v.obstructionDelay);
    a("traffic_motion", v.trafficMotion);
    a("distance_prepaid", v.distancePrepaid);
    a("pace", v.pace);
    a("priority", v.priority);
    a("swerves", v.swerves);
    a("swerves_over", v.swervesOver);
}

struct ServiceVehicle { ///< the working day of a bus, delivery van, vessel or recovery truck
    Id mover = kNone, district = kNone, node = kNone;
    std::vector<Id> stops;
    int next = 0;
    int served = 0;
    Id vehicle = kNone, job = kNone; ///< itself, and for a recovery truck the vehicle it is fetching
};
inline void io(auto& a, ServiceVehicle& v) {
    a("mv", v.mover);
    a("d", v.district);
    a("n", v.node);
    a("stops", v.stops);
    a("next", v.next);
    a("served", v.served);
    a("veh", v.vehicle);
    a("job", v.job);
}

struct Incident {
    Id id = kNone, type = kNone, reportedType = kNone;
    IncidentStatus status = IncidentStatus::Undetected;
    double severity = 0, reportedSeverity = 0, certainty = 0;
    Id district = kNone, edge = kNone, node = kNone, building = kNone;
    SimTime created = 0, reported = 0, arrived = 0, closed = 0;
    Id lead = kNone, parent = kNone, subject = kNone, subjectPerson = kNone;
    std::vector<double> work; ///< outstanding unit-minutes per need
    std::vector<Id> units, assisting;
    int casualties = 0;
    bool blocking = false, disputed = false;
    std::string outcome;
};
inline void io(auto& a, Incident& v) {
    a("id", v.id);
    a("ty", v.type);
    a("rty", v.reportedType);
    a("st", v.status);
    a("sev", v.severity);
    a("rsev", v.reportedSeverity);
    a("cert", v.certainty);
    a("d", v.district);
    a("e", v.edge);
    a("n", v.node);
    a("b", v.building);
    a("t0", v.created);
    a("tr", v.reported);
    a("ta", v.arrived);
    a("tc", v.closed);
    a("lead", v.lead);
    a("par", v.parent);
    a("sub", v.subject);
    a("subp", v.subjectPerson);
    a("work", v.work);
    a("units", v.units);
    a("aid", v.assisting);
    a("cas", v.casualties);
    a("blk", v.blocking);
    a("disp", v.disputed);
    a("out", v.outcome);
}

struct Investigation {
    Id id = kNone, incident = kNone, agency = kNone, subjectAgency = kNone, subjectPerson = kNone;
    std::string title, finding;
    double effort = 10, progress = 0, evidence = 0.5;
    SimTime opened = 0, closed = 0;
    bool accountability = false, reviewed = false, open = true, substantiated = false;
    Id investigator = kNone; ///< person who leads the case
    bool oversight = false;  ///< held by the oversight commission; `agency` is then kNone
};
inline void io(auto& a, Investigation& v) {
    a("id", v.id);
    a("inc", v.incident);
    a("ag", v.agency);
    a("sub", v.subjectAgency);
    a("subp", v.subjectPerson);
    a("title", v.title);
    a("finding", v.finding);
    a("effort", v.effort);
    a("prog", v.progress);
    a("evid", v.evidence);
    a("t0", v.opened);
    a("t1", v.closed);
    a("acc", v.accountability);
    a("rev", v.reviewed);
    a("open", v.open);
    a("subst", v.substantiated);
    a("lead", v.investigator);
    a("oversight", v.oversight);
}

/// Loss of one component of the target. Physics/Fracture.h says which part of the target a cell is.
struct Hit {
    int cell = 0;
    double skin = 0, body = 0; ///< windows, and the wall, surface or panel behind them; 0..1
};
inline void io(auto& a, Hit& v) {
    a("c", v.cell);
    a("s", v.skin);
    a("b", v.body);
}

/// One repair job. An open record is what is broken: nothing else stores it, so closing the record is the only way to mend
/// anything.
struct Damage {
    Id id = kNone, incident = kNone, target = kNone, contractor = kNone;
    TargetKind kind = TargetKind::Road;
    RecoveryStage stage = RecoveryStage::Occurred;
    double severity = 0, x = 0, y = 0;
    double cost = 0, paid = 0, materials = 0, labour = 0, done = 0; ///< currency, tonnes, crew-days
    int crews = 0, reworks = 0, priority = 0;
    bool closesRoad = false, replacement = false;
    std::string label;
    std::array<SimTime, kRecoveryStageCount> reached{};
    DamageCause cause = DamageCause::Impact;
    int cell = 0;          ///< component where it began
    std::vector<Hit> hits; ///< ascending by cell; emptied when the repair passes inspection
    Id cordon = kNone;     ///< street closed in front of a building until the debris is cleared
    StallReason stall = StallReason::None;
    int idleDays = 0;   ///< in a row, on site
    int setbacks = 0;   ///< times that new damage undid finished work
    int standDowns = 0; ///< times that the contractor left before the work was done
};
inline void io(auto& a, Damage& v) {
    a("id", v.id);
    a("inc", v.incident);
    a("tgt", v.target);
    a("con", v.contractor);
    a("k", v.kind);
    a("st", v.stage);
    a("sev", v.severity);
    a("x", v.x);
    a("y", v.y);
    a("cost", v.cost);
    a("paid", v.paid);
    a("mat", v.materials);
    a("lab", v.labour);
    a("done", v.done);
    a("crews", v.crews);
    a("rework", v.reworks);
    a("prio", v.priority);
    a("closes", v.closesRoad);
    a("repl", v.replacement);
    a("label", v.label);
    a("at", v.reached);
    a("cause", v.cause);
    a("cell", v.cell);
    a("hits", v.hits);
    a("cordon", v.cordon);
    a("stall", v.stall);
    a("idle", v.idleDays);
    a("setbacks", v.setbacks);
    a("left", v.standDowns);
}

struct Contractor {
    std::string name;
    int crews = 0, busy = 0, completed = 0;
    int baseCrews = 0;
    double productivity = 1;
    bool roads = true, buildings = true, vehicles = false;
};
inline void io(auto& a, Contractor& v) {
    a("name", v.name);
    a("crews", v.crews);
    a("busy", v.busy);
    a("done", v.completed);
    a("base", v.baseCrews);
    a("prod", v.productivity);
    a("roads", v.roads);
    a("bld", v.buildings);
    a("veh", v.vehicles);
}

/// Something a commander asks the Director to decide. The deputy director's office settles it if the Director does not.
struct Request {
    Id id = kNone, agency = kNone;
    RequestKind kind = RequestKind::Funding;
    int detail = 0;
    double amount = 0;
    SimTime created = 0;
    std::string text, resolution;
    bool open = true;
};
inline void io(auto& a, Request& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("k", v.kind);
    a("detail", v.detail);
    a("amount", v.amount);
    a("t", v.created);
    a("text", v.text);
    a("res", v.resolution);
    a("open", v.open);
}

/// A standing agreement on which of two agencies leads a kind of incident that both claim.
struct Protocol {
    Id lead = kNone, other = kNone, type = kNone;
    SimTime since = 0, until = 0;
    int used = 0;
};
inline void io(auto& a, Protocol& v) {
    a("lead", v.lead);
    a("other", v.other);
    a("type", v.type);
    a("t0", v.since);
    a("t1", v.until);
    a("used", v.used);
}

/// Two agencies pooling investigators for a limited time.
struct JointOperation {
    Id a = kNone, b = kNone;
    SimTime started = 0, ends = 0;
    bool complete = false;
};
inline void io(auto& a, JointOperation& v) {
    a("a", v.a);
    a("b", v.b);
    a("t0", v.started);
    a("t1", v.ends);
    a("done", v.complete);
}

/// Advice from the oversight commission. The agency answers first; the Director may overrule a refusal.
struct Recommendation {
    Id id = kNone, agency = kNone;
    Policy policy = Policy::Transparency;
    double level = 0.7;
    SimTime issued = 0;
    AdviceStatus status = AdviceStatus::Open;
    std::string text;
};
inline void io(auto& a, Recommendation& v) {
    a("id", v.id);
    a("ag", v.agency);
    a("policy", v.policy);
    a("level", v.level);
    a("t", v.issued);
    a("st", v.status);
    a("text", v.text);
}

/// The commission belongs to no agency. The Director decides its funding but neither its cases nor its findings.
struct Oversight {
    double funding = 0.5, spent = 0;
    Id nextAudit = 0;
    int audits = 0, cases = 0, findings = 0;
    std::vector<Recommendation> recommendations;
};
inline void io(auto& a, Oversight& v) {
    a("funding", v.funding);
    a("spent", v.spent);
    a("next", v.nextAudit);
    a("audits", v.audits);
    a("cases", v.cases);
    a("findings", v.findings);
    a("recommendations", v.recommendations);
}

struct LogEntry {
    int64_t seq = 0;
    SimTime t = 0;
    LogCategory category = LogCategory::System;
    int level = 0; ///< 0 routine, 1 notable, 2 serious
    Id agency = kNone, incident = kNone;
    std::string text;
};
inline void io(auto& a, LogEntry& v) {
    a("seq", v.seq);
    a("t", v.t);
    a("c", v.category);
    a("lv", v.level);
    a("ag", v.agency);
    a("inc", v.incident);
    a("text", v.text);
}

struct DayRecord {
    int day = 0;
    double confidence = 0, responseMinutes = 0, recoveryFunds = 0, congestion = 0;
    int incidents = 0, resolved = 0, casualties = 0, openDamage = 0, roadsClosed = 0, personnel = 0, vehiclesReady = 0;
    double morale = 0; ///< mean over everybody employed
};
inline void io(auto& a, DayRecord& v) {
    a("day", v.day);
    a("confidence", v.confidence);
    a("response_min", v.responseMinutes);
    a("recovery_funds", v.recoveryFunds);
    a("congestion", v.congestion);
    a("incidents", v.incidents);
    a("resolved", v.resolved);
    a("casualties", v.casualties);
    a("open_damage", v.openDamage);
    a("roads_closed", v.roadsClosed);
    a("personnel", v.personnel);
    a("vehicles_ready", v.vehiclesReady);
    a("morale", v.morale);
}

enum class CommandType : int {
    AppointLeader,
    DismissLeader,
    SetPolicy,
    SetPriority,
    SetBudgetShare,
    AuthoriseReform,
    SetCooperation,
    DecideRequest,
    ReviewInvestigation,
    SetRecoveryBudget,
    PrioritiseDamage,
    ReportPhysicalDamage,
    AdviseOfficial,
    TriggerIncident,
    ReportImpact,
    EnableOfficers, ///< moves a city from an older save to the officer model
    FocusOfficer,   ///< a = person, b = 1 to follow as an important character, 0 to stop
    AdviseOfficer,  ///< a = person, b = Activity or -1, c = Approach or -1, x = strength
    SetStaffing,
    SetStrength,
    SetOversightFunding,
    AnswerRecommendation,
    SetProtocol,
    SetProfile,          ///< a = Profile: how often things come to a fight; a setting of the game, not an order of the minister
    BeginCampaign,       ///< turns this city into one of Operations Mode, for good
    OperationsSetting,   ///< a = CampaignSetting, x = value
    OperationsDeploy,    ///< a = unit, b = 0 send, 1 send as a reserve, 2 call back, 3 use the reserve
    OperationsOrder,     ///< a = combat::Will of the crews; 4 lets the commanders decide, 5 takes command back
    OperationsRequest,   ///< a = TeamKind: the nearest such team, b = 1 as a reserve
    ReportInjury,        ///< a = 4 * id + 1 for a resident, + 2 for an officer; x = severity: somebody hurt by a player on foot
    EstablishAirService, ///< a = agency; b = 1: a new city that has one from the beginning
    CommandTogether,     ///< tasks are recorded and watched over from now on, see Command/
    GroupMember,         ///< a = group, b = vehicle or none to dissolve it, c = 1 takes the vehicle out
    GroupTask,           ///< a = group, b = GroupOrder, c = its incident or district
    Count
};
constexpr const char* kCommandNames[] = {"appoint_leader",
                                         "dismiss_leader",
                                         "set_policy",
                                         "set_priority",
                                         "set_budget_share",
                                         "authorise_reform",
                                         "set_cooperation",
                                         "decide_request",
                                         "review_investigation",
                                         "set_recovery_budget",
                                         "prioritise_damage",
                                         "report_physical_damage",
                                         "advise_official",
                                         "trigger_incident",
                                         "report_impact",
                                         "enable_officers",
                                         "focus_officer",
                                         "advise_officer",
                                         "set_staffing",
                                         "set_strength",
                                         "set_oversight_funding",
                                         "answer_recommendation",
                                         "set_protocol",
                                         "set_profile",
                                         "begin_campaign",
                                         "operations_setting",
                                         "operations_deploy",
                                         "operations_order",
                                         "operations_request",
                                         "report_injury",
                                         "establish_air_service",
                                         "command_together",
                                         "group_member",
                                         "group_task"};

/// Every outside influence on the simulation is a command. Scenario + seed + command list reproduces a run exactly.
struct Command {
    SimTime t = 0;
    CommandType type = CommandType::SetPolicy;
    Id a = kNone, b = kNone, c = kNone;
    double x = 0;
};
inline void io(auto& a, Command& v) {
    a("t", v.t);
    a("type", v.type);
    a("a", v.a);
    a("b", v.b);
    a("c", v.c);
    a("x", v.x);
}

/// Version 4 gave every person and vehicle a physical place. Version 3 joined the damage, officer, agency and establishment
/// formats. Older saves are converted when they are loaded.
constexpr int kOldestSaveVersion = 1, kSaveVersion = 10;
constexpr int kMostFocused = 12; ///< officers who may be advised from outside at the same time

/// Regional extensions: true world facts are not automatically institutional knowledge.
struct CrimeNetwork {
    Id district = kNone;
    std::vector<Id> members;
    double influence = 0.5;
    int findings = 0;
    double funds = 0; ///< what their offences brought in
    int arms = 0;     ///< illegal weapons in the hands of the group
    int joined = 0, left = 0;
    Id leader = kNone;
    double morale = 0.6, fatigue = 0;
    int clashes = 0, hurt = 0, dead = 0, successions = 0;
};
inline void io(auto& a, CrimeNetwork& v) {
    a("district", v.district);
    a("members", v.members);
    a("influence", v.influence);
    a("findings", v.findings);
    // Only groups that live on have these, so that cities without them are saved as before.
    if (std::remove_cvref_t<decltype(a)>::kReading || v.funds != 0 || v.arms || v.joined || v.left) {
        a("funds", v.funds);
        a("arms", v.arms);
        a("joined", v.joined);
        a("left", v.left);
    }
    const CrimeNetwork fresh;
    if (std::remove_cvref_t<decltype(a)>::kReading || v.leader != kNone || v.dead || v.morale != fresh.morale ||
        v.fatigue != fresh.fatigue || v.clashes || v.hurt || v.successions) {
        a("leader", v.leader);
        a("morale", v.morale);
        a("fatigue", v.fatigue);
        a("clashes", v.clashes);
        a("hurt", v.hurt);
        a("dead", v.dead);
        a("successions", v.successions);
    }
}
struct CrimeLink {
    Id incident = kNone, network = kNone;
    bool reviewed = false, supported = false;
};
inline void io(auto& a, CrimeLink& v) {
    a("incident", v.incident);
    a("network", v.network);
    a("reviewed", v.reviewed);
    a("supported", v.supported);
}
enum class CrowdIntent : int { Participate, Observe, Disrupt };
struct CrowdMember {
    Id civilian = kNone;
    CrowdIntent intent = CrowdIntent::Participate;
    double agitation = 0;
    bool departed = false, disorder = false;
};
inline void io(auto& a, CrowdMember& v) {
    a("civilian", v.civilian);
    a("intent", v.intent);
    a("agitation", v.agitation);
    a("departed", v.departed);
    a("disorder", v.disorder);
}
struct Gathering {
    Id incident = kNone;
    std::vector<CrowdMember> members;
    bool closed = false, disorderReported = false;
};
inline void io(auto& a, Gathering& v) {
    a("incident", v.incident);
    a("members", v.members);
    a("closed", v.closed);
    a("disorder_reported", v.disorderReported);
}
struct CollisionRecord {
    Id incident = kNone, vehicle = kNone, driver = kNone;
    SimTime treated = 0;
    bool injured = false, admitted = false, medicalResponse = false;
};
inline void io(auto& a, CollisionRecord& v) {
    a("incident", v.incident);
    a("vehicle", v.vehicle);
    a("driver", v.driver);
    a("treated", v.treated);
    a("injured", v.injured);
    a("admitted", v.admitted);
    a("medical_response", v.medicalResponse);
}
struct AgencyReport {
    Id incident = kNone, agency = kNone, type = kNone;
    SimTime received = 0, updated = 0;
    double severity = 0, certainty = 0;
    bool observed = false;
    Id initialType = kNone;
    double initialSeverity = 0, initialCertainty = 0;
};
inline void io(auto& a, AgencyReport& v) {
    a("incident", v.incident);
    a("agency", v.agency);
    a("type", v.type);
    a("received", v.received);
    a("updated", v.updated);
    a("severity", v.severity);
    a("certainty", v.certainty);
    a("observed", v.observed);
    a("initial_type", v.initialType);
    a("initial_severity", v.initialSeverity);
    a("initial_certainty", v.initialCertainty);
}
struct RegionalBrief {
    SimTime at = 0;
    int reported = 0, serious = 0, uncertain = 0, inquiries = 0, linkedFindings = 0;
};
inline void io(auto& a, RegionalBrief& v) {
    a("at", v.at);
    a("reported", v.reported);
    a("serious", v.serious);
    a("uncertain", v.uncertain);
    a("inquiries", v.inquiries);
    a("linked_findings", v.linkedFindings);
}
struct RegionalLife {
    bool enabled = false;
    Rng rng;
    std::vector<CrimeNetwork> networks;
    std::vector<CrimeLink> links;
    std::vector<Gathering> gatherings;
    std::vector<CollisionRecord> collisions;
    std::vector<AgencyReport> reports;
    RegionalBrief brief;
};
inline void io(auto& a, RegionalLife& v) {
    a("enabled", v.enabled);
    a("rng", v.rng);
    a("networks", v.networks);
    a("links", v.links);
    a("gatherings", v.gatherings);
    a("collisions", v.collisions);
    a("reports", v.reports);
    a("brief", v.brief);
}

struct World {
    int saveVersion = kSaveVersion;
    int migratedFrom = 0; ///< version of the older save this city was converted from; such a city cannot be replayed
    /// Every member has a character of their own. A city from a version 1 save runs without until EnableOfficers is applied.
    bool individualOfficers = true;
    Scenario scenario;
    uint64_t seed = 0;
    std::array<Rng, static_cast<size_t>(Stream::Count)> rng{};
    SimTime now = 0;
    uint64_t eventSeq = 0, eventsProcessed = 0;
    std::vector<Event> events; ///< binary heap ordered by (t, seq)

    std::vector<District> districts;
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::vector<Building> buildings;
    std::vector<Lot> lots; ///< marked kerbside spaces of an imported map
    std::vector<Vehicle> vehicles;
    std::vector<Person> people;
    std::vector<Unit> units;
    std::vector<Official> officials;
    std::vector<Agency> agencies;
    std::vector<Civilian> civilians;
    std::vector<Mover> movers;
    std::vector<Id> freeMovers;
    std::vector<ServiceVehicle> buses, vans, vessels, tows;
    std::vector<Id> towQueue;        ///< vehicles waiting to be recovered
    std::vector<Incident> incidents; ///< all incidents; index is the id
    std::vector<Id> activeIncidents;
    std::vector<Investigation> investigations;
    std::vector<Damage> damages;
    std::vector<Contractor> contractors;
    std::vector<Request> requests;
    std::vector<Protocol> protocols;
    std::vector<JointOperation> jointOperations;
    Oversight oversight;
    std::vector<LogEntry> log; ///< most recent entries only
    std::vector<DayRecord> days;
    std::vector<Command> commands;

    Weather weather = Weather::Clear;
    std::array<double, kPriorityCount> priorities{0.5, 0.5, 0.5, 0.5, 0.5};
    double recoveryFunds = 0, recoveryAnnual = 0, recoverySpent = 0, materials = 0;
    double securityEnvelope = 0; ///< per year
    double economyIndex = 1;
    int64_t logSeq = 0;
    uint64_t logHash = 0xcbf29ce484222325ull;
    DayRecord today;
    double todayResponse = 0;
    int todayResponses = 0;
    std::array<int64_t, 3> tripsByMode{};
    int64_t reroutes = 0, strandedTrips = 0;
    int64_t spacesTaken = 0, unparked = 0; ///< drivers who had to look again, and who found nothing legal

    std::vector<Officer> officers; ///< same index as `people`
    std::vector<Scene> scenes;
    std::vector<Conduct> conduct;
    std::vector<Message> messages; ///< most recent only
    OfficerModel officerModel;
    OfficerStats officerStats;
    RegionalLife regional;
    Society society;
    Campaign campaign; ///< Operations Mode
    LawState law;
    EmergencyState emergency;
    AviationState aviation; ///< helicopters, see Aviation/
    Tasking tasking;
    est::State establishment; ///< officials' profiles, divisions, equipment and accountability; see Establishment/
};
inline void io(auto& a, World& v) {
    a("save_version", v.saveVersion);
    a("migrated_from", v.migratedFrom);
    a("individual_officers", v.individualOfficers);
    a("scenario", v.scenario);
    a("seed", v.seed);
    a("rng", v.rng);
    a("now", v.now);
    a("event_seq", v.eventSeq);
    a("events_processed", v.eventsProcessed);
    a("events", v.events);
    a("districts", v.districts);
    a("nodes", v.nodes);
    a("edges", v.edges);
    a("buildings", v.buildings);
    if (std::remove_reference_t<decltype(a)>::kReading || !v.lots.empty()) a("lots", v.lots);
    a("vehicles", v.vehicles);
    a("people", v.people);
    a("units", v.units);
    a("officials", v.officials);
    a("agencies", v.agencies);
    a("civilians", v.civilians);
    a("movers", v.movers);
    a("free_movers", v.freeMovers);
    a("buses", v.buses);
    a("vans", v.vans);
    a("vessels", v.vessels);
    a("tows", v.tows);
    a("tow_queue", v.towQueue);
    a("incidents", v.incidents);
    a("active_incidents", v.activeIncidents);
    a("investigations", v.investigations);
    a("damages", v.damages);
    a("contractors", v.contractors);
    a("requests", v.requests);
    a("protocols", v.protocols);
    a("joint_operations", v.jointOperations);
    a("oversight", v.oversight);
    a("log", v.log);
    a("days", v.days);
    a("commands", v.commands);
    a("weather", v.weather);
    a("priorities", v.priorities);
    a("recovery_funds", v.recoveryFunds);
    a("recovery_annual", v.recoveryAnnual);
    a("recovery_spent", v.recoverySpent);
    a("materials", v.materials);
    a("security_envelope", v.securityEnvelope);
    a("economy_index", v.economyIndex);
    a("log_seq", v.logSeq);
    a("log_hash", v.logHash);
    a("today", v.today);
    a("today_response", v.todayResponse);
    a("today_responses", v.todayResponses);
    a("trips_by_mode", v.tripsByMode);
    a("reroutes", v.reroutes);
    a("stranded_trips", v.strandedTrips);
    a("spaces_taken", v.spacesTaken);
    a("unparked", v.unparked);
    a("officers", v.officers);
    a("scenes", v.scenes);
    a("conduct", v.conduct);
    a("messages", v.messages);
    a("officer_model", v.officerModel);
    a("officer_stats", v.officerStats);
    a("establishment", v.establishment);
    a("emergency", v.emergency);
    a("regional", v.regional);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.society.enabled) a("society", v.society);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.law.enabled) a("law", v.law);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.campaign.on) a("campaign", v.campaign);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.aviation.enabled) a("aviation", v.aviation);
    if (std::remove_cvref_t<decltype(a)>::kReading || v.tasking.enabled) a("tasking", v.tasking);
}

} // namespace metro
